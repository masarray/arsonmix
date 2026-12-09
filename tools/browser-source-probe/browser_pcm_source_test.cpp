// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/browser/BrowserPcmSource.h"
#include "stereo_probe.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <numbers>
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
int main(){return run(44100)&&run(48000)&&run(96000)?0:1;}
