// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/GraphicEq31Spectrum.h"
#include <iostream>
#include <numbers>

int main(){
    using namespace armix::builtin_fx;
    GraphicEq31SpectrumTap tap;
    GraphicEq31Spectrum analyzer;
    GraphicEq31Spectrum::Bands bands{};
    std::array<float,128> l{},r{};
    std::uint64_t sample=0;
    auto feed=[&](double hz,float amplitude,bool flipped,double rate=48000.){
        for(std::size_t i=0;i<l.size();++i){
            l[i]=amplitude*float(std::sin(2.*std::numbers::pi*hz*static_cast<double>(sample++)/rate));
            r[i]=flipped?-l[i]:l[i];
        }
        tap.push(l.data(),r.data(),static_cast<int>(l.size()),rate);
    };
    for(int i=0;i<64;++i)feed(1000.,.5f,true);
    if(analyzer.poll(tap,bands))return 1;
    tap.setRequested(true);
    for(int i=0;i<64;++i)feed(1000.,.5f,true);
    if(!analyzer.poll(tap,bands))return 2;
    const auto peak=std::max_element(bands.begin(),bands.end());
    if(graphicEq31Hz[static_cast<std::size_t>(peak-bands.begin())]!=1000.||
       std::abs(*peak+6.0206f)>.08f)return 3;
    for(int i=0;i<64;++i)feed(4000.,.6f,false);
    tap.setRequested(false);
    tap.setRequested(true);
    if(analyzer.poll(tap,bands))return 4;
    for(int i=0;i<64;++i)feed(4000.,.6f,false,44100.);
    if(!analyzer.poll(tap,bands)||bands[23]<-5.||bands[17]>-65.)return 5;
    for(int i=0;i<96;++i)feed(1000.,.2f,false);
    if(!analyzer.poll(tap,bands))return 6; // first complete group survives backlog
    feed(1000.,.2f,false);
    if(analyzer.poll(tap,bands))return 7; // forward sample gap cannot bridge old window
    const float nan=std::numeric_limits<float>::quiet_NaN();
    l.fill(nan);r.fill(nan);
    for(int i=0;i<64;++i)tap.push(l.data(),r.data(),128,48000.);
    if(!analyzer.poll(tap,bands)||*std::max_element(bands.begin(),bands.end())!=-72.f)return 8;
    std::cout<<"GEQ31 spectrum tap, stereo calibration, epoch, sample gap and finite PCM PASS\n";
}
