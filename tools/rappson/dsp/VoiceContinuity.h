// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DspPrimitives.h"
namespace rappson::dsp {
// The wet signal is always current, supported PCM. Never hold a previous
// correction sample (which creates a DC-like residual during speech edges).
// Grain coverage already tends continuously to zero at the renderer's
// minimum overlap. Admission fade is independent of the coverage envelope.
class VoiceContinuity final {
public:
    void prepare(double rate) noexcept {
        attack_=1.f/static_cast<float>(std::max(1.,std::round(rate*.002)));
        release_=1.f/static_cast<float>(std::max(1.,std::round(rate*.004)));
        reset();
    }
    void reset() noexcept {amount_=0.f;}
    float process(float dry,float wet,bool ready,bool admit,float coverage,float mix) noexcept {
        amount_=admit&&ready?std::min(1.f,amount_+attack_):std::max(0.f,amount_-release_);
        if(!ready||coverage<=0.f||amount_<=0.f||mix<=0.f)return dry;
        const float u=amount_;
        return blend(dry,wet,std::clamp(coverage*mix,0.f,1.f)*u*u*(3.f-2.f*u));
    }
private:
    float amount_=0.f,attack_=1.f,release_=1.f;
};
// Optional M6C crossfade ablation. Use measured local dry/wet covariance,
// not a blanket equal-power crossfade (which boosts correlated PCM).
// Correct only the intermediate seam; exact dry and full wet stay intact.
// One bounded control-rate square root; no extra voice or latency.
class CoherentVoiceContinuity final {
public:
    void prepare(double rate) noexcept {
        attack_=1.f/static_cast<float>(std::max(1.,std::round(rate*.002)));
        release_=1.f/static_cast<float>(std::max(1.,std::round(rate*.004)));
        momentA_=coefficient(rate,5);liftA_=coefficient(rate,2);
        stride_=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));reset();
    }
    void reset() noexcept {amount_=d2_=w2_=cross_=lift_=target_=0;tick_=0;}
    float process(float dry,float wet,bool ready,bool admit,float coverage,float mix) noexcept {
        amount_=admit&&ready?std::min(1.f,amount_+attack_):std::max(0.f,amount_-release_);
        if(!ready||coverage<=0.f||amount_<=0.f||mix<=0.f){
            d2_=w2_=cross_=lift_=target_=0;tick_=0;return dry;
        }
        const float u=amount_,weight=std::clamp(coverage*mix,0.f,1.f)*u*u*(3.f-2.f*u);
        d2_=flush(d2_+momentA_*(dry*dry-d2_));
        w2_=flush(w2_+momentA_*(wet*wet-w2_));
        cross_=flush(cross_+momentA_*(dry*wet-cross_));
        if(tick_==0){
            target_=0;const float sum=d2_+w2_;
            if(d2_>1.e-7f&&w2_>1.e-7f){
                const float denominator=std::max(.4f*sum,sum+2.f*cross_);
                target_=std::clamp(std::sqrt(2.f*sum/denominator)-1.f,0.f,.42f);
            }
            tick_=stride_;
        }
        --tick_;lift_+=liftA_*(target_-lift_);
        return blend(dry,wet,weight)*(1.f+4.f*weight*(1.f-weight)*lift_);
    }
private:
    float amount_=0,attack_=1,release_=1,momentA_=0,liftA_=0,d2_=0,w2_=0,cross_=0,lift_=0,target_=0;
    unsigned stride_=1,tick_=0;
};
// One correction seam for coverage, voice admission, transient guard and
// user Mix. Apply covariance lift at the actual combined blend weight. No extra
// delayed tap, grain, extrapolated PCM or gain on exact dry/full wet.
class UnifiedVoiceContinuity final {
public:
    void prepare(double rate) noexcept {
        attack_=1.f/static_cast<float>(std::max(1.,std::round(rate*.002)));
        release_=1.f/static_cast<float>(std::max(1.,std::round(rate*.004)));
        momentA_=coefficient(rate,5);smooth_=coefficient(rate,2);
        stride_=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));reset();
    }
    void reset()noexcept{amount_=d2_=w2_=cross_=lift_=target_=0;tick_=0;}
    float process(float dry,float wet,bool ready,bool admit,float coverage,float mix)noexcept{
        amount_=admit&&ready?std::min(1.f,amount_+attack_):std::max(0.f,amount_-release_);
        const float u=amount_,w=ready?std::clamp(coverage*mix,0.f,1.f)*u*u*(3.f-2.f*u):0.f;
        // Decay history through missing support, do not synthesize or hold
        // old PCM. The envelope cannot conceal a complete phase null.
        if(!ready&&d2_==0.f&&w2_==0.f&&cross_==0.f&&lift_==0.f&&target_==0.f){
            // Retain the control phase but avoid three empty moments and
            // a square root decision during unsupported silence.
            if(tick_==0)tick_=stride_;
            --tick_;return dry;
        }
        d2_=flush(d2_+momentA_*((ready?dry*dry:0.f)-d2_));
        w2_=flush(w2_+momentA_*((ready?wet*wet:0.f)-w2_));
        cross_=flush(cross_+momentA_*((ready?dry*wet:0.f)-cross_));
        if(tick_==0){
            target_=0;
            if(d2_>1.e-7f&&w2_>1.e-7f){
                const float sum=d2_+w2_;
                const float denominator=std::max(.4f*sum,sum+2.f*cross_);
                target_=std::clamp(std::sqrt(2.f*sum/denominator)-1.f,0.f,.42f);
            }
            tick_=stride_;
        }
        --tick_;lift_=flush(lift_+smooth_*(target_-lift_));
        if(w<=0.f)return dry;
        if(w>=1.f)return wet;
        return blend(dry,wet,w)*(1.f+4.f*w*(1.f-w)*lift_);
    }
private:
    float amount_=0,attack_=1,release_=1,momentA_=0,smooth_=0,d2_=0,w2_=0,cross_=0,lift_=0,target_=0;
    unsigned stride_=1,tick_=0;
};
}
