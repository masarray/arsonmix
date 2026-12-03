// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../HarmonyPitchSynchronous.h"
#include "HarmonyScalePlan.h"
#include "LivePitch.h"
#include "HarmonyMeter.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace arsonmix::harmony_v2 {

inline constexpr auto catalogIdentity = "armix.builtin.harmony-v2.v1";

struct Controls {
    int key = 2;
    Scale scale = Scale::naturalMinor;
    unsigned voices = 3;
    float pitchSemitones = 0.f;
    float formant = 0.f; // normalized local waveform dilation
    float drive = 0.f;
    float widener = .55f;
    float lowCutHz = 80.f;
    float highCutHz = 12000.f;
    float mix = .38f;
    float outputDb = 0.f;
};

struct PreparedControls {
    Controls values;
    float pitchRatio = 1.f;
    float resonance = 1.f;
    float lowCutAlpha = 0.f;
    float highCutAlpha = 1.f;
    float outputGain = 1.f;
};

struct Voicing {
    float sourcePeriod = 0.f;
    std::array<float,3> ratios{};
};

// Derive once when the accepted detector snapshot or control state changes.
// A zero voice ratio makes a missing or out-of-range role fade out.
inline Voicing prepareVoicing(float hz, const PreparedControls& settings, double rate) noexcept
{
    Voicing result;
    if (!std::isfinite(hz) || hz < 65.f || hz > 900.f || !std::isfinite(rate) ||
        rate < 32000. || rate > 192000.)
        return result;
    const float note = 69.f + 12.f * std::log2(hz / 440.f);
    const auto plan = planVoices(static_cast<int>(std::lround(note)),
                                 settings.values.key, settings.values.scale);
    if (!plan)
        return result;
    result.sourcePeriod = static_cast<float>(rate / hz);
    const auto count = std::min<std::size_t>(settings.values.voices, result.ratios.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (!plan->targetMidi[i])
            continue;
        const float ratio = settings.pitchRatio * std::exp2((*plan->targetMidi[i] - note) / 12.f);
        if (ratio >= .5f && ratio <= 2.f)
            result.ratios[i] = ratio;
    }
    return result;
}

class HarmonyVoiceCore {
public:
    static constexpr std::size_t capacity = 16384;

    bool prepare(double sampleRate) noexcept
    {
        rate_ = std::isfinite(sampleRate) && sampleRate >= 32000. && sampleRate <= 192000.
              ? sampleRate : 0.;
        delay_ = static_cast<std::size_t>(std::lround(rate_ * .040));
        smoothing_ = rate_ > 0. ? float(-std::expm1(-1. / (rate_ * .008))) : 0.f;
        time_ = 0;
        mono_.fill(0.f);
        dryLeft_.fill(0.f);
        dryRight_.fill(0.f);
        roleGain_.fill(0.f);
        roleRatio_.fill(0.f);
        rolePeriod_.fill(0.f);
        lowState_.fill(0.f);
        highState_.fill(0.f);
        wet_ = drive_ = width_ = lower_ = 0.f;
        upper_ = gain_ = 1.f;
        voice_.reset();
        meter_.prepare(rate_);
        primed_ = false;
        return rate_ > 0.;
    }

    int latencySamples() const noexcept { return static_cast<int>(delay_); }

    HarmonyMeter::Frame meterFrame() const noexcept { return meter_.frame(); }

    bool prepareControls(Controls c, PreparedControls& out) const noexcept
    {
        for (float value : {c.pitchSemitones, c.formant, c.drive, c.widener,
                            c.lowCutHz, c.highCutHz, c.mix, c.outputDb})
            if (!std::isfinite(value))
                return false;
        if (rate_ == 0. || c.key < 0 || c.key > 11 || c.voices > 3 ||
            (c.scale != Scale::major && c.scale != Scale::naturalMinor) ||
            c.lowCutHz < 0.f || c.highCutHz <= c.lowCutHz ||
            c.highCutHz > .48 * rate_ || c.pitchSemitones < -12.f || c.pitchSemitones > 12.f ||
            c.formant < -1.f || c.formant > 1.f || c.drive < 0.f || c.drive > 1.f ||
            c.widener < 0.f || c.widener > 1.f || c.mix < 0.f || c.mix > 1.f ||
            c.outputDb < -24.f || c.outputDb > 12.f)
            return false;
        const auto alpha = [&](float hz) { return float(-std::expm1(-6.283185307179586 * hz / rate_)); };
        out = {c, std::exp2(c.pitchSemitones / 12.f), 1.f + .08f * c.formant,
               alpha(c.lowCutHz), alpha(c.highCutHz), std::pow(10.f, c.outputDb / 20.f)};
        return true;
    }

