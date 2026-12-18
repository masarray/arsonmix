// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <limits>

namespace armix::rt {
// Single-worker cadence. Caller supplies a monotonic nanosecond clock and
// holds a separate PrimaryRenderClock ticket. This never publishes a
// hardware receipt, sleeps, owns a thread, or retries missed blocks.
class DiscardClockCadence final {
    static constexpr std::uint64_t nsPerSecond=1000000000u;
public:
    bool start(std::uint64_t now,unsigned rate,unsigned frames) noexcept {
        active_=false;
        if(rate<8000||rate>384000||frames==0||frames>8192)return false;
        rate_=rate;
        frames_=frames;
        periodUnits_=static_cast<std::uint64_t>(frames)*nsPerSecond;
        next_=now;
        remainder_=0;
        active_=true;
        advance();
        return active_;
    }
    bool active() const noexcept {return active_;}
    std::uint64_t nextDeadline() const noexcept {return next_;}
    // Return at most one block per call. If more than one block elapsed,
    // rebase rather than draining several queued generations in a burst.
    unsigned take(std::uint64_t now) noexcept {
        if(!active_||now<next_)return 0;
        const auto late=now-next_;
        const auto whole=periodUnits_/rate_;
        if(late>=whole) {next_=now;remainder_=0;}
        advance();
        return active_?frames_:0;
    }
private:
    void advance() noexcept {
        // Preserve fractional nanoseconds at e.g. 44.1 kHz.
        const auto total=periodUnits_+remainder_;
        const auto delta=total/rate_;
        if(next_>std::numeric_limits<std::uint64_t>::max()-delta){
            active_=false;
            return;
        }
        next_+=delta;
        remainder_=total%rate_;
    }
    std::uint64_t next_=0,periodUnits_=0,remainder_=0;
    unsigned rate_=0,frames_=0;
    bool active_=false;
};
}
