// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace armix::native_mixer {
// Ordered, portable karaoke recipe. EQ remains available to the manual vocal guide,
// not an extra insert on top of the owner's reference rack.
enum class GuidedVocalFx : unsigned {
    noise, compressor, eq, pitch, reverb, delay, reverbSis, deEzzer,
    browserDucker, browser8D, mainDynamicEq, mainDeEzzer, enhancer, limiter, done
};
enum class GuidedFxTarget { mic, browser, main };
inline constexpr std::array guidedVocalCatalog{
    "armix.builtin.anti-noiz.v1","armix.builtin.channel-compressor.v1",
    "armix.builtin.channel-eq.v1","armix.builtin.antivals.v1",
    "armix.builtin.alosis-reverb.v2","armix.builtin.vocal-delay.v2",
    "armix.builtin.vocal-reverb.v1","armix.builtin.de-ezzer.v1",
    "armix.builtin.auto-ducker.v1","armix.builtin.8d-sonku.v1",
    "armix.builtin.dynamic-eq.v1","armix.builtin.de-ezzer.v1",
    "armix.builtin.enhancer.v2","armix.builtin.limiter.v1"};
constexpr GuidedFxTarget guidedFxTarget(GuidedVocalFx fx) noexcept {
    return fx>=GuidedVocalFx::mainDynamicEq?GuidedFxTarget::main:
           fx>=GuidedVocalFx::browserDucker?GuidedFxTarget::browser:GuidedFxTarget::mic;
}
constexpr bool isGuidedVocalEffect(GuidedVocalFx step,std::string_view catalog,bool exactRecipe=false) noexcept {
    const auto i=static_cast<unsigned>(step);
    if(i>=guidedVocalCatalog.size())return false;
    return catalog==guidedVocalCatalog[i]||
        (!exactRecipe&&step==GuidedVocalFx::reverb&&catalog=="armix.builtin.vocal-reverb.v1")||
        (step==GuidedVocalFx::delay&&catalog=="armix.builtin.vocal-throw.v1")||
        (step==GuidedVocalFx::enhancer&&catalog=="armix.builtin.enhancer.v1");
}
enum class GuidedVocalSource { unpatched, mono, stereo };
constexpr bool guidedGoalVocalEffect(bool karaoke,GuidedVocalSource source,GuidedVocalFx fx) noexcept {
    if(fx==GuidedVocalFx::done||fx==GuidedVocalFx::eq)return false;
    // An empty mic strip may be set up before the microphone is connected.
    // A pre-existing stereo physical source is preserved; don't tune or
    // noise-gate a stereo line/music input as if it were a mono microphone.
    if(source==GuidedVocalSource::stereo&&(fx==GuidedVocalFx::noise||fx==GuidedVocalFx::pitch))return false;
    if(karaoke)return true;
    return fx==GuidedVocalFx::noise||fx==GuidedVocalFx::compressor||fx==GuidedVocalFx::deEzzer;
}
constexpr bool guidedManualVocalEffect(GuidedVocalFx fx) noexcept {
    return fx==GuidedVocalFx::noise||fx==GuidedVocalFx::compressor||fx==GuidedVocalFx::eq||
           fx==GuidedVocalFx::reverb||fx==GuidedVocalFx::delay||fx==GuidedVocalFx::deEzzer;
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
