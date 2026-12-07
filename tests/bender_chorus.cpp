// SPDX-License-Identifier: AGPL-3.0-only
// Diagnostic: known F0, continuous upper-register sung vowel, no natural gaps.
// Compile against exact baseline and candidate separately. No false claim of
// physical vocal parity from this synthetic probe.
#include "Core.h"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <vector>
using arsonmix::bender::Core;
static constexpr double pi=3.14159265358979323846;
int main(){
  for(int rate:{44100,48000,96000})for(int pattern=0;pattern<3;++pattern)for(float mix:{1.f,.3f}){
    Core c;c.prepare(rate);c.setParameters({2.77f,3.77f,mix,50,false});
    const int frame=rate/50,n=rate*2;
    double phase=0,outputPhase=0,xp=0,yp=0,sinY=0,cosY=0;unsigned correct=0,tracked=0,total=0,low=0,frames=0,hits=0,longest=0,run=0;unsigned rng=1927;
    std::vector<float> input(n),expected(n);std::vector<double> phases(n),hzs(n);
    for(int i=0;i<n;++i){
      const double t=double(i)/rate;
      const double f=(pattern==0?587.3295:pattern==1?545+145*std::sin(2*pi*.72*t):760+108*std::sin(2*pi*.63*t)) * std::exp2(.38*std::sin(2*pi*5.8*t)/12);
      phase+=2*pi*f/rate;outputPhase+=2*pi*f*std::exp2(2.77/12)/rate;
      const double a=.13+.055*std::sin(2*pi*3.1*t),colour=.5+.45*std::sin(2*pi*2.4*t);
      rng=rng*1664525u+1013904223u;
      const float x=float(a*(.65*std::sin(phase)+(.2+.55*colour)*std::sin(2*phase)+(.72-.55*colour)*std::sin(3*phase)+.12*std::sin(4*phase))+.009*(double(rng>>8)/16777216.-.5));
      input[i]=x;phases[i]=outputPhase;hzs[i]=f;
    }
    auto out=input;std::vector<double> timing;timing.reserve(n/64+1);
    // One sample processing matches NativeCore, but time one full 64-sample
    // callback equivalent. Extract the wet component for MIX 30 diagnostics.
    for(int start=0;start<n;start+=64){const auto began=std::chrono::steady_clock::now();
      for(int i=start;i<std::min(n,start+64);++i){
        c.process(&out[i],1);
        if(i<rate/5)continue;
        const float f=c.detectedHz();++total;tracked+=f>0;correct+=f>0&&std::abs(1200*std::log2(f/hzs[i]))<=100;
        const double y=(out[i]-(1-mix)*input[i])/mix;
        xp+=input[i]*input[i];yp+=y*y;sinY+=y*std::sin(phases[i]);cosY+=y*std::cos(phases[i]);
        if(total%frame==0){++frames;const bool gap=yp<.0625*xp;low+=gap;run=gap?run+1:0;longest=std::max(longest,run);
          // The expected fundamental should remain audibly represented.
          hits+=2*std::hypot(sinY,cosY)/frame>.20*std::sqrt(xp/frame);xp=yp=sinY=cosY=0;}
      }
      timing.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-began).count());
    }
    std::sort(timing.begin(),timing.end());
    std::printf("chorus rate=%d pattern=%d mix=%.2f correct=%.3f lock=%.3f wet_gaps=%u/%u max_gap_ms=%u target_fundamental=%u/%u p99_us=%.2f\n",rate,pattern,mix,100.*correct/total,100.*tracked/total,low,frames,longest*20,hits,frames,timing[std::min(timing.size()-1,timing.size()*99/100)]);
  }
}
