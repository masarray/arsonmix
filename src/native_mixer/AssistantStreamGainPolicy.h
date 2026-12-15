// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace armix::assistant {
// CONTROL-only policy. Not an analyzer and never called from PCM callbacks.
// Snapshots must come from the selected STREAM sink after its final limiter.
struct StreamGainKey {
    std::uint64_t workspace{}, routeEpoch{}, sink{}, limiter{}, settingsRevision{}, measurementGeneration{};
    bool valid() const noexcept {
        return workspace && routeEpoch && sink && limiter && settingsRevision && measurementGeneration;
    }
    bool operator==(const StreamGainKey&) const = default;
};
struct StreamGainEvidence {
    StreamGainKey key{};
    bool verifiedStream{}, fresh{}, activeLimiter{};
    double measuredProgrammeSeconds{}, integratedLufs{}, maxTruePeakDbtp{}, peakGainReductionDb{};
    double inputGainDb{}, minInputGainDb{}, maxInputGainDb{};
};
struct StreamGainTarget { double lufs{}, maxDbtp{}; };
struct StreamGainOffer {
    StreamGainKey key{};
    double fromDb{}, toDb{};
};
inline std::optional<StreamGainOffer> suggestStreamGain(
    const StreamGainEvidence& e, StreamGainTarget t) noexcept
{
    if(!e.key.valid() || !e.verifiedStream || !e.fresh || !e.activeLimiter
       || !std::isfinite(e.measuredProgrammeSeconds) || e.measuredProgrammeSeconds < 20.0
       || !std::isfinite(e.integratedLufs) || e.integratedLufs <= -60.0 || e.integratedLufs > 0.0
       || !std::isfinite(e.maxTruePeakDbtp) || e.maxTruePeakDbtp <= -60.0
       || !std::isfinite(e.peakGainReductionDb) || e.peakGainReductionDb < 0.0
       || !std::isfinite(e.inputGainDb) || !std::isfinite(e.minInputGainDb) || !std::isfinite(e.maxInputGainDb)
       || e.inputGainDb < e.minInputGainDb || e.inputGainDb > e.maxInputGainDb
       || !std::isfinite(t.lufs) || t.lufs < -36.0 || t.lufs > -8.0
       || !std::isfinite(t.maxDbtp) || t.maxDbtp < -12.0 || t.maxDbtp >= 0.0)
        return {};
    const double delta = t.lufs - e.integratedLufs;
    const double headroom = t.maxDbtp - e.maxTruePeakDbtp;
    double change{};
    if (headroom < 0.0)
        change = std::min({0.0, delta, headroom - 0.5});
    else if (delta > 1.0 && e.peakGainReductionDb < 2.0)
        change = std::clamp(delta, 0.0, std::max(0.0, headroom - 0.5));
    else if (delta < -1.0)
        change = delta;
    const auto to = std::clamp(e.inputGainDb + std::clamp(change, -2.0, 2.0),
                               e.minInputGainDb, e.maxInputGainDb);
    if(std::abs(to - e.inputGainDb) < 0.5) return {};
    return StreamGainOffer{e.key,e.inputGainDb,to};
}
inline bool stillApplies(const StreamGainOffer& accepted,
                         const StreamGainEvidence& current, StreamGainTarget target) noexcept {
    const auto latest = suggestStreamGain(current,target);
    // A newer settings revision/device/graph/measurement epoch invalidates pending UI.
    // Recompute the exact offer; never silently apply a different delta on OK.
    return latest && accepted.key == latest->key
        && accepted.fromDb == latest->fromDb && accepted.toDb == latest->toDb;
}
}
