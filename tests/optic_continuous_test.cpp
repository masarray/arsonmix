// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
using namespace arsonmix::optic;
int main(){
 constexpr double rate=48000.,tau=6.283185307179586;
 // Neutral spectral path alignment independently of Core dry ring.
 ContinuousVoice neutral;assert(neutral.prepare(rate));
 std::vector<float> l(16384),r(l.size());l[4096]=r[4096]=.5f;
 neutral.process(l.data(),r.data(),int(l.size()));assert(!neutral.faulted());
 size_t peak=0;for(size_t i=0;i<l.size();++i)if(std::abs(l[i])>std::abs(l[peak]))peak=i;
 std::cout<<"continuous_neutral_impulse declared="<<neutral.latencySamples()<<" observed="<<int(peak)-4096<<" amplitude="<<l[peak]<<std::endl;
 assert(std::abs(int(peak)-4096-neutral.latencySamples())<=2&&std::abs(l[peak])>.1f);
 auto a=std::make_unique<Core>(),b=std::make_unique<Core>();
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  assert(a->prepare(sr,QualityProfile::continuousSpectralExperimental));
  assert(a->latencySamples()>0&&a->latencySamples()<8192);
 }
 int failed=0;
 for(auto profile:{QualityProfile::continuousSpectralExperimental,QualityProfile::continuousCoupledExperimental})
 for(double hz:{80.,155.,260.})for(auto ch:{Character::banana,Character::chipmunk,Character::demon}){
  assert(a->prepare(rate,profile)&&b->prepare(rate,profile));
  Settings s{};s.character=ch;assert(a->setSettings(s)&&b->setSettings(s));
  std::vector<float> x(48000),y(48000),z(48000),w(48000);
  for(size_t i=0;i<x.size();++i)x[i]=y[i]=z[i]=w[i]=float(.2*std::sin(tau*hz*i/rate));
  a->process(x.data(),y.data(),int(x.size()));
  for(size_t i=0;i<z.size();){int n=int(std::min<size_t>(127,z.size()-i));b->process(z.data()+i,w.data()+i,n);i+=n;}
  assert(!a->faulted()&&!b->faulted());
  double error=0,origI=0,origQ=0,shiftI=0,shiftQ=0;
  const double target=hz*std::exp2(characters[unsigned(ch)].pitch/12.);
  for(size_t i=12000;i<x.size();++i){
   assert(std::isfinite(x[i])&&std::isfinite(y[i]));
   error=std::max({error,double(std::abs(x[i]-z[i])),double(std::abs(y[i]-w[i]))});
   origI+=x[i]*std::cos(tau*hz*i/rate);origQ+=x[i]*std::sin(tau*hz*i/rate);
   shiftI+=x[i]*std::cos(tau*target*i/rate);shiftQ+=x[i]*std::sin(tau*target*i/rate);
  }
  const double original=2*std::hypot(origI,origQ)/36000.,shifted=2*std::hypot(shiftI,shiftQ)/36000.;
  std::cout<<"continuous_tone profile="<<int(profile)<<" "<<characters[unsigned(ch)].name<<" f0="<<hz<<" original="<<original<<" target="<<shifted<<" partition="<<error<<std::endl;
  assert(error<1e-6);
  if(!(shifted>.035&&shifted>original))++failed;
 }
 std::cout<<"continuous_failed_quality_cases="<<failed<<std::endl;
 assert(failed==0);
}
