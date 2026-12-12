// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/LimiterProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>
using namespace armix::builtin_fx;
namespace {
void check(bool ok,const char* reason){if(!ok){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T>T& find(juce::Component& root,const char* id){
    auto* x=dynamic_cast<T*>(root.findChildWithID(id));check(x,"control is mounted");return *x;
}
bool eq(double a,double b){return std::abs(a-b)<1e-4;}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    LimiterProcessor p;p.prepareToPlay(48000.,128);p.sealForRealtime();
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* native=dynamic_cast<LimiterNativeEditor*>(editor.get());check(native,"actual browser-free Limiter factory");
    int power=0;
    bool admitted=true;
    armix::ui::BuiltInFxBypass bypass=armix::ui::BuiltInFxBypass::none;
    const auto analysis=std::make_shared<LimiterProcessor::Analysis>();
    native->bindHost({[&]{return admitted;},[]{return true;},[&]{return bypass;},[&]{++power;},"Vocal",analysis,{}, {},
        [](const juce::String& id)->std::optional<LimiterProcessor::Settings>{
            if(id!="stored")return {};
            auto s=limiter::presets.front().settings;s.gainDb=12.f;s.ceilingDb=-15.f;
            s.style=limiter::Style::punch;return s;
        }});
    native->setHostVisible(true);
    auto& gain=find<juce::Slider>(*native,"limiter.gain");
    auto& ceiling=find<juce::Slider>(*native,"limiter.ceiling");
    auto& threshold=find<juce::Slider>(*native,"limiter.threshold");
    auto& release=find<juce::Slider>(*native,"limiter.release");
    auto& automatic=find<juce::TextButton>(*native,"limiter.auto");
    const auto original=p.accepted();
    auto& preset=find<juce::TextButton>(*native,"limiter.preset");
    const auto presetBefore=preset.getButtonText();
    gain.onDragStart();
    gain.setValue(6,juce::sendNotificationSync);gain.setValue(7,juce::sendNotificationSync);
    for(int i=0;i<4;++i){
        native->refreshHostState();
        check(gain.isEnabled()&&eq(gain.getValue(),7)&&preset.getButtonText()==presetBefore,
              "interleaved editor refresh cannot overwrite the user-owned knob or flash its preset");
    }
    gain.onDragEnd();
    check(p.pending()&&p.accepted()==original,"two drag edits coalesce but no optimistic accepted state");
    check(eq(gain.getValue(),7)&&preset.isEnabled()&&preset.getButtonText()==presetBefore,
          "release preserves the newest knob value without preset flicker");
    p.consumeRealtimeEdits();p.serviceControl();native->refreshHostState();
    check(p.pending()&&eq(p.accepted().settings.gainDb,6)&&eq(gain.getValue(),7)&&preset.getButtonText()==presetBefore,
          "first receipt updates engine, not the newer knob position");
    p.consumeRealtimeEdits();p.serviceControl();native->refreshHostState();
    check(!p.pending()&&eq(p.accepted().settings.gainDb,7)&&eq(gain.getValue(),7),"terminal callback accepted latest gain");
    ceiling.setValue(-3,juce::sendNotificationSync);p.consumeRealtimeEdits();p.serviceControl();
    threshold.setValue(-12,juce::sendNotificationSync);p.consumeRealtimeEdits();p.serviceControl();
    check(eq(p.accepted().settings.gainDb,9)&&eq(p.accepted().settings.ceilingDb,-3),
          "linked threshold alters gain and never moves the independent ceiling");
    if(p.accepted().settings.autoRelease){automatic.onClick();p.consumeRealtimeEdits();p.serviceControl();}
    juce::Thread::sleep(45);juce::Timer::callPendingTimersSynchronously();
    check(release.isEnabled(),"manual switch enables release");release.setValue(125,juce::sendNotificationSync);
    p.consumeRealtimeEdits();p.serviceControl();check(eq(p.accepted().settings.releaseMs,125),"manual release settles from actual processor");
    find<juce::TextButton>(*native,"limiter.advanced").onClick();
    check(native->chooseTarget(5),"custom delivery uses processor target table");
    find<juce::Slider>(*native,"limiter.target-lufs").setValue(-19,juce::sendNotificationSync);
    find<juce::Slider>(*native,"limiter.target-dbtp").setValue(-2.1,juce::sendNotificationSync);
    check(eq(p.target().lufs,-19)&&eq(p.target().dbtp,-2.1)&&eq(p.accepted().settings.ceilingDb,-3),
          "delivery targets are advisory, not limiter threshold writes");
    find<juce::TextButton>(*native,"limiter.output-lock").onClick();
    check(native->choosePreset(0),"factory preset accepted");
    p.consumeRealtimeEdits();p.serviceControl();
    check(eq(p.accepted().settings.gainDb,9)&&eq(p.accepted().settings.ceilingDb,-3),"preset lock preserves gain and ceiling");
    check(!native->chooseUserPreset("missing")&&native->chooseUserPreset("stored"),"user preset load needs an existing record");
    p.consumeRealtimeEdits();p.serviceControl();
    check(p.accepted().settings.style==limiter::Style::punch&&eq(p.accepted().settings.gainDb,9)&&
          eq(p.accepted().settings.ceilingDb,-3),"user preset uses accepted output lock");
    find<juce::TextButton>(*native,"limiter.analysis.reset").onClick();
    check(!p.pending(),"analysis reset does not queue parameter edits");
    find<juce::TextButton>(*native,"limiter.power").onClick();check(power==1,"power reaches existing host");
    find<juce::TextButton>(*native,"limiter.advanced").onClick();
    juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
    for(int block=0;block<40;++block){
        for(int ch=0;ch<2;++ch)for(int i=0;i<128;++i)pcm.setSample(ch,i,(ch==0?.50f:.018f)*std::sin(float(i+block*128)*.35f));
        p.processBlock(pcm,midi);
    }
    juce::Thread::sleep(55);juce::Timer::callPendingTimersSynchronously();
    auto face=native->createComponentSnapshot(native->getLocalBounds(),true,1.f);
    check(face.isValid()&&face.getWidth()==780,"actual native renderer");
    // Default renderer at 780 x 470: independently driven stereo LED lanes.
    // Count lit colour, not labels, down each optical lane center.
    const auto litPixels=[](const juce::Image& image,int x){
        int count=0;
        for(int y=82;y<220;++y){
            const auto pixel=image.getPixelAt(x,y);
            if(std::max(pixel.getRed(),pixel.getGreen())>100 &&
               int(std::max(pixel.getRed(),pixel.getGreen()))-int(pixel.getBlue())>48)++count;
        }
        return count;
    };
    const int right=780-22-(780*3/10),group=2*(780*3/10)/5;
    const int inL=right+group/4,inR=right+3*group/4;
    const int outL=right+780*3/10-group+group/4,outR=right+780*3/10-group+3*group/4;
    check(litPixels(face,inL)>litPixels(face,inR)&&litPixels(face,outL)>litPixels(face,outR),
          "real stereo meter renders separate left and right levels");
    for(int i=0;i<40;++i){pcm.clear();p.processBlock(pcm,midi);}
    juce::Thread::sleep(55);juce::Timer::callPendingTimersSynchronously();
    const auto held=native->createComponentSnapshot(native->getLocalBounds(),true,1.f);
    check(litPixels(held,inL)>0&&litPixels(held,inL)<litPixels(face,inL)&&
          litPixels(held,outL)>0&&litPixels(held,outL)<litPixels(face,outL),
          "silence leaves a held LED after both live level bars fall");
    for(const auto width:{590,780}){
        native->setSize(width,width==590?413:470);
        const auto bounds=native->getLocalBounds();
        for(const auto* dial:{&gain,&threshold,&ceiling,&release})
            check(bounds.contains(dial->getBounds())&&dial->getHeight()>=86,"control geometry survives compact layout");
        check(!gain.getBounds().intersects(threshold.getBounds())&&
              !ceiling.getBounds().intersects(release.getBounds()),"rotary controls do not overlap");
    }
    if(argc==2){
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
        check(!file.exists()||file.deleteFile(),"remove stale raster");juce::FileOutputStream o(file);
        check(o.openedOk()&&juce::PNGImageFormat().writeImageToStream(face,o),"save native raster");
    }
    bypass=armix::ui::BuiltInFxBypass::insert;native->refreshHostState();
    const auto dim=native->createComponentSnapshot(native->getLocalBounds(),true,1.f);
    check(face.getPixelAt(437,4)==dim.getPixelAt(437,4)&&face.getPixelAt(200,90)!=dim.getPixelAt(200,90),
          "bypass only dims the body");
    gain.setValue(4,juce::sendNotificationSync);check(p.pending(),"edit queued before window closes");
    native->setHostVisible(false);editor.reset();p.consumeRealtimeEdits();p.serviceControl();
    auto reopened=armix::ui::createHostedAudioEditor(p);
    check(reopened&&eq(find<juce::Slider>(*reopened,"limiter.gain").getValue(),4),"real accepted ACK survives close/reopen");
    std::cout<<"PASS: native Limiter factory, coalesced controls, threshold, release, delivery, recall lock, close/reopen and bypass\n";
}
