// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace armix::builtin_fx::limiter {
enum class Style : std::uint8_t { natural, punch, smooth };
struct Settings {
    float gainDb=0, ceilingDb=-1, releaseMs=180;
    Style style=Style::natural;
    bool autoRelease=true;
    bool operator==(const Settings&) const = default;
};
inline bool validSettings(const Settings& s) noexcept {
    return std::isfinite(s.gainDb)&&s.gainDb>=-12&&s.gainDb<=18&&
        std::isfinite(s.ceilingDb)&&s.ceilingDb>=-24&&s.ceilingDb<=0&&
        std::isfinite(s.releaseMs)&&s.releaseMs>=20&&s.releaseMs<=1000&&
        static_cast<unsigned>(s.style)<=static_cast<unsigned>(Style::smooth);
}
struct Preset { const char* id; const char* name; Settings settings; };
inline constexpr std::array<Preset,6> presets{{
    {"balanced-live-stream","Balanced Live Stream",{3,-2,180,Style::natural,true}},
    {"clean-peak-control","Clean Peak Control",{0,-1,180,Style::natural,false}},
    {"transparent-master","Transparent Master",{0,-1,250,Style::smooth,true}},
    {"punchy-drums","Punchy Drums",{0,-1,100,Style::punch,true}},
    {"smooth-vocal-speech","Smooth Vocal/Speech",{0,-2,250,Style::smooth,true}},
    {"bass-control","Bass Control",{0,-1,350,Style::smooth,false}}
}};
struct Summary {
    double drivenPeak=0, outputPeak=0, minimumGain=1;
    std::uint64_t invalidSamples=0;
    // Actual pre-drive input and post-limiter output extrema; optional telemetry only.
    double inputL=0,inputR=0,outputL=0,outputR=0;
};
class Core;
class Prepared final {
    friend class Core;
    Settings settings_{};
    double rate_=0, drive_=1, ceiling_=1, fast_=0, slow_=0, density_=0;
    double kneeStart_=1, kneeEnd_=1, kneeCurve_=0;
    unsigned rampSamples_=1;
public:
    // Preparation belongs to control, never to the render callback.
    static std::optional<Prepared> make(Settings s, double rate) noexcept {
        if (!std::isfinite(rate)||rate<8000||rate>192000||!validSettings(s))return std::nullopt;
        Prepared p;
        p.settings_=s; p.rate_=rate;
        p.drive_=std::pow(10.0,s.gainDb/20.0);
        // Use the representable float ceiling as the effective bound.
        p.ceiling_=static_cast<float>(std::pow(10.0,s.ceilingDb/20.0));
        const auto coefficient=[rate](double ms){return -std::expm1(-1000.0/(rate*ms));};
        constexpr double fastMs[]{60,40,80}, slowMs[]{300,180,350};
        const auto i=static_cast<unsigned>(s.style);
        // Match slope at both joins: unity below C-w, sample ceiling above
        // C+w. A short causal knee eases the onset of limiting without a
        // lookahead buffer, saturation or relaxed sample ceiling.
        constexpr double kneeFractions[]{.10,.05,.12};
        const double w=p.ceiling_*kneeFractions[i];
        p.kneeStart_=p.ceiling_-w;
        p.kneeEnd_=p.ceiling_+w;
        p.kneeCurve_=1./(4.*w);
        p.fast_=coefficient(s.autoRelease?fastMs[i]:s.releaseMs);
        p.slow_=coefficient(s.autoRelease?slowMs[i]:s.releaseMs);
        p.density_=s.autoRelease?coefficient(80):0;
        p.rampSamples_=static_cast<unsigned>(std::ceil(rate*0.005));
        return p;
    }
    const Settings& settings() const noexcept { return settings_; }
    double ceiling() const noexcept { return ceiling_; }
};
class Core final {
public:
    static constexpr int latencySamples=0;
    // Quiescent prepare. Same-rate equivalent prepares preserve temporal state.
    bool prepare(const Prepared& p) noexcept {
        if (p.rate_==0) return false;
        if (p.rate_==active_.rate_) return apply(p);
        active_=p; reset(); return true;
    }
    // Audio-thread block boundary; prepared settings are immutable value packets.
    bool apply(const Prepared& p) noexcept {
        if (p.rate_==0 || p.rate_!=active_.rate_) return false;
        if (p.settings_==active_.settings_) return true;
        if (p.drive_!=active_.drive_) {
            remaining_=p.rampSamples_;
            driveStep_=(p.drive_-drive_)/remaining_;
        }
        active_=p; return true;
    }
    void reset() noexcept {
        gain_=1; density_=0; drive_=active_.drive_; driveStep_=0; remaining_=0;
    }
    const Settings& settings() const noexcept { return active_.settings_; }
    double effectiveCeiling() const noexcept { return active_.ceiling_; }
    bool ready() const noexcept { return active_.rate_!=0; }
    // Non-overlapping stereo channel buffers; caller owns their lifetime.
    Summary process(float* left,float* right,unsigned frames,bool stereoMeter=false) noexcept {
        return stereoMeter?render<true,true>(left,right,frames):render<true,false>(left,right,frames);
    }
    // The closed editor does not need per-block extrema. The render recurrence
    // and finite-input handling remain identical; no second DSP implementation.
    void processUnmetered(float* left,float* right,unsigned frames) noexcept {
        (void)render<false,false>(left,right,frames);
    }
private:
    template<bool measure,bool stereoMeter>
    Summary render(float* left,float* right,unsigned frames) noexcept {
        Summary m;
        if (!ready() || !left || !right) return m;
        double drive=drive_, g=gain_, density=density_;
        unsigned remaining=remaining_;
        const double ceiling=active_.ceiling_, fast=active_.fast_, slow=active_.slow_;
        const double densityCoeff=active_.density_;
        const double kneeStart=active_.kneeStart_, kneeEnd=active_.kneeEnd_, kneeCurve=active_.kneeCurve_;
        for (unsigned i=0;i<frames;++i) {
            if (remaining) { drive+=driveStep_; if (!--remaining) drive=active_.drive_; }
            double l=left[i], r=right[i];
            if (!std::isfinite(l)) {l=0; if constexpr(measure)++m.invalidSamples;}
            if (!std::isfinite(r)) {r=0; if constexpr(measure)++m.invalidSamples;}
            if constexpr(stereoMeter){m.inputL=std::max(m.inputL,std::abs(l));m.inputR=std::max(m.inputR,std::abs(r));}
            l*=drive; r*=drive; // double handles every finite float even at +18 dB
            const double peak=std::max(std::abs(l),std::abs(r));
            if constexpr(measure)m.drivenPeak=std::max(m.drivenPeak,peak);
            double safe=1.;
            if(peak>=kneeEnd) safe=ceiling/peak;
            else if(peak>kneeStart){
                const double over=peak-kneeStart;
                safe=1.-(over*over*kneeCurve)/peak;
            }
            if (densityCoeff!=0 && (safe!=1.0 || density!=0.0)) {
                // Demand duty cycle/depth changes slowly, not at individual bass cycles.
                const double demand=std::min(1.0,4.0*(1.0-safe));
                density+=densityCoeff*(demand-density);
                if (density<1e-12) density=0;
            }
            if (g!=1 || safe!=1) {
                // A new peak can only pull gain down. Do not compute a release
                // step that the peak cap would discard anyway.
                if (safe<=g) g=safe;
                else {
                    double beta=fast;
                    if (densityCoeff!=0) {
                        const double weight=std::max(std::min(1.0,3.0*density),std::min(1.0,1.25*(1.0-g)));
                        beta+=(slow-fast)*weight;
                    }
                    g=std::min(safe,g+(1.0-g)*beta);
                }
                if (g>1.0-1e-9 && safe==1.0) g=1;
            }
            // Conversion cannot round beyond the representable bound except for
            // arithmetic roundoff; explicit bound protects the last ULP.
            const float outL=static_cast<float>(std::clamp(l*g,-ceiling,ceiling));
            const float outR=static_cast<float>(std::clamp(r*g,-ceiling,ceiling));
            left[i]=outL; right[i]=outR;
            if constexpr(measure){
                const double ol=std::abs(double(outL)),orr=std::abs(double(outR));
                m.outputPeak=std::max(m.outputPeak,std::max(ol,orr));
                if constexpr(stereoMeter){m.outputL=std::max(m.outputL,ol);m.outputR=std::max(m.outputR,orr);}
                m.minimumGain=std::min(m.minimumGain,g);
            }
        }
        drive_=drive; gain_=g; density_=density; remaining_=remaining;
        return m;
    }
    Prepared active_{};
    double drive_=1, driveStep_=0, gain_=1, density_=0;
    unsigned remaining_=0;
};
static_assert(sizeof(Core)<=1024);
} // namespace armix::builtin_fx::limiter
