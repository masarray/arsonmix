// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeFaderPanel.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
static void check(bool b,const char* msg){if(!b){std::cerr<<msg<<"\n";std::exit(1);}}
int runFaderPanelProbe(int argc,char** argv){
    std::cerr<<"FADER_PROBE: init GUI\n";
    juce::ScopedJuceInitialiser_GUI gui;
    std::cerr<<"FADER_PROBE: artwork\n";
    HardwareArtwork art;
    std::cerr<<"FADER_PROBE: components\n";
    NativeFaderPanel ch(art),main(art);
    ch.setBounds(0,0,149,293);main.setBounds(0,0,149,293);
    FaderProjection s;s.channel=1;s.db=0;s.available=true;
    ch.setAccepted(s);s.channel=2;s.main=true;s.stereo=true;main.setAccepted(s);
    std::cerr<<"FADER_PROBE: projection and keyboard\n";
    check(ch.travel()==juce::Rectangle<float>(80,70,32,190),"reference fader travel");
    int commands=0;FaderIntent last{};
    ch.onIntent=[&](FaderIntent i){++commands;last=i;};
    check(ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey)),"keyboard intent");
    check(commands==1&&last.channel==1&&last.edge==0&&last.final&&std::abs(last.db-0.1f)<.0001f,"keyboard intent payload");
    FaderProjection unavailable;unavailable.channel=1;
    ch.setAccepted(unavailable);check(!ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&commands==1,"unavailable command");
    s.channel=1;s.main=false;s.stereo=false;s.db=0;ch.setAccepted(s);
    // Exercise actual JUCE pixels at one logical pixel per raster pixel.
    // The 10px lane begins at x19; 2px each side leave six live pixels.
    constexpr int x=22,bottom=277,pitch=14;
    auto raster=[&] {
        juce::Image result(juce::Image::RGB,149,293,true);
        juce::Graphics painter(result);ch.paint(painter);return result;
    };
    const auto off=raster();
    s.meterLeft=-44;ch.setAccepted(s,1000);
    const auto low=raster();
    s.meterLeft=-8;ch.setAccepted(s,1020);
    const auto high=raster();
    for(int column=21;column<27;++column)
        check(low.getPixelAt(column,bottom-5)!=off.getPixelAt(column,bottom-5),"six-pixel portrait aperture");
    check(low.getPixelAt(20,bottom-5)==off.getPixelAt(20,bottom-5)&&
          low.getPixelAt(27,bottom-5)==off.getPixelAt(27,bottom-5),"two dark optical rails per lane");
    for(int row=1;row<=12;++row)
        check(low.getPixelAt(x,bottom-row)!=off.getPixelAt(x,bottom-row),"twelve-pixel portrait cell");
    for(int row:{13,14})
        check(low.getPixelAt(x,bottom-row)==juce::Colour(0xff02070b)&&
              high.getPixelAt(x,bottom-row)==low.getPixelAt(x,bottom-row),"stationary dark two-pixel separator");
    check(low.getPixelAt(x,bottom-5)==high.getPixelAt(x,bottom-5)&&
          high.getPixelAt(x,bottom-5).getGreen()>high.getPixelAt(x,bottom-5).getRed(),
          "fixed-height gradient does not move with level");
    const int peakY=bottom-13*pitch-5;
    check(high.getPixelAt(x,peakY).getRed()>high.getPixelAt(x,peakY).getGreen(),"amber upper held cell");
    s.meterLeft=-60;ch.setAccepted(s,1030);
    const auto falling=raster();
    check(falling.getPixelAt(x,bottom-5)==off.getPixelAt(x,bottom-5)&&
          falling.getPixelAt(x,peakY)==high.getPixelAt(x,peakY),"held LED independently survives zero live level");
    ch.setAccepted(s,1991);
    const auto released=raster();
    check(released.getPixelAt(x,peakY)==off.getPixelAt(x,peakY)&&
          released.getPixelAt(x,peakY+pitch)!=off.getPixelAt(x,peakY+pitch),"held LED releases by a whole row");
    ++s.meterEpoch;ch.setAccepted(s,2000);
    check(raster().getPixelAt(x,peakY+pitch)==off.getPixelAt(x,peakY+pitch),"device epoch clears stale held peaks");

    s.meterLeft=-30;ch.setAccepted(s,2020);
    s.channel=2;s.main=true;s.stereo=true;s.meterLeft=-3;s.meterRight=-25;
    main.setAccepted(s,2020);
    const auto renderMain=[&]{
        juce::Image result(juce::Image::RGB,149,293,true);
        juce::Graphics painter(result);main.paint(painter);return result;
    }();
    const int upper=bottom-12*pitch-4;
    check(renderMain.getPixelAt(16,upper)!=renderMain.getPixelAt(29,upper),"independent stereo/MAIN live lanes");
    s.channel=1;s.main=false;s.stereo=false;
    std::cerr<<"FADER_PROBE: first native render\n";
    juce::Image frame(juce::Image::RGB,300,293,true);
    juce::Graphics g(frame);
    {juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(0,0,149,293);ch.paint(g);}
    std::cerr<<"FADER_PROBE: MAIN native render\n";
    {juce::Graphics::ScopedSaveState saved(g);g.setOrigin(151,0);g.reduceClipRegion(0,0,149,293);main.paint(g);}
    std::cerr<<"FADER_PROBE: PNG output\n";
    if(argc>1){
        auto f=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!f.exists()||f.deleteFile(),"stale render");
        juce::FileOutputStream stream(f);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(frame,stream),"write rendered panels");
    }
    // Exercise real JUCE paint, reuse cache, and change telemetry only.
    std::cerr<<"FADER_PROBE: repeated telemetry and paint\n";
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i){s.meterLeft=-60+float(i%61);ch.setAccepted(s);ch.paint(g);}
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cerr<<"FADER_PROBE: teardown\n";
    check(commands==1,"readback emitted command");
    std::cout<<"PASS: actual JUCE fader panel, V51 six-by-twelve LED face and independent hold, original grain, two cap roles, keyboard/availability/readback; 1000 offscreen paints "<<ms<<" ms (not product frame or RAM benchmark)\n";
    return 0;
}
