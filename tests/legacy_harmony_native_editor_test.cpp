// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>

using namespace armix::builtin_fx;
using B=armix::ui::BuiltInFxBypass;
using S=armix::harmony::Settings;
namespace {
void check(bool v,const char* reason){if(!v){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T> T& find(juce::Component& c,const char* id){
    auto* view=dynamic_cast<T*>(c.findChildWithID(id));check(view,"actual control mounted");return *view;
}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    ChannelHarmonyProcessor p;p.prepareToPlay(48000.,128);p.sealForRealtime();
    check(p.isReady(),"legacy Harmonice actual processor prepared");
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* face=dynamic_cast<LegacyHarmonyNativeEditor*>(editor.get());check(face,"actual FX rack editor factory");
    bool active=true;unsigned seq=0,toggles=0;auto gate=B::none;
    constexpr std::uint64_t guide=9007199254741053ULL;
    const LegacyHarmonyNativeEditor::Host host{
        "CH03 / FX 1",[&]{return active;},[]{return true;},[&](S s){return p.queueAccepted(s,++seq);},
        [&]{return gate;},[&]{++toggles;},[]{return std::vector<LegacyHarmonyNativeEditor::Source>{{guide,"Music Player"}};},
        {},[](const juce::String&)->std::optional<S>{S s;s.key=3;s.wet=.4f;return s;},{}
    };
    face->bindHost(host);
    auto settle=[&]{p.consumeRealtimeEdits();ChannelHarmonyProcessor::Completion a;
        check(p.pollCompletion(a)&&a.requestId==seq&&a.applied,"real RT ACK");
        if(editor)face->refresh();};
    auto click=[&](const char* id){find<juce::Button>(*face,id).onClick();};
    auto render=[&]{return face->createComponentSnapshot(face->getLocalBounds(),true,1.f);};
    const auto bright=render();
    check(bright.getWidth()==800&&bright.getHeight()==345,"approved compact geometry");
    if(argc==2){
        const juce::File file(argv[1]);check(!file.exists()||file.deleteFile(),"remove stale capture");
        juce::FileOutputStream out(file);check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(bright,out),"write native capture");
    }
    click("harm.guide-1");check(!p.musicSourceChannel()&&p.acceptedSettings().guideMode==0,"no premature guide activation");
    settle();check(p.musicSourceChannel()==guide&&p.acceptedSettings().guideChannelId==guide,"exact 64-bit guide key");
    check(find<juce::Button>(*face,"harm.source").isVisible(),"live guide visible");
    check(face->recallUser("existing","Existing"),"portable user preset");settle();
    check(p.acceptedSettings().key==3&&p.musicSourceChannel()==guide,"reuse valid session guide");
    click("harm.note-7");settle();check(!p.musicSourceChannel()&&p.acceptedSettings().key==7,"selecting key returns to Manual");
    click("harm.scale-1");settle();click("harm.voices-5");settle();click("harm.tune");settle();
    check(p.acceptedSettings().scale==1&&p.acceptedSettings().voices==5&&p.acceptedSettings().correction,"scale, voices and tune");
    auto& wet=find<juce::Slider>(*face,"harm.dial-2");
    wet.setValue(57,juce::sendNotificationSync);wet.setValue(64,juce::sendNotificationSync);
    check(p.acceptedSettings().wet<.41f,"dial reads accepted state until receipt");
    settle();settle();check(std::abs(p.acceptedSettings().wet-.64f)<.001f,"coalesced latest dial over freshly accepted base");
    click("harm.guide-1");settle();
    check(face->recallFactory(0),"approved Double Light");
    editor.reset();settle();check(p.acceptedSettings().voiceMode==1&&!p.musicSourceChannel(),"close preserves accepted doubler transition");
    editor=armix::ui::createHostedAudioEditor(p);
    face=dynamic_cast<LegacyHarmonyNativeEditor*>(editor.get());check(face,"reopen editor");face->bindHost(host);
    const auto on=render();gate=B::insert;face->refresh();const auto dim=render();
    check(on.getPixelAt(90,5)==dim.getPixelAt(90,5)&&on.getPixelAt(205,190)!=dim.getPixelAt(205,190),"bypass only dims body");
    click("harm.power");check(toggles==1,"power routes to actual owner");
    click("harm.mode-0");check(p.stateSnapshotQuiescent(),"disabled control cannot queue under bypass");
    active=false;click("harm.power");check(toggles==1,"stale lease cannot change rack power");
    std::cout<<"PASS: legacy Harmonice native rack factory, exact guide ID, actual RT receipts, four control families, preset, close/reopen and bypass\n";
}
