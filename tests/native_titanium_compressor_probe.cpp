// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/NativeTitaniumCompressorEditor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include "../src/NativeCompressorPresets.h"
#include "../src/NativeTitaniumFxControls.h"
#include <numbers>
#include <set>
#include <iostream>

static bool expect(bool passed,const char* text){
    if(!passed)std::cerr<<text<<'\n';return passed;
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace armix::builtin_fx;
    using armix::ui::titanium_fx::KnobLamp;
    // A dark contact-shadow fixture overlaps the track. The selected lamp
    // must survive that overlap without whitening its warm signal colour.
    juce::Image cap(juce::Image::ARGB,54,54,true);
    { juce::Graphics g(cap); g.fillAll(juce::Colours::black.withAlpha(.4f)); }
    const auto lampPixel=[&](KnobLamp lamp){
        juce::Image image(juce::Image::ARGB,64,64,true);
        juce::Graphics g(image);
        g.fillAll(juce::Colour(0xff202b30));
        constexpr auto pi=juce::MathConstants<float>::pi;
        armix::ui::titanium_fx::paintKnob(g,4,4,56,56,.9f,1.25f*pi,2.75f*pi,
                                          juce::Colour(0xffe0b761),cap,lamp);
        return image.getPixelAt(32,7);
    };
    const auto previous=lampPixel(KnobLamp::titanium);
    const auto forward=lampPixel(KnobLamp::titaniumForward);
    if(!expect(forward.getRed()>previous.getRed()+12&&forward.getRed()>forward.getBlue()+70,
               "Compressor lamp must stay bright and amber above photographed shadow"))return 1;
    std::set<std::string> factoryNames;
    for(const auto& entry:compressor_presets::factory){
        ChannelCompressor processor;
        if(!expect(factoryNames.insert(entry.name).second&&entry.settings.makeupDb>0.f&&
                   processor.stageUnpublished(entry.settings)&&processor.prepare(48000.),
                   "Factory preset names must be unique and makeup positive"))return 1;
        std::array<float,1024> tone{};
        for(size_t i=0;i<tone.size();++i)
            tone[i]=.01f*std::sin(2.f*std::numbers::pi_v<float>*float(i)/48.f);
        processor.processMono(tone.data(),tone.size());
        float peak=0.f;
        for(float v:tone){
            if(!expect(std::isfinite(v),"Factory preset produced a non-finite sample"))return 1;
            peak=std::max(peak,std::abs(v));
        }
        const auto expected=.01f*(1.f-entry.settings.mix+
            entry.settings.mix*std::pow(10.f,entry.settings.makeupDb/20.f));
        if(!expect(std::abs(peak-expected)<.00001f&&peak>.01f,
                   "Factory makeup must actually raise a quiet vocal-level signal"))return 1;
    }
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
    juce::Slider* threshold=nullptr;juce::Slider* ratio=nullptr;juce::Button* power=nullptr;int sliders=0;
    for(auto* c:e->getChildren()){
        if(auto* s=dynamic_cast<juce::Slider*>(c)){++sliders;if(s->getComponentID()=="titanium.comp.THRESHOLD")threshold=s;if(s->getComponentID()=="titanium.comp.RATIO")ratio=s;}
        if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getName()=="Compressor power")power=b;
    }
    if(!expect(readCount==1&&editCount==0&&sliders==7&&threshold&&ratio&&threshold->isEnabled()&&
               std::abs(threshold->getValue()-channelCompressorFactoryDefault.thresholdDb)<.001&&power,"controls did not bind to accepted processor state"))return 1;
    if(!expect(threshold->getBounds()==juce::Rectangle<int>{38,173,56,56},
               "Threshold must retain the larger touch target centered between caption and readout"))return 1;
    auto settings=p.acceptedSettings();settings.thresholdDb=-32.f;settings.mix=.45f;settings.ratio=3.f;settings.kneeDb=6.f;
    pending=true;
    if(!expect(p.queueSettings(settings,27)&&p.acceptedSettings().thresholdDb==channelCompressorFactoryDefault.thresholdDb,"queued edit appeared as accepted prematurely"))return 1;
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
               enabled.getPixelAt(506,84)!=quiet.getPixelAt(506,84)&&
               enabled.getPixelAt(506,320)==quiet.getPixelAt(506,320)&&
               brightness(enabled,441,320)>brightness(enabled,441,84)+.25f&&
               brightness(enabled,475,320)>brightness(enabled,475,84)+.25f,
               "GR must light from 0 dB down; IN and OUT must light from bottom up"))return 1;
    const auto bezel=enabled.getPixelAt(480,55);
    if(!expect(bezel.getRed()<24&&bezel.getGreen()<24&&bezel.getBlue()<24,
               "Compressor meter bezel must stay near-black, not gray"))return 1;
    const auto wedge=enabled.getPixelAt(393,140);
    const auto fill=enabled.getPixelAt(389,246);
    if(!expect(wedge.getRed()>wedge.getBlue()&&fill.getGreen()>fill.getRed(),
               "Transfer plot must separate amber reduction above from teal transfer below"))return 1;
    power->onClick();attach();
    auto disabled=e->createComponentSnapshot(e->getLocalBounds());
    if(!expect(bypassed&&disabled.getPixelAt(170,220).getBrightness()<enabled.getPixelAt(170,220).getBrightness()&&
        disabled.getPixelAt(14,15)==enabled.getPixelAt(14,15),"accepted bypass must shade body, not titlebar"))return 1;
    bypassed=false;attach();
    const auto gesture=[&](juce::Point<float> start,juce::Point<float> end){
        const auto now=juce::Time::getCurrentTime();
        const auto src=juce::Desktop::getInstance().getMainMouseSource();
        const auto event=[&](juce::Point<float> point,int flags,bool drag){
            return juce::MouseEvent(src,point,juce::ModifierKeys(flags),0.f,0.f,0.f,0.f,0.f,e,e,now,start,now,1,drag);
        };
        e->mouseDown(event(start,juce::ModifierKeys::leftButtonModifier,false));
        e->mouseDrag(event(end,juce::ModifierKeys::leftButtonModifier,true));
        e->mouseUp(event(end,0,true));
    };
    gesture({283,227},{306,227});
    if(!expect(std::abs(threshold->getValue()+26.)<.01&&std::abs(ratio->getValue()-3.)<.01,
               "Threshold handle should change only threshold, without waiting for audio ACK"))return 1;
    gesture({418,171},{418,227});
    if(!expect(std::abs(ratio->getValue()-6.)<.01&&std::abs(threshold->getValue()+26.)<.01,
               "Ratio handle should change only ratio, without replacing the queued threshold"))return 1;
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
