// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include "../core/FxLifecyclePolicy.h"
#include <cstddef>
#include <cstdint>

namespace armix::device {
// CONTROL: one open per STOP-clock episode; a failed open may retry once on
// a fresh MMDevice topology event, not on each timer tick or default change.
class StandbyPlaybackAttempt final {
public:
    bool begin(std::uint64_t clock,std::uint64_t topology,std::uint64_t now) noexcept {
        if(!clock)return false;
        if(clock_!=clock){*this={};clock_=clock;}
        if(waiting_||ready_||attempts_>=2)return false;
        if(attempts_&&(!topology||topology==topology_||now<last_||now-last_<2000))return false;
        topology_=topology;last_=now;++attempts_;waiting_=true;
        return true;
    }
    void finish(std::uint64_t clock,bool ready) noexcept {
        if(clock&&clock==clock_&&waiting_){waiting_=false;ready_=ready;}
    }
    void lost(std::uint64_t clock) noexcept {
        if(clock&&clock==clock_)ready_=false;
    }
private:
    std::uint64_t clock_=0,topology_=0,last_=0;
    unsigned attempts_=0;
    bool waiting_=false,ready_=false;
};

// SOFTWARE AUDIO only. Keep the chosen fallback quiet even if the old
// device's MAIN trim or plug-in output was large. Preserve MAIN zero/mono.
class StandbyPlaybackEnvelope final {
public:
    void process(std::uint64_t clock,std::uint64_t sink,unsigned rate,float gain,bool mono,
                 float* l,float* r,int n) noexcept {
        if(!clock||!sink||!rate||!l||!r||n<=0)return;
        if(clock!=clock_||sink!=sink_){clock_=clock;sink_=sink;fade_=0.f;}
        const float step=1.f/(.04f*static_cast<float>(rate)); // 40 ms
        const float level=armix::rt::finitePcmSample(gain)?std::clamp(gain,0.f,2.f):0.f;
        for(int i=0;i<n;++i){
            fade_=std::min(1.f,fade_+step);
            const auto limited=[g=fade_,level](float x) noexcept {
                return armix::rt::finitePcmSample(x)?std::clamp(x*level,-1.f,1.f)*(.125f*g):0.f;
            };
            if(mono){const auto m=limited(.5f*l[i]+.5f*r[i]);l[i]=r[i]=m;}
            else {l[i]=limited(l[i]);r[i]=limited(r[i]);}
        }
    }
private:
    std::uint64_t clock_=0,sink_=0;
    float fade_=0.f;
};
}
