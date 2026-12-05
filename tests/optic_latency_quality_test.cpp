// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <cassert>
#include <chrono>
#include <cstdint>
#include <algorithm>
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
// Fixed synthetic phrase: harmonic-rich vowel, fricative-like noise, silence,
// changed register, and a second consonant. No third-party recording.
static std::vector<float> phrase(){
 std::vector<float> x(48000*2);std::uint32_t seed=0x12345678u;float noise=0;double phase=0;
 for(size_t i=0;i<x.size();++i){
  const double t=i/rate;
  seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
  const float random=float(double(seed)/2147483648.-1.);
  noise+=.35f*(random-noise);
  const bool voiced=t<.5||(t>=.85&&t<1.38);
  const bool fricative=(t>=.5&&t<.69)||(t>=1.38&&t<1.55);
  const double f0=t<.5?155.+18*std::sin(tau*4*t):215.+25*std::sin(tau*3*t);
  phase+=tau*f0/rate;
  if(voiced){
   const double local=t<.5?t:t-.85, length=t<.5?.5:.53;
   const double env=std::min({1.,local/.012,(length-local)/.012});
   double v=0;
   for(int k=1;k<=18;++k){
    const double freq=k*f0,q=(freq-850.)/320.,z=(freq-2200.)/440.;
    v+=(.005+.028/(1+q*q)+.017/(1+z*z))*std::sin(k*phase+.13*k);
   }
   x[i]=float(v*env);
  }else if(fricative)x[i]=.24f*noise;
 }
 return x;
}
static double corr(const std::vector<float>& x,const std::vector<float>& y,size_t a,size_t b,int delay){
 double xy=0,xx=0,yy=0;
 for(size_t i=a;i<b;++i){double l=x[i],r=y[i+size_t(delay)];xy+=l*r;xx+=l*l;yy+=r*r;}
 return xy/std::sqrt(xx*yy+1e-20);
}
static double rms(const std::vector<float>& x,size_t a,size_t b){
 double ss=0;for(size_t i=a;i<b;++i)ss+=double(x[i])*x[i];return std::sqrt(ss/(b-a));
}
struct PhraseResult{std::vector<float> l,r;int latency=0;uint64_t fits=0;double p99=0,max=0;};
static PhraseResult phraseRender(const std::vector<float>& in,QualityProfile profile,int block){
 auto c=std::make_unique<Core>();assert(c->prepare(rate,profile));Settings s{};s.character=Character::banana;assert(c->setSettings(s));
 PhraseResult r{in,in,c->latencySamples(),0,0,0};std::vector<double> costs;costs.reserve(in.size()/block+1);
 for(size_t i=0;i<in.size();){const int n=int(std::min<size_t>(block,in.size()-i));
  auto t=std::chrono::steady_clock::now();c->process(r.l.data()+i,r.r.data()+i,n);
  costs.push_back(std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count()/(n/rate));
  r.fits=std::max(r.fits,c->acceptedEnvelopeFits());i+=n;
 }
 std::sort(costs.begin(),costs.end());r.p99=costs[size_t(.99*(costs.size()-1))];r.max=costs.back();
 for(size_t i=0;i<in.size();++i){assert(std::isfinite(r.l[i])&&std::isfinite(r.r[i]));assert(std::abs(r.l[i])<2&&std::abs(r.r[i])<2);}
 return r;
}
// Analytic formant envelope oracle: compare the actual shifted PCM
// against a known spectral shape, not accepted-fit counts. Gain-invariant
// error on target harmonics, with the same test for the 40 ms baseline.
static double shape(double f,double warp){
 const auto peak=[&](double center,double width){const double x=(f-center*warp)/(width*warp);return 1./(1.+x*x);};
 return .08+.9*peak(700,180)+.65*peak(1900,300)+.3*peak(2800,380);
}
static double formantError(QualityProfile profile,Character character,double f0){
 auto c=std::make_unique<Core>();assert(c->prepare(rate,profile));
 Settings s{};s.character=character;assert(c->setSettings(s));
 std::vector<float> l(96000),r;
 for(int k=1;k*f0<4500.;++k){
  double amp=.035*shape(k*f0,1);
  for(size_t i=0;i<l.size();++i)l[i]+=float(amp*std::sin(tau*k*f0*i/rate));
 }
 r=l;
 uint64_t fits=0;
 for(size_t i=0;i<l.size();i+=128){const auto n=int(std::min<size_t>(128,l.size()-i));c->process(l.data()+i,r.data()+i,n);fits=std::max(fits,c->acceptedEnvelopeFits());}
 const auto v=characters[unsigned(character)];
 const double dest=f0*std::exp2(v.pitch/12.),warp=std::exp2(.5*v.formant);
 std::vector<double> errors;
 for(int k=1;k*dest<3800;++k)if(k*dest>=350&&k*dest/warp<4300){
  const double amp=std::max(1e-8,component(l,k*dest,48000));
  errors.push_back(20*std::log10(amp/shape(k*dest,warp)));
 }
 assert(errors.size()>=5);
 double mean=0,error=0;for(double e:errors)mean+=e;mean/=errors.size();
 for(double e:errors)error+=(e-mean)*(e-mean);
 error=std::sqrt(error/errors.size());
 std::cout<<"formant_oracle "<<characters[unsigned(character)].name<<" f0="<<f0<<" delay="<<c->latencySamples()<<" error_db="<<error<<" fits="<<fits<<std::endl;
 assert(std::isfinite(error));
 return error;
}
int main(){
 impulse(QualityProfile::reference40ms,1920);impulse(QualityProfile::liveCandidate,1152);impulse(QualityProfile::ultra10msExperimental,480);
 std::cout<<"aligned_impulse_samples reference=1920 candidate=1152 experimental=480\n";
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
 // Report extreme register/ratio diagnostics separately; do not silently
 // call them qualified by the mid-register gate.
 for(double hz:{65.,80.,110.})for(auto ch:{Character::chipmunk,Character::demon}){
  const auto a=voice(QualityProfile::reference40ms,ch,hz),b=voice(QualityProfile::liveCandidate,ch,hz);
  std::cout<<"edge "<<characters[unsigned(ch)].name<<" f0="<<hz<<" ref target="<<a.target<<" live target="<<b.target<<" rms="<<b.rms<<" acquire="<<b.acquired<<std::endl;
  assert(std::isfinite(b.target)&&b.rms>.01&&b.rms<.5);
  if(hz>=80.)assert(b.target>.04&&b.target>=a.target*.45);
 }
 double refError=0,liveError=0;int cases=0;
 for(double f0:{110.,180.,260.})for(auto ch:{Character::banana,Character::giant}){
  refError+=formantError(QualityProfile::reference40ms,ch,f0);
  liveError+=formantError(QualityProfile::liveCandidate,ch,f0);++cases;
 }
 std::cout<<"formant_oracle_mean ref="<<refError/cases<<" live="<<liveError/cases<<std::endl;
 assert(liveError/cases<=refError/cases+1.0);
 // M2d pinned 24 ms analytic mean was 14.3599 dB on this fixture.
 // Preserve the existing 1 dB noninferiority budget against it too.
 assert(liveError/cases<=14.3599+1.0);
 const auto input=phrase();
 const auto a=phraseRender(input,QualityProfile::reference40ms,128);
 const auto b=phraseRender(input,QualityProfile::liveCandidate,128);
 const auto c=phraseRender(input,QualityProfile::liveCandidate,127);
 double maxDiff=0;for(size_t i=0;i<b.l.size();++i){maxDiff=std::max({maxDiff,double(std::abs(b.l[i]-c.l[i])),double(std::abs(b.r[i]-c.r[i]))});}
 const double refCorr=corr(input,a.l,24000+2400,33120-1000,a.latency);
 const double liveCorr=corr(input,b.l,24000+2400,33120-1000,b.latency);
 const double silence=rms(b.l,rate*.79+b.latency,rate*.83+b.latency);
 std::cout<<"phrase ref_fricative_corr="<<refCorr<<" live_fricative_corr="<<liveCorr<<" silence_rms="<<silence<<" partition_max_diff="<<maxDiff<<" ref_fits="<<a.fits<<" live_fits="<<b.fits<<" ref_p99_budget="<<a.p99<<" live_p99_budget="<<b.p99<<" live_max_budget="<<b.max<<std::endl;
 assert(maxDiff<1e-6);assert(liveCorr>.70);assert(silence<.001);assert(b.fits>=a.fits*.8);
 // Experimental profile: report failure to transform rather than equating
 // the dry impulse delay with usable shifted voice across the register.
 for(double hz:{65.,80.,110.,150.,180.,260.,400.})for(auto ch:{Character::banana,Character::chipmunk,Character::demon}){
  const auto u=voice(QualityProfile::ultra10msExperimental,ch,hz);
  const bool usable=u.target>.04&&u.target>u.original;
  std::cout<<"ultra10 "<<characters[unsigned(ch)].name<<" f0="<<hz<<" target="<<u.target<<" original="<<u.original<<" rms="<<u.rms<<" usable="<<usable<<std::endl;
  assert(std::isfinite(u.target)&&u.rms>.01&&u.rms<.5);
  if(hz>=150.)assert(usable);
 }
 std::cout<<"OPTIC latency and synthetic voiced qualification passed (recorded listening pending)\n";
}
