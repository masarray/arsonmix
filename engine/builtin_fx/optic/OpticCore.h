// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticPresets.h"
#include "OpticWaveVoice.h"
#include "OpticFormantShape.h"
#include <memory>
#include <algorithm>
#include <array>
#include <cmath>
namespace arsonmix::optic {
// Isolated acoustic candidate. No catalog registration until admission.
// Owner calls prepare off audio thread; setSettings/process serialized on render owner.
// Dedicated waveform-only candidate. Historic renderers are built from pinned commits.
class Core {
 struct Fx {float ring,drive,band,low,hold,flutter;};
 inline static constexpr std::array<Fx,10> fx{{
  {0,0,0,0,0,0},{0,0,0,0,0,.20f},{0,.65f,0,0,0,0},
  {.94f,.10f,0,0,0,0},{.60f,.38f,.28f,0,0,.30f},
  {0,.25f,.90f,0,.12f,0},{0,.65f,.78f,0,0,0},
  {0,0,0,.9f,0,.35f},{.38f,.23f,.25f,0,.95f,.55f},
  {0,.10f,0,.18f,0,.60f}
 }};
 static constexpr std::size_t MaxDry=8192,MaxRoom=32768;
 std::array<std::unique_ptr<float[]>,2> dry_{},room_{};
 std::size_t drySize_=0,roomSize_=0;
 // Character voicing applies only to the fully transformed wet signal.
 struct Tone {float b0=1,b1=0,b2=0,a1=0,a2=0;};
 struct ToneState {float z1=0,z2=0;};
 struct Channel {float lo=0,hi=0,water=0,held=0;std::array<ToneState,2> tone{};};
 std::array<Tone,2> tone_{};
 std::array<float,2> toneAmount_{},toneTarget_{};
 static Tone voicing(double rate,double hz,double db,bool shelf)noexcept{
  const double w=6.283185307179586*hz/rate,c=std::cos(w),v=std::sin(w),a=std::pow(10.,db/40.);
  double b0,b1,b2,a0,a1,a2;
  if(shelf){const double k=std::sqrt(2.*a)*v;
   b0=a*((a+1)+(a-1)*c+k);b1=-2*a*((a-1)+(a+1)*c);b2=a*((a+1)+(a-1)*c-k);
   a0=(a+1)-(a-1)*c+k;a1=2*((a-1)-(a+1)*c);a2=(a+1)-(a-1)*c-k;
  }else{const double k=v/(2*.85);b0=1+k*a;b1=-2*c;b2=1-k*a;a0=1+k/a;a1=-2*c;a2=1-k/a;}
  return {float(b0/a0),float(b1/a0),float(b2/a0),float(a1/a0),float(a2/a0)};
 }
 float toneSample(float x,Channel& s)const noexcept{
  for(size_t i=0;i<tone_.size();++i){auto& z=s.tone[i];
   if(toneAmount_[i]==0.f){z={};continue;}
   const auto& f=tone_[i];const float y=f.b0*x+z.z1;
   z.z1=f.b1*x-f.a1*y+z.z2;z.z2=f.b2*x-f.a2*y;
   if(std::abs(z.z1)<1.e-20f)z.z1=0.f;
   if(std::abs(z.z2)<1.e-20f)z.z2=0.f;
   x+=toneAmount_[i]*(y-x);
  }
  return x;
 }
 std::array<Channel,2> ch_{};
 std::unique_ptr<WaveVoice> wave_;
 FormantShape formant_;
 float characterBlend_=0.f;
 Settings target_{};Fx current_{};
 double rate_=0;float alpha_=0,loA_=0,hiA_=0,waterA_=0,ringStep_=0,slowStep_=0;
 float mix_=1,gain_=1,gainTarget_=1,space_=0,feedback_=0,phase_=0,slow_=0;
 std::array<float,5> roomWeights_{1,0,0,0,0},roomTargets_{1,0,0,0,0};
 std::array<std::array<std::size_t,2>,5> roomTaps_{};
 std::size_t position_=0,holdClock_=0,holdPeriod_=1;
 bool ready_=false;
 static float finite(float v)noexcept{return std::isfinite(v)?v:0.f;}
 void approach(float& a,float b)const noexcept{a+=alpha_*(b-a);if(std::abs(a-b)<1e-6f)a=b;}
 static float soft(float x,float d)noexcept {return x/(1.f+d*std::abs(x));}
public:
 bool prepare(double rate)noexcept{
  ready_=false;if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
  wave_.reset();
  try{
   auto wave=std::make_unique<WaveVoice>();
   if(!wave->prepare(rate)||!formant_.prepare(rate))return false;
   const auto drySize=historyCapacity(std::size_t(wave->latencySamples())+1);
   // Maximum defined room tap is 117 ms; ceil before power-of-two rounding.
   const auto roomSize=historyCapacity(std::size_t(std::ceil(rate*.117))+1);
   if(drySize>MaxDry||roomSize>MaxRoom)return false;
   std::array<std::unique_ptr<float[]>,2> dry,room;
   for(auto& x:dry)x=std::make_unique<float[]>(drySize);
   for(auto& x:room)x=std::make_unique<float[]>(roomSize);
   wave_=std::move(wave);dry_=std::move(dry);room_=std::move(room);
   drySize_=drySize;roomSize_=roomSize;
  }catch(...){return false;}
  characterBlend_=target_.characterOn&&target_.characterAmount>0&&target_.character!=Character::natural?1.f:0.f;
  rate_=rate;position_=holdClock_=0;phase_=slow_=0;current_={};ch_={};roomWeights_={1,0,0,0,0};roomTargets_=roomWeights_;
  const auto coefficient=[rate](double hz){return float(-std::expm1(-6.283185307179586*hz/rate));};
  alpha_=coefficient(18);loA_=coefficient(380);hiA_=coefficient(3600);waterA_=coefficient(650);
  tone_[0]=voicing(rate,900.,2.5,false);tone_[1]=voicing(rate,4000.,6.,true);toneAmount_={};toneTarget_={};
  holdPeriod_=std::max<std::size_t>(1,std::size_t(rate/2400));
  ringStep_=float(83./rate);slowStep_=float(6./rate);
  constexpr float taps[5][2]={{.011f,.017f},{.016f,.023f},{.039f,.053f},{.083f,.117f},{.061f,.097f}};
  for(std::size_t i=0;i<5;++i)for(std::size_t j=0;j<2;++j)roomTaps_[i][j]=std::size_t(rate*taps[i][j]);
  mix_=target_.mix;space_=feedback_=0;gain_=std::pow(10.f,target_.outputDb/20.f);
  ready_=true;return setSettings(target_);
 }
 int latencySamples()const noexcept{return ready_?wave_->latencySamples():0;}
 std::size_t storageBytes()const noexcept{return sizeof(Core)+(wave_?wave_->storageBytes():0)+2*(drySize_+roomSize_)*sizeof(float);}
 bool faulted()const noexcept{return wave_&&wave_->faulted();}
 bool setSettings(const Settings& s)noexcept{
  if(!ready_||!valid(s))return false;
  const auto v=characters[unsigned(s.character)];
  const float a=s.characterOn?s.characterAmount:0.f;
  const float semitones=v.pitch*a;
  wave_->set(semitones);
  #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
  toneTarget_={s.character==Character::banana?a*s.voicing:0.f,s.character==Character::demon?a*s.voicing:0.f};
  #else
  toneTarget_={};
  #endif
  if(position_==0)toneAmount_=toneTarget_;
  // Normalized preset formant values express up to +/-6 semitones.
  formant_.set(semitones,6.f*v.formant*a,true,s.character,a);
  if(position_==0)characterBlend_=semitones!=0.f?1.f:0.f;
  target_=s;gainTarget_=std::pow(10.f,s.outputDb/20.f);roomTargets_.fill(0);roomTargets_[unsigned(s.space)]=1;
  // Before the first sample, recall is initialization, not automation.
  // Match explicit initial settings independent of prior prepare history.
  if(position_==0){mix_=s.mix;gain_=gainTarget_;roomWeights_=roomTargets_;}
  return true;
 }
 void process(float* l,float* r,int count)noexcept{
  if(!ready_||!l||!r||count<=0)return;
  const auto f=fx[unsigned(target_.effect)];const float ea=target_.effectOn?target_.effectAmount:0.f;
  const Fx desired{f.ring*ea,f.drive*ea,f.band*ea,f.low*ea,f.hold*ea,f.flutter*ea};
  const float sa=target_.spaceOn&&target_.space!=Space::dry?target_.spaceAmount:0.f;
  const std::size_t latency=std::size_t(latencySamples());
  // One bounded chunk preserves aligned dry before the existing pitch engine writes wet PCM.
  for(int offset=0;offset<count;){
   const int n=std::min(64,count-offset);
   std::array<float,64> dl{},dr{};
   for(int i=0;i<n;++i){
    const auto pos=(position_+std::size_t(i))&(drySize_-1);
    l[offset+i]=finite(l[offset+i]);r[offset+i]=finite(r[offset+i]);
    dry_[0][pos]=l[offset+i];dry_[1][pos]=r[offset+i];
    const auto tap=(pos+drySize_-latency)&(drySize_-1);dl[i]=dry_[0][tap];dr[i]=dry_[1][tap];
   }
   wave_->process(l+offset,r+offset,n);
   for(int i=0;i<n;++i,++position_){
    formant_.process(dl[i],dr[i],l[offset+i],r[offset+i]);
    {
     const float wanted=target_.characterOn&&target_.characterAmount>0&&target_.character!=Character::natural?1.f:0.f;
     approach(characterBlend_,wanted);
     // Only the user's explicit bypass/neutral setting can change this mix.
     // No voicing, F0 or grain coverage is allowed to inject raw speech.
     if(characterBlend_!=1.f){l[offset+i]=dl[i]+characterBlend_*(l[offset+i]-dl[i]);
      r[offset+i]=dr[i]+characterBlend_*(r[offset+i]-dr[i]);}
    }
    approach(current_.ring,desired.ring);approach(current_.drive,desired.drive);approach(current_.band,desired.band);
    approach(current_.low,desired.low);approach(current_.hold,desired.hold);approach(current_.flutter,desired.flutter);
    approach(space_,sa);approach(feedback_,sa*.48f);approach(mix_,target_.mix);approach(gain_,gainTarget_);
    for(std::size_t k=0;k<5;++k)approach(roomWeights_[k],roomTargets_[k]);
    for(size_t k=0;k<tone_.size();++k)approach(toneAmount_[k],toneTarget_[k]);
    phase_+=ringStep_;if(phase_>=1)phase_-=1;slow_+=slowStep_;if(slow_>=1)slow_-=1;
    // Triangle oscillators avoid transcendental per sample. Ring modulation, not a vocoder.
    const float ring=1.f-4.f*std::abs(phase_-.5f),flutter=1.f-4.f*std::abs(slow_-.5f);
    const bool capture=holdClock_==0;
    if(++holdClock_>=holdPeriod_)holdClock_=0;
    const auto pos=position_&(roomSize_-1);
    float* sample[2]={l+offset+i,r+offset+i};const float dry[2]={dl[i],dr[i]};
    for(std::size_t c=0;c<2;++c){
     auto& s=ch_[c];float x=finite(*sample[c]);
     s.lo+=loA_*(x-s.lo);s.hi+=hiA_*((x-s.lo)-s.hi);s.water+=waterA_*(x-s.water);
     x+=current_.band*(s.hi-x);x+=current_.low*(s.water-x);
     x*=1.f+current_.ring*(ring-1.f);x*=1.f+.32f*current_.flutter*flutter;
     if(capture)s.held=x;
     x+=current_.hold*(s.held-x);
     x=soft(x*(1.f+current_.drive),current_.drive);
     float echo=0;
     // Fixed taps and smoothed profile weights: no abrupt delay read-head jumps.
     if(space_>0||feedback_>0)for(std::size_t k=1;k<5;++k)if(roomWeights_[k]>0){
      const auto a=(pos+roomSize_-roomTaps_[k][c])&(roomSize_-1);
      const auto b=(pos+roomSize_-roomTaps_[k][1-c])&(roomSize_-1);
      echo+=roomWeights_[k]*(.65f*room_[c][a]+.35f*room_[c][b]);
     }
     room_[c][pos]=soft(x+feedback_*echo,.12f);
     x+=space_*.55f*echo;
     x=toneSample(x,s);
     *sample[c]=finite((mix_==1.f?x:mix_==0.f?dry[c]:dry[c]+mix_*(x-dry[c]))*gain_);
    }
   }
   offset+=n;
  }
 }
};
} // namespace arsonmix::optic
