// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace armix::native_mixer {

struct SmartIoRobotPose {
    float eyelid=1.f, gaze=0.f, head=0.f;
    std::uint32_t nextFrame=std::numeric_limits<std::uint32_t>::max();
};

// Clocks are presentation-only. Each schedule has distinct cues and a bounded
// time to its next repaint; blinking cannot set, hold or reset the head pose.
inline SmartIoRobotPose smartIoRobotPose(std::uint32_t age,std::uint32_t variation) noexcept {
    SmartIoRobotPose p;
    const auto wake=[&](std::uint32_t dt){p.nextFrame=std::min(p.nextFrame,dt);};
    const auto ease=[](float t){return t*t*(3.f-2.f*t);};
    const auto pulse=[&](std::uint32_t cue,std::uint32_t start,std::uint32_t end,std::uint32_t ramp){
        if(cue<start){wake(start-cue);return 0.f;}
        if(cue>=end)return 0.f;
        const auto edge=std::min(cue-start,end-cue);
        if(edge<ramp)wake(std::min(16u,end-cue));
        else wake(end-cue-ramp+1u);
        return ease(float(std::min(edge,ramp))/float(ramp));
    };
    constexpr std::uint32_t blinkCycle=14030u;
    constexpr std::array<std::uint32_t,5> blinkCues{820u,3190u,6980u,10130u,12590u};
    constexpr std::uint32_t shut=55u, open=105u, blinkLength=shut+open;
    const auto blinkTime=(age+variation%160u)%blinkCycle;
    bool gotCue=false;
    for(const auto cue:blinkCues){
        if(blinkTime<cue){wake(cue-blinkTime);gotCue=true;break;}
        if(blinkTime<cue+blinkLength){
            const auto dt=blinkTime-cue;
            p.eyelid=dt<=shut?1.f-ease(float(dt)/float(shut)):
                ease(float(dt-shut)/float(open));
            wake(std::min(16u,blinkLength-dt));gotCue=true;break;
        }
    }
    if(!gotCue)wake(blinkCycle-blinkTime+blinkCues.front());

    constexpr std::uint32_t gazeCycle=4670u;
    const auto gazeTime=age%gazeCycle;
    p.gaze=((age/gazeCycle)%2u==0u?1.f:-1.f)*pulse(gazeTime,1310u,1960u,175u);
    if(gazeTime>=1960u)wake(gazeCycle-gazeTime+1310u);

    constexpr std::uint32_t headCycle=5810u;
    const auto headTime=age%headCycle;
    p.head=((age/headCycle)%2u==0u?1.f:-1.f)*pulse(headTime,2160u,3090u,260u);
    if(headTime>=3090u)wake(headCycle-headTime+2160u);
    return p;
}
} // namespace armix::native_mixer
