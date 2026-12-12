// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/NativeTitaniumCompressorEditor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <iostream>

static bool expect(bool passed,const char* text){
    if(!passed)std::cerr<<text<<'\n';return passed;
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace armix::builtin_fx;
    ChannelCompressorProcessor p;p.prepareToPlay(48000,128);
    auto owned=armix::ui::createHostedAudioEditor(p);
    auto* e=dynamic_cast<NativeTitaniumCompressorEditor*>(owned.get());
    if(!expect(p.hasEditor()&&e&&e->getWidth()==795&&e->getHeight()==377,"actual factory did not open Titanium Compressor"))return 1;
    bool valid=true,pending=false,bypassed=false;
    int readCount=0,editCount=0;
    float gr=0.f;
    auto read=[&]() -> std::optional<NativeTitaniumCompressorEditor::State>{
        ++readCount;if(!valid)return {};
        return NativeTitaniumCompressorEditor::State{p.acceptedSettings(),
            armix::ui::builtInFxBypass(true,bypassed,false,false),true,bypassed,pending,true,-12.f,-13.f,gr,1};
    };
    auto attach=[&]{
        NativeTitaniumCompressorEditor::Host h;h.read=read;h.edit=[&](const auto&){++editCount;return false;};
        h.power=[&](bool next){bypassed=next;return true;};e->bindHost(std::move(h));
    };
    attach();
    juce::Slider* threshold=nullptr;juce::Button* power=nullptr;int sliders=0;
    for(auto* c:e->getChildren()){
        if(auto* s=dynamic_cast<juce::Slider*>(c)){++sliders;if(s->getComponentID()=="titanium.comp.THRESHOLD")threshold=s;}
        if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getName()=="Compressor power")power=b;
    }
    if(!expect(readCount==1&&editCount==0&&sliders==7&&threshold&&threshold->isEnabled()&&
               std::abs(threshold->getValue()+18)<.001&&power,"controls did not bind to accepted processor state"))return 1;
    if(!expect(threshold->getBounds()==juce::Rectangle<int>{38,173,56,56},
               "Threshold must retain the larger touch target centered between caption and readout"))return 1;
    auto settings=p.acceptedSettings();settings.thresholdDb=-32.f;settings.mix=.45f;
    pending=true;
    if(!expect(p.queueSettings(settings,27)&&p.acceptedSettings().thresholdDb==-18.f,"queued edit appeared as accepted prematurely"))return 1;
    juce::AudioBuffer<float> pcm(2,128);pcm.clear();juce::MidiBuffer midi;
    p.processBlock(pcm,midi);ChannelCompressorProcessor::Completion receipt;
    if(!expect(p.pollCompletion(receipt)&&receipt.requestId==27&&receipt.applied,"audio owner did not acknowledge change"))return 1;
    pending=false;attach();
    if(!expect(std::abs(threshold->getValue()+32)<.001,"UI did not follow accepted control receipt"))return 1;
    const auto quiet=e->createComponentSnapshot(e->getLocalBounds());
    gr=8.f;attach();
    auto enabled=e->createComponentSnapshot(e->getLocalBounds());
    const auto brightness=[](const juce::Image& im,int x,int y){return im.getPixelAt(x,y).getBrightness();};
    if(!expect(brightness(enabled,509,84)>brightness(quiet,509,84)+.25f&&
               enabled.getPixelAt(509,320)==quiet.getPixelAt(509,320)&&
               brightness(enabled,441,320)>brightness(enabled,441,84)+.25f&&
               brightness(enabled,475,320)>brightness(enabled,475,84)+.25f,
               "GR must light from 0 dB down; IN and OUT must light from bottom up"))return 1;
    const auto wedge=enabled.getPixelAt(393,140);
    const auto fill=enabled.getPixelAt(389,246);
    if(!expect(wedge.getRed()>wedge.getBlue()&&fill.getGreen()>fill.getRed(),
               "Transfer plot must separate amber reduction above from teal transfer below"))return 1;
    power->onClick();attach();
    auto disabled=e->createComponentSnapshot(e->getLocalBounds());
    if(!expect(bypassed&&disabled.getPixelAt(170,220).getBrightness()<enabled.getPixelAt(170,220).getBrightness()&&
        disabled.getPixelAt(14,15)==enabled.getPixelAt(14,15),"accepted bypass must shade body, not titlebar"))return 1;
    valid=false;attach();
    if(!expect(!threshold->isEnabled()&&!power->isEnabled()&&editCount==0,"stale instance left controls enabled or submitted work"))return 1;
    if(argc>1){
        auto file=juce::File(juce::String::fromUTF8(argv[1]));
        if(file.existsAsFile())file.deleteFile();
        juce::FileOutputStream stream(file);
        if(!expect(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(enabled,stream),"could not save Titanium raster"))return 1;
    }
    std::cout<<"Titanium Compressor factory, seven controls, audio ACK, accepted bypass and invalid lease PASS\n";
}
