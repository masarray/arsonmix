// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeFaderPanel.h"
#include <chrono>
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
static void check(bool b,const char* msg){if(!b){std::cerr<<msg<<"\n";std::exit(1);}}
int runFaderPanelProbe(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    HardwareArtwork art;
    NativeFaderPanel ch(art),main(art);
    ch.setBounds(0,0,149,293);main.setBounds(0,0,149,293);
    FaderProjection s;s.channel=1;s.db=0;s.available=true;
    ch.setAccepted(s);s.channel=2;s.main=true;s.stereo=true;main.setAccepted(s);
    check(ch.travel()==juce::Rectangle<float>(80,70,32,190),"reference fader travel");
    int commands=0;FaderIntent last{};
    ch.onIntent=[&](FaderIntent i){++commands;last=i;};
    check(ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey)),"keyboard intent");
    check(commands==1&&last.channel==1&&last.edge==0&&last.final&&std::abs(last.db-0.1f)<.0001f,"keyboard intent payload");
    FaderProjection unavailable;unavailable.channel=1;
    ch.setAccepted(unavailable);check(!ch.keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&commands==1,"unavailable command");
    s.channel=1;s.main=false;s.stereo=false;s.db=0;ch.setAccepted(s);
    juce::Image frame(juce::Image::RGB,300,293,true);
    juce::Graphics g(frame);
    ch.paint(g);g.setOrigin(151,0);main.paint(g);g.setOrigin(-151,0);
    if(argc>1){
        auto f=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!f.exists()||f.deleteFile(),"stale render");
        juce::FileOutputStream stream(f);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(frame,stream),"write rendered panels");
    }
    // Exercise real JUCE paint, reuse cache, and change telemetry only.
    const auto start=std::chrono::steady_clock::now();
    for(int i=0;i<1000;++i){s.meterLeft=-60+float(i%61);ch.setAccepted(s);ch.paint(g);}
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    check(commands==1,"readback emitted command");
    std::cout<<"PASS: actual JUCE fader panel, original grain, two cap roles, keyboard/availability/readback; 1000 offscreen paints "<<ms<<" ms (not product frame or RAM benchmark)\n";
}
