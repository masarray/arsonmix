// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <cstdint>

namespace armix::device {
// Soft suggestions never queue. Re-check the current condition once the
// assistant has a quiet foreground window, and reserve one shared time slot.
class AssistantConversationPacing final {
public:
    bool eligible(std::uint64_t now, bool available) noexcept {
        if(!available){quiet_=false;return false;}
        if(!quiet_){quiet_=true;quietSince_=now;return false;}
        return now>=quietSince_&&now-quietSince_>=6'000&&now>=nextOptional_;
    }
    void spoke(std::uint64_t now) noexcept {
        quiet_=false;
        nextOptional_=now+18'000;
    }
private:
    std::uint64_t quietSince_=0,nextOptional_=0;
    bool quiet_=false;
};

// Message thread only. Infer a candidate from live channel peak snapshots,
// not voice recognition, integrated LUFS, or hardware preamp gain.
class AssistantContextCadence final {
public:
    bool tick(std::uint64_t now) noexcept {
        if(next_ && now<next_) return false;
        next_=now+1000;
        return true;
    }
    bool observeQuiet(std::uint64_t now, std::uint64_t callbacks, float peakDb) noexcept {
        if(!callbacks || callbacks==callbacks_ || (last_ && (now<last_ || now-last_>2500))) {
            clearEvidence();
            callbacks_=callbacks;last_=now;
            return false;
        }
        callbacks_=callbacks;last_=now;
        if(!std::isfinite(peakDb)||peakDb>-22.f){clearEvidence();return false;}
        if(!start_)start_=now;
        if(peakDb>=-38.f){
            if(!active_)min_=max_=peakDb;
            else {if(peakDb<min_)min_=peakDb;if(peakDb>max_)max_=peakDb;}
            if(active_<20)++active_;
            lastActive_=now;
        }
        const bool ready=now-start_>=12'000&&active_>=6&&max_-min_>=4.f&&
            lastActive_&&now-lastActive_<=2500;
        if(now-start_>20'000){clearEvidence();return false;}
        return ready;
    }
    void clearEvidence() noexcept {start_=lastActive_=0;active_=0;min_=max_=0;}
private:
    std::uint64_t next_=0,start_=0,last_=0,lastActive_=0,callbacks_=0;
    unsigned active_=0;
    float min_=0,max_=0;
};
}
