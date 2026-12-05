// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticPresets.h"
#include "OpticContinuousVoice.h"
#include "OpticWaveVoice.h"
#include <memory>
#include "../harmony_v2/HarmonyLiveRenderer.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace arsonmix::optic {
// Isolated acoustic candidate. No catalog registration until admission.
// Owner calls prepare off audio thread; setSettings/process serialized on render owner.
// Fixed prepare-time latency. 40 ms reference remains available for A/B.
// Live candidate 24 ms: no graph latency change on preset/automation.
enum class QualityProfile { liveCandidate, reference40ms, ultra10msExperimental, continuousSpectralExperimental, continuousCoupledExperimental, waveformReplacementCandidate };
class Core {
 struct Fx {float ring,drive,band,low,hold,flutter;};
 inline static constexpr std::array<Fx,10> fx{{
  {0,0,0,0,0,0},{0,0,0,0,0,.20f},{0,.65f,0,0,0,0},
  {.94f,.10f,0,0,0,0},{.60f,.38f,.28f,0,0,.30f},
  {0,.25f,.90f,0,.12f,0},{0,.65f,.78f,0,0,0},
  {0,0,0,.9f,0,.35f},{.38f,.23f,.25f,0,.95f,.55f},
  {0,.10f,0,.18f,0,.60f}
 }};
 static constexpr std::size_t drySize=8192, roomSize=32768;
 std::array<std::array<float,drySize>,2> dry_{};
 std::array<std::array<float,roomSize>,2> room_{};
 struct Channel {float lo=0,hi=0,water=0,held=0;};
 std::array<Channel,2> ch_{};
 // Instantiate only the selected comparison renderer during prepare.
 std::unique_ptr<harmony_v2::HarmonyLiveRenderer> pitch_;
 std::unique_ptr<ContinuousVoice> continuous_;
 std::unique_ptr<WaveVoice> wave_;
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
 bool prepare(double rate,QualityProfile profile=QualityProfile::liveCandidate)noexcept{
  ready_=false;if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
  continuous_.reset();wave_.reset();pitch_.reset();
  if(profile==QualityProfile::waveformReplacementCandidate){
   try{wave_=std::make_unique<WaveVoice>();if(!wave_->prepare(rate)||wave_->latencySamples()>=int(drySize)){wave_.reset();return false;}}
   catch(...){wave_.reset();return false;}
  }else if(profile==QualityProfile::continuousSpectralExperimental||profile==QualityProfile::continuousCoupledExperimental){
   try{
    continuous_=std::make_unique<ContinuousVoice>();
    if(!continuous_->prepare(rate,profile==QualityProfile::continuousCoupledExperimental)||continuous_->latencySamples()>=int(drySize)){continuous_.reset();return false;}
   }catch(...){continuous_.reset();return false;}
  }else{
   if(profile!=QualityProfile::liveCandidate&&profile!=QualityProfile::reference40ms&&profile!=QualityProfile::ultra10msExperimental)return false;
   try{
    pitch_=std::make_unique<harmony_v2::HarmonyLiveRenderer>();
    if(!pitch_->prepare(rate,false,profile!=QualityProfile::reference40ms,profile==QualityProfile::ultra10msExperimental?10:24)){pitch_.reset();return false;}
   }catch(...){pitch_.reset();return false;}
  }
  characterBlend_=target_.characterOn&&target_.characterAmount>0&&target_.character!=Character::natural?1.f:0.f;
  rate_=rate;position_=holdClock_=0;phase_=slow_=0;current_={};ch_={};roomWeights_={1,0,0,0,0};roomTargets_=roomWeights_;
  for(auto& d:dry_)d.fill(0);
  for(auto& r:room_)r.fill(0);
  const auto coefficient=[rate](double hz){return float(-std::expm1(-6.283185307179586*hz/rate));};
  alpha_=coefficient(18);loA_=coefficient(380);hiA_=coefficient(3600);waterA_=coefficient(650);
  holdPeriod_=std::max<std::size_t>(1,std::size_t(rate/2400));
  ringStep_=float(83./rate);slowStep_=float(6./rate);
  constexpr float taps[5][2]={{.011f,.017f},{.016f,.023f},{.039f,.053f},{.083f,.117f},{.061f,.097f}};
  for(std::size_t i=0;i<5;++i)for(std::size_t j=0;j<2;++j)roomTaps_[i][j]=std::size_t(rate*taps[i][j]);
  mix_=target_.mix;space_=feedback_=0;gain_=std::pow(10.f,target_.outputDb/20.f);
  ready_=true;return setSettings(target_);
 }
 int latencySamples()const noexcept{return ready_?(wave_?wave_->latencySamples():continuous_?continuous_->latencySamples():pitch_->latencySamples()):0;}
 float trackedHz()const noexcept{return ready_&&pitch_?pitch_->trackedHz():0.f;}
 std::uint64_t acceptedEnvelopeFits()const noexcept{return ready_&&pitch_?pitch_->acceptedEnvelopeFits(0):0;}
 bool faulted()const noexcept{return (wave_&&wave_->faulted())||(continuous_&&continuous_->faulted());}
 bool setSettings(const Settings& s)noexcept{
  if(!ready_||!valid(s))return false;
  const auto v=characters[unsigned(s.character)];
  const float a=s.characterOn?s.characterAmount:0.f;
  harmony_v2::Controls p{};p.mode=harmony_v2::Mode::shift;p.voices=0;
  p.pitchSemitones=v.pitch*a;p.formant=v.formant*a;p.drive=0;p.widener=0;p.lowCutHz=0;p.highCutHz=15000;
  p.mix=(p.pitchSemitones!=0||p.formant!=0)?1.f:0.f;p.outputDb=0;
  if(wave_){wave_->set(p.pitchSemitones);if(position_==0)characterBlend_=p.mix;}
  else if(continuous_)continuous_->set(p.pitchSemitones,p.formant);
  else if(!pitch_||!pitch_->setControls(p))return false;
  target_=s;gainTarget_=std::pow(10.f,s.outputDb/20.f);roomTargets_.fill(0);roomTargets_[unsigned(s.space)]=1;
  // Before the first sample, recall is initialization, not automation.
  // Match explicit initial settings independent of prior prepare history.
  if(wave_&&position_==0){mix_=s.mix;gain_=gainTarget_;roomWeights_=roomTargets_;}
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
    const auto pos=(position_+std::size_t(i))&(drySize-1);
    l[offset+i]=finite(l[offset+i]);r[offset+i]=finite(r[offset+i]);
    dry_[0][pos]=l[offset+i];dry_[1][pos]=r[offset+i];
    const auto tap=(pos+drySize-latency)&(drySize-1);dl[i]=dry_[0][tap];dr[i]=dry_[1][tap];
   }
   if(wave_)wave_->process(l+offset,r+offset,n);
   else if(continuous_)continuous_->process(l+offset,r+offset,n);
   else pitch_->process(l+offset,r+offset,n);
   for(int i=0;i<n;++i,++position_){
    if(continuous_||wave_){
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
    phase_+=ringStep_;if(phase_>=1)phase_-=1;slow_+=slowStep_;if(slow_>=1)slow_-=1;
    // Triangle oscillators avoid transcendental per sample. Ring modulation, not a vocoder.
    const float ring=1.f-4.f*std::abs(phase_-.5f),flutter=1.f-4.f*std::abs(slow_-.5f);
    const bool capture=holdClock_==0;
    if(++holdClock_>=holdPeriod_)holdClock_=0;
    const auto pos=position_&(roomSize-1);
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
      const auto a=(pos+roomSize-roomTaps_[k][c])&(roomSize-1);
      const auto b=(pos+roomSize-roomTaps_[k][1-c])&(roomSize-1);
      echo+=roomWeights_[k]*(.65f*room_[c][a]+.35f*room_[c][b]);
     }
     room_[c][pos]=soft(x+feedback_*echo,.12f);
     x+=space_*.55f*echo;
     *sample[c]=finite((wave_?(mix_==1.f?x:mix_==0.f?dry[c]:dry[c]+mix_*(x-dry[c])):dry[c]+mix_*(x-dry[c]))*gain_);
    }
   }
   offset+=n;
  }
 }
};
} // namespace arsonmix::optic
