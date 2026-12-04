// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyVoiceCore.h"

namespace arsonmix::harmony_v2 {
class HarmonyLiveRenderer {
public:
    bool prepare(double rate) noexcept
    {
        phase_ = 0;
        usedHz_ = -1.f;
        voicing_ = {};
        ready_ = core_.prepare(rate);
        if (!ready_) return false;
        rate_ = rate;
        detector_.prepare(rate);
        return core_.prepareControls({}, prepared_);
    }
    bool setControls(Controls controls) noexcept
    {
        if (!core_.prepareControls(controls,prepared_)) return false;
        usedHz_ = -1.f;
        return true;
    }
    int latencySamples() const noexcept { return core_.latencySamples(); }
    float trackedHz() const noexcept { return detector_.hz(); }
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
            if (const float hz=detector_.hz(); hz != usedHz_) {
                usedHz_ = hz;
                voicing_ = prepareVoicing(hz,prepared_,rate_);
            }
        }
    }

private:
    HarmonyVoiceCore core_;
    LivePitch detector_;
    PreparedControls prepared_{};
    Voicing voicing_{};
    double rate_ = 0.;
    float usedHz_ = -1.f;
    int phase_ = 0;
    bool ready_ = false;
};
}
