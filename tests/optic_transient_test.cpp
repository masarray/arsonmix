// SPDX-License-Identifier: AGPL-3.0-only
// The same source is compiled against both current and pinned WaveVoice.
#include "OpticWaveVoice.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>
using arsonmix::optic::WaveVoice;
constexpr double rate=48000.,pi=3.14159265358979323846;
int main(){
 for(float shift:{6.f,12.f,-12.f}){
  auto v=std::make_unique<WaveVoice>();assert(v->prepare(rate));v->set(shift);
  const int delay=v->latencySamples(),n=144000;
  std::vector<float> x(n),y(n);std::vector<int> onsets;std::vector<double> inputEnergy;
  std::uint32_t seed=1076;
  // Isolated tapered broadband attacks at all splice phases.
  for(int k=0;k<24;++k){
   const int at=4800+k*5371+(k%7)*31,len=120+(k%3)*48;
   onsets.push_back(at+len/2);double energy=0;float lp=0;
   for(int i=0;i<len;++i){
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    const float z=float(double(seed)/2147483648.-1.);
    lp+=.65f*(z-lp);
    const double env=.5-.5*std::cos(2*pi*i/(len-1));
    const float sample=float(.42*env*lp);
    x[at+i]=y[at+i]=sample;energy+=double(sample)*sample;
   }
   inputEnergy.push_back(energy);
  }
  for(int i=0;i<n;){const int k=std::min(127,n-i);v->process(x.data()+i,y.data()+i,k);i+=k;}
  assert(!v->faulted());
  int missing=0,excess=0;double centroid=0,error=0;
  for(size_t k=0;k<onsets.size();++k){
   const int center=onsets[k]+delay;double e=0,m=0;
   for(int i=center-1440;i<center+1440;++i){const double z=double(x[i])*x[i];e+=z;m+=z*(i-center);}
   const double ratio=e/inputEnergy[k];
   if(ratio<.15)++missing;
   if(ratio>1.75)++excess;
   centroid+=e>1.e-10?std::abs(m/e)/rate*1000.:30.;
   error+=std::abs(10*std::log10(std::max(ratio,1.e-8)));
  }
  std::cout<<"transient_fixture,"<<shift<<","<<missing<<","<<excess<<","<<centroid/onsets.size()<<","<<error/onsets.size()<<"\n";
 }
}
