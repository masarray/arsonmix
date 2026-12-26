// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace armix::browser {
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
