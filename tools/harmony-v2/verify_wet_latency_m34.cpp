// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <cstdio>
#include <vector>
#include <memory>
#include <cmath>
using namespace arsonmix::harmony_v2;
constexpr double pi=3.14159265358979323846;
static double rms(const std::vector<float>& v,int a,int b){
    double e=0;for(int i=a;i<b;++i)e+=double(v[i])*v[i];return std::sqrt(e/(b-a));
}
// The amplitude step occurs after the detector and resynthesis are warm.
// Measure the isolated wet envelope, not a nominal delay getter.
static bool measure(double rate,double hz){
    const int n=int(rate*.95),on=int(rate*.45),window=int(rate*.008);
    std::vector<float> src(n),l,r,split,sr;
    for(int i=0;i<n;++i){
        const double p=2*pi*hz*i/rate;
        const double gain=i<on?.055:.19;
        src[i]=float(gain*(std::sin(p)+.4*std::sin(2*p)+.2*std::sin(3*p)));
    }
    Controls c;c.mode=Mode::harmony;c.key=0;c.scale=Scale::major;c.voices=1;c.mix=1;c.widener=0;c.lowCutHz=0;c.highCutHz=12000;
    auto a=std::make_unique<HarmonyLiveRenderer>(),b=std::make_unique<HarmonyLiveRenderer>();
    if(!a->prepare(rate)||!b->prepare(rate)||!a->setControls(c)||!b->setControls(c)||a->latencySamples()!=0)return false;
    l=src;r=src;split=src;sr=src;
    for(int i=0;i<n;i+=127)a->process(l.data()+i,r.data()+i,std::min(127,n-i));
    for(int i=0;i<n;i+=73)b->process(split.data()+i,sr.data()+i,std::min(73,n-i));
    if(l!=split||r!=sr||l!=r)return false;
    for(int i=0;i<n;++i){if(!std::isfinite(l[i]))return false;l[i]-=src[i];}
    const double low=rms(l,int(rate*.30),int(rate*.40)),high=rms(l,int(rate*.78),int(rate*.9));
    if(low<.001||high<2*low)return false;
    const double threshold=.5*(low+high);
    int crossing=-1;
    for(int i=on;i+window<n;i+=std::max(1,int(rate*.0005))){
        if(rms(l,i,i+window)>=threshold&&rms(l,i+window,i+2*window)>=threshold){crossing=i+window/2;break;}
    }
    if(crossing<0)return false;
#ifdef M34_BASELINE
    const int age=a->backingLookbackSamples();
#else
    const int age=a->activeBackingLookbackSamples();
    if(age>=a->backingLookbackSamples()||age<int(rate*.0159))return false;
#endif
    std::printf("m34_warm,%.0f,%.3f,%.6f,%.6f,%.9g,%.9g\n",rate,hz,1000.*age/rate,1000.*(crossing-on)/rate,low,high);
    return true;
}
#ifndef M34_BASELINE
static bool policy(double rate){
    HarmonyWetLookback w;w.prepare(rate);
    // High, mid, low and worst legal interval, at all supported rates.
    for(float hz:{65.f,82.f,110.f,147.f,220.f,440.f,880.f}){
        for(float ratio:{.5f,.75f,1.f,1.5f,2.f}){
            w.reset();const float period=float(rate)/hz;
            w.update(period,{ratio,0,0},true);
            if(w.samples()>std::size_t(std::lround(rate*.040))||float(w.samples())<HarmonyWetLookback::required(period,ratio))return false;
            const auto saved=w.samples();
            w.update(float(rate)/880.f,{2.f,0,0},false);
            if(w.samples()!=saved)return false;
            w.update(float(rate)/65.f,{.5f,0,0},false);
            if(w.samples()<saved||float(w.samples())<HarmonyWetLookback::required(float(rate)/65.f,.5f))return false;
            w.update(float(rate)/880.f,{2.f,0,0},true);
            if(w.samples()!=std::size_t(std::lround(rate*.016)))return false;
        }
    }
    return true;
}
#endif
int main(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
#ifndef M34_BASELINE
        if(!policy(rate)){std::fprintf(stderr,"M3.4 policy FAIL %.0f\n",rate);return 1;}
#endif
        for(double hz:{146.8324,261.6256,440.})if(!measure(rate,hz)){
            std::fprintf(stderr,"M3.4 wet response FAIL %.0f %.3f\n",rate,hz);return 1;
        }
    }
    return 0;
}
