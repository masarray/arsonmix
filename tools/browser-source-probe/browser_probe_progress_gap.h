// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <algorithm>

namespace armix::browser::probe {
// Test-clock observer, deliberately not a runtime watchdog. Each independent
// progress stream has its own deadline; visibility gates only OSR presentation.
class ProgressGap final {
public:
    explicit constexpr ProgressGap(std::uint64_t limitMs) noexcept:limit(limitMs){}
    constexpr bool active(bool next,std::uint64_t now) noexcept {
        if(next==enabled)return sample(now,false);
        if(enabled&&!sample(now,false))return false;
        enabled=next;last=now;
        return true;
    }
    constexpr bool sample(std::uint64_t now,bool progressed) noexcept {
        if(!enabled)return true;
        if(now<last)return false; // monotonic test clock required
        longest=std::max(longest,now-last);
        if(progressed)last=now;
        return longest<limit;
    }
    constexpr std::uint64_t maximumMs()const noexcept{return longest;}
private:
    std::uint64_t limit{},last{},longest{};
    bool enabled=false;
};
inline constexpr std::uint64_t pcmGapLimitMs=1000;
inline constexpr std::uint64_t visibleFrameGapLimitMs=1500;
}
