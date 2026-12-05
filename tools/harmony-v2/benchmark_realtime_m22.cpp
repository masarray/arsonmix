// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>
using namespace arsonmix::harmony_v2;
int main(int argc,char** argv){
    if(argc!=5&&argc!=6)return 2;
    const bool dynamic=argc==6&&std::string_view(argv[5])=="dynamic";
    if(argc==6&&!dynamic)return 2;
    const double rate=std::stod(argv[1]);
    const int block=std::stoi(argv[2]),instances=std::stoi(argv[3]),voices=std::stoi(argv[4]);
    if(block<32||block>512||instances<1||instances>16||voices<1||voices>3)return 2;
    constexpr double pi=3.141592653589793;
    const int warm=int(rate*.3/block),count=int(rate*.9/block);
    std::vector<float> signal(std::size_t(warm+count)*block);
    // Steady harmonically rich voiced input, intentionally synchronized
    // across instances to stress simultaneous analysis schedules.
    double phase=0.;std::uint32_t noise=123u;
    for(std::size_t i=0;i<signal.size();++i){
        double x=0;
        for(int k=1;k*120.<4400.;++k){
            const double f=k*120.,a=(f-700.)/180.,b=(f-1900.)/300.;
            x+=(.002+.012/(1+a*a)+.009/(1+b*b))*std::sin(2*pi*f*i/rate);
        }
        if(dynamic){
            // Phase-continuous vibrato/glides, true note leaps and short
            // consonant-like noise; same fixture for both source revisions.
            const double t=i/rate,segment=std::fmod(t,.36);
            const double st=segment<.13?0.:segment<.20?(segment-.13)/.07*3.:segment<.29?3.:7.;
            const double f0=120.*std::exp2((st+.55*std::sin(2*pi*5.3*t))/12.);
            phase+=2*pi*f0/rate;x=0.;
            if(segment>.32&&segment<.35){noise=noise*1664525u+1013904223u;x=(double(noise>>8)/16777216.-.5)*.08;}
            else for(int k=1;k*f0<4400.;++k){const double f=k*f0,a=(f-700.)/180.,b=(f-1900.)/300.;x+=(.002+.012/(1+a*a)+.009/(1+b*b))*std::sin(k*phase);}
        }
        signal[i]=float(x);
    }
    struct Instance{
        HarmonyLiveRenderer engine;
        std::vector<float> l,r;
        explicit Instance(int n):l(n),r(n){}
    };
    std::vector<std::unique_ptr<Instance>> group;
    Controls c;c.mode=Mode::harmony;c.voices=unsigned(voices);c.mix=.65f;c.formant=.65f;
    for(int i=0;i<instances;++i){
        auto x=std::make_unique<Instance>(block);
        if(!x->engine.prepare(rate)||!x->engine.setControls(c))return 3;
        group.push_back(std::move(x));
    }
    std::vector<double> times;times.reserve(count);
    double energy=0;int voiced=0;
    for(int b=0;b<warm+count;++b){
        for(auto& x:group){
            std::copy_n(signal.data()+b*block,block,x->l.data());
            std::copy_n(signal.data()+b*block,block,x->r.data());
        }
        const auto start=std::chrono::steady_clock::now();
        const int editPeriod=std::max(1,int(rate*.12/block));
        if(dynamic&&b%editPeriod==0){
            const int edit=b/editPeriod;
            c.formant=(edit%2)?-.55f:.65f;c.mix=(edit%3)?.55f:.8f;
            for(auto& x:group)if(!x->engine.setControls(c))return 3;
        }
        for(auto& x:group)x->engine.process(x->l.data(),x->r.data(),block);
        const double ratio=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()*rate/block;
        if(b>=warm){
            times.push_back(ratio);
            for(auto& x:group){
                if(x->engine.trackedHz()>0)++voiced;
                for(float s:x->l){if(!std::isfinite(s))return 4;energy+=double(s)*s;}
                for(float s:x->r)if(!std::isfinite(s))return 4;
            }
        }
    }
    if(voiced<count*instances*(dynamic?.60:.90)||energy<1.e-6)return 5;
    double sum=0;for(double t:times)sum+=t;
    std::sort(times.begin(),times.end());
    const auto percentile=[&](double p){return times[std::min(times.size()-1,std::size_t(std::ceil(p*times.size())-1))];};
    std::cout<<std::setprecision(9)<<rate<<","<<block<<","<<instances<<","<<voices<<","
        <<sum/times.size()<<","<<percentile(.95)<<","<<percentile(.99)<<","<<percentile(.999)<<","<<times.back()<<","<<energy<<"\n";
}
