// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace armix::native_mixer {
enum class GuidedVocalFx : unsigned { noise, compressor, eq, reverb, delay, enhancer, limiter, done };
inline constexpr std::array guidedVocalCatalog{
    "armix.builtin.anti-noiz.v1","armix.builtin.channel-compressor.v1",
    "armix.builtin.channel-eq.v1","armix.builtin.alosis-reverb.v2",
    "armix.builtin.vocal-delay.v2","armix.builtin.enhancer.v1","armix.builtin.limiter.v1"};
constexpr bool isGuidedVocalEffect(GuidedVocalFx step,std::string_view catalog) noexcept {
    const auto i=static_cast<unsigned>(step);
    if(i>=guidedVocalCatalog.size())return false;
    return catalog==guidedVocalCatalog[i]||
        (step==GuidedVocalFx::reverb&&catalog=="armix.builtin.vocal-reverb.v1")||
        (step==GuidedVocalFx::delay&&catalog=="armix.builtin.vocal-throw.v1");
}
// Karaoke extends the starter without copying physical pins, user settings,
// or routing the example's private player decks. An empty strip can be
// prepared before the mic arrives; time-based delay needs a confirmed source.
enum class GuidedVocalSource { unpatched, mono, stereo };
constexpr bool guidedGoalVocalEffect(bool karaoke,GuidedVocalSource source,GuidedVocalFx fx) noexcept {
    return fx==GuidedVocalFx::compressor||
        (karaoke&&(fx==GuidedVocalFx::reverb||
            (fx==GuidedVocalFx::delay&&source!=GuidedVocalSource::unpatched)||
            (fx==GuidedVocalFx::noise&&source==GuidedVocalSource::mono)));
}
// CONTROL only: prove changing signal on the accepted mic strip, not speech
// recognition. The caller rejects stale route, meters and other incoming WIRE.
class GuidedMicSignal final {
public:
    bool observe(std::uint32_t now,std::uint64_t callback,float peak) noexcept {
        if(!callback||callback==seen_)return false;
        seen_=callback;
        if(!std::isfinite(peak)||peak< -48.f||peak>=0.f){
            count_=0;
            return false;
        }
        if(!count_||now-start_>1600u){start_=now;lo_=hi_=peak;count_=1;return false;}
        lo_=std::min(peak,lo_);hi_=std::max(peak,hi_);
        if(count_<12)++count_;
        return count_>=3&&now-start_>=180u&&hi_-lo_>=3.f;
    }
private:
    std::uint64_t seen_=0;
    std::uint32_t start_=0;
    unsigned count_=0;
    float lo_=0.f,hi_=0.f;
};
}
