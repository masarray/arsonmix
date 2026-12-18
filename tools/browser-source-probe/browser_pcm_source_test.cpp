// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserPcmSource.h"
#include "stereo_probe.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <cstdio>
using armix::browser::BrowserPcmSource;
using armix::browser_probe::StereoProbe;
static bool run(int rate){
    BrowserPcmSource source;
    const int period=rate/100;
    if(!source.prepare(rate,period))return false;
    source.start(2,48000);
    std::array<float,480> l{},r{};
    std::array<float,960> outL{},outR{};
    const float* pcm[]={l.data(),r.data()};
    const float* output[]={outL.data(),outR.data()};
    StereoProbe meter(rate);meter.start(2,rate);
    for(int block=0;block<130;++block){
        for(int i=0;i<480;++i){
            const auto t=double(block*480+i)/48000.;
            l[i]=float(.2*std::sin(2*std::numbers::pi*440*t));
            r[i]=float(.2*std::sin(2*std::numbers::pi*660*t));
        }
        if(source.push(pcm,480)!=480)return false;
        source.pull(outL.data(),outR.data(),period);
        meter.packet(output,period);
    }
    if(!meter.pass()||std::abs(meter.frequency(0)-440)>5||
       std::abs(meter.frequency(1)-660)>5||source.status().overflowFrames)return false;
    const auto silent=[&]{
        source.pull(outL.data(),outR.data(),period);
        return std::all_of(outL.begin(),outL.begin()+period,[](float v){return v==0;})&&
               std::all_of(outR.begin(),outR.begin()+period,[](float v){return v==0;});
    };
    source.stop();
    if(source.push(pcm,480)!=0||!silent())return false;
    source.start(2,48000);
    if(source.push(pcm,480)!=480)return false;
    source.stop();source.start(2,48000);
    if(!silent())return false;
    source.start(1,48000);
    if(source.push(pcm,480)!=0||!silent())return false;
    source.start(2,44100);
    return source.push(pcm,480)==0&&silent();
}
// Six 10 ms packets are delayed twice during producer scheduling stalls.
// The render clock and all other sources continue. Distinguish priming
// before playback from a real loss after the reserve is already full.
static bool recoverJitter(int rate,int period){
    BrowserPcmSource source;
    if(!source.prepare(rate,period))return false;
    source.start(2,48000);
    std::array<float,480> l{},r{};
    std::array<float,512> outL{},outR{};
    l.fill(.25f);r.fill(-.25f);
    const float* pcm[]={l.data(),r.data()};
    int due=0;
    std::uint64_t lowDuringGap=0,overAtStart=0,underAtStart=0;
    for(int frame=0;frame<rate*2;frame+=period){
        const auto ms=frame*1000/rate;
        const bool delayed=(ms>=250&&ms<310)||(ms>=1250&&ms<1310);
        if(!delayed){
            while(due<=ms){
                if(source.push(pcm,480)!=480)return false;
                due+=10;
            }
        }
        if(ms<250){overAtStart=source.status().overflowFrames;underAtStart=source.status().underflowFrames;}
        source.pull(outL.data(),outR.data(),period);
        if(delayed)for(int j=0;j<period;++j)
            if(!std::isfinite(outL[j])||!std::isfinite(outR[j])||outL[j]<.23f||outR[j]>-.23f)++lowDuringGap;
    }
    const auto after=source.status();
    std::printf("Browser %d Hz / %d frames, two 60 ms packet gaps: low=%llu starvation=%llu overflow=%llu\n",
        rate,period,static_cast<unsigned long long>(lowDuringGap),
        static_cast<unsigned long long>(after.underflowFrames-underAtStart),
        static_cast<unsigned long long>(after.overflowFrames-overAtStart));
    return lowDuringGap==0&&after.underflowFrames==underAtStart&&after.overflowFrames==overAtStart;
}
int main(){
    const bool steady=run(44100)&&run(48000)&&run(96000);
    const bool a=recoverJitter(44100,128),b=recoverJitter(48000,128),c=recoverJitter(96000,256);
    // The field report uses Windows Audio at a 10 ms / 480-frame quantum.
    const bool field=recoverJitter(48000,480);
    return steady&&a&&b&&c&&field?0:1;
}

