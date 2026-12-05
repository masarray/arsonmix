// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../HarmonyPitchSynchronous.h"
#include "HarmonyHarmonicEnvelope.h"
#include "HarmonyAcousticWet.h"
#include "HarmonyScalePlan.h"
#include "HarmonyMode.h"
#include "LivePitch.h"
#include "HarmonyMeter.h"
#include "HarmonyWetSource.h"
#include "HarmonyWetLookback.h"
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
    float formant = 0.f; // normalized spectral target; legacy local dilation
    float drive = 0.f;
    float widener = .55f;
    float lowCutHz = 80.f;
    float highCutHz = 12000.f;
    float mix = .38f;
    float outputDb = 0.f;
    Mode mode = Mode::legacy;
};

struct PreparedControls {
    Controls values;
    float pitchRatio = 1.f;
    float resonance = 1.f;
    float lowCutAlpha = 0.f;
    float highCutAlpha = 1.f;
    float outputGain = 1.f;
    float hpG=0.f,lpG=0.f,hpBlend=0.f,formantRatio=1.f;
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
    result.sourcePeriod = static_cast<float>(rate / hz);
    if (settings.values.mode == Mode::shift) {
        result.ratios[0] = settings.pitchRatio; // independent monophonic wet transposition
        return result;
    }
    const auto plan = planVoices(static_cast<int>(std::lround(note)),
                                 settings.values.key, settings.values.scale);
    if (!plan)
        return result;
    const auto count = std::min<std::size_t>(settings.values.voices, result.ratios.size());
    for (std::size_t i = 0; i < count; ++i) {
        if (!plan->targetMidi[i])
            continue;
        float ratio = settings.pitchRatio * std::exp2((*plan->targetMidi[i] - note) / 12.f);
        // Harmony register policy: preserve pitch class and fold only an
        // unsupported octave into the causal renderer's range. Legacy is exact.
        if (settings.values.mode == Mode::harmony) {
            if (ratio > 2.f) ratio *= .5f;
            else if (ratio < .5f) ratio *= 2.f;
        }
        if (ratio >= .5f && ratio <= 2.f)
            result.ratios[i] = ratio;
    }
    return result;
}

class HarmonyVoiceCore {
public:
    static constexpr std::size_t capacity = 16384;

    bool prepare(double sampleRate,bool separateSum=false,bool shortAlignedShift=false,int shortDelayMs=24) noexcept
    {
        rate_ = std::isfinite(sampleRate) && sampleRate >= 32000. && sampleRate <= 192000.
              ? sampleRate : 0.;
        separateSum_=separateSum;
        // Opt-in aligned monophonic shift candidate only; all existing
        // Harmony callers keep their original 40 ms history.
        if(shortAlignedShift&&(separateSum||(shortDelayMs!=24&&shortDelayMs!=10))){rate_=0.;return false;}
        shortAlignedShift_=shortAlignedShift;
        fidelityShift_=shortAlignedShift&&shortDelayMs==24;
        shiftAttack_=rate_>0.?float(-std::expm1(-1./(rate_*.0025))):1.f;
        delay_ = static_cast<std::size_t>(std::lround(rate_ * (shortAlignedShift?shortDelayMs*.001:.040)));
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
        hp_={};lp_={};envelopeRunning_.fill(false);pitchHistory_.fill(0.f);
        hpG_=lpG_=hpBlend_=0.f;hpNorm_=lpNorm_=1.f;
        if(rate_>0.){envelope_.prepare(rate_);stereo_.prepare(rate_);}
        wet_ = drive_ = width_ = lower_ = 0.f;
        upper_ = gain_ = 1.f;
        voice_.reset();
        wetSource_.prepare(rate_);wetLookback_.prepare(rate_);
        meter_.prepare(rate_);
        primed_ = false;
        transition_ = harmonyBlend_ = 1.f;
        transitionStep_ = rate_ > 0. ? float(1. / (rate_ * .008)) : 1.f;
        activeControls_ = {}; activeVoicing_ = {};
        return rate_ > 0.;
    }

