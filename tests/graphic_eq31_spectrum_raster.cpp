// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/GraphicEq31Processor.h"
#include "../src/ArSonFixedFxFace.h"
#include "../src/EmbeddedInterLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <numbers>

namespace armix::builtin_fx {
struct GraphicEq31RasterProbe {
    static auto& toggle(GraphicEq31Editor& editor) {return editor.drawerToggle_;}
    static auto& level(GraphicEq31Editor& editor) {return editor.level_;}
    static void refresh(GraphicEq31Editor& editor) {editor.timerCallback();}
    static auto levels(const GraphicEq31Editor& editor) {return editor.spectrumDb_;}
    static auto peaks(const GraphicEq31Editor& editor) {return editor.spectrumPeak_;}
};
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    using namespace armix::builtin_fx;
    using Probe=GraphicEq31RasterProbe;
    juce::ScopedJuceInitialiser_GUI initialise;
    armix::ui::EmbeddedInterLookAndFeel typography;
    typography.install();
    GraphicEq31Processor processor,control;
    const std::array<float,GraphicEq31Core::bandCount> flat{};
    const bool flatPreset=processor.setBandsFromPreset(flat,0.f)&&control.setBandsFromPreset(flat,0.f);
    processor.prepareToPlay(48000,128);control.prepareToPlay(48000,128);
    GraphicEq31Editor editor(processor);
    armix::ui::FixedFxFace host(editor);
    constexpr int authoredW=1430,closedH=280,openH=436;
    constexpr int x1000=743,y0=294,base=402,pitch=9;
    int fail=0;
    const auto check=[&](bool ok,const char* what){
        if(!ok){std::cerr<<"FAIL: "<<what<<'\n';++fail;}
    };
    check(flatPreset&&processor.isReady()&&control.isReady(),"production processors prepared with explicit flat preset");
    const auto output=juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]);
    const auto capture=[&](const char* name){
        const auto image=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
        auto stream=output.getChildFile(name).createOutputStream();
        if(stream){stream->setPosition(0);stream->truncate();}
        check(stream&&juce::PNGImageFormat{}.writeImageToStream(image,*stream),"write exact JUCE raster");
        return image;
    };
    const auto colourNear=[](juce::Colour c,juce::Colour target,int tolerance){
        return std::abs(int(c.getRed())-int(target.getRed()))<=tolerance&&
            std::abs(int(c.getGreen())-int(target.getGreen()))<=tolerance&&
            std::abs(int(c.getBlue())-int(target.getBlue()))<=tolerance;
    };
    const auto blue=[](juce::Colour p){return p.getBlue()>180&&p.getGreen()>110&&p.getRed()<130;};
    const auto knobPixels=[&](const juce::Image& img){
        int count=0;
        const auto r=Probe::level(editor).getBounds();
        for(int y=r.getY();y<r.getBottom();++y)
            for(int x=r.getX();x<r.getRight();++x)
                if(blue(img.getPixelAt(x,y)))++count;
        return count;
    };
    int scale=100;
    editor.bindHostFaceSize(scale,[&](int request){scale=request;host.apply(scale);return scale;});
    editor.bindHostDrawerSize([&](int h){host.setAuthoredHeight(h);host.apply(scale);});
    host.addToDesktop(0);
    host.setVisible(true);
    check(editor.isShowing(),"Native peer and editor are showing");
    check(Probe::toggle(editor).getBounds()==juce::Rectangle<int>(1064,10,100,24),"aligned live header toggle");
    auto closed=capture("geq31-closed.png");
    check(closed.getWidth()==authoredW&&closed.getHeight()==closedH,"collapsed chassis exactly 1430x280");
    const auto capPos=Probe::level(editor).getBounds().getCentre();
    check(knobPixels(closed)>120,"cyan output arc visibly lit at 0 dB");
    Probe::level(editor).setValue(6.0,juce::dontSendNotification);
    auto maxKnob=capture("geq31-output-max.png");
    check(knobPixels(maxKnob)>knobPixels(closed),"pointer and arc move with control");
    for(int dy=-8;dy<=8;++dy)for(int dx=-8;dx<=8;++dx)
        check(closed.getPixelAt(capPos.x+dx,capPos.y+dy)==maxKnob.getPixelAt(capPos.x+dx,capPos.y+dy),
            "metal cap centre stays fixed when pointer moves");
    Probe::level(editor).setValue(0.0,juce::dontSendNotification);
    const auto channelBytes=128*sizeof(float);
    const std::array<double,6> audition{63.,100.,315.,1600.,6300.,12500.};
    std::uint64_t frame=0;
    juce::AudioBuffer<float> pcm(2,128),untapped(2,128);
    juce::MidiBuffer midi;
    int fastBlocks=0,fullBlocks=0;
    const auto produce=[&](double amplitude,bool fullDemo,bool tryFlat){
        for(int block=0;block<64;++block){
            for(int i=0;i<128;++i){
                const double time=double(frame++)/48000.;
                auto s=amplitude*std::sin(2.*std::numbers::pi*1000.*time);
                if(fullDemo)for(const auto hz:audition)
                    s+=.071*std::sin(2.*std::numbers::pi*hz*time);
                pcm.setSample(0,i,float(s));pcm.setSample(1,i,-float(s));
                untapped.setSample(0,i,float(s));untapped.setSample(1,i,-float(s));
            }
            // The host tries the exact-unity shortcut, then always renders
            // the ordinary callback for any denied block. Exercise that same
            // admission on both processors; never starve telemetry on denial.
            const bool fast=tryFlat&&processor.tryExactIdle(pcm.getReadPointer(0),pcm.getReadPointer(1),128);
            const bool referenceFast=tryFlat&&control.tryExactIdle(untapped.getReadPointer(0),untapped.getReadPointer(1),128);
            check(fast==referenceFast,"spectrum tap does not change exact-idle admission");
            if(fast)++fastBlocks;
            else {++fullBlocks;processor.processBlock(pcm,midi);}
            if(!referenceFast)control.processBlock(untapped,midi);
            for(int side=0;side<2;++side)
                check(std::memcmp(pcm.getReadPointer(side),untapped.getReadPointer(side),channelBytes)==0,
                      "spectrum tap must leave audio bit-identical");
        }
        Probe::refresh(editor);
    };
    check(!(processor.spectrumTap().epoch()&1u),"closed drawer leaves PCM tap off");
    Probe::toggle(editor).onClick();
    check(host.getHeight()==openH&&host.getWidth()==authoredW,"click opens exact 1430x436 chassis");
    check(processor.spectrumTap().epoch()&1u,"open native editor enables PCM tap");
    // The 4,096-frame low-rate window needs ~40,960 source frames at 48 kHz.
    // Drain each bounded 8,192-frame group so the rendered 100 Hz cell is
    // based on real low-band PCM, never on a warm-up placeholder.
    for(int warmup=0;warmup<6;++warmup)produce(.25,true,true);
    auto lit=capture("geq31-open-spectrum.png");
    check(lit.getWidth()==authoredW&&lit.getHeight()==openH,"expanded raster dimensions");
    const auto faceColour=lit.getPixelAt(1074,29);
    check(faceColour.getRed()<86&&faceColour.getGreen()<132&&faceColour.getBlue()<150&&
          faceColour.getBlue()>faceColour.getRed(),"Spectrum active button uses dark teal, not a pale overlay");
    unsigned metalBrightness=0;
    for(int y=-8;y<=8;++y)for(int x=-8;x<=8;++x)
        metalBrightness+=closed.getPixelAt(capPos.x+x,capPos.y+y).getRed();
    check(metalBrightness<17u*17u*65u,"original cap stays dark; shadow ink does not attenuate the PNG");
    check(colourNear(lit.getPixelAt(105,293),juce::Colour(0xff020303),3),"LCD substrate near black");
    check(colourNear(lit.getPixelAt(x1000,330),juce::Colours::black,2),"black frame remains opaque over computed LEDs");
    const auto step=[](float db){return juce::jlimit(0,12,juce::roundToInt((db+72.f)/6.f));};
    const auto measured1000=Probe::levels(editor)[17];
    const auto highStep=step(measured1000);
    std::cout<<"GEQ31 admitted fast blocks="<<fastBlocks<<" full blocks="<<fullBlocks
             <<" | accepted output="<<processor.acceptedLevelDb()
             <<" dB | actual 1kHz="<<measured1000<<" dBFS\n";
    check(highStep==10&&std::abs(measured1000+12.0412f)<.25f,
          "actual antiphase stereo 1 kHz lands on 1 kHz band at -12 dBFS");
    const auto sampleBand=[&](int band){
        const auto led=step(Probe::levels(editor)[std::size_t(band)]);
        const int sx=63+40*band,sy=base-led*pitch+4;
        return lit.getPixelAt(sx,sy);
    };
    const auto warm=sampleBand(7),mint=sampleBand(12),cyan=sampleBand(19),lavender=sampleBand(25);
    check(warm.getRed()>190&&warm.getGreen()>145&&warm.getBlue()<140,"vivid yellow band rendered");
    check(mint.getGreen()>185&&mint.getRed()<155,"vivid mint band rendered");
    check(cyan.getGreen()>140&&cyan.getBlue()>190,"vivid cyan band rendered");
    check(lavender.getBlue()>185&&lavender.getRed()>110,"vivid lavender band rendered");
    const auto glow=lit.getPixelAt(x1000-10,base-highStep*pitch+4);
    check(glow.getBlue()>28&&glow.getBlue()<110,"one-pixel shoulder visible without washing out black");
    for(int i=0;i<5;++i)produce(.0625,false,false);
    auto held=capture("geq31-peak-hold.png");
    const auto liveStep=step(Probe::levels(editor)[17]),holdStep=step(Probe::peaks(editor)[17]);
    check(liveStep==8&&holdStep==10,"peak remains above decayed live level");
    int litHeld=0;
    const auto start=base-holdStep*pitch;
    for(int y=start+2;y<start+pitch;++y)
        if(blue(held.getPixelAt(x1000,y)))++litHeld;
    check(start>=y0&&litHeld==7,"held LED occupies all seven pixels of one cell");
    check(colourNear(held.getPixelAt(x1000,start+1),juce::Colours::black,2),"held LED does not cross frame separator");
    check(colourNear(held.getPixelAt(x1000,start+pitch+4),juce::Colour(0xff101618),6),"gap above live bar retains unlit track");
    processor.setBandFromUi(17,-6.0f);control.setBandFromUi(17,-6.0f);
    produce(.1,false,false);
    check(fullBlocks>0&&processor.getLatencySamples()==0&&control.getLatencySamples()==0,
          "ordinary callback exercised; reported path latency is zero samples");
    for(const auto size:{50,75}){
        scale=size;host.apply(scale);
        check(host.getHeight()==openH*scale/100&&editor.getHeight()==openH,"S/M keeps same authored expanded geometry");
    }
    scale=100;host.apply(scale);
    Probe::toggle(editor).onClick();
    check(host.getHeight()==closedH&&!(processor.spectrumTap().epoch()&1u),"closing returns to 280px and disables audio tap");
    const auto reclosed=capture("geq31-reclosed.png");
    check(closed.getPixelAt(450,5)==reclosed.getPixelAt(450,5),"chassis remains unchanged after round trip");
    host.setVisible(false);
    host.removeFromDesktop();
    if(fail==0)std::cout<<"GEQ31 JUCE raster, four spectrum colours, full peak cell, fixed cap, S/M/L, real PCM and zero added audio delay PASS\n";
    return fail?1:0;
}
