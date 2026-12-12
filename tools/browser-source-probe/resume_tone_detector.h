// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace armix::browser::probe {
// The offline fixture emits a 500 Hz square wave. Look for its fundamental
// over 10 ms (five cycles), not arbitrary desktop sounds or total peak level.
class ResumeToneDetector {
public:
    explicit ResumeToneDetector(unsigned rate) noexcept
        : period_(std::max(1u, rate / 100)), step_(2.0 * std::numbers::pi * 500 / std::max(1u, rate)) {}
    void reset() noexcept { samples_=0; sine_=cosine_=power_=0; }
    bool push(float value) noexcept {
        const double x=std::isfinite(value)?value:0.f;
        const auto phase=samples_*step_;
        sine_+=x*std::sin(phase);
        cosine_+=x*std::cos(phase);
        power_+=x*x;
        if(++samples_<period_)return false;
        const double harmonic=2*(sine_*sine_+cosine_*cosine_)/period_;
        const bool match=harmonic>0.7*power_&&harmonic>period_*0.0000125;
        reset();return match;
    }
private:
    unsigned period_,samples_=0;
    double step_,sine_=0,cosine_=0,power_=0;
};
}
