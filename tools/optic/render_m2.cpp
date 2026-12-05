// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/optic/OpticCore.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
#include <string>
using namespace arsonmix::optic;
// Offline only. Raw little-endian IEEE float PCM from controlled corpus tool.
// Absolute callback clock, flush aligned dry delay for length-matched evidence.
int main(int argc,char** argv){
 try{
  if(argc!=6)throw std::runtime_error("input.f32 rate preset-index profile output.f32");
  const double rate=std::stod(argv[2]);const auto index=std::stoul(argv[3]);const int mode=std::stoi(argv[4]);
  if(index>=presets.size()||mode<0||mode>2)throw std::runtime_error("invalid selector");
  const auto profile=mode==0?QualityProfile::reference40ms:mode==1?QualityProfile::liveCandidate:QualityProfile::ultra10msExperimental;
  auto core=std::make_unique<Core>();if(!core->prepare(rate,profile)||!core->setSettings(presets[index].sound))throw std::runtime_error("prepare");
  std::ifstream src(argv[1],std::ios::binary|std::ios::ate);const auto bytes=src.tellg();
  if(bytes<=0||bytes%4||bytes>std::streamoff(192000*60*4))throw std::runtime_error("invalid PCM length");
  const size_t n=size_t(bytes)/sizeof(float);const size_t delay=size_t(core->latencySamples());
  std::vector<float> dry(n),l(n+delay),r(n+delay);src.seekg(0);src.read(reinterpret_cast<char*>(dry.data()),bytes);
  if(!src)throw std::runtime_error("PCM read");
  for(float v:dry)if(!std::isfinite(v)||std::abs(v)>1.f)throw std::runtime_error("PCM value");
  std::copy(dry.begin(),dry.end(),l.begin());r=l;
  double total=0;std::vector<double> costs;costs.reserve(l.size()/128+1);size_t tracked=0;uint64_t fits=0;
  for(size_t at=0;at<l.size();){
   int block=int(std::min<size_t>(128,l.size()-at));auto t=std::chrono::steady_clock::now();
   core->process(l.data()+at,r.data()+at,block);
   const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
   total+=elapsed;costs.push_back(elapsed/(block/rate));
   if(core->trackedHz()>0)tracked+=size_t(block);
   fits=std::max(fits,core->acceptedEnvelopeFits());at+=size_t(block);
  }
  double x2=0,y2=0,d2=0,xy=0,peak=0;
  for(size_t i=0;i<n;++i){
   const double x=dry[i],y=.5*(l[i+delay]+r[i+delay]);
   if(!std::isfinite(y)||!std::isfinite(l[i+delay])||!std::isfinite(r[i+delay]))throw std::runtime_error("nonfinite PCM");
   x2+=x*x;y2+=y*y;d2+=(x-y)*(x-y);xy+=x*y;peak=std::max({peak,std::abs(double(l[i+delay])),std::abs(double(r[i+delay]))});
   l[i]=float(y);
  }
  if(x2<1.e-8||y2<1.e-8||peak>4.)throw std::runtime_error("silent or unbounded output");
  std::ofstream dst(argv[5],std::ios::binary);dst.write(reinterpret_cast<const char*>(l.data()),std::streamsize(n*sizeof(float)));
  if(!dst)throw std::runtime_error("PCM write");
  std::sort(costs.begin(),costs.end());
  std::cout<<"recorded,"<<presets[index].id<<","<<mode<<","<<rate<<","<<delay<<","<<std::sqrt(x2/n)<<","<<std::sqrt(y2/n)<<","<<peak<<","<<std::sqrt(d2/x2)<<","<<xy/std::sqrt(x2*y2)<<","<<double(tracked)/l.size()<<","<<fits<<","<<total/(l.size()/rate)<<","<<costs[size_t(.99*(costs.size()-1))]<<","<<costs.back()<<"\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
