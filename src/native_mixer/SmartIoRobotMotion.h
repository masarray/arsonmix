// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace armix::native_mixer {

enum class SmartIoRobotExpression { warm, curious, delighted, focused, playful, bright };

struct SmartIoRobotPose {
    float eyelid=1.f, gaze=0.f, head=0.f, expressionStrength=0.f;
    SmartIoRobotExpression expression=SmartIoRobotExpression::warm;
    std::uint32_t nextFrame=std::numeric_limits<std::uint32_t>::max();
};

// Both raster views occupy one neck-registered envelope. Fade the front
// only once the incoming shell is mostly opaque: a conventional two-sided
// source-over fade would briefly make the solid helmet translucent.
struct SmartIoHelmetBlend {
    float front=1.f, side=0.f;
    bool mirror=false;
};
inline SmartIoHelmetBlend smartIoHelmetBlend(float yaw, bool hasFront) noexcept {
    const float side=std::clamp(yaw<0.f?-yaw:yaw,0.f,1.f);
    const float tail=std::clamp((side-.90f)*10.f,0.f,1.f);
    return {hasFront?1.f-tail*tail*(3.f-2.f*tail):0.f,hasFront?side:1.f,yaw>0.f};
}

// Clocks are presentation-only. Each schedule has distinct cues and a bounded
// time to its next repaint; blinking cannot set, hold or reset the head pose.
inline SmartIoRobotPose smartIoRobotPose(std::uint32_t age,std::uint32_t variation,bool needsHelp=false) noexcept {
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
    // Counter-mixed lanes: no audio clock, global RNG or per-frame
    // randomness. Each stable event has its own jittered start/duration.
    const auto mix=[](std::uint32_t key) noexcept {
        key^=key>>16;key*=0x7feb352du;key^=key>>15;key*=0x846ca68bu;return key^(key>>16);
    };
    const auto event=[&](std::uint32_t window,std::uint32_t salt) noexcept {
        return mix(variation^salt^(window*0x9e3779b9u));
    };

    // Roughly two blinks in a short Ready toast, even without a head turn.
    constexpr std::uint32_t blinkWidth=1850u;
    const auto blinkWindow=age/blinkWidth, blinkTime=age%blinkWidth;
    const auto blinkStart=[&](std::uint32_t w){
        const auto h=event(w,0x395a307du);
        return w==0u?445u+h%300u:385u+h%735u;
    };
    const auto blinkCue=blinkStart(blinkWindow);
    const auto blinkHash=event(blinkWindow,0xc73fb641u);
    const auto close=46u+blinkHash%15u;
    const auto reopen=87u+(blinkHash>>9)%31u;
    const auto done=blinkCue+close+reopen;
    if(blinkTime<blinkCue)wake(blinkCue-blinkTime);
    else if(blinkTime<done){
        const auto dt=blinkTime-blinkCue;
        p.eyelid=dt<=close?1.f-ease(float(dt)/float(close)):
            ease(float(dt-close)/float(reopen));
        wake(std::min(16u,done-blinkTime));
    }else wake(blinkWidth-blinkTime+blinkStart(blinkWindow+1u));

    const std::uint32_t gazeWidth=needsHelp?1170u:2010u;
    const auto gazeWindow=age/gazeWidth, gazeTime=age%gazeWidth;
    const auto gazeStart=[&](std::uint32_t w){
        return needsHelp?60u+event(w,0x56a19e3bu)%140u:260u+event(w,0x56a19e3bu)%675u;
    };
    const auto gazeCue=gazeStart(gazeWindow);
    const auto gazeHash=event(gazeWindow,0x3112afa7u);
    const auto gazeEnd=gazeCue+465u+(gazeHash>>3)%440u;
    p.gaze=(gazeHash&1u?1.f:-1.f)*pulse(gazeTime,gazeCue,gazeEnd,142u);
    if(gazeTime>=gazeEnd)wake(gazeWidth-gazeTime+gazeStart(gazeWindow+1u));

    const std::uint32_t moodWidth=needsHelp?1050u:1640u;
    const auto moodWindow=age/moodWidth, moodTime=age%moodWidth;
    const auto moodStart=[&](std::uint32_t w){
        return needsHelp?25u+event(w,0x806fd875u)%135u:235u+event(w,0x806fd875u)%630u;
    };
    const auto moodCue=moodStart(moodWindow);
    const auto moodHash=event(moodWindow,0x6209b02fu);
    const auto moodEnd=moodCue+335u+(moodHash>>4)%340u;
    if(moodTime<moodCue)wake(moodCue-moodTime);
    else if(moodTime<moodEnd){
        if(needsHelp)p.expression=(moodHash&1u)?SmartIoRobotExpression::curious:SmartIoRobotExpression::focused;
        else switch(moodHash%5u){
            case 0u:p.expression=SmartIoRobotExpression::curious;break;
            case 1u:p.expression=SmartIoRobotExpression::delighted;break;
            case 2u:p.expression=SmartIoRobotExpression::focused;break;
            case 3u:p.expression=SmartIoRobotExpression::playful;break;
            default:p.expression=SmartIoRobotExpression::bright;break;
        }
        p.expressionStrength=pulse(moodTime,moodCue,moodEnd,94u);
    }else wake(moodWidth-moodTime+moodStart(moodWindow+1u));

    constexpr std::uint32_t headCycle=10450u;
    const auto headTime=age%headCycle;
    p.head=((age/headCycle)%2u==0u?1.f:-1.f)*pulse(headTime,4030u,5100u,310u);
    if(headTime>=5100u)wake(headCycle-headTime+4030u);
    return p;
}
} // namespace armix::native_mixer

