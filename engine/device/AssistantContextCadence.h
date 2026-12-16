// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <cstdint>

namespace armix::device {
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
