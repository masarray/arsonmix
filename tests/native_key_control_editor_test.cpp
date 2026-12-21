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
    const KeyControlDetentMotion detent{0.f,1.f};
    check(detent.position(0.)==0.f&&detent.position(30.)>0.f&&detent.position(30.)<1.f,
          "detent starts from previous rendered position and rolls");
    check(detent.position(175.)>1.f&&detent.position(310.)==1.f&&detent.pulse(310.)==0.f,
          "bounded mechanical rebound ends at the accepted note, with no glow timer tail");
    const KeyControlDetentMotion down{0.f,-1.f};
    const auto kick=detent.grip(48.),reverse=down.grip(48.),idle=detent.grip(310.);
    check(kick.x>2.f&&reverse.x<-2.f&&kick.scaleY>1.12f&&kick.y<-1.5f&&
          idle.angle==0.f&&idle.scaleY==1.f,"grip leans by direction, stretches and settles");
    const KeyControlDetentMotion end{5.9f,6.f};
    check(end.position(175.)<=6.18f&&end.position(1000.)==6.f,"bounded boundary after a rapid retarget");
    juce::ScopedJuceInitialiser_GUI gui;
    const auto& cap=armix::builtin_fx::detail::keyControlGripLayer();
    check(cap.getPixelAt(0,0).getAlpha()==0,"only geometry outside the metal silhouette is transparent");
    for(int y=9;y<40;++y)for(int x=12;x<50;++x)
        check(cap.getPixelAt(x,y).getAlpha()==255,"metal grip must fully occlude the moving drum");
    check(cap.getPixelAt(16,4).getBrightness()>cap.getPixelAt(16,38).getBrightness()+.28f,
          "a defined chrome highlight contrasts with the lower metal shading");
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
    native->setHostVisible(true);
    const auto face=snap();check(face.getWidth()==680&&face.getHeight()==266,"authoritative V6.1 face geometry");
    // Measure the editor's actual composed pixels, not just the source alpha.
    // These points sit over the illuminated drum; any inherited shadow opacity
    // leaks the drum into their RGB even though the output PNG is fully opaque.
    for(const auto pos:{juce::Point<int>{24,30},juce::Point<int>{34,37},juce::Point<int>{42,31}}){
        const auto expected=cap.getPixelAt(pos.x,pos.y);
        const auto rendered=face.getPixelAt(309+pos.x,56+pos.y);
        check(expected.getAlpha()==255&&
              std::abs(int(rendered.getRed())-int(expected.getRed()))<=2&&
              std::abs(int(rendered.getGreen())-int(expected.getGreen()))<=2&&
              std::abs(int(rendered.getBlue())-int(expected.getBlue()))<=2,
              "actual composed KeyControl grip must fully cover the drum");
    }
    const auto saveRaster=[](const juce::Image& snapshot,const juce::File& file){
        check(!file.exists()||file.deleteFile(),"remove stale raster");
        juce::FileOutputStream out(file);check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(snapshot,out),"save native raster");
    };
    const auto rasterBase=argc==2?juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]):juce::File{};
    if(argc==2)saveRaster(face,rasterBase);
    auto& up=find<juce::Button>(*native,"key.up");
    auto& wheel=find<juce::Component>(*native,"key.wheel");
    up.onClick();up.onClick();
    check(sequence==1&&p.acceptedKey()==0&&!up.isEnabled(),"one in flight; cannot announce the requested value before ACK");
    const auto fence=std::make_shared<std::atomic<std::uint64_t>>(1);
    check(!p.queueMidiKey(-2,fence,1),"MIDI never steals GUI mailbox ownership");
    settle();native->refreshHostState();
    check(p.acceptedKey()==1&&wheel.getDescription()=="+1 semitones"&&up.isEnabled(),"native displays accepted callback state");
    juce::Thread::sleep(48);
    const auto movingGrip=snap();
    int movedGripPixels=0;
    for(int y=50;y<75;++y)for(int x=297;x<383;++x)
        movedGripPixels+=movingGrip.getPixelAt(x,y)!=face.getPixelAt(x,y);
    check(movedGripPixels>120,"actual rendered grip above the drum moves after accepted pitch ACK");
    if(argc==2)saveRaster(movingGrip,rasterBase.getSiblingFile("key-control-native-detent.png"));
    native->setHostVisible(false);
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
    if(argc==2){
        saveRaster(bright,rasterBase.getSiblingFile("key-control-native-active.png"));
        saveRaster(dim,rasterBase.getSiblingFile("key-control-native-bypassed.png"));
    }
    const auto hotPixels=[](const juce::Image& image,juce::Rectangle<int> region){
        int total=0;
        for(int y=region.getY();y<region.getBottom();++y)
            for(int x=region.getX();x<region.getRight();++x){
                const auto c=image.getPixelAt(x,y);
                // The centered orange BYPASSED word overlaps the drum. Its
                // green channel is 165, unlike the active warm-white LED core.
                total+=c.getRed()>224&&c.getGreen()>185&&c.getRed()>c.getBlue()+55;
            }
        return total;
    };
    const auto checkEmitter=[&](juce::Rectangle<int> region,const char* label){
        const auto on=hotPixels(bright,region),off=hotPixels(dim,region);
        if(on<=16||off>=on)std::cerr<<label<<": active "<<on<<", bypassed "<<off<<'\n';
        check(on>16&&off<on,label);
    };
    checkEmitter({313,119,54,49},"drum LED core is warm and turns off in bypass");
    checkEmitter({289,217,38,27},"LCD LED core is warm and turns off in bypass");
    check(bright.getPixelAt(400,5)==dim.getPixelAt(400,5)&&bright.getPixelAt(200,120)!=dim.getPixelAt(200,120),
          "bypass dims body, not chrome");
    find<juce::Button>(*native,"key.power").onClick();check(powers==1,"power delegates to rack");
    retained=false;native->refreshHostState();
    find<juce::Button>(*native,"key.reset").onClick();check(sequence==3&&p.stateSnapshotQuiescent(),"stale insert can't modify state");
    std::cout<<"PASS: mounted KeyControl V6.1, accepted semitones, input boundaries, MIDI contention, power, stale lease and close/reopen\n";
}
