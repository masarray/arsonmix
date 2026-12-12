// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace armix::browser {
// One automatic retry for a previously usable, visible Browser. A failed
// startup cannot loop; a healthy replacement must earn another retry.
class BrowserRecoveryBudget final {
public:
    void begin() noexcept { ready_=false; }
    void observedFrame(std::uint64_t now) noexcept {
        if(!ready_){ready_=true;readyAt_=now;}
    }
    bool claim(std::uint64_t now,bool visible) noexcept {
        if(!visible||!ready_)return false;
        if(spent_&&now-readyAt_<stableMs)return false;
        spent_=true;
        ready_=false;
        return true;
    }
    void reset() noexcept { spent_=false;ready_=false; }
    static constexpr std::uint64_t stableMs=60000;
private:
    std::uint64_t readyAt_=0;
    bool spent_=false,ready_=false;
};
}
