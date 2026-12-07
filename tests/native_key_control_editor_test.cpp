// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/KeyControlProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>
using namespace armix::builtin_fx;
using Bypass=armix::ui::BuiltInFxBypass;
namespace {
void check(bool ok,const char* reason){if(!ok){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T>T& find(juce::Component& root,const char* id){
    auto* p=dynamic_cast<T*>(root.findChildWithID(id));check(p,"native control mounted");return *p;
}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    KeyControlProcessor p;p.prepareToPlay(48000.,128);p.sealForRealtime();
    check(p.isReady(),"actual processor prepared");
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* native=dynamic_cast<KeyControlNativeEditor*>(editor.get());check(native,"native rack factory");
    bool retained=true;auto bypass=Bypass::none;std::uint64_t sequence=0;int powers=0;
    const KeyControlNativeEditor::Host host{[&]{return retained;},[]{return true;},
        [&](int value,std::uint64_t base){return base==p.acceptedRevision()&&p.queueKey(value,++sequence);},
        [&]{return bypass;},[&]{++powers;}};
    native->bindHost(host);
    auto settle=[&]{
        p.consumeRealtimeEdits();KeyControlProcessor::Completion ack;
        check(p.pollCompletion(ack)&&ack.applied&&ack.requestId==sequence,"one real realtime receipt");
    };
    auto snap=[&]{return native->createComponentSnapshot(native->getLocalBounds(),true,1.f);};
    const auto face=snap();check(face.getWidth()==680&&face.getHeight()==266,"authoritative V6.1 face geometry");
    if(argc==2){
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        check(!file.exists()||file.deleteFile(),"remove stale raster");
        juce::FileOutputStream out(file);check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(face,out),"save native raster");
    }
    auto& up=find<juce::Button>(*native,"key.up");
    auto& wheel=find<juce::Component>(*native,"key.wheel");
    up.onClick();up.onClick();
    check(sequence==1&&p.acceptedKey()==0&&!up.isEnabled(),"one in flight; cannot announce the requested value before ACK");
    const auto fence=std::make_shared<std::atomic<std::uint64_t>>(1);
    check(!p.queueMidiKey(-2,fence,1),"MIDI never steals GUI mailbox ownership");
    settle();native->refreshHostState();
    check(p.acceptedKey()==1&&wheel.getDescription()=="+1 semitones"&&up.isEnabled(),"native displays accepted callback state");
    check(wheel.keyPressed(juce::KeyPress(juce::KeyPress::endKey)),"wheel keyboard");
    editor.reset();settle();check(p.acceptedKey()==6,"close leaves host receipt valid");
    editor=armix::ui::createHostedAudioEditor(p);
    native=dynamic_cast<KeyControlNativeEditor*>(editor.get());check(native,"reopen actual editor");
    native->bindHost(host);
    check(!find<juce::Button>(*native,"key.up").isEnabled()&&find<juce::Component>(*native,"key.wheel").getDescription()=="+6 semitones","reopen accepted key and boundary");
    find<juce::Button>(*native,"key.reset").onClick();settle();native->refreshHostState();
    check(p.acceptedKey()==0,"reset uses actual zero");
    check(p.queueMidiKey(-2,fence,1),"MIDI can edit after GUI ACK");
    native->refreshHostState();check(!find<juce::Button>(*native,"key.reset").isEnabled(),"GUI observes MIDI in flight");
    p.consumeRealtimeEdits();p.serviceMidiKey();native->refreshHostState();
    check(p.acceptedKey()==-2&&find<juce::Component>(*native,"key.wheel").getDescription().endsWith("2 semitones"),"MIDI readback visible");
    const auto bright=snap();bypass=Bypass::insert;native->refreshHostState();const auto dim=snap();
    check(bright.getPixelAt(400,5)==dim.getPixelAt(400,5)&&bright.getPixelAt(200,120)!=dim.getPixelAt(200,120),
          "bypass dims body, not chrome");
    find<juce::Button>(*native,"key.power").onClick();check(powers==1,"power delegates to rack");
    retained=false;native->refreshHostState();
    find<juce::Button>(*native,"key.reset").onClick();check(sequence==3&&p.stateSnapshotQuiescent(),"stale insert can't modify state");
    std::cout<<"PASS: mounted KeyControl V6.1, accepted semitones, input boundaries, MIDI contention, power, stale lease and close/reopen\n";
}
