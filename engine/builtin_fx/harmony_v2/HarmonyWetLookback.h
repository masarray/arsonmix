// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
namespace arsonmix::harmony_v2 {
// One shared source timeline for all roles. The maximum stays 40 ms;
// never expose this internal backing age as host PDC. No moving read tap:
// each admitted grain retains its own immutable source epoch and width.
class HarmonyWetLookback final {
public:
    void prepare(double rate) noexcept {
        for(std::size_t i=0;i<tiers_.size();++i)
            tiers_[i]=std::size_t(std::lround(rate*milliseconds_[i]*.001));
        reset();
    }
    void reset() noexcept {samples_=tiers_.back();}
    std::size_t samples() const noexcept {return samples_;}
    // A resampled grain spans P/ratio. Reserve the full nominal +/- .56P
    // search and interpolation margin, plus the renderer's 1.2P minimum.
    // The existing per-grain proof remains authoritative for actual epochs.
    static float required(float period,float ratio) noexcept {
        return std::max(1.2f*period,period/std::min(ratio,1.f)+.56f*period+4.f);
    }
    // Equivalent nominal support inequality, no audio-rate division.
    static bool supports(float period,float ratio,float delay) noexcept {
        return (delay-.56f*period-4.f)*std::min(ratio,1.f)>=period;
    }
    bool update(float period,const std::array<float,3>& ratios,bool drained) noexcept {
        if(!(period>=8.f&&period<=3200.f)||!std::isfinite(period))return false;
        float minRatio=2.f;bool has=false;
        for(float ratio:ratios)if(ratio>=.5f&&ratio<=2.f){has=true;minRatio=std::min(minRatio,ratio);}
        if(!has)return false;
        const auto need=required(period,minRatio);
        // 1 ms guard hysteresis before upward retier; reserve it at entry
        // when possible. Never use hysteresis to admit an unsafe window.
        const auto margin=float(tiers_.back())*.025f;
        std::size_t target=tiers_.back();
        for(auto tier:tiers_)if(float(tier)>=need+margin){target=tier;break;}
        if(!drained&&need<=float(samples_))return false;
        if(target==samples_)return false;
        samples_=target;return true;
    }
private:
    static constexpr std::array<double,4> milliseconds_{16.,24.,32.,40.};
    std::array<std::size_t,4> tiers_{};
    std::size_t samples_=0;
};
}