    // Stereo in-place. voicing and controls are audio-thread-owned snapshots.
    // Caller must align parallel graph paths with latencySamples().
    void process(float* left, float* right, std::size_t count,
                 const PreparedControls& controls, const Voicing& voicing,
                 LivePitch* detector = nullptr) noexcept
    {
        if (rate_ == 0. || !left || !right)
            return;
        if (!primed_) {
            wet_ = controls.values.mix;
            width_ = controls.values.widener;
            drive_ = controls.values.drive;
            gain_ = controls.outputGain;
            lower_ = controls.lowCutAlpha;
            upper_ = controls.highCutAlpha;
            primed_ = true;
        }
        constexpr std::array<float,3> pan{-.72f,.80f,-.17f};
        for (std::size_t i = 0; i < count; ++i, ++time_) {
            const auto write = static_cast<std::size_t>(time_) & (capacity - 1);
            // Reject non-finite PCM before it can contaminate the delayed
            // history, pitch detector and recursive wet filters.
            dryLeft_[write] = std::isfinite(left[i]) ? left[i] : 0.f;
            dryRight_[write] = std::isfinite(right[i]) ? right[i] : 0.f;
            mono_[write] = .5f * (dryLeft_[write] + dryRight_[write]);
            if (detector) detector->push(mono_[write]);
            const auto dry = (write + capacity - delay_) & (capacity - 1);
            meter_.observe(0,std::max(std::abs(dryLeft_[dry]),std::abs(dryRight_[dry])));
            approach(wet_, controls.values.mix);
            approach(drive_, controls.values.drive);
            approach(width_, controls.values.widener);
            approach(lower_, controls.lowCutAlpha);
            approach(upper_, controls.highCutAlpha);
            approach(gain_, controls.outputGain);
            std::array<float,2> sum{};
            for (std::size_t role = 0; role < pan.size(); ++role) {
                const float ratio = voicing.ratios[role];
                const bool active = ratio >= .5f && ratio <= 2.f &&
                                    voicing.sourcePeriod >= 8.f && voicing.sourcePeriod <= 3200.f;
                if (active) {
                    roleRatio_[role] = ratio;
                    rolePeriod_[role] = voicing.sourcePeriod;
                } else if (roleGain_[role] < .0001f) {
                    if (roleRatio_[role] > 0.f)
                        voice_.resetVoice(static_cast<int>(role));
                    roleGain_[role] = roleRatio_[role] = 0.f;
                    continue;
                }
                const auto v = voice_.process(static_cast<int>(role), time_, write, mono_,
                    rolePeriod_[role], roleRatio_[role],
                    static_cast<float>(delay_), controls.resonance,
                    true, true, true, active);
                approach(roleGain_[role], active && v.ready ? 1.f : 0.f);
                const float voice = v.sample * roleGain_[role] * .38f;
                meter_.observe(role+1,voice);
                sum[0] += voice * (1.f - width_ * pan[role]);
                sum[1] += voice * (1.f + width_ * pan[role]);
            }
            left[i] = (dryLeft_[dry] * (1.f-wet_) + processWet(sum[0],0) * wet_) * gain_;
            right[i] = (dryRight_[dry] * (1.f-wet_) + processWet(sum[1],1) * wet_) * gain_;
            meter_.finishSample();
        }
    }

private:
    void approach(float& state, float target) const noexcept { state += smoothing_ * (target - state); }

    float processWet(float value, std::size_t side) noexcept
    {
        lowState_[side] += lower_ * (value - lowState_[side]);
        value -= lowState_[side];
        highState_[side] += upper_ * (value - highState_[side]);
        const float driven = highState_[side] * (1.f + 3.f * drive_);
        return driven / (1.f + drive_ * std::abs(driven));
    }

    armix::harmony::PitchSynchronousVoice<capacity,3> voice_;
    HarmonyMeter meter_;
    std::array<float,capacity> mono_{}, dryLeft_{}, dryRight_{};
    std::array<float,3> roleGain_{}, roleRatio_{}, rolePeriod_{};
    std::array<float,2> lowState_{},highState_{};
    std::uint64_t time_ = 0;
    std::size_t delay_ = 0;
    double rate_ = 0.;
    float smoothing_ = 0.f, wet_ = 0.f, drive_ = 0.f, width_ = 0.f;
    float gain_ = 1.f, lower_ = 0.f, upper_ = 1.f;
    bool primed_ = false;
};

} // namespace arsonmix::harmony_v2
