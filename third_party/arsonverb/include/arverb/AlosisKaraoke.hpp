// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>

namespace arverb {
struct AlosisKaraokeTiming {
    float preMs, echoMs, feedback;
};
inline AlosisKaraokeTiming alosisKaraokeTiming(float decay, float bpm) noexcept {
    using std::clamp;
    const float echo = bpm >= 40.f && bpm <= 240.f ? 45000.f / bpm
        : clamp(220.f * decay, 240.f, 650.f);
    const float pre = std::min(clamp(22.f * decay, 20.f, 60.f), echo * .14f);
    // Calibrate to -30 dB after the phrase's repeat window, not a second RT60.
    const float window = clamp(1.15f * decay, .85f, 4.2f);
    const float feedback = clamp(std::exp(-3.45387764f * echo * .001f / window), .18f, .59f);
    return {pre, echo, feedback};
}
} // namespace arverb
