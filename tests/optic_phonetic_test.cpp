// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
using namespace arsonmix::optic;
constexpr double pi=3.14159265358979323846;
static double power(const std::vector<float>& x,size_t a,size_t b){double e=0.;for(auto i=a;i<b;++i)e+=double(x[i])*x[i];return e/(b-a);}
int main(){
 for(double rate:{32000.,44100.,48000.,96000.,192000.}){
  const auto n=size_t(rate*1.2),delay=size_t(std::lround(rate*.032));
  const auto s=[&](double t){return size_t(std::lround(rate*t));};
  std::vector<float> input(n),l(n),r(n),x(n),y(n),pl(n),pr(n),mask(n),ql(n),qr(n),qm(n);
  std::uint32_t seed=1076;float lp=0;
  for(size_t i=0;i<n;++i){const double t=i/rate;
   // Rich periodic harmonics, then an isolated nonperiodic high-band burst.
   if(t>.08&&t<.40){double v=0.;for(int h=1;h<=18;++h)v+=std::sin(2*pi*180*h*t)/h;input[i]=float(.12*v);}
   else if(t>.60&&t<.90){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;const float z=float(double(seed)/2147483648.-1.);lp+=.3f*(z-lp);input[i]=.25f*(z-lp);}
   l[i]=x[i]=input[i];r[i]=y[i]=-input[i];
  }
  auto a=std::make_unique<WaveVoice>(),b=std::make_unique<WaveVoice>();assert(a->prepare(rate)&&b->prepare(rate));
  a->set(-12);b->set(-12);a->setPhonetic(1.f);b->setPhonetic(1.f);
  for(size_t i=0;i<n;){const int k=int(std::min<size_t>(127,n-i));a->process(l.data()+i,r.data()+i,k,pl.data()+i,pr.data()+i,mask.data()+i);i+=k;}
  for(size_t i=0;i<n;){const int k=int(std::min<size_t>(251,n-i));b->process(x.data()+i,y.data()+i,k,ql.data()+i,qr.data()+i,qm.data()+i);i+=k;}
  assert(!a->faulted()&&!b->faulted());assert(l==x&&r==y&&pl==ql&&pr==qr&&mask==qm);
  for(size_t i=0;i<n;++i){assert(std::isfinite(pl[i])&&std::isfinite(pr[i])&&mask[i]>=0&&mask[i]<=1&&std::abs(pl[i]+pr[i])<1e-6f);if(i<delay)assert(pl[i]==0&&pr[i]==0);}
  const double voiced=power(pl,delay+s(.16),delay+s(.34))/power(input,s(.16),s(.34));
  const double noise=power(pl,delay+s(.66),delay+s(.85))/power(input,s(.66),s(.85));
  const double silence=power(pl,delay+s(.48),delay+s(.55));
  assert(voiced<.001&&noise>.10&&noise<1.1&&silence<1e-9);
  // Disabled lane must not change any canonical samples or phase decisions.
  auto c=std::make_unique<WaveVoice>();assert(c->prepare(rate));c->set(-12);x=input;for(size_t i=0;i<n;++i)y[i]=-x[i];c->process(x.data(),y.data(),int(n));
  assert(l==x&&r==y&&a->phaseHolds()==c->phaseHolds()&&a->phaseSlips()==c->phaseSlips());
  std::cout<<"phonetic "<<rate<<" voiced_power_ratio="<<voiced<<" noise_power_ratio="<<noise<<" silence="<<silence<<" canonical_and_partition=PASS\n";
  // Exercise user bypass and effect/character changes on actual Core.
  auto core=std::make_unique<Core>();assert(core->prepare(rate));auto settings=presets[12].sound;assert(core->setSettings(settings));
  l=input;r=input;for(size_t i=0;i<n;){int k=int(std::min<size_t>(127,n-i));if(i>s(.3)&&i<s(.3)+127){settings.effect=Effect::ring;settings.effectAmount=.8f;assert(core->setSettings(settings));}if(i>s(.6)&&i<s(.6)+127){settings.character=Character::baby;assert(core->setSettings(settings));}if(i>s(.95)&&i<s(.95)+127){settings.characterOn=false;settings.effectOn=false;settings.spaceOn=false;assert(core->setSettings(settings));}core->process(l.data()+i,r.data()+i,k);i+=k;}
  assert(!core->faulted()&&core->latencySamples()==int(delay));for(size_t i=0;i<n;++i)assert(std::isfinite(l[i])&&std::isfinite(r[i])&&std::abs(l[i])<4.f&&std::abs(r[i])<4.f);
 }
}
