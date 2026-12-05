// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMusicalGesture.h"

namespace arsonmix::harmony_v2 {
class HarmonyLiveRenderer {
public:
    bool prepare(double rate,bool separateSum=true,bool shortAlignedShift=false,int shortDelayMs=24) noexcept
    {
        phase_ = 0;
        usedHz_ = -1.f;
        lastTrustedHz_=0.f;seedAge_=0;seedHold_=std::isfinite(rate)&&rate>0.?unsigned(std::lround(rate*.032)):0u;
        fidelityShift_=shortAlignedShift&&shortDelayMs==24;
        voicing_=target_={};targetMotionHz_.fill(0.f);gesture_.reset();usedSequence_=0;separateSum_=separateSum;shortShift_=shortAlignedShift;
        ratioAlpha_=std::isfinite(rate)&&rate>0.?float(-std::expm1(-32./(rate*.010))):1.f;
        ready_ = core_.prepare(rate,separateSum,shortShift_,shortDelayMs);
        if (!ready_) return false;
        rate_ = rate;
        detector_.prepare(rate);detector_.setExpressive(shortShift_);
        return core_.prepareControls({}, prepared_);
    }
    bool setControls(Controls controls) noexcept
    {
        if(shortShift_&&controls.mode!=Mode::shift)return false;
        const auto before=prepared_.values;
        if (!core_.prepareControls(controls,prepared_)) return false;
        detector_.setExpressive(shortShift_||(separateSum_&&controls.mode==Mode::harmony));
        if(before.mode!=controls.mode){gesture_.reset();usedSequence_=0;target_=voicing_={};targetMotionHz_.fill(0.f);}
        if(before.key!=controls.key||before.scale!=controls.scale||before.pitchSemitones!=controls.pitchSemitones)gesture_.clearRegisters();
        usedHz_ = -1.f;
        return true;
    }
    int latencySamples() const noexcept { return core_.latencySamples(); }
    float trackedHz() const noexcept { return detector_.hz(); }
    int backingLookbackSamples() const noexcept {return core_.backingLookbackSamples();}
    // Audio-owned; for offline inspection after process, not cross-thread polling.
    int activeBackingLookbackSamples() const noexcept {return core_.activeBackingLookbackSamples();}
    int musicalAnchor() const noexcept {return gesture_.anchor();}
    auto acousticWorkStats() const noexcept {return core_.acousticWorkStats();}
    std::uint64_t acceptedEnvelopeFits(std::size_t role) const noexcept {return core_.acceptedEnvelopeFits(role);}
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
                if(target_.sourcePeriod>0.f&&hz>0.f){
                    const float inverseHz=1.f/hz,low=.5f*hz,high=2.f*hz;
                    for(std::size_t i=0;i<3;++i){
                        auto& motion=targetMotionHz_[i];
                        motion=stepHarmonyTargetHz(motion,target_.ratios[i]*hz,low,high,ratioAlpha_);
                        voicing_.ratios[i]=motion>0.f?std::clamp(motion*inverseHz,.5f,2.f):0.f;
                    }
                }else{targetMotionHz_.fill(0.f);voicing_.ratios={};}
            }else {
                // A missed/uncertain frame must not keep admitting new voiced grains.
                // The original path is untouched; only OPTIC's opt-in shift uses confidence.
                float accepted=shortShift_&&detector_.confidence()<.69f?0.f:hz;
                if(fidelityShift_){
                    // Retain only a bounded seed. The delayed-source guard must
                    // independently prove periodicity before any new grain.
                    if(accepted>0.f){lastTrustedHz_=accepted;seedAge_=0;}
                    else if(seedAge_<seedHold_){seedAge_=std::min(seedHold_,seedAge_+32u);accepted=lastTrustedHz_;}
                }
                if(accepted!=usedHz_){usedHz_=accepted;voicing_=prepareVoicing(accepted,prepared_,rate_);}
            }
        }
    }

private:
    HarmonyVoiceCore core_;
    LivePitch detector_;
    PreparedControls prepared_{};
    Voicing voicing_{},target_{};
    HarmonyMusicalGesture gesture_{};
    std::array<float,3> targetMotionHz_{};
    unsigned usedSequence_=0;
    float ratioAlpha_=1.f;
    bool separateSum_=true,shortShift_=false,fidelityShift_=false;
    float lastTrustedHz_=0.f;
    unsigned seedAge_=0,seedHold_=0;
    double rate_ = 0.;
    float usedHz_ = -1.f;
    int phase_ = 0;
    bool ready_ = false;
};
}
