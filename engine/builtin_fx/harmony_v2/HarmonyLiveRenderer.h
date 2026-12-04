// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMusicalGesture.h"

namespace arsonmix::harmony_v2 {
class HarmonyLiveRenderer {
public:
    bool prepare(double rate,bool separateSum=true) noexcept
    {
        phase_ = 0;
        usedHz_ = -1.f;
        voicing_=target_={};gesture_.reset();usedSequence_=0;separateSum_=separateSum;
        ratioAlpha_=std::isfinite(rate)&&rate>0.?float(-std::expm1(-32./(rate*.010))):1.f;
        ready_ = core_.prepare(rate,separateSum);
        if (!ready_) return false;
        rate_ = rate;
        detector_.prepare(rate);detector_.setExpressive(false);
        return core_.prepareControls({}, prepared_);
    }
    bool setControls(Controls controls) noexcept
    {
        const auto before=prepared_.values;
        if (!core_.prepareControls(controls,prepared_)) return false;
        detector_.setExpressive(separateSum_&&controls.mode==Mode::harmony);
        if(before.mode!=controls.mode){gesture_.reset();usedSequence_=0;target_=voicing_={};}
        if(before.key!=controls.key||before.scale!=controls.scale||before.pitchSemitones!=controls.pitchSemitones)gesture_.clearRegisters();
        usedHz_ = -1.f;
        return true;
    }
    int latencySamples() const noexcept { return core_.latencySamples(); }
    float trackedHz() const noexcept { return detector_.hz(); }
    int backingLookbackSamples() const noexcept {return core_.backingLookbackSamples();}
    int musicalAnchor() const noexcept {return gesture_.anchor();}
    auto acousticWorkStats() const noexcept {return core_.acousticWorkStats();}
    HarmonyMeter::Frame meterFrame() const noexcept { return core_.meterFrame(); }
    std::array<float,3> voiceRatios() const noexcept { return core_.renderedRatios(); }

    void process(float* left,float* right,int count) noexcept
    {
        if (!ready_ || !left || !right) return;
        for (int start = 0; start < count;) {
            const int span = std::min(count-start,32-phase_);
            core_.process(left+start,right+start,static_cast<std::size_t>(span),prepared_,voicing_,&detector_);
            start += span;
            phase_ += span;
            if (phase_ != 32) continue;
            phase_ = 0;
            const float hz=detector_.hz();
            if(separateSum_&&prepared_.values.mode==Mode::harmony){
                const auto seq=detector_.sequence();const bool fresh=seq!=usedSequence_;
                if(fresh){usedSequence_=seq;gesture_.observe(hz,detector_.confidence());}
                if(fresh||hz!=usedHz_){
                    usedHz_=hz;target_=gesture_.plan(hz,prepared_,rate_);
                    if(detector_.confidence()<.69f)target_={};
                }
                voicing_.sourcePeriod=target_.sourcePeriod;
                for(std::size_t i=0;i<3;++i){
                    const float target=target_.ratios[i];auto& current=voicing_.ratios[i];
                    if(target==0.f||current==0.f)current=target;
                    else{current+=ratioAlpha_*(target-current);if(std::abs(target-current)<1.e-5f)current=target;}
                }
            }else if(hz!=usedHz_){usedHz_=hz;voicing_=prepareVoicing(hz,prepared_,rate_);}
        }
    }

private:
    HarmonyVoiceCore core_;
    LivePitch detector_;
    PreparedControls prepared_{};
    Voicing voicing_{},target_{};
    HarmonyMusicalGesture gesture_{};
    unsigned usedSequence_=0;
    float ratioAlpha_=1.f;
    bool separateSum_=true;
    double rate_ = 0.;
    float usedHz_ = -1.f;
    int phase_ = 0;
    bool ready_ = false;
};
}
