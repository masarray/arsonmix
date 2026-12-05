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
}
