// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMusicalGesture.h"

namespace arsonmix::harmony_v2 {
class HarmonyLiveRenderer {
public:
    bool prepare(double rate,bool separateSum=true) noexcept
    {
        phase_ = 0;
        guideKey_=guideRoot_=guideQuality_=-1;guideSeventh_=0;
        guideScale_=Scale::major;
        usedHz_ = -1.f;
        voicing_=target_={};targetMotionHz_.fill(0.f);gesture_.reset();usedSequence_=0;gestureSamples_=0;separateSum_=separateSum;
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
        if(before.mode!=controls.mode){gesture_.reset();usedSequence_=0;gestureSamples_=0;target_=voicing_={};targetMotionHz_.fill(0.f);}
        if(before.key!=controls.key||before.scale!=controls.scale||before.pitchSemitones!=controls.pitchSemitones)gesture_.clearRegisters();
        usedHz_ = -1.f;
        return true;
    }
    // Audio-owner only; the processor passes an accepted/still fresh source.
    void setMusicGuide(int key,Scale scale,int chordRoot,int chordQuality,int seventh=0) noexcept {
        if(key<0||key>=12||(scale!=Scale::major&&scale!=Scale::naturalMinor)){key=-1;scale=Scale::major;}
        if(chordRoot<0||chordRoot>=12||(chordQuality!=0&&chordQuality!=1)){chordRoot=-1;chordQuality=-1;}
        if(chordRoot<0||(seventh!=10&&seventh!=11))seventh=0;
        if(key==guideKey_&&scale==guideScale_&&chordRoot==guideRoot_&&chordQuality==guideQuality_&&seventh==guideSeventh_)return;
        guideKey_=key;guideScale_=scale;guideRoot_=chordRoot;guideQuality_=chordQuality;guideSeventh_=seventh;
        // Replan even for the *same lead note*. Do not reset anchor, vibrato
        // evidence, wet filter history or current role positions.
        usedHz_=-1.f;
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
                gestureSamples_=std::min(gestureSamples_+32,static_cast<int>(rate_*.25));
                if(fresh){
                    usedSequence_=seq;
                    gesture_.observe(hz,detector_.confidence(),float(gestureSamples_/rate_));
                    gestureSamples_=0;
                }
                if(fresh||hz!=usedHz_){
                    usedHz_=hz;
                    // LivePitch itself retains the previous positive F0 for
                    // one inconclusive frame. Keep the already accepted parts
                    // during that gap, without accepting a new note or chord.
                    // Actual wet admission still requires local source evidence.
                    if(hz<=0.f)target_={};
                    else if(detector_.confidence()>=.69f){
                        if(guideKey_<0)target_=gesture_.plan(hz,prepared_,rate_,guideRoot_,guideQuality_,guideSeventh_);
                        else {
                            // A detected key is for planning only, not a persisted parameter.
                            PreparedControls context=prepared_;
                            context.values.key=guideKey_;context.values.scale=guideScale_;
                            target_=gesture_.plan(hz,context,rate_,guideRoot_,guideQuality_,guideSeventh_);
                        }
                    }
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
            }else if(hz!=usedHz_){usedHz_=hz;voicing_=prepareVoicing(hz,prepared_,rate_);}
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
    int gestureSamples_=0;
    float ratioAlpha_=1.f;
    int guideKey_=-1,guideRoot_=-1,guideQuality_=-1,guideSeventh_=0;
    Scale guideScale_=Scale::major;
    bool separateSum_=true;
    double rate_ = 0.;
    float usedHz_ = -1.f;
    int phase_ = 0;
    bool ready_ = false;
};
}
