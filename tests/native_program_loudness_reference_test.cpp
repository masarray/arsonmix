// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/dsp/NativeProgramLoudness.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
using armix::dsp::NativeProgramLoudness;
namespace {
constexpr unsigned rate=48000,n=960;
struct Fixture {
    NativeProgramLoudness meter;
    std::array<float,n> pcm{};
    std::uint64_t pos=0;
    double maxM=-INFINITY,maxS=-INFINITY,minM=INFINITY,minS=INFINITY;
    void reset(){meter.prepare(rate,2,1);pos=0;maxM=maxS=-INFINITY;minM=minS=INFINITY;}
    void segment(double seconds,double db,double hz=1000,double phase=0,bool taper=false){
        const auto frames=static_cast<unsigned>(std::llround(seconds*rate));
        const double amplitude=std::pow(10.,db/20);
        for(unsigned offset=0;offset<frames;){
            const unsigned count=std::min(static_cast<unsigned>(n-pos%n),frames-offset);
            for(unsigned i=0;i<count;++i){
                const auto k=offset+i;
                const double envelope=taper?std::min({1.,k/480.,(frames-1-k)/480.}):1.;
                pcm[i]=static_cast<float>(amplitude*envelope*std::sin(2*std::numbers::pi*hz*(pos+i)/rate+phase));
            }
            if(!meter.process(pcm.data(),pcm.data(),count,pos))std::abort();
            offset+=count;pos+=count;
            if(pos%n==0){const auto v=meter.read();
                if(v.momentaryValid){maxM=std::max(maxM,v.momentary);minM=std::min(minM,v.momentary);}
                if(v.shortTermValid){maxS=std::max(maxS,v.shortTerm);minS=std::min(minS,v.shortTerm);}}
        }
    }
};
unsigned failures=0;
void verify(const char* name,double value,double target,double low=.1,double high=.1){
    const bool pass=std::isfinite(value)&&value>=target-low&&value<=target+high;
    std::cout<<name<<","<<value<<","<<target<<","<<(pass?"PASS":"FAIL")<<'\n';
    if(!pass)++failures;
}
}
int main(){
    Fixture f;
    std::cout<<"case,measured,expected,status\n";
    // Generated signals from EBU Tech 3341:2023 Table 1, not official WAVs.
    for(double level:{-23.,-33.}){
        f.reset();f.segment(20,level);const auto v=f.meter.read();
        verify("3341-1/2 M",v.momentary,level);verify("3341-1/2 S",v.shortTerm,level);verify("3341-1/2 I",v.integrated,level);
    }
    f.reset();f.segment(10,-36);f.segment(60,-23);f.segment(10,-36);verify("3341-3 I",f.meter.read().integrated,-23);
    f.reset();f.segment(10,-72);f.segment(10,-36);f.segment(60,-23);f.segment(10,-36);f.segment(10,-72);verify("3341-4 I",f.meter.read().integrated,-23);
    f.reset();f.segment(20,-26);f.segment(20.1,-20);f.segment(20,-26);verify("3341-5 I",f.meter.read().integrated,-23);
    for(unsigned i=0;i<20;++i){
        f.reset();f.segment(1+i*.15,-INFINITY);f.segment(3,-23);f.segment(1,-INFINITY);verify("3341-10 max S",f.maxS,-23);
        f.reset();f.segment(1+i*.02,-INFINITY);f.segment(.4,-23);f.segment(1,-INFINITY);verify("3341-13 max M",f.maxM,-23);
    }
    const std::array<double,5> hz{12000,12000,8000,6000,12000},phase{0,45,60,67.5,45};
    for(unsigned i=0;i<hz.size();++i){
        f.reset();const double amplitude=i==4?1.41:.5;
        f.segment(.5,20*std::log10(amplitude),hz[i],phase[i]*std::numbers::pi/180,true);
        f.meter.finish();verify("3341-15..19 TP",f.meter.read().truePeak,i==4?3:-6,.4,.2);
    }
    std::cout<<"failures="<<failures<<'\n';return failures?1:0;
}
