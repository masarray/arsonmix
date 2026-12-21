// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/NativeTitaniumEqEditor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <iostream>

namespace {
using A = armix::ui::FxCaptionPower;
using B = armix::ui::BuiltInFxBypass;
using armix::ui::captionPowerFromReadback;
static_assert(captionPowerFromReadback(false,B::none)==A::unavailable);
static_assert(captionPowerFromReadback(true,B::none)==A::active);
static_assert(captionPowerFromReadback(true,B::insert)==A::bypassed);
static_assert(captionPowerFromReadback(true,B::rack)==A::inheritedBypass);
static_assert(captionPowerFromReadback(true,B::global)==A::inheritedBypass);
}
static bool expect(bool v,const char* why){
    if(!v)std::cerr<<why<<'\n';
    return v;
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace armix::builtin_fx;
    ChannelEqProcessor p;p.prepareToPlay(48000,128);
    auto owned=armix::ui::createHostedAudioEditor(p);
    auto* e=dynamic_cast<NativeTitaniumEqEditor*>(owned.get());
    if(!expect(p.hasEditor()&&e&&e->getWidth()==795&&e->getHeight()==423,"actual factory did not open Titanium Parametric EQ"))return 1;
    bool valid=true,bypass=false;
    int editCount=0;
    auto bind=[&]{
        NativeTitaniumEqEditor::Host h;
        h.read=[&]() -> std::optional<NativeTitaniumEqEditor::State>{
            if(!valid)return {};
            return NativeTitaniumEqEditor::State{p.acceptedBands(),p.acceptedSampleRate(),true,
                !p.stateSnapshotQuiescent(),true,bypass,armix::ui::builtInFxBypass(true,bypass,false,false)};
        };
        h.edit=[&](size_t i,const Band& band){++editCount;return p.queueBand(i,band,15);};
        h.power=[&](bool b){bypass=b;return true;};e->bindHost(std::move(h));
    };
    bind();
    juce::Button* power=nullptr;int sliders=0,enabledSliders=0;
    for(auto* c:e->getChildren()){
        if(auto* slider=dynamic_cast<juce::Slider*>(c)){++sliders;if(slider->isEnabled())++enabledSliders;}
        if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getTitle()=="Parametric EQ power")power=b;
    }
    if(!expect(sliders==3&&enabledSliders==3&&power&&power->isEnabled(),"accepted EQ controls did not bind"))return 1;
    const auto old=p.acceptedBands();
    auto bank=old;
    bank[2].enabled=true;bank[2].frequencyHz=320;bank[2].gainDb=7;
    bank[4].enabled=true;bank[4].frequencyHz=2450;bank[4].gainDb=-4;
    auto invalid=bank;invalid.back().frequencyHz=90000;
    if(!expect(!p.queuePresetBank(invalid,12)&&p.stateSnapshotQuiescent()&&p.acceptedBands()[2].gainDb==old[2].gainDb,
               "invalid last band must reject the entire preset"))return 1;
    if(!expect(p.queuePresetBank(bank,13)&&!p.queueBand(2,bank[2],14)&&
               p.acceptedBands()[2].gainDb==old[2].gainDb&&p.acceptedBands()[4].gainDb==old[4].gainDb,
               "accepted UI changed before audio ACK or accepted a competing edit"))return 1;
    juce::AudioBuffer<float> pcm(2,128);pcm.clear();juce::MidiBuffer midi;
    p.processBlock(pcm,midi);ChannelEqProcessor::Completion done;
    if(!expect(p.pollCompletion(done)&&done.requestId==13&&done.applied&&done.bandIndex==ChannelEq::bandCount&&
        p.acceptedBands()[2].gainDb==7&&p.acceptedBands()[4].gainDb==-4,"all bands did not publish in one accepted callback"))return 1;
    bind();auto active=e->createComponentSnapshot(e->getLocalBounds());
    const auto gold=active.getPixelAt(268,154),mint=active.getPixelAt(440,204);
    if(!expect(gold.getRed()>gold.getBlue()+15&&mint.getGreen()>mint.getRed()+15,
               "accepted bell curves must have different positive/negative band-coloured fills"))return 1;

    // Exercise the real JUCE editor mouse handlers and queued host/processor
    // transaction. A visible peer is needed by the production timer lifecycle.
    e->addToDesktop(0);e->setVisible(true);
    const auto beforeDrag=p.acceptedBands();
    const size_t lpf=beforeDrag.size()-1;
    const juce::Point<float> pos{33.f+585.f*float(std::log(beforeDrag[lpf].frequencyHz/20.)/std::log(1000.)),187.f};
    const auto now=juce::Time::getCurrentTime();
    auto event=[&](juce::Point<float> xy,bool down,bool drag){
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),xy,
            juce::ModifierKeys(down?juce::ModifierKeys::leftButtonModifier:0),0.f,0.f,0.f,0.f,0.f,e,e,now,pos,now,1,drag);
    };
    const auto tick=[]{
        juce::Thread::sleep(52);
        juce::Timer::callPendingTimersSynchronously();
    };
    if(!expect(!beforeDrag[lpf].enabled&&e->isShowing(),"visible PEQ editor with an inactive LPF required"))return 1;
    e->mouseDown(event(pos,true,false));
    e->mouseDrag(event(pos,true,true));
    e->mouseDrag(event({pos.x,pos.y+10.f},true,true)); // LPF has no vertical control
    e->mouseUp(event(pos,false,false));
    tick();
    if(!expect(editCount==0&&p.stateSnapshotQuiescent(),"selection or gain-axis-only LPF movement submitted an edit"))return 1;
    e->mouseDown(event(pos,true,false));
    const auto moved=juce::Point<float>{pos.x-55.f,pos.y};
    e->mouseDrag(event(moved,true,true));
    e->mouseUp(event(moved,false,true));
    for(int i=0;i<5&&editCount==0;++i)tick();
    if(!expect(editCount==1&&!p.stateSnapshotQuiescent()&&!p.acceptedBands()[lpf].enabled&&
        p.acceptedBands()[lpf].frequencyHz==beforeDrag[lpf].frequencyHz,"disabled LPF drag must submit one edit and await PCM ACK"))return 1;
    p.processBlock(pcm,midi);
    if(!expect(p.pollCompletion(done)&&done.requestId==15&&done.applied&&done.bandIndex==lpf&&
        p.acceptedBands()[lpf].enabled&&p.acceptedBands()[lpf].frequencyHz<beforeDrag[lpf].frequencyHz,
        "dragged LPF enable and new cutoff did not publish in the same callback"))return 1;
    const auto afterDrag=p.acceptedBands();
    for(size_t i=0;i<lpf;++i){
        const auto& b=afterDrag[i];const auto& oldBand=beforeDrag[i];
        if(!expect(b.enabled==oldBand.enabled&&b.frequencyHz==oldBand.frequencyHz&&b.gainDb==oldBand.gainDb&&
            b.q==oldBand.q&&b.slope==oldBand.slope,"drag mutated a different EQ band"))return 1;
    }
    e->setVisible(false);e->removeFromDesktop();

    power->onClick();bind();auto off=e->createComponentSnapshot(e->getLocalBounds());
    if(!expect(bypass&&off.getPixelAt(136,255).getBrightness()<active.getPixelAt(136,255).getBrightness()&&
       off.getPixelAt(15,15)==active.getPixelAt(15,15),"accepted bypass must shade plot, not titlebar"))return 1;
    valid=false;bind();
    if(!expect(!power->isEnabled(),"stale lease must disable Power"))return 1;
    if(argc>1){
        auto file=juce::File(juce::String::fromUTF8(argv[1]));
        if(file.existsAsFile())file.deleteFile();
        juce::FileOutputStream out(file);
        if(!expect(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(active,out),"image output failed"))return 1;
    }
    std::cout<<"Titanium Parametric EQ factory, actual callback bank ACK, atomic invalid-bank rejection, pointer drag/ACK, optics, bypass and stale lease PASS\n";
}
