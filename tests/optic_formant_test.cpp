// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticFormantShape.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <cstdint>
#include <vector>
using arsonmix::optic::FormantShape;
constexpr double rate=48000.,pi=3.14159265358979323846;
struct Resonator{
 double r,c,y1=0,y2=0;
 Resonator(double hz,double bw):r(std::exp(-pi*bw/rate)),c(2*r*std::cos(2*pi*hz/rate)){}
 double process(double x){const double y=(1-r)*x+c*y1-r*r*y2;y2=y1;y1=y;return y;}
};
static double amplitude(const std::vector<float>& x,double hz){
 double i=0,q=0;for(size_t n=48000;n<x.size();++n){i+=x[n]*std::cos(2*pi*hz*n/rate);q+=x[n]*std::sin(2*pi*hz*n/rate);}return std::hypot(i,q);
}
int main(){
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  FormantShape f;assert(f.prepare(sr));f.set(0,0);
  for(int i=0;i<20000;++i){const float a=float(.2*std::sin(i*.17)),b=-.5f*a;float l=a,r=b;f.process(a,b,l,r);assert(l==a&&r==b);}
 }
 // Isolate envelope correction: a source vocal-tract model with F1/F2
 // 1000/2400 Hz and a coupled octave-down model with 500/1200 Hz.
 // Source and wet share deterministic harmonic excitation (100/50 Hz).
 FormantShape f;assert(f.prepare(rate));f.set(-12,-4.32f);
 Resonator s1(1000,180),s2(2400,240),w1(500,90),w2(1200,120);
 std::vector<float> base(96000),out(base.size());
 for(size_t i=0;i<base.size();++i){
  const double src=s2.process(s1.process(i%480==0?1.:0.));
  const float wet=float(w2.process(w1.process(i%960==0?1.:0.)));
  float l=wet,r=-wet;f.process(float(src),float(src),l,r);
  assert(std::isfinite(l)&&std::isfinite(r)&&std::abs(l+r)<1.e-6);
  base[i]=wet;out[i]=l;
 }
 // Desired first formant ~779 Hz. Measure relative harmonic energy at
 // 750/800 vs 500 Hz; this is a direction test, not exact relocation.
 const double before=(amplitude(base,750)+amplitude(base,800))/amplitude(base,500);
 const double after=(amplitude(out,750)+amplitude(out,800))/amplitude(out,500);
 std::cout<<"formant_direction "<<before<<" "<<after<<std::endl;
 assert(after>before*1.01);
 // Actual runtime protected-low mode: F2 should move toward 1870 Hz,
 // not further attenuate the low harmonic structure.
 assert(f.prepare(rate));f.set(-12,-4.32f,true);
 Resonator ds1(1000,180),ds2(2400,240),dw1(500,90),dw2(1200,120);
 for(size_t i=0;i<base.size();++i){
  const double src=ds2.process(ds1.process(i%480==0?1.:0.));
  const float wet=float(dw2.process(dw1.process(i%960==0?1.:0.)));
  float l=wet,r=-wet;f.process(float(src),float(src),l,r);
  base[i]=wet;out[i]=l;
 }
 const double protectedBefore=(amplitude(base,1850)+amplitude(base,1900))/amplitude(base,1200);
 const double protectedAfter=(amplitude(out,1850)+amplitude(out,1900))/amplitude(out,1200);
 const double lowRatio=amplitude(out,50)/amplitude(base,50);
 std::cout<<"formant_protected "<<protectedBefore<<" "<<protectedAfter<<" low="<<lowRatio<<std::endl;
 assert(protectedAfter>=protectedBefore&&lowRatio>.98&&lowRatio<1.02);
 // Actual runtime high-character envelope direction, pitch +12,
 // desired formant +5.4 st: 700 Hz source F1 -> ~956 vs coupled 1400.
 assert(f.prepare(rate));f.set(12,5.4f,true);
 Resonator us1(700,140),us2(1600,220),uw1(1400,280),uw2(3200,440);
 for(size_t i=0;i<base.size();++i){
  const double src=us2.process(us1.process(i%480==0?1.:0.));
  const float wet=float(uw2.process(uw1.process(i%240==0?1.:0.)));
  float l=wet,r=-wet;f.process(float(src),float(src),l,r);
  base[i]=wet;out[i]=l;
 }
 const double upBefore=amplitude(base,1000)/amplitude(base,1400);
 const double upAfter=amplitude(out,1000)/amplitude(out,1400);
 std::cout<<"formant_up "<<upBefore<<" "<<upAfter<<std::endl;
 assert(upAfter>upBefore*1.01);
 // Presence path independently of LPC (requested and coupled formants
 // match). Source-guided gain must not inject the source's 3 kHz tone.
 assert(f.prepare(rate));f.set(-12,-12,true);
 for(size_t i=0;i<base.size();++i){
  const float src=float(.2*std::sin(2*pi*3000*i/rate));
  const float wet=float(.2*std::sin(2*pi*1500*i/rate));
  float l=wet,r=-wet;f.process(src,src,l,r);
  base[i]=wet;out[i]=l;
  assert(std::abs(l+r)<1.e-6);
 }
 const double presenceGain=amplitude(out,1500)/amplitude(base,1500);
 const double leakage=amplitude(out,3000)/amplitude(out,1500);
 std::cout<<"articulation_presence "<<presenceGain<<" source_leak="<<leakage<<std::endl;
 assert(presenceGain>1.04&&presenceGain<1.4&&leakage<1.e-4);
 // Connected articulation proxy: high-band-rich source with attenuated
 // wet consonant on a strong low fundamental. Deficit correction must
 // increase the existing mapped band, never inject source frequency.
 assert(f.prepare(rate));f.set(-12,-12,true);
 for(size_t i=0;i<base.size();++i){
  const float src=float(.08*std::sin(2*pi*200*i/rate)+.17*std::sin(2*pi*3000*i/rate));
  const float wet=float(.14*std::sin(2*pi*100*i/rate)+.035*std::sin(2*pi*1500*i/rate));
  float l=wet,r=-wet;f.process(src,src,l,r);base[i]=wet;out[i]=l;
  assert(std::isfinite(l)&&std::abs(l+r)<1.e-6);
 }
 const double hi=amplitude(out,1500)/amplitude(base,1500),lo=amplitude(out,100)/amplitude(base,100);
 const double leak=amplitude(out,3000)/amplitude(out,1500);
 std::cout<<"articulation_deficit gain="<<hi<<" low="<<lo<<" source_leak="<<leak<<std::endl;
 assert(hi>1.25&&hi<1.6&&lo>.98&&lo<1.02&&leak<1.e-4);
 // Eligible filters warm before fitting; neutral and retired bands
 // stop processing only after gain release. Exercise live transitions.
 assert(f.prepare(rate));
 for(int i=0;i<96000;++i){
  if(i==12000)f.set(-12,-4.32f,true);
  if(i==36000)f.set(0,0,true);
  if(i==60000)f.set(12,5.4f,true);
  if(i==72000)f.set(0,0,true);
  const float src=float(.08*std::sin(2*pi*200*i/rate)+.12*std::sin(2*pi*3000*i/rate));
  const float wet=float(.10*std::sin(2*pi*100*i/rate)+.08*std::sin(2*pi*1500*i/rate));
  float l=wet,r=-wet;f.process(src,src,l,r);
  assert(std::isfinite(l)&&std::abs(l+r)<1.e-6&&std::abs(l)<.4f);
  if(i<12000||i>90000){assert(f.processingMask()==0&&l==wet);}
  if(i>20000&&i<35000){assert((f.processingMask()&7u)==0&&f.processingMask()!=0);}
 }
 std::cout<<"formant_sparse_automation PASS"<<std::endl;
 // Isolate each intentional spectral signature at unchanged pitch,
 // formant and input. Broadband source exercises LPC complexity;
 // wet multitone makes contrast measurable independent of pitch engine.
 using arsonmix::optic::Character;
 for(auto ch:{Character::banana,Character::duck,Character::baby,Character::alien}){
  FormantShape ref,cur;assert(ref.prepare(rate)&&cur.prepare(rate));
  ref.set(6,4,true);cur.set(6,4,true,ch,1);
  std::uint32_t seed=1076;
  for(size_t i=0;i<base.size();++i){
   seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
   const float src=float(.1*(double(seed)/2147483648.-1.));
   float wet=0;
   for(double hz:{150.,570.,900.,1420.,2240.,3540.})wet+=float(.02*std::sin(2*pi*hz*i/rate));
   float l=wet,r=-wet,x=wet,y=-wet;
   ref.process(src,src,l,r);cur.process(src,src,x,y);
   base[i]=l;out[i]=x;assert(std::isfinite(x)&&std::abs(x+y)<1.e-6);
  }
  const double high=ch==Character::banana?900:ch==Character::duck?1420:2240;
  const double low=ch==Character::duck?570:ch==Character::baby?900:1420;
  const double contrast=(amplitude(out,high)/amplitude(out,low))/(amplitude(base,high)/amplitude(base,low));
  const double fundamental=amplitude(out,150)/amplitude(base,150);
  std::cout<<"character_signature "<<unsigned(ch)<<" contrast="<<contrast<<" fundamental="<<fundamental<<std::endl;
  assert(contrast>1.06&&fundamental>.96&&fundamental<1.04);
 }
 // Identical shape at two mic gains, then a relative effort sweep.
 // Verify bounded source-following accent, settling, and exact neutral.
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  FormantShape a,b;assert(a.prepare(sr)&&b.prepare(sr));
  a.set(6,4,true,Character::banana,1);b.set(6,4,true,Character::banana,1);
  std::uint32_t seed=1076;double peak=0,steady=0,error=0;
  for(int i=0;i<int(sr*2.5);++i){
   seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
   const double t=i/sr;
   const float src=float((t<.5?.025:.12)*(double(seed)/2147483648.-1.));
   float l=.1f*float(std::sin(2*pi*900*t)),r=-l,x=l,y=r;
   a.process(src,src,l,r);b.process(src*.5f,src*.5f,x,y);
   assert(std::isfinite(l)&&std::abs(l+r)<1e-6);
   peak=std::max(peak,a.expressionAccent());
   if(t>.7)error=std::max(error,std::abs(a.expressionAccent()-b.expressionAccent()));
   if(t>2.)steady=std::max(steady,a.expressionAccent());
  }
  std::cout<<"expressive_effort "<<sr<<" peak="<<peak<<" steady="<<steady<<" mic_gain_error="<<error<<std::endl;
  assert(peak>.10&&peak<=.12&&steady<.01&&error<1e-5);
  a.set(0,0,true,Character::natural,0);assert(a.expressionAccent()==0.);
 }
}
