// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
using namespace arsonmix::optic;
constexpr double tau=6.283185307179586;
static double component(const std::vector<float>& x,double rate,double hz,size_t a,size_t b){
 double i=0,q=0;for(size_t n=a;n<b;++n){i+=x[n]*std::cos(tau*hz*n/rate);q+=x[n]*std::sin(tau*hz*n/rate);}return 2*std::hypot(i,q)/(b-a);
}
static double rms(const std::vector<float>& x,size_t a,size_t b){
 double e=0;for(size_t n=a;n<b;++n)e+=double(x[n])*x[n];return std::sqrt(e/(b-a));
}
int main(){
 std::cout<<"wave_storage core="<<sizeof(Core)<<" wave="<<sizeof(WaveVoice)<<std::endl;
 auto a=std::make_unique<Core>(),b=std::make_unique<Core>();
 for(double rate:{32000.,44100.,48000.,96000.,192000.}){
  Settings s{};s.character=Character::banana;s.mix=0;
  assert(a->prepare(rate)&&a->setSettings(s));
  const int delay=a->latencySamples();assert(delay==int(std::lround(rate*.032)));
  std::cout<<"storage_at_rate "<<rate<<" "<<a->storageBytes()<<std::endl;
  if(rate<=48000)assert(a->storageBytes()<225*1024);
  const size_t n=size_t(rate*.2);std::vector<float> l(n),r(n);
  a->process(l.data(),r.data(),int(n));l[0]=.25f;r[0]=-.125f;
  a->process(l.data(),r.data(),int(n));assert(!a->faulted());
  for(size_t i=0;i<n;++i){assert(std::abs(l[i]-(i==size_t(delay)?.25f:0.f))<1e-6);assert(std::abs(r[i]-(i==size_t(delay)?-.125f:0.f))<1e-6);}
 }
 // Reprepare down from 192k must actually release maximum history capacity.
 assert(a->prepare(48000));assert(a->storageBytes()<225*1024);
 constexpr double rate=48000.;
 for(double hz:{65.,80.,110.,155.,260.,400.})for(auto ch:{Character::banana,Character::chipmunk,Character::demon}){
  // A was previously prepared with mix=0; B initially has mix=1.
  // Identical explicit pre-audio recall must remove that history dependence.
  Settings s{};s.character=ch;assert(a->prepare(rate)&&b->prepare(rate));assert(a->setSettings(s)&&b->setSettings(s));
  std::vector<float> x(96000),y(x.size()),z(x.size()),w(x.size());
  for(size_t i=0;i<x.size();++i){x[i]=z[i]=float(.2*std::sin(tau*hz*i/rate));y[i]=w[i]=-x[i];}
  a->process(x.data(),y.data(),int(x.size()));
  for(size_t i=0;i<z.size();){int n=int(std::min<size_t>(127,z.size()-i));b->process(z.data()+i,w.data()+i,n);i+=n;}
  assert(!a->faulted()&&!b->faulted());
  double partition=0,stereo=0;for(size_t i=0;i<x.size();++i){assert(std::isfinite(x[i])&&std::isfinite(y[i]));partition=std::max({partition,double(std::abs(x[i]-z[i])),double(std::abs(y[i]-w[i]))});stereo=std::max(stereo,double(std::abs(x[i]+y[i])));}
  const double dest=hz*std::exp2(characters[unsigned(ch)].pitch/12.);
  const double target=component(x,rate,dest,24000,72000),original=component(x,rate,hz,24000,72000),energy=rms(x,24000,72000),purity=target/(std::sqrt(2.)*energy);
  std::cout<<"wave_tone "<<characters[unsigned(ch)].name<<" f0="<<hz<<" target="<<target<<" original="<<original<<" purity="<<purity<<" partition="<<partition<<" stereo="<<stereo<<std::endl;
  assert(partition<1e-6&&stereo<1e-6&&target>.15&&original<.025&&purity>.8&&energy>.10&&energy<.18);
  if(characters[unsigned(ch)].pitch>0)assert(purity>.98);
 }
 // Neutral standalone waveform path must be sample-exact, including
 // arbitrary high-band content and both stereo lanes, not just Core dry mix.
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  auto unity=std::make_unique<WaveVoice>();assert(unity->prepare(sr));
  const int delay=unity->latencySamples();const size_t n=size_t(sr*.2);
  std::vector<float> x(n),y(n),dry(n),right(n);
  for(size_t i=0;i<n;++i){x[i]=dry[i]=float(.2*std::sin(tau*.37*i)+.1*std::cos(tau*.11*i));y[i]=right[i]=float(.14*std::cos(tau*.31*i));}
  for(size_t i=0;i<n;){const int k=int(std::min<size_t>(127,n-i));unity->process(x.data()+i,y.data()+i,k);i+=k;}
  assert(!unity->faulted());
  for(size_t i=0;i<n;++i){assert(x[i]==(i<size_t(delay)?0.f:dry[i-delay]));assert(y[i]==(i<size_t(delay)?0.f:right[i-delay]));}
  // Activate after a fully populated neutral history: no reset/invalid read.
  unity->set(6);unity->process(x.data(),y.data(),int(n));assert(!unity->faulted());
 }
 // Cycle-slip scheduler: continuous harmonic low voice, shared stereo
 // phase and nonzero actual hold/slip activity across supported rates.
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  auto phase=std::make_unique<WaveVoice>();assert(phase->prepare(sr));phase->set(-12);
  const size_t n=size_t(sr*.6);std::vector<float> l(n),r(n);
  for(size_t i=0;i<n;++i){const double p=tau*87*i/sr;l[i]=float(.14*std::sin(p)+.045*std::sin(2*p)+.025*std::sin(3*p));r[i]=-l[i];}
  for(size_t i=0;i<n;){const int k=int(std::min<size_t>(127,n-i));phase->process(l.data()+i,r.data()+i,k);i+=k;}
  const double target=component(l,sr,43.5,size_t(sr*.15),size_t(sr*.55));
  std::cout<<"phase_cycle "<<sr<<" hold="<<phase->phaseHolds()<<" slip="<<phase->phaseSlips()<<" target="<<target<<std::endl;
  assert(!phase->faulted()&&phase->phaseHolds()>10&&phase->phaseSlips()>5&&target>.10);
  for(size_t i=0;i<n;++i)assert(std::abs(l[i]+r[i])<1.e-6f);
 }
 // Dynamic source-phase regression: harmonic chirp, separated broadband
 // consonant, silence, and a new voiced phrase. Same exact render under
 // different callback partitions; no invalid history access or dry route.
 {
  constexpr int n=96000;
  auto a=std::make_unique<WaveVoice>(),b=std::make_unique<WaveVoice>();
  assert(a->prepare(rate)&&b->prepare(rate));a->set(-12);b->set(-12);
  std::vector<float> l(n),r(n),x(n),y(n);
  double p=0.;std::uint32_t seed=1076;
  for(int i=0;i<n;++i){
   const double t=i/rate,f=80+35*std::sin(tau*.7*t);
   p+=tau*f/rate;float z=0;
   if(t<.65||t>.85){
    const double edge=t<.65?std::min(t,.65-t):t-.85;
    z=float(std::clamp(edge/.008,0.,1.)*(.13*std::sin(p)+.06*std::sin(2*p)+.035*std::sin(3*p)));
   }else if(t>.69&&t<.74){
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
    z=float(.09*(double(seed)/2147483648.-1.)*std::sin(3.141592653589793*(t-.69)/.05));
   }
   l[i]=x[i]=z;r[i]=y[i]=-z;
  }
  for(int i=0;i<n;){const int k=std::min(127,n-i);a->process(l.data()+i,r.data()+i,k);i+=k;}
  for(int i=0;i<n;){const int k=std::min(251,n-i);b->process(x.data()+i,y.data()+i,k);i+=k;}
  assert(!a->faulted()&&!b->faulted()&&a->phaseHolds()==b->phaseHolds()&&a->phaseSlips()==b->phaseSlips());
  double peak=0,voiced=0,silent=0;
  for(int i=0;i<n;++i){
   assert(std::isfinite(l[i])&&std::abs(l[i]+r[i])<1.e-6f&&std::abs(l[i]-x[i])<1.e-7f);
   peak=std::max(peak,double(std::abs(l[i])));
   if(i>int(rate*.2)&&i<int(rate*.5))voiced+=double(l[i])*l[i];
   if(i>int(rate*.79)&&i<int(rate*.85))silent+=double(l[i])*l[i];
  }
  std::cout<<"phase_dynamic hold="<<a->phaseHolds()<<" slip="<<a->phaseSlips()<<" peak="<<peak<<" voiced_rms="<<std::sqrt(voiced/(rate*.3))<<" silence_rms="<<std::sqrt(silent/(rate*.06))<<std::endl;
  assert(a->phaseHolds()>30&&a->phaseSlips()>20&&peak<.5&&voiced>10&&silent<.01);
 }
 // Above Nyquist after octave-up: ensure interpolation suppresses the alias.
 auto v=std::make_unique<WaveVoice>();assert(v->prepare(rate));v->set(12);
 std::vector<float> l(48000),r(l.size());
 for(size_t i=0;i<l.size();++i)l[i]=r[i]=float(.2*std::sin(tau*18000*i/rate));
 v->process(l.data(),r.data(),int(l.size()));assert(!v->faulted());
 const double alias=rms(l,12000,48000);std::cout<<"wave_alias_rms="<<alias<<std::endl;assert(alias<.01);
 // Time-varying controls, format extremes and silence: fixed delay, no fault.
 for(double sr:{32000.,192000.}){
  assert(v->prepare(sr));const int delay=v->latencySamples();
  std::vector<float> x(127),y(127);
  for(int block=0;block<4000;++block){
   if(block%31==0)v->set(float((block/31)%3==0?12:(block/31)%3==1?-12:0));
   for(size_t i=0;i<x.size();++i){x[i]=block%200<100?float(.2*std::sin(tau*130*(block*127+i)/sr)):0.f;y[i]=x[i];}
   v->process(x.data(),y.data(),int(x.size()));assert(!v->faulted()&&v->latencySamples()==delay);
   for(float sample:x)assert(std::isfinite(sample)&&std::abs(sample)<1.f);
  }
 }
 std::cout<<"waveform replacement engineering gates PASS; listening pending\n";
}
