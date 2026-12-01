// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Control.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace armix::builtin_fx::enhancer;
using Clock=std::chrono::steady_clock;
int main(){
 constexpr std::size_t frames=64,blocks=12000;
 std::array<float,frames> srcL{},srcR{},l{},r{};
 for(std::size_t i=0;i<frames;++i){srcL[i]=.45f*std::sin(float(i)*.12f)+.13f*std::sin(float(i)*.72f);srcR[i]=.39f*std::sin(float(i)*.14f)+.12f*std::cos(float(i)*.81f);}
 std::array<double,blocks> ns{};double checksum=0;
 for(double fs:{48000.,96000.}){
  for(unsigned mode=0;mode<3;++mode){
   Parameters p=mode==0?Parameters::neutral():mode==1?Parameters{}:Parameters{1,1,1,1,1,0,true};
   Control c;if(!c.prepare(fs,2,1,p))return 1;
   for(std::size_t i=0;i<blocks+1000;++i){
    l=srcL;r=srcR;auto t=Clock::now();
    if(!c.process(l.data(),r.data(),frames))return 2;
    auto e=Clock::now();checksum+=l[i%frames]+r[i%frames];
    if(i>=1000)ns[i-1000]=std::chrono::duration<double,std::nano>(e-t).count();
   }
   std::sort(ns.begin(),ns.end());
   double sum=0;for(auto v:ns)sum+=v;
   const double avg=sum/(blocks*frames);
   std::printf("rate=%.0f mode=%s mean_ns_frame=%.2f core_pct_est=%.3f p50_us=%.3f p95_us=%.3f p99_us=%.3f max_us=%.3f\n",fs,mode==0?"neutral":mode==1?"signature":"maximum",avg,avg*fs/1e7,ns[blocks/2]/1000,ns[blocks*95/100]/1000,ns[blocks*99/100]/1000,ns.back()/1000);
  }
 }
 std::printf("checksum=%.9g (shared runner advisory, not physical FAT)\n",checksum);
}
