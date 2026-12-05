// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
using namespace arsonmix::optic;
constexpr double rate=48000.,tau=6.283185307179586;
static double component(const std::vector<float>& x,double hz,size_t first){
 double a=0,b=0,w=0;
 for(size_t i=first;i<x.size();++i){const double t=double(i-first)/double(x.size()-first-1);
  const double window=.5-.5*std::cos(tau*t);a+=window*x[i]*std::cos(tau*hz*i/rate);b+=window*x[i]*std::sin(tau*hz*i/rate);w+=window;}
 return 2*std::hypot(a,b)/w;
}
static void impulse(QualityProfile profile,int delay){
 auto c=std::make_unique<Core>();assert(c->prepare(rate,profile));assert(c->latencySamples()==delay);
 Settings s{};s.mix=0;assert(c->setSettings(s));
 std::vector<float> l(8192),r(8192);c->process(l.data(),r.data(),int(l.size()));
 l[0]=.25f;r[0]=-.125f;c->process(l.data(),r.data(),int(l.size()));
 for(size_t i=0;i<l.size();++i){assert(std::abs(l[i]-(i==size_t(delay)?.25f:0.f))<1e-6);assert(std::abs(r[i]-(i==size_t(delay)?-.125f:0.f))<1e-6);}
}
struct Metrics{double target,original,rms,ms;int acquired;};
static Metrics voice(QualityProfile p, Character character,double hz){
 auto c=std::make_unique<Core>();assert(c->prepare(rate,p));
 Settings s{};s.character=character;s.effectAmount=0;s.spaceAmount=0;
 assert(c->setSettings(s));
 std::vector<float> l(48000),r(48000);
 for(size_t i=0;i<l.size();++i){double phase=tau*hz*i/rate;l[i]=r[i]=float(.16*std::sin(phase)+.035*std::sin(phase*2)+.017*std::sin(phase*3));}
 int acquired=-1;auto start=std::chrono::steady_clock::now();
 for(size_t i=0;i<l.size();i+=32){c->process(l.data()+i,r.data()+i,32);if(acquired<0&&std::abs(c->trackedHz()-hz)<.08*hz)acquired=int(i+32);}
 double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
 double sum=0;for(size_t i=12000;i<l.size();++i){assert(std::isfinite(l[i])&&std::isfinite(r[i]));sum+=double(l[i])*l[i];}
 const double target=hz*std::exp2(characters[unsigned(character)].pitch/12.);
 return {component(l,target,12000),component(l,hz,12000),std::sqrt(sum/(l.size()-12000)),ms,acquired};
}
int main(){
 impulse(QualityProfile::reference40ms,1920);impulse(QualityProfile::liveCandidate,1152);
 std::cout<<"aligned_impulse_samples reference=1920 candidate=1152\n";
 for(double hz:{110.,180.,260.})for(auto ch:{Character::banana,Character::giant}){
  const auto a=voice(QualityProfile::reference40ms,ch,hz),b=voice(QualityProfile::liveCandidate,ch,hz);
  std::cout<<"voice "<<characters[unsigned(ch)].name<<" f0="<<hz<<" ref target="<<a.target<<" source="<<a.original<<" rms="<<a.rms<<" acquire="<<a.acquired<<" cpu_ms="<<a.ms
   <<" live target="<<b.target<<" source="<<b.original<<" rms="<<b.rms<<" acquire="<<b.acquired<<" cpu_ms="<<b.ms<<std::endl;
  assert(a.acquired>0&&b.acquired>0);
  assert(b.rms>.015&&b.rms<.5);
  // A meaningful shift must survive shortening, not silently fall back to dry.
  assert(b.target>.012&&b.target>b.original);
  assert(b.target>=a.target*.50);
  if(hz==180.)assert(b.acquired<=a.acquired);
 }
 std::cout<<"OPTIC latency and synthetic voiced qualification passed (recorded listening pending)\n";
}
