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
    std::cout<<"PASS: actual JUCE fader panel, original grain, two cap roles, keyboard/availability/readback; 1000 offscreen paints "<<ms<<" ms (not product frame or RAM benchmark)\n";
    return 0;
}
