// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <cstdint>

namespace armix::device {
// UI/control only. Observe existing native receipts; no worker, microphone
// capture, new meters, allocation, or control commands from this policy.
class MixerAssistantNoticePolicy final {
public:
    enum class Notice { none, renderLate, outputNearLimit };
    struct Sample {
        std::uint64_t scope=0, callbacks=0;
        unsigned overBudgetInWindow=0;
        bool pressureValid=false;
        float outputPeak=0.f;
    };
    Notice observe(std::uint64_t now,Sample frame) noexcept {
        if(!frame.scope||!frame.callbacks||frame.scope!=scope_||
           now<lastTick_||now-lastTick_>750||frame.callbacks<callbacks_){
            late_={};level_={};
            scope_=frame.scope;callbacks_=frame.callbacks;lastTick_=now;
            return Notice::none;
        }
        // An unchanged/stalled callback is not another positive sample.
        if(frame.callbacks==callbacks_)return Notice::none;
        callbacks_=frame.callbacks;lastTick_=now;
        const bool late=frame.pressureValid&&frame.overBudgetInWindow>=3&&frame.overBudgetInWindow<=64;
        const bool high=std::isfinite(frame.outputPeak)&&frame.outputPeak>=.99f;
        const bool warnLate=late_.observe(now,late,1000);
        const bool warnLevel=level_.observe(now,high,750);
        if(spoken_&&now>=lastSpoken_&&now-lastSpoken_<12'000)return Notice::none;
        return warnLate?Notice::renderLate:warnLevel?Notice::outputNearLimit:Notice::none;
    }
    // A covered/dismissed bubble hasn't been delivered. Re-evaluate against a
    // fresh callback before trying again; never replay stale messages.
    void acknowledge(Notice notice,std::uint64_t now) noexcept {
        if(notice==Notice::none)return;
        (notice==Notice::renderLate?late_:level_).spoken=true;
        spoken_=true;lastSpoken_=now;
    }
private:
    struct Latch {
        std::uint64_t since=0,clearSince=0;
        bool observing=false,clearing=false,spoken=false;
        bool observe(std::uint64_t now,bool condition,std::uint64_t delay) noexcept {
            if(!condition){
                observing=false;
                if(!clearing){clearing=true;clearSince=now;}
                if(now-clearSince>=4'000)spoken=false;
                return false;
            }
            clearing=false;
            if(!observing){observing=true;since=now;}
            return !spoken&&now-since>=delay;
        }
    };
    Latch late_,level_;
    std::uint64_t scope_=0,callbacks_=0,lastTick_=0,lastSpoken_=0;
    bool spoken_=false;
};
} // namespace armix::device
