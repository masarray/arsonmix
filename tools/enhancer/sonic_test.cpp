// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Core.h"
#include "../../engine/builtin_fx/enhancer/Presets.h"
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <complex>
using namespace armix::builtin_fx::enhancer;
constexpr double pi=3.14159265358979323846;
static void require(bool ok,const char* name){if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}}
static double mag(const std::vector<float>& x,double fs,double hz,std::size_t begin){
 std::complex<double> s{};for(std::size_t i=begin;i<x.size();++i)s+=double(x[i])*std::polar(1.,-2*pi*hz*double(i)/fs);
 return 2*std::abs(s)/double(x.size()-begin);
}
static double db(double a){return 20*std::log10(std::max(a,1e-12));}
static std::vector<float> tone(double fs,double hz,float amp,Parameters p){
 std::vector<float> x(static_cast<std::size_t>(fs*2));
 for(std::size_t i=0;i<x.size();++i)x[i]=amp*float(std::sin(2*pi*hz*double(i)/fs));
 Core c;require(c.prepare(fs,1,p),"prepare");require(c.process(x.data(),nullptr,x.size()),"render");return x;
}
int main(){
 for(double fs:{44100.,48000.,96000.,192000.}){
  const auto start=static_cast<std::size_t>(fs);
  for(const auto& pr:presets)require(pr.params.valid(),"preset validity");
  Parameters bass=Parameters::neutral();bass.amount=1;bass.bass=1;
  Parameters body=Parameters::neutral();body.amount=1;body.body=1;
  Parameters detail=Parameters::neutral();detail.amount=1;detail.detail=1;
  auto b=tone(fs,80,.10f,bass),w=tone(fs,220,.10f,body),d=tone(fs,1700,.10f,detail),c=tone(fs,4300,.10f,detail);
  double bassLift=db(mag(b,fs,80,start)/.1),bodyLift=db(mag(w,fs,220,start)/.1),detailLift=db(mag(d,fs,1700,start)/.1);
  double clarityLift=db(mag(c,fs,4300,start)/.1);
  std::printf("clarity_4300Hz_db=%.3f\n",clarityLift);
  require(clarityLift>2.5&&clarityLift<7,"upper clarity lane authority");
  double h2=db(mag(b,fs,160,start)/mag(b,fs,80,start)),h2hi=db(mag(d,fs,3400,start)/mag(d,fs,1700,start));
  auto quiet=tone(fs,80,.003f,bass);double quietH2=db(mag(quiet,fs,160,start)/mag(quiet,fs,80,start));
  auto loud=tone(fs,80,.8f,bass);double loudH2=db(mag(loud,fs,160,start)/mag(loud,fs,80,start));
  auto hf=tone(fs,18000,.25f,detail);const double aliasHz=std::abs(fs-36000.);
  double alias=aliasHz<fs/2?db(mag(hf,fs,aliasHz,start)):-240;
  std::printf("E2 rate=%.0f bass_db=%.3f body_db=%.3f detail_db=%.3f H2_bass_dbc=%.3f H2_detail_dbc=%.3f quiet_H2=%.3f loud_H2=%.3f 18k_H2_fold_dbfs=%.3f\n",fs,bassLift,bodyLift,detailLift,h2,h2hi,quietH2,loudH2,alias);
  require(bassLift>2&&bassLift<6&&bodyLift>2&&bodyLift<6&&detailLift>.7&&detailLift<5,"lane authority");
  require(h2>-45&&h2<-12&&h2hi>-55&&h2hi<-12,"meaningful bounded harmonic contribution");
  require(quietH2>-65&&loudH2<-10,"level context");
  require(alias<-62,"18k second-harmonic fold bound");
  Parameters maxed{1,1,1,1,1,0,true};
  for(double hz:{40.,60.,80.,120.,220.,1000.}){
   auto hot=tone(fs,hz,.99f,maxed);
   for(float v:hot)require(std::isfinite(v)&&std::abs(v)<=1.000001f,"Smart residual headroom");
  }
  std::vector<float> l(8192),r(8192);
  for(std::size_t i=0;i<l.size();++i){
   l[i]=.72f*float(std::sin(2*pi*63*i/fs))+.27f*float(std::sin(2*pi*1900*i/fs));
   r[i]=.9f*float(std::sin(2*pi*97*i/fs));
  }
  Core linked;require(linked.prepare(fs,2,maxed),"linked prepare");
  require(linked.process(l.data(),r.data(),l.size()),"linked hot transient");
  for(std::size_t i=0;i<l.size();++i)require(std::abs(l[i])<=1.000001f&&std::abs(r[i])<=1.000001f,"stereo linked sample headroom");
  l={1.25f,-1.25f};r={.5f,-.5f};const auto dryL=l,dryR=r;
  require(linked.process(l.data(),r.data(),l.size())&&l==dryL&&r==dryR,"upstream over preserved");
  maxed.smart=false;
  auto in=tone(fs,80,.9f,maxed);float peak=0;
  for(float v:in){require(std::isfinite(v),"finite hot");peak=std::max(peak,std::abs(v));}
  require(peak>1,"Smart off has no hidden ceiling");
 }
 // V2 musical voicing probes: low extension, air vs glare, and
 // frequency-selective width without artificial delays or mono loss.
 constexpr double fs=48000.;
 const auto start=std::size_t(fs);
 Parameters bass=Parameters::neutral();bass.amount=1;bass.bass=1;
 Parameters detail=Parameters::neutral();detail.amount=1;detail.detail=1;
 const auto sub=tone(fs,46,.10f,bass),air=tone(fs,10500,.10f,detail),glare=tone(fs,4300,.10f,detail);
 detail.smart=false;const auto rawGlare=tone(fs,4300,.10f,detail);
 const double subDb=db(mag(sub,fs,46,start)/.1),airDb=db(mag(air,fs,10500,start)/.1);
 const double glareDb=db(mag(glare,fs,4300,start)/.1),rawGlareDb=db(mag(rawGlare,fs,4300,start)/.1);
 std::printf("V2 sub46=%.3f dB air10500=%.3f dB glare4300=%.3f dB rawGlare4300=%.3f dB\n",subDb,airDb,glareDb,rawGlareDb);
 require(subDb>4.0&&subDb<6.5,"deep bass extends without excessive sub boost");
 require(airDb>3.0&&airDb<8.0&&glareDb<rawGlareDb-1.0,"air with bounded adaptive presence");
 Parameters width=Parameters::neutral();width.amount=1;width.width=1;
 auto sideBoost=[&](double hz){
  std::vector<float> l(std::size_t(fs*2)),r(l.size()),side(l.size());
  for(std::size_t i=0;i<l.size();++i){const float mid=.20f*float(std::sin(2*pi*400*i/fs)),s=.08f*float(std::sin(2*pi*hz*i/fs));l[i]=mid+s;r[i]=mid-s;}
  const auto dryL=l,dryR=r;Core core;require(core.prepare(fs,2,width)&&core.process(l.data(),r.data(),l.size()),"width render");
  for(std::size_t i=0;i<l.size();++i){require(std::abs((l[i]+r[i])-(dryL[i]+dryR[i]))<1e-6f,"width mono sum unchanged");side[i]=.5f*(l[i]-r[i]);}
  return db(mag(side,fs,hz,start)/.08);
 };
 const double lowWidth=sideBoost(65),upperWidth=sideBoost(6500);
 std::printf("V2 side65=%.3f dB side6500=%.3f dB\n",lowWidth,upperWidth);
 require(lowWidth<1.0&&upperWidth>3.0&&upperWidth<8.0,"frequency-selective stereo width authority");
 std::puts("PASS E2 spectral lane authority and high-frequency fold probe (not exhaustive alias qualification)");
}
