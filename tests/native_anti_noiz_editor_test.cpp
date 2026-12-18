// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/AntiNoizProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace armix::builtin_fx;
using P=AntiNoizProcessor;
using K=P::Control::Kind;
using B=armix::ui::BuiltInFxBypass;
namespace {
void check(bool ok,const char* reason){if(!ok){std::cerr<<reason<<'\n';std::exit(1);}}
template<class T>T& find(juce::Component& root,const char* id){
    auto* c=dynamic_cast<T*>(root.findChildWithID(id));check(c,"native control mounted");return *c;
}
bool near(float a,float b){return std::abs(a-b)<.0001f;}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI init;
    P p;p.prepareToPlay(48000,128);p.sealForRealtime();
    check(p.isReady()&&p.getLatencySamples()==256,"uses existing native processor");
    const auto starter=p.readObservation();
    check(starter.profile&&starter.factoryProfile&&!starter.learning,"fresh instance seeds the built-in profile without Learn");
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* face=dynamic_cast<AntiNoizNativeEditor*>(editor.get());check(face,"rack returns the actual native editor");
    bool retained=true;B gate=B::none;std::uint64_t serial=0;int slotEnables=0;
    std::function<void(bool)> notify;
    AntiNoizNativeEditor::Host host{
        [&]{return retained;},[]{return true;},[&]{return gate;},[&]{++slotEnables;},
        [&](K cmd,P::Core::Settings s,std::function<void(bool)> cb){
            if(notify)return false;
            const auto id=++serial;
            const bool accepted=cmd==K::settings?p.queueSettings(s,id):cmd==K::learn?p.queueLearn(id):
                cmd==K::clearProfile?p.queueClearProfile(id):p.queueAudition(id);
            if(accepted)notify=std::move(cb);return accepted;
        },{},[](const juce::String& name)->std::optional<P::Core::Settings>{
            if(name!="saved")return {};P::Core::Settings stored;stored.cleanDb=11.5f;return stored;}, {}};
    auto settle=[&]{
        check(bool(notify),"host owns one receipt");
        p.consumeRealtimeEdits();P::Completion ack{};
        check(p.pollCompletion(ack)&&ack.id==serial&&ack.applied,"real Anti Noiz PCM receipt");
        auto callback=std::move(notify);notify={};callback(true);
    };
    face->bindHost(host);
    auto& power=find<armix::ui::FxCaptionPowerControl>(*face,"an.power");
    auto& close=find<armix::ui::FloatingCloseButton>(*face,"an.close");
    check(power.getBounds()==juce::Rectangle<int>(418,7,24,24) &&
          close.getBounds()==juce::Rectangle<int>(446,7,24,24),
          "real Anti Noiz editor uses the Titanium caption buttons and bounds");
    auto snap=[&]{return face->createComponentSnapshot(face->getLocalBounds(),true,1.f);};
    auto write=[&](const juce::Image& image,const juce::String& path){
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(path);
        check(!file.exists()||file.deleteFile(),"remove stale render");
        juce::FileOutputStream out(file);
        check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,out),"native raster rendered");
    };
    const auto dryRender=snap();
    check(dryRender.getWidth()==480&&dryRender.getHeight()==529,"compact companion face");
    const auto blue=[&](int x,int y){return int(dryRender.getPixelAt(x,y).getBlue());};
    check(blue(34,275)>blue(8,275)+12&&blue(445,275)>blue(472,275)+12&&
          blue(235,292)>blue(239,292)+3,
          "shared lighter Titanium deck has a recessed center reveal against the mixer chassis");
    if(argc==2)write(dryRender,argv[1]);
    auto press=[&](const char* id){find<juce::Button>(*face,id).onClick();};
    auto& threshold=find<juce::Slider>(*face,"an.pause-threshold");
    auto& program=find<juce::Button>(*face,"an.program");
    auto& denoise=find<juce::Slider>(*face,"an.denoise-threshold");
    auto& lcd=find<juce::Button>(*face,"an.lcd");
    auto& learn=find<juce::Button>(*face,"an.learn");
    check(program.getHeight()==32&&program.getBottom()+10==lcd.getY()&&
          lcd.getBottom()+29==threshold.getY()&&threshold.getBottom()+26==find<juce::Button>(*face,"an.mode-0").getY()&&
          threshold.getBounds().getCentreX()==127&&denoise.getBounds().getCentreX()==353&&
          threshold.getWidth()==134&&threshold.getHeight()==104&&learn.getHeight()==29&&
          face->getHeight()-learn.getBottom()==13,
          "compact native grid has no clipping or shrunken hit targets");
    check(p.acceptedSettings().manual.enabled&&threshold.isEnabled()&&near(float(threshold.getValue()),-50.f)&&
          near(float(denoise.getValue()),0.f)&&near(p.acceptedSettings().manual.rangeDb,18.f),
          "Expander and factory spectral controls start at the approved Default values");
    const auto presetBefore=program.getButtonText();
    threshold.onDragStart();
    threshold.setValue(-48,juce::sendNotificationSync);threshold.setValue(-46,juce::sendNotificationSync);
    threshold.setValue(-45,juce::sendNotificationSync);
    face->refresh();
    check(near(p.acceptedSettings().manual.thresholdDb,-50.f)&&serial==1,"no optimistic state, one in-flight plus latest dial");
    threshold.onDragEnd();
    check(near(float(threshold.getValue()),-45.f)&&program.isEnabled()&&program.getButtonText()==presetBefore,
          "release holds the draft and keeps preset chrome stable before ACK");
    settle();check(near(p.acceptedSettings().manual.thresholdDb,-48.f)&&serial==2,"coalesced edit submits after receipt");
    check(near(float(threshold.getValue()),-45.f)&&program.isEnabled()&&program.getButtonText()==presetBefore,
          "earlier ACK cannot rewind a newer dial draft");
    settle();check(near(p.acceptedSettings().manual.thresholdDb,-45.f)&&near(float(threshold.getValue()),-45.f),
          "coalesced latest value accepted without a final jump");
    press("an.audition");check(serial==2,"no Noise Only without live qualified profile");
    check(face->recallFactory(3),"select factory");
    settle();
    check(p.acceptedSettings().manual.enabled&&p.acceptedSettings().manual.gate&&near(p.acceptedSettings().manual.rangeDb,96.f),
          "factory Gate preset preserved exactly");
    press("an.pro");check(face->getWidth()==572&&face->getHeight()==736,"expanded expander");
    check(!find<juce::Slider>(*face,"an.pause-threshold").isVisible()&&find<juce::Slider>(*face,"an.threshold").isVisible()&&!find<juce::Slider>(*face,"an.ratio").isEnabled(),
        "Gate and expander control ownership");
    if(argc==2)write(snap(),juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("anti-noiz-native-expander.png").getFullPathName());
    press("an.tab-1");check(face->getHeight()==663,"compact Spectral page");check(find<juce::Slider>(*face,"an.noise-offset").isVisible(),"spectral page mounted");
    if(argc==2)write(snap(),juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("anti-noiz-native-spectral.png").getFullPathName());
    press("an.tab-2");check(face->getHeight()==592,"compact Sidechain page");check(find<juce::Slider>(*face,"an.hpf").isVisible()&&
        !find<juce::Slider>(*face,"an.margin").isEnabled(),"sidechain margin requires Smart Voice");
    if(argc==2)write(snap(),juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("anti-noiz-native-sidechain.png").getFullPathName());
    check(face->recallUser("saved"),"existing shared user preset callback used");
    editor.reset();settle();check(near(p.acceptedSettings().cleanDb,11.5f),"close retains audio receipt");
    editor=armix::ui::createHostedAudioEditor(p);face=dynamic_cast<AntiNoizNativeEditor*>(editor.get());check(face,"reopen");face->bindHost(host);
    press("an.pro");press("an.tab-1");
    check(near(float(find<juce::Slider>(*face,"an.reduction").getValue()),11.5f)&&
        find<juce::Slider>(*face,"an.music").isVisible(),"reopen reflects accepted spectral value under Pro");
    press("an.pro");
    juce::AudioBuffer<float> pcm(2,128);pcm.clear();juce::MidiBuffer midi;p.processBlock(pcm,midi);
    face->refresh();check(find<juce::Button>(*face,"an.learn").isEnabled(),"learn uses real live observation");
    auto& learnedDenoise=find<juce::Slider>(*face,"an.denoise-threshold");
    check(learnedDenoise.isEnabled()&&p.readObservation().factoryProfile,
          "Denoise is available on the factory profile before any Learn");
    press("an.learn");settle();
    std::mt19937 gen(9);
    std::uniform_real_distribution<float> noise(-.003f,.003f);
    for(int block=0;block<1125;++block){
        for(int ch=0;ch<2;++ch)for(int i=0;i<128;++i)pcm.setSample(ch,i,noise(gen));
        p.processBlock(pcm,midi);
        if(block%31==0)face->refresh();
    }
    face->refresh();
    const auto learned=p.readObservation();
    check(learnedDenoise.isEnabled()&&learned.profile&&!learned.factoryProfile&&
          learned.learnStatus==P::LearnStatus::Accepted&&!p.acceptedSettings().spectralManual,
          "optional Learn replaces the starter without changing the dial mode");
    learnedDenoise.setValue(6,juce::sendNotificationSync);
    check(!p.acceptedSettings().spectralManual,"mode is not fabricated before engine receipt");
    settle();
    check(p.acceptedSettings().spectralManual&&near(p.acceptedSettings().noiseOffsetDb,6.f)&&
          near(p.acceptedSettings().cleanDb,11.5f),"clockwise uses the real profile offset, not the reduction cap");
    if(argc==2)write(snap(),juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("anti-noiz-native-live-glow.png").getFullPathName());
    const auto count=serial;press("an.lcd");check(serial==count,"LCD view switch submits no audio edit");
    gate=B::rack;face->refresh();const auto off=snap();
    check(!find<juce::Button>(*face,"an.learn").isEnabled()&&!find<juce::Button>(*face,"an.power").isEnabled(),
        "rack bypass blocks Learn and upstream Power");
    check(off.getPixelAt(398,7)==dryRender.getPixelAt(398,7)&&off.getPixelAt(205,124)!=dryRender.getPixelAt(205,124),"bypass only dims body");
    const auto amberCount=[&](juce::Rectangle<int> area){
        int count=0;
        for(int y=area.getY();y<area.getBottom();++y)for(int x=area.getX();x<area.getRight();++x){
            const auto c=off.getPixelAt(x,y);
            if(c.getRed()>145&&int(c.getRed())-int(c.getGreen())>35&&
               int(c.getGreen())-int(c.getBlue())>35)++count;
        }
        return count;
    };
    check(amberCount({418,7,24,24})>6&&amberCount({90,240,300,85})>100,
          "accepted bypass keeps the amber caption control and large amber BYPASSED text");
    if(argc==2)write(off,juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getSiblingFile("anti-noiz-native-bypassed.png").getFullPathName());
    gate=B::insert;face->refresh();press("an.power");check(slotEnables==1,"slot power delegates to existing rack authority");
    gate=B::none;face->refresh();press("an.power");settle();check(!p.acceptedSettings().enabled,"DSP power independently accepted");
    retained=false;face->refresh();check(!face->recallFactory(0),"invalidated lease cannot write");
    std::cout<<"PASS: Anti Noiz native live control, coalescing, accepted state, three Pro pages, safeguards and close/reopen\n";
}
