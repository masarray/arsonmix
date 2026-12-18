// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>

namespace armix::native_mixer {
inline constexpr std::uint32_t smartIoBubblePopMs=248u,smartIoBubbleApexMs=136u;
struct SmartIoBubblePose {
    float scaleX=1.f,scaleY=1.f,dx=0.f,dy=0.f,alpha=1.f;
};

inline constexpr SmartIoBubblePose smartIoBubblePose(std::uint32_t age,bool enabled=true) noexcept {
    if(!enabled||age>=smartIoBubblePopMs)return {};
    const auto lerp=[](float a,float b,float t){return a+(b-a)*t;};
    constexpr SmartIoBubblePose launch{.67f,.80f,-11.f,7.f,.78f};
    constexpr SmartIoBubblePose apex{1.055f,1.035f,3.f,-2.f,1.f};
    if(age<smartIoBubbleApexMs){
        const float elapsed=float(age)/float(smartIoBubbleApexMs);
        const float rest=1.f-elapsed,progress=1.f-rest*rest*rest;
        return {lerp(launch.scaleX,apex.scaleX,progress),lerp(launch.scaleY,apex.scaleY,progress),
            lerp(launch.dx,apex.dx,progress),lerp(launch.dy,apex.dy,progress),
            lerp(launch.alpha,1.f,std::min(1.f,float(age)/52.f))};
    }
    const float t=float(age-smartIoBubbleApexMs)/float(smartIoBubblePopMs-smartIoBubbleApexMs);
    const float settle=t*t*(3.f-2.f*t);
    return {lerp(apex.scaleX,1.f,settle),lerp(apex.scaleY,1.f,settle),
        lerp(apex.dx,0.f,settle),lerp(apex.dy,0.f,settle),1.f};
}
}