    int latencySamples() const noexcept {return separateSum_?0:static_cast<int>(delay_);}
    // Historic maximum, used by aligned compatibility and capacity tests.
    int backingLookbackSamples() const noexcept {return static_cast<int>(delay_);}
    int activeBackingLookbackSamples() const noexcept {return static_cast<int>(separateSum_&&activeControls_.values.mode==Mode::harmony?wetLookback_.samples():delay_);}

    HarmonyMeter::Frame meterFrame() const noexcept { return meter_.frame(); }
    auto acousticWorkStats() const noexcept {return envelope_.workStats();}
    std::uint64_t acceptedEnvelopeFits(std::size_t role) const noexcept {return envelope_.accepted(role);}
    std::array<float,3> renderedRatios() const noexcept {return activeVoicing_.ratios;}

    bool prepareControls(Controls c, PreparedControls& out) const noexcept
    {
        for (float value : {c.pitchSemitones, c.formant, c.drive, c.widener,
                            c.lowCutHz, c.highCutHz, c.mix, c.outputDb})
            if (!std::isfinite(value))
                return false;
        if (rate_ == 0. || !validMode(c.mode) || c.key < 0 || c.key > 11 || c.voices > 3 ||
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
        out.hpG=AcousticFilter::coefficient(rate_,std::max(20.f,c.lowCutHz));
        out.lpG=AcousticFilter::coefficient(rate_,c.highCutHz);
        out.hpBlend=c.lowCutHz>0.f?1.f:0.f;
        out.formantRatio=std::exp2(.5f*c.formant); // bounded +/-6 st target, not calibrated output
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
            hpG_=controls.hpG;lpG_=controls.lpG;hpBlend_=controls.hpBlend;
            hpNorm_=AcousticFilter::normalization(hpG_);lpNorm_=AcousticFilter::normalization(lpG_);
            activeControls_ = controls; activeVoicing_ = voicing;
            harmonyBlend_ = controls.values.mode==Mode::harmony&&controls.values.voices==0?0.f:1.f;
            primed_ = true;
        }
        // Old mode keeps its accepted controls while fading to aligned dry.
        // New mode begins from dry; do not feed new ratios to old grain clocks.
        if (activeControls_.values.mode == controls.values.mode) {
            activeControls_ = controls; activeVoicing_ = voicing;
        }
        constexpr std::array<float,3> pan{-.72f,.80f,-.17f};
        for (std::size_t i = 0; i < count; ++i, ++time_) {
            const auto write = static_cast<std::size_t>(time_) & (capacity - 1);
            // Reject non-finite PCM before it can contaminate the delayed
            // history, pitch detector and recursive wet filters.
            dryLeft_[write] = std::isfinite(left[i]) ? left[i] : 0.f;
            dryRight_[write] = std::isfinite(right[i]) ? right[i] : 0.f;
            mono_[write] = .5f * (dryLeft_[write] + dryRight_[write]);
            if (detector) {
                detector->push(mono_[write]);
                if((write&31u)==0u)pitchHistory_[write/32]=detector->hz();
            }
            const auto dry = (write + capacity - delay_) & (capacity - 1);
            const auto lead=separateSum_?write:dry;
            meter_.observe(0,std::max(std::abs(dryLeft_[lead]),std::abs(dryRight_[lead])));
            if (activeControls_.values.mode != controls.values.mode) {
                transition_ = std::max(0.f, transition_ - transitionStep_);
                if (transition_ == 0.f) {
                    voice_.reset(); roleGain_.fill(0.f); roleRatio_.fill(0.f); rolePeriod_.fill(0.f);
                    envelope_.clearDormant();envelopeRunning_.fill(false);wetSource_.reset();wetLookback_.reset();
                    if(separateSum_&&activeControls_.values.mode==Mode::harmony){
                        lowState_={};highState_={};stereo_.z1=stereo_.z2=stereo_.low=0.f;
                    }
                    activeControls_ = controls; activeVoicing_ = voicing;
                    harmonyBlend_ = controls.values.mode==Mode::harmony&&controls.values.voices==0?0.f:1.f;
                }
            } else transition_ = std::min(1.f, transition_ + transitionStep_);
            const auto& cfg = activeControls_;
            const auto& current = activeVoicing_;
            const bool shift = cfg.values.mode == Mode::shift;
            const bool harmony = cfg.values.mode == Mode::harmony;
            const bool neutralShift = shift && cfg.values.pitchSemitones == 0.f && cfg.values.formant == 0.f;
            approach(wet_, cfg.values.mix);
            approach(drive_, cfg.values.drive);
            approach(width_, cfg.values.widener);
            approach(lower_, cfg.lowCutAlpha);
            approach(upper_, cfg.highCutAlpha);
            approach(gain_, cfg.outputGain);
            // Shared normalization per stereo pair. Recompute only when
            // the smoothed coefficient actually changes, including automation.
            const float oldHp=hpG_,oldLp=lpG_;
            approach(hpG_,cfg.hpG);approach(lpG_,cfg.lpG);approach(hpBlend_,cfg.hpBlend);
            if(hpG_!=oldHp)hpNorm_=AcousticFilter::normalization(hpG_);
            if(lpG_!=oldLp)lpNorm_=AcousticFilter::normalization(lpG_);
            std::array<float,2> sum{};
            float shiftCoverage = 0.f;
            const float sourceF0=current.sourcePeriod>0.f?float(rate_)/current.sourcePeriod:0.f;
            const float delayedF0=detector?(time_>=delay_?pitchHistory_[dry/32]:0.f):sourceF0;
            const bool natural=separateSum_&&harmony;
            const bool guardedShift=shortAlignedShift_&&shift;
            const bool hasRole=current.ratios[0]>0.f||current.ratios[1]>0.f||current.ratios[2]>0.f;
            bool retier=false;
            // Fixed absolute clock, not callback partition. Shrink only
            // after all roles have drained. Grow on a required support
            // change; old admitted grains drain their frozen epochs.
            if(natural&&hasRole&&(time_&31u)==0u){
                const bool drained=roleGain_[0]<.0001f&&roleGain_[1]<.0001f&&roleGain_[2]<.0001f;
                retier=wetLookback_.update(current.sourcePeriod,current.ratios,drained);
                if(retier)wetSource_.invalidate();
            }
            const auto wetDelay=natural?wetLookback_.samples():delay_;
            const auto wetSourceIndex=(write+capacity-wetDelay)&(capacity-1);
            // Detector snapshots already describe an older analysis window.
            // Do not delay their F0 a second time for live backing: verify
            // the actual grain-source timeline locally instead.
            const float quality=(natural||guardedShift)?wetSource_.tick(mono_,time_,wetSourceIndex,wetDelay,hasRole&&!neutralShift?current.sourcePeriod:0.f,guardedShift,guardedShift&&fidelityShift_):1.f;
            const float localPeriod=guardedShift?wetSource_.localPeriod():0.f;
            const float renderPeriod=localPeriod>0.f?localPeriod:current.sourcePeriod;
            const float renderF0=renderPeriod>0.f?float(rate_)/renderPeriod:0.f;
            const bool sourceTrusted=(natural||guardedShift)?(hasRole&&!neutralShift&&wetSource_.trusted()):
                cfg.values.mode!=Mode::legacy&&!neutralShift&&hasRole&&
                delayedF0>=65.f&&std::abs(delayedF0-sourceF0)<=.15f*sourceF0;
            // Invalidate the old spectral epoch on a source-timeline jump.
            // Keep accepted EQ gains releasing smoothly, never reset dry.
            envelope_.pushSource(mono_[wetSourceIndex],sourceTrusted&&!retier,guardedShift?renderF0:natural?sourceF0:delayedF0,natural,guardedShift);
            for (std::size_t role = 0; role < pan.size(); ++role) {
                const float ratio = current.ratios[role];
                const bool active = !neutralShift && (!shift || role == 0) && ratio >= .5f && ratio <= 2.f &&
                                    current.sourcePeriod >= 8.f && current.sourcePeriod <= 3200.f;
                const bool admit=active&&(!guardedShift||wetSource_.admit())&&(!natural||(wetSource_.admit()&&
                    HarmonyWetLookback::supports(current.sourcePeriod,ratio,float(wetDelay))));
                if (admit) {
                    roleRatio_[role] = ratio;
                    rolePeriod_[role] = guardedShift?renderPeriod:current.sourcePeriod;
                } else if (roleGain_[role] < .0001f) {
                    if(envelopeRunning_[role]){envelope_.clearRole(role);envelopeRunning_[role]=false;}
                    if (roleRatio_[role] > 0.f)
                        voice_.resetVoice(static_cast<int>(role));
                    roleGain_[role] = roleRatio_[role] = 0.f;
                    continue;
                }
                const auto v = voice_.process(static_cast<int>(role), time_, write, mono_,
                    rolePeriod_[role], roleRatio_[role],
                    static_cast<float>(wetDelay), cfg.values.mode==Mode::legacy?cfg.resonance:1.f,
                    true, true, true, admit, natural&&wetSource_.trusted()&&quality>.85f, true,
                    natural&&roleRatio_[role]>=1.5f, nullptr, false, false, true,
                    cfg.values.mode!=Mode::legacy,guardedShift);
                if(guardedShift&&fidelityShift_&&admit&&v.ready&&wetSource_.trusted())
                    roleGain_[role]+=shiftAttack_*(1.f-roleGain_[role]);
                else approach(roleGain_[role], admit && v.ready ? 1.f : 0.f);
                // Do not amplify nearly empty overlap into an audible
                // fragment. Existing coverage is continuous at its floor.
                const float coverage = (shift||natural)?std::clamp(v.coverage,0.f,1.f):1.f;
                float sample=v.sample;
                if(cfg.values.mode!=Mode::legacy){
                    // Active roles just accepted the common source period.
                    // A draining role needs no new F0 or analysis admission.
                    const float f0=active?(guardedShift?renderF0:sourceF0):0.f;
                    // The shared source uses the same delayed F0 for all roles.
                    // The detector is live while the source comparator is
                    // delayed. Release the correction on disagreement rather
                    // than fitting an envelope across unrelated note epochs.
                    const bool trusted=admit&&v.ready&&v.coverage>.5f&&sourceTrusted;
                    if(trusted||envelopeRunning_[role]){
                        envelopeRunning_[role]=true;
                        sample=envelope_.processRole(role,sample,trusted,
                            f0*roleRatio_[role],(natural||guardedShift)?std::min(v.coverage,quality):v.coverage,cfg.formantRatio,natural||guardedShift);
                    }
                }
                // Guarded shift fades unsupported/unvoiced segments into the aligned dry.
                // Use the identical complementary coefficient in both contributions.
                const float shiftBlend=coverage*(guardedShift?quality:1.f);
                const float voice = sample * roleGain_[role] * (shift ? shiftBlend : natural?.38f*coverage*quality:.38f);
                if (!shift) meter_.observe(role+1,voice);
                if (shift) {
                    shiftCoverage = roleGain_[role] * shiftBlend;
                    sum[0] += voice; sum[1] += voice;
                } else {
                    sum[0] += voice * (1.f - width_ * pan[role]);
                    sum[1] += voice * (1.f + width_ * pan[role]);
                }
            }
            const float wetAmount = wet_ * transition_;
            // Shift has a single unity-gain wet voice. Missing/unvoiced grain
            // support crossfades to aligned stereo dry instead of silence.
            if (shift) {
                sum[0] += dryLeft_[lead] * (1.f-shiftCoverage);
                sum[1] += dryRight_[lead] * (1.f-shiftCoverage);
                meter_.observe(1,std::max(std::abs(sum[0]),std::abs(sum[1])));
            }
            const bool legacy=cfg.values.mode==Mode::legacy;
            auto wetLeft = processWet(sum[0],0,legacy,natural), wetRight = processWet(sum[1],1,legacy,natural);
            // Keep both filter histories warm across mode transitions. Side
            // decoration is applied after nonlinear processing, preserving mid.
            const float side=natural?0.f:stereo_.side(.5f*(wetLeft+wetRight));
            if(shift){const float extra=width_*side;wetLeft+=extra;wetRight-=extra;}
            // Zero harmony roles is dry-through, with a sample-continuous
            // crossfade for live voice-count edits. Legacy remains unchanged.
            const float targetBlend = harmony&&cfg.values.voices==0?0.f:1.f;
            if(harmony){approach(harmonyBlend_,targetBlend);if(std::abs(harmonyBlend_-targetBlend)<.00001f)harmonyBlend_=targetBlend;}
            const float blend = harmony ? wetAmount*harmonyBlend_ : wetAmount;
            // Live Harmony Mix is a backing send. Dry stays at unity,
            // regardless of pitch confidence, grain coverage or wet fade.
            const float dryGain=separateSum_&&harmony?1.f:1.f-blend;
            left[i] = (dryLeft_[lead]*dryGain + wetLeft*blend)*gain_;
            right[i] = (dryRight_[lead]*dryGain + wetRight*blend)*gain_;
            meter_.finishSample();
        }
    }

private:
    void approach(float& state, float target) const noexcept { state += smoothing_ * (target - state); }

