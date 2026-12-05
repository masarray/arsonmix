// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../third_party/signalsmith/signalsmith-stretch.h"
#include <array>
#include <cmath>
#include <algorithm>
namespace arsonmix::optic {
// Alternate character renderer. No detector-controlled raw fallback.
// Separate source/output buffers; fixed absolute quantum; no reset on
// silence or on character updates. Prepare is non-RT; one render owner.
// This is an acoustic experiment, not callback admission.
class ContinuousVoice final {
 static constexpr int Q=32;
 signalsmith::stretch::SignalsmithStretch<float> stretch_{1076};
 std::array<std::array<float,Q>,2> input_{},output_{};
 int pos_=0,delay_=0;
 float pitch_=0,formant_=0,targetPitch_=0,targetFormant_=0,alpha_=1;
 bool ready_=false,fault_=false,started_=false,coupled_=false;
public:
 bool prepare(double rate,bool coupled=false) {
  coupled_=coupled;
  ready_=false;fault_=false;started_=false;pos_=0;input_={};output_={};
  if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
  stretch_.configure(2,int(std::lround(rate*.032)),int(std::lround(rate*.008)),true);
  stretch_.reset();
  delay_=stretch_.inputLatency()+stretch_.outputLatency()+Q;
  alpha_=float(-std::expm1(-Q/(rate*.015)));
  pitch_=formant_=targetPitch_=targetFormant_=0;
  stretch_.setTransposeFactor(1.f);stretch_.setFormantFactor(1.f,!coupled_);
  stretch_.setFormantBase(0.f);
  ready_=delay_>Q;
  return ready_;
 }
 int latencySamples()const noexcept{return ready_?delay_:0;}
 bool faulted()const noexcept{return fault_;}
 void set(float semitones,float normalizedFormant)noexcept {
  targetPitch_=semitones;targetFormant_=6.f*normalizedFormant;
  if(!started_){pitch_=targetPitch_;formant_=targetFormant_;}
 }
 void process(float* l,float* r,int n)noexcept{
  if(!ready_||!l||!r||n<=0)return;
  for(int i=0;i<n;++i){
   input_[0][pos_]=l[i];input_[1][pos_]=r[i];
   l[i]=fault_?0.f:output_[0][pos_];r[i]=fault_?0.f:output_[1][pos_];
   started_=true;
   if(++pos_!=Q)continue;
   pos_=0;
   if(fault_)continue;
   pitch_+=alpha_*(targetPitch_-pitch_);formant_+=alpha_*(targetFormant_-formant_);
   if(std::abs(targetPitch_-pitch_)<1e-4f)pitch_=targetPitch_;
   if(std::abs(targetFormant_-formant_)<1e-4f)formant_=targetFormant_;
   try{
    // Absolute formant warp, independently of the pitch shift.
    stretch_.setTransposeSemitones(pitch_);
    if(!coupled_)stretch_.setFormantSemitones(formant_,true);
    const float* in[]={input_[0].data(),input_[1].data()};
    float* out[]={output_[0].data(),output_[1].data()};
    stretch_.process(in,Q,out,Q,false);
    for(const auto& lane:output_)for(float x:lane)if(!std::isfinite(x))fault_=true;
   }catch(...){fault_=true;}
  }
 }
};
} // namespace arsonmix::optic
