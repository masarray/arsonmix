// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace armix::browser {
// Producer only. Capture PTS is CEF's capture timeline, NOT worker arrival
// time. Ignore small timestamp quantization/jitter and large clock rebases.
// Keep exact mailbox drops separate from the estimated source discontinuity.
struct BrowserPcmTimeline final {
    std::uint64_t epoch=0;
    std::int64_t lastPts=-1;
    std::uint32_t previousFrames=0,pendingFrames=0;
    static constexpr std::uint32_t toleranceFrames=240; // 5 ms at 48 kHz
    void lost(std::uint64_t frames) noexcept {
        pendingFrames=static_cast<std::uint32_t>(std::min<std::uint64_t>(
            std::uint64_t(pendingFrames)+frames,std::numeric_limits<std::uint32_t>::max()));
    }
    void capture(std::uint64_t generation,int frames,std::int64_t pts) noexcept {
        if(epoch!=generation){*this={};epoch=generation;}
        if(lastPts>=0&&pts>=lastPts&&previousFrames) {
            const auto elapsed=static_cast<std::uint64_t>(pts)-static_cast<std::uint64_t>(lastPts);
            // CEF timestamp units are integer milliseconds. A backwards or
            // very long jump is a clock/stream rebase, not a queued second of audio.
            if(elapsed<=2000) {
                const auto elapsedFrames=elapsed*48u;
                if(elapsedFrames>=std::uint64_t(previousFrames)+toleranceFrames)
                    lost(elapsedFrames-previousFrames);
            }
        }
        lastPts=pts;previousFrames=static_cast<std::uint32_t>(frames);
    }
    void published() noexcept {pendingFrames=0;}
};
}
