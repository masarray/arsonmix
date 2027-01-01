// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace armix::browser {
// Receiver only. The ASRC consumer counts real starvation separately from
// initial/recovery priming. Sample the existing counters off the render clock;
// a stalled receiver may have no capture-side backlog or PTS discontinuity.
class BrowserRenderPressure final {
public:
    void reset() noexcept {generation_=0;underflow_=0;observed_=false;}
    bool observe(std::uint64_t generation,std::uint64_t underflow,bool active) noexcept {
        const bool increased=active&&observed_&&generation_==generation&&underflow>underflow_;
        generation_=generation;underflow_=underflow;observed_=active;
        return increased;
    }
private:
    std::uint64_t generation_=0,underflow_=0;
    bool observed_=false;
};

// UI-clock only. Measured audio pressure temporarily reduces windowless
// paint frequency, never the decoder, mixer or audio output clock.
class BrowserAudioFirstPolicy final {
public:
    static constexpr int normalFps=30,pressureFps=15;
    static constexpr std::uint64_t holdMs=5000;
    int update(std::uint64_t now,std::uint64_t pressureAt,bool active) noexcept {
        const bool recent=active&&pressureAt!=0&&now>=pressureAt&&now-pressureAt<holdMs;
        const int wanted=recent?pressureFps:normalFps;
        if(wanted==fps_)return 0;
        fps_=wanted;return wanted;
    }
    int fps()const noexcept{return fps_;}
private:
    int fps_=normalFps;
};
}
