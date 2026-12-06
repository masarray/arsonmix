// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <cstdio>
#include <vector>
#include <memory>
#include <cmath>
#include <fstream>
#include <cstdint>
#include <string>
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
    for(int i=on;i+2*window<=n;i+=std::max(1,int(rate*.0005))){
        if(rms(l,i,i+window)>=threshold&&rms(l,i+window,i+2*window)>=threshold){crossing=i+window/2;break;}
    }
    if(crossing<0)return false;
#ifdef M34_BASELINE
    const int age=a->backingLookbackSamples();
#else
    const int age=a->activeBackingLookbackSamples();
    if(age>=a->backingLookbackSamples()||age<int(rate*.0159))return false;
#endif
    int cold=-1;
    for(int i=0;i+2*window<on;i+=std::max(1,int(rate*.0005)))
        if(rms(l,i,i+window)>=.25*low&&rms(l,i+window,i+2*window)>=.25*low){cold=i+window/2;break;}
    if(cold<0)return false;
    std::printf("m34_warm,%.0f,%.3f,%.6f,%.6f,%.9g,%.9g,%.6f\n",rate,hz,1000.*age/rate,1000.*(crossing-on)/rate,low,high,1000.*cold/rate);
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
// Explicit retier stress, decoupled from pitch-detector acquisition. The
// full live path is separately tested above and on pinned singer PCM.
static bool retierStress(double rate){
    auto core=std::make_unique<HarmonyVoiceCore>();if(!core->prepare(rate,true))return false;
    Controls c;c.mode=Mode::harmony;c.voices=1;c.mix=1;c.widener=0;c.lowCutHz=0;c.highCutHz=12000;
    PreparedControls p;if(!core->prepareControls(c,p))return false;
    const int n=int(rate*1.45);std::vector<float> src(n),l(n),r(n);double phase=0;
    int shortAge=0,longAge=0,heldAge=0,reentryAge=0;int previous=0;
    for(int start=0;start<n;){
        const auto t=start/rate;const double hz=t<.32?220.:t<.64?82.:220.;
        const bool silence=t>=.90&&t<1.15;
        const auto count=std::min(32,n-start);
        Voicing v;if(!silence){v.sourcePeriod=float(rate/hz);v.ratios[0]=t>=.32&&t<.64?.5f:1.25f;}
        for(int i=start;i<start+count;++i){phase+=2*pi*hz/rate;src[i]=silence?0.f:float(.16*(std::sin(phase)+.35*std::sin(2*phase)+.14*std::sin(3*phase)));l[i]=r[i]=src[i];}
        core->process(l.data()+start,r.data()+start,count,p,v);
#ifndef M34_BASELINE
        const int age=core->activeBackingLookbackSamples();
        if(t>.25&&t<.30)shortAge=age;
        if(t>.55&&t<.60)longAge=age;
        if(t>.78&&t<.85)heldAge=age;
        if(t>1.35)reentryAge=age;
        if(t>.30&&t<.85&&age<previous)return false;
        previous=age;
#else
        (void)previous;
#endif
        for(int i=start;i<start+count;++i){if(!std::isfinite(l[i])||l[i]!=r[i]||std::abs(l[i])>1.f)return false;l[i]-=src[i];}
        start+=count;
    }
#ifndef M34_BASELINE
    if(shortAge!=int(std::lround(rate*.016))||longAge!=int(std::lround(rate*.040))||heldAge!=longAge||reentryAge!=shortAge)return false;
#else
    shortAge=longAge=heldAge=reentryAge=core->backingLookbackSamples();
#endif
    const double low=rms(l,int(rate*.22),int(rate*.30)),bass=rms(l,int(rate*.55),int(rate*.62)),after=rms(l,int(rate*.78),int(rate*.86)),reentry=rms(l,int(rate*1.35),n);
    if(std::min({low,bass,after,reentry})<.001)return false;
    std::printf("m34_retier,%.0f,%d,%d,%d,%d,%.9g,%.9g,%.9g,%.9g\n",rate,shortAge,longAge,heldAge,reentryAge,low,bass,after,reentry);return true;
}
static bool singer(const char* path,double rate){
    std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f)return false;
    const auto size=f.tellg();if(size<=0||size%std::streamoff(sizeof(float))||size>std::streamoff(16*1024*1024))return false;
    std::vector<float> src(std::size_t(size)/sizeof(float));f.seekg(0);f.read(reinterpret_cast<char*>(src.data()),size);if(!f)return false;
    auto a=std::make_unique<HarmonyLiveRenderer>(),b=std::make_unique<HarmonyLiveRenderer>();
    Controls c;c.mode=Mode::harmony;c.voices=3;c.mix=1;c.widener=0;
    if(!a->prepare(rate)||!b->prepare(rate)||!a->setControls(c)||!b->setControls(c))return false;
    auto l=src,r=src,x=src,y=src;const int n=int(src.size());
    double ageSum=0;int ageCount=0;
    for(int i=0;i<n;i+=127){a->process(l.data()+i,r.data()+i,std::min(127,n-i));
#ifndef M34_BASELINE
        if(a->trackedHz()>0){ageSum+=1000.*a->activeBackingLookbackSamples()/rate;++ageCount;}
#else
        if(a->trackedHz()>0){ageSum+=1000.*a->backingLookbackSamples()/rate;++ageCount;}
#endif
    }
    for(int i=0;i<n;i+=73)b->process(x.data()+i,y.data()+i,std::min(73,n-i));
    if(l!=x||r!=y||l!=r||!ageCount||a->latencySamples()!=0)return false;
    for(int i=0;i<n;++i){if(!std::isfinite(l[i])||std::abs(l[i])>2.f)return false;l[i]-=src[i];}
    const int begin=int(rate*.2);if(n<=begin)return false;
    const double wet=rms(l,begin,n);if(wet<.001)return false;
    int supported=0,frames=0;const int frame=int(rate*.020);
    for(int i=begin;i+frame<=n;i+=frame){if(rms(src,i,i+frame)<.01)continue;++frames;if(rms(l,i,i+frame)>.001)++supported;}
    if(!frames)return false;
    std::printf("m34_singer,%.0f,%.9g,%.9g,%.9g\n",rate,wet,double(supported)/frames,ageSum/ageCount);return true;
}
int main(int argc,char** argv){
    if(argc==3)return singer(argv[1],std::stod(argv[2]))?0:1;
    if(argc!=1)return 2;
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
#ifndef M34_BASELINE
        if(!policy(rate)){std::fprintf(stderr,"M3.4 policy FAIL %.0f\n",rate);return 1;}
#endif
        if(!retierStress(rate)){std::fprintf(stderr,"M3.4 retier stress FAIL %.0f\n",rate);return 1;}
        for(double hz:{146.8324,261.6256,440.})if(!measure(rate,hz)){
            std::fprintf(stderr,"M3.4 wet response FAIL %.0f %.3f\n",rate,hz);return 1;
        }
    }
    return 0;
}