    float processWet(float value, std::size_t side,bool legacy,bool natural) noexcept
    {
        if(!natural){
            lowState_[side] += lower_ * (value - lowState_[side]);
            const float oldHP=value-lowState_[side];
            highState_[side] += upper_ * (oldHP - highState_[side]);
        }
        const float highpass=hp_[side].processPrepared(value,hpG_,hpNorm_,true);
        const float high= value+hpBlend_*(highpass-value);
        const float filtered=lp_[side].processPrepared(high,lpG_,lpNorm_,false);
        const float wet=legacy?highState_[side]:filtered;
        // Exactly the previous formula at zero drive, without division.
        if(drive_==0.f)return wet;
        const float driven = wet * (1.f + 3.f * drive_);
        return driven / (1.f + drive_ * std::abs(driven));
    }

    armix::harmony::PitchSynchronousVoice<capacity,3> voice_;
    HarmonyMeter meter_;
    HarmonyWetSource wetSource_;
    HarmonyWetLookback wetLookback_;
    HarmonicEnvelopeBank<3> envelope_{};
    std::array<bool,3> envelopeRunning_{};
    std::array<float,capacity/32> pitchHistory_{};
    std::array<AcousticFilter,2> hp_{},lp_{};
    ShiftStereo stereo_{};
    float hpG_=0.f,lpG_=0.f,hpBlend_=0.f,hpNorm_=1.f,lpNorm_=1.f;
    std::array<float,capacity> mono_{}, dryLeft_{}, dryRight_{};
    std::array<float,3> roleGain_{}, roleRatio_{}, rolePeriod_{};
    std::array<float,2> lowState_{},highState_{};
    std::uint64_t time_ = 0;
    std::size_t delay_ = 0;
    bool shortAlignedShift_=false,fidelityShift_=false;
    float shiftAttack_=1.f;
    double rate_ = 0.;
    float smoothing_ = 0.f, wet_ = 0.f, drive_ = 0.f, width_ = 0.f;
    float gain_ = 1.f, lower_ = 0.f, upper_ = 1.f;
    bool primed_ = false,separateSum_=false;
    PreparedControls activeControls_{};
    Voicing activeVoicing_{};
    float transition_=1.f, transitionStep_=1.f, harmonyBlend_=1.f;
};

} // namespace arsonmix::harmony_v2
