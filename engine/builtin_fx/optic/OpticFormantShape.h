// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include "OpticPresets.h"
namespace arsonmix::optic {
// Bounded LPC envelope-ratio equalizer on the transformed signal only.
// This is a low-resolution formant shaping approximation, not a
// source-filter vocoder or exact pole-frequency relocation.
class FormantShape final {
 static constexpr int Order=12,History=512,Bands=7;
 static constexpr double Pi=3.14159265358979323846;
 inline static constexpr std::array<double,Bands> centers{360,570,900,1420,2240,3540,5000};
 struct Filter {float b=0,a1=0,a2=0;};
 struct State {float z1=0,z2=0;};
 std::array<Filter,Bands> filters_{};
 std::array<std::array<State,Bands>,2> states_{};
 std::array<std::array<float,History>,2> source_{};
 std::array<float,2> accum_{},previous_{};
 std::array<float,Bands> gains_{},targets_{};
 struct Basis {std::array<double,Order+1> re{},im{};double emphasis=1;bool valid=false;};
 std::array<Basis,Bands> from_{},to_{};
 double analysisRate_=12000,pitch_=0,formant_=0;
 int decimation_=1,decPhase_=0,write_=0,filled_=0,until_=0,window_=288,interval_=144;
 float alpha_=0;
 std::array<float,2> presenceLo1_{},presenceLo2_{};
 float presencePole_=0,energyAlpha_=0,presenceAttack_=0,presenceRelease_=0;
 float sourceEnergy_=0,sourceHighEnergy_=0,presence_=0,presenceTarget_=0;
 // Match the mapped consonant energy share, not the source waveform.
 std::array<float,2> wetLo1_{},wetLo2_{};
 float wetPole_=0,wetEnergy_=0,wetHighEnergy_=0,deficit_=0,deficitTarget_=0;
 bool active_=false,ready_=false,protectLow_=false,deep_=false;
 unsigned eligible_=0,warm_=0;
 Character signature_=Character::natural;
 float signatureAmount_=0;
 double effortReference_=0.,expressionAccent_=0.;
 bool expressive_=false;
 // Creative spectral archetypes, not fitted celebrity/film voice models.
 // Band centers: 360,570,900,1420,2240,3540,5000 Hz.
 // Preserve fundamental, distinguish nasal/honky/bright/hollow cues.
 static constexpr std::array<float,Bands> signatureDb(Character ch)noexcept{
  switch(ch){
   case Character::banana:return {0,1.2f,1.8f,-1.0f,.55f,0,0};
   case Character::duck:return {0,-1.0f,1.8f,1.8f,0,-.35f,0};
   case Character::baby:return {0,0,-.35f,0,.65f,.65f,0};
   case Character::alien:return {0,0,.6f,-1.8f,1.8f,0,0};
   default:return {};
  }
 }
 std::array<float,Bands> signatureBias_{};
 static constexpr unsigned PresenceMask=(1u<<3)|(1u<<4)|(1u<<5);
 Basis basis(double f)const noexcept{
  Basis out;
  if(f<80||f>analysisRate_*.43)return out;
  const double w=2*Pi*f/analysisRate_,c=std::cos(w),s=std::sin(w);
  out.re[0]=1;out.im[0]=0;
  for(int j=1;j<=Order;++j){out.re[j]=out.re[j-1]*c-out.im[j-1]*s;out.im[j]=out.im[j-1]*c+out.re[j-1]*s;}
  out.emphasis=1+.92*.92-2*.92*c;out.valid=true;return out;
 }
 static double denom(const Basis& b,const std::array<double,Order+1>& a)noexcept{
  double re=1,im=0,expand=.985;
  for(int j=1;j<=Order;++j){re+=expand*a[j]*b.re[j];im+=expand*a[j]*b.im[j];expand*=.985;}
  return std::max(1.e-7,(re*re+im*im)*b.emphasis);
 }
 void fit()noexcept{
  targets_.fill(0);
  if(!active_||filled_<window_)return;
  std::array<double,History> x{};
  double e0=0,e1=0;
  for(int j=0;j<window_;++j){const int p=(write_-window_+j+History)&(History-1);e0+=double(source_[0][p])*source_[0][p];e1+=double(source_[1][p])*source_[1][p];}
  const int lane=e1>e0?1:0;
  const double energy=std::max(e0,e1)/window_;
  expressionAccent_=0.;
  if(energy<1.e-8)return;
  // Relative energy of the existing pre-emphasized analysis frame is a
  // proxy for vocal effort, not a speech/laugh/singing classifier. Follow
  // it only at LPC cadence (12 ms), with a slower reference (~300 ms).
  // No absolute mic level, F0 modulation, amplitude gating or extra filter.
  if(expressive_){
   if(effortReference_<=0.)effortReference_=energy;
   const double relative=energy/std::max(effortReference_,1.e-12);
   expressionAccent_=.12*std::clamp((relative-1.5)/2.5,0.,1.);
   effortReference_+=(energy-effortReference_)*(energy>effortReference_?.04:.025);
  }
  // Unwindowed second-order prediction residual. A single sinusoid
  // (including low-register sinusoids) has an essentially exact AR(2)
  // representation. The stabilized LPC residual alone cannot distinguish
  // it from real vocal excitation because reflection clipping raises it.
  double p00=0,p01=0,p11=0,p0=0,p1=0,yy=0;
  for(int j=2;j<window_;++j){
   const int p=(write_-window_+j+History)&(History-1);
   const double y=source_[lane][p],u=source_[lane][(p+History-1)&(History-1)],v=source_[lane][(p+History-2)&(History-1)];
   p00+=u*u;p01+=u*v;p11+=v*v;p0+=u*y;p1+=v*y;yy+=y*y;
  }
  const double determinant=p00*p11-p01*p01;
  if(yy<=1.e-12||determinant<=1.e-12*p00*p11)return;
  const double b0=(p0*p11-p1*p01)/determinant,b1=(p1*p00-p0*p01)/determinant;
  const double ar2Residual=std::max(0.,(yy-b0*p0-b1*p1)/yy);
  const double complexity=std::clamp((ar2Residual-.00015)/.006,0.,1.);
  if(complexity==0)return;
  // Tapered autocorrelation; stable reflection coefficients plus diagonal load.
  for(int j=0;j<window_;++j){const double t=double(j)/(window_-1);x[j]=source_[lane][(write_-window_+j+History)&(History-1)]*(4*t*(1-t));}
  std::array<double,Order+1> r{},a{},next{};
  for(int lag=0;lag<=Order;++lag)for(int j=lag;j<window_;++j)r[lag]+=x[j]*x[j-lag];
  if(r[0]<1.e-9)return;
  double error=r[0]*1.0005;a[0]=1;
  for(int k=1;k<=Order;++k){
   double sum=r[k];for(int j=1;j<k;++j)sum+=a[j]*r[k-j];
   const double reflection=std::clamp(-sum/std::max(error,1.e-12),-.95,.95);
   next=a;next[k]=reflection;
   for(int j=1;j<k;++j)next[j]=a[j]+reflection*a[k-j];
   a=next;error*=1-reflection*reflection;
  }
  // Near-pure periodic test tones and unreliable/silent fits should not
  // acquire resonant coloration. Attenuation changes only EQ, never dry mix.
  const double residual=error/r[0];
  const double confidence=complexity*std::clamp((residual-.002)/.018,0.,1.);
  for(int j=0;j<Bands;++j){
   if(!from_[j].valid||!to_[j].valid)continue;
   if(protectLow_&&pitch_<-8&&j<3)continue;
   // Envelope amplitude ratio E(f/formantRatio)/E(f/pitchRatio).
   double db=10*std::log10(denom(from_[j],a)/denom(to_[j],a));
   // Modest presence compensation for deep shifts, separate from
   // inferred formant movement; never boost sub-bass.
   if(pitch_<-6&&j>=3&&j<=5)db+=1.2*(-pitch_-6)/6;
   // Deep shifts have sparse/weak low harmonics; use conservative correction.
   // Stronger shaping can alter periodicity cues on connected speech.
   const double strength=pitch_<-8?(protectLow_?.18:.35):.75;
   db=std::clamp(db,-3.0,3.0)*confidence*strength;
   // Reuse the existing fit confidence, bands and gain smoother. No
   // independent oscillators, dry injection, or additional filter stage.
   if(signatureBias_[j]!=0)db=std::clamp(db+signatureBias_[j]*confidence*(1.+expressionAccent_),-3.5,3.5);
   targets_[j]=float(std::pow(10.,db/20.)-1.);
  }
 }
public:
 bool prepare(double rate)noexcept{
  ready_=false;if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
  decimation_=std::max(1,int(std::lround(rate/12000.)));analysisRate_=rate/decimation_;
  window_=std::clamp(int(std::lround(analysisRate_*.024)),Order+2,History);
  interval_=std::max(1,int(std::lround(analysisRate_*.012)));
  for(int j=0;j<Bands;++j){
   const double w=2*Pi*centers[j]/rate,a=std::sin(w)/(2*1.45);
   filters_[j]={float(a/(1+a)),float(-2*std::cos(w)/(1+a)),float((1-a)/(1+a))};
  }
  states_={};source_={};accum_={};previous_={};gains_={};targets_={};
  write_=filled_=decPhase_=0;until_=interval_;pitch_=formant_=0;active_=false;protectLow_=false;deep_=false;eligible_=warm_=0;signature_=Character::natural;signatureAmount_=0;signatureBias_={};effortReference_=expressionAccent_=0.;expressive_=false;
  alpha_=float(-std::expm1(-1./(rate*.018)));
  presencePole_=float(-std::expm1(-2*Pi*1800/rate));energyAlpha_=float(-std::expm1(-1./(rate*.003)));
  presenceAttack_=float(-std::expm1(-1./(rate*.004)));presenceRelease_=alpha_;
  wetPole_=float(-std::expm1(-2*Pi*900/rate));wetLo1_={};wetLo2_={};
  wetEnergy_=wetHighEnergy_=deficit_=deficitTarget_=0;
  presenceLo1_={};presenceLo2_={};sourceEnergy_=sourceHighEnergy_=presence_=presenceTarget_=0;
  ready_=true;return true;
 }
 void set(float pitch,float formantSemitones,bool protectLow=false,Character signature=Character::natural,float amount=0.f)noexcept{
  if(!ready_||!std::isfinite(pitch)||!std::isfinite(formantSemitones)||!std::isfinite(amount))return;
  amount=std::clamp(amount,0.f,1.f);
  if(pitch_==pitch&&formant_==formantSemitones&&protectLow_==protectLow&&signature_==signature&&signatureAmount_==amount)return;
  pitch_=pitch;formant_=formantSemitones;protectLow_=protectLow;
  signature_=signature;signatureAmount_=amount;
  signatureBias_=signatureDb(signature);
  expressive_=false;
  for(auto& db:signatureBias_){db*=amount;expressive_=expressive_||db!=0.f;}
  if(!expressive_)effortReference_=expressionAccent_=0.;
  const bool deep=protectLow_&&pitch_<-6;
  if(deep!=deep_){
   deep_=deep;presenceTarget_=deficitTarget_=0;
   presenceLo1_={};presenceLo2_={};wetLo1_={};wetLo2_={};
   sourceEnergy_=sourceHighEnergy_=wetEnergy_=wetHighEnergy_=0;
  }
  active_=std::abs(pitch_-formant_)>.15;
  eligible_=deep_?PresenceMask:0u;
  targets_.fill(0);
  if(active_){
   const double p=std::exp2(pitch_/12.),f=std::exp2(formant_/12.);
   for(int j=0;j<Bands;++j){
    from_[j]=basis(centers[j]/p);to_[j]=basis(centers[j]/f);
    if(from_[j].valid&&to_[j].valid&&!(protectLow_&&pitch_<-8&&j<3))eligible_|=1u<<j;
   }
  }
 }
 unsigned processingMask()const noexcept{return warm_;}
 double expressionAccent()const noexcept{return expressionAccent_;}
 void process(float dryL,float dryR,float& l,float& r)noexcept{
  if(!ready_)return;
  // Source-guided consonant presence for deep characters. Analysis
  // only: no source samples enter the wet correction sum. Two-pole
  // highpass energy ratio distinguishes high-band-rich articulation.
  if(deep_){
  const float source[2]={dryL,dryR};float highEnergy=0;
  for(int c=0;c<2;++c){
   presenceLo1_[c]+=presencePole_*(source[c]-presenceLo1_[c]);
   const float h=source[c]-presenceLo1_[c];
   presenceLo2_[c]+=presencePole_*(h-presenceLo2_[c]);
   const float v=h-presenceLo2_[c];highEnergy+=.5f*v*v;
  }
  sourceEnergy_+=energyAlpha_*(.5f*(dryL*dryL+dryR*dryR)-sourceEnergy_);
  sourceHighEnergy_+=energyAlpha_*(highEnergy-sourceHighEnergy_);
  // The deep-character mapped highpass is approximately 900 Hz at
  // octave-down. Compare pre-correction wet share to the aligned source
  // share. Only a bounded gain on existing wet bandpasses can result.
  const float wet[2]={l,r};float wetHigh=0;
  for(int c=0;c<2;++c){
   wetLo1_[c]+=wetPole_*(wet[c]-wetLo1_[c]);const float h=wet[c]-wetLo1_[c];
   wetLo2_[c]+=wetPole_*(h-wetLo2_[c]);const float z=h-wetLo2_[c];wetHigh+=.5f*z*z;
  }
  wetEnergy_+=energyAlpha_*(.5f*(l*l+r*r)-wetEnergy_);
  wetHighEnergy_+=energyAlpha_*(wetHigh-wetHighEnergy_);
  }
  accum_[0]+=.5f*(dryL+dryR);accum_[1]+=.5f*(dryL-dryR);
  if(++decPhase_==decimation_){
   decPhase_=0;
   for(int c=0;c<2;++c){const float x=accum_[c]/decimation_;source_[c][write_]=x-.92f*previous_[c];previous_[c]=x;accum_[c]=0;}
   write_=(write_+1)&(History-1);filled_=std::min(filled_+1,History);
   if(--until_==0){fit();until_=interval_;}
   presenceTarget_=deep_&&sourceEnergy_>1.e-6f?.18f*std::clamp((sourceHighEnergy_/sourceEnergy_-.035f)/.10f,0.f,1.f)*float(std::clamp((-pitch_-6)/6,0.,1.)):0.f;
   deficitTarget_=0;
   if(presenceTarget_>0&&wetEnergy_>1.e-7f&&wetHighEnergy_>1.e-9f){
    const float wanted=sourceHighEnergy_/sourceEnergy_,actual=wetHighEnergy_/wetEnergy_;
    // A soft deficit knee suppresses extra enhancement for already clear
    // vowels/fricatives. Bounded boost (not AGC); never amplify silence.
    const float deficit=std::clamp((wanted-actual)/std::max(wanted,.035f),0.f,1.f);
    deficitTarget_=.22f*std::clamp((deficit-.12f)/.65f,0.f,1.f)*(presenceTarget_/.18f);
   }
  }
  presence_+=(presenceTarget_>presence_?presenceAttack_:presenceRelease_)*(presenceTarget_-presence_);
  if(std::abs(presence_-presenceTarget_)<1.e-6f)presence_=presenceTarget_;
  deficit_+=(deficitTarget_>deficit_?presenceAttack_:presenceRelease_)*(deficitTarget_-deficit_);
  if(std::abs(deficit_-deficitTarget_)<1.e-6f)deficit_=deficitTarget_;
  const float presence=presence_+deficit_;
  bool enabled=presence_!=0;
  unsigned running=eligible_|(presence!=0?PresenceMask:0u);
  std::array<float,Bands> combined{};
  for(int j=0;j<Bands;++j){
   const unsigned bit=1u<<j;
   if(!(running&bit)&&gains_[j]==0&&targets_[j]==0)continue;
   gains_[j]+=alpha_*(targets_[j]-gains_[j]);if(std::abs(gains_[j]-targets_[j])<1.e-6f)gains_[j]=targets_[j];
   const float articulation=j==3?.6f:j==4?1.f:j==5?.8f:0.f;
   combined[j]=gains_[j]+presence*articulation;enabled=enabled||gains_[j]!=0;
   if(gains_[j]!=0||targets_[j]!=0)running|=bit;
  }
  // All eligible bands are warm before the first fit. Retired bands
  // continue rendering throughout their smooth gain release, then clear
  // state once. Ineligible bands cannot contribute to the correction.
  const unsigned retired=warm_&~running;
  if(retired)for(int j=0;j<Bands;++j)if(retired&(1u<<j)){states_[0][j]={};states_[1][j]={};}
  warm_=running;
  if(!running)return;
  // Use one wet-only correction sum.
  float* lanes[2]={&l,&r};
  for(int c=0;c<2;++c){const float x=*lanes[c];float correction=0;
   for(int j=0;j<Bands;++j){if(!(running&(1u<<j)))continue;const auto f=filters_[j];auto& z=states_[c][j];
    const float y=f.b*x+z.z1;z.z1=z.z2-f.a1*y;z.z2=-f.b*x-f.a2*y;
    if(std::abs(z.z1)<1.e-20f)z.z1=0;
    if(std::abs(z.z2)<1.e-20f)z.z2=0;
    correction+=combined[j]*y;
   }
   if(enabled)*lanes[c]=x+correction;
  }
 }
};
} // namespace arsonmix::optic
