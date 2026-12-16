// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace armix::lms {
inline constexpr std::uint32_t limiterNeutralInk=0xff9aabb3,limiterTargetGreen=0xff87ffac,
    limiterTargetAmber=0xffffb45f,limiterTargetRed=0xffff7483,limiterDeepAmber=0xffff962e,
    limiterDeepRed=0xffff475d;

// Display only. The selected delivery target is an advisory +/-1 LU band;
// accept the values shown at one decimal, not a hidden sub-tenth difference.
inline std::uint32_t limiterDeliveryInk(double value,bool valid,double target,bool truePeak)noexcept{
    if(!valid||!std::isfinite(value)||!std::isfinite(target))return limiterNeutralInk;
    if(truePeak){
        if(value>target)return limiterTargetRed;
        return value>=target-.3?limiterTargetAmber:limiterTargetGreen;
    }
    const double delta=std::round(value*10.0)-std::round(target*10.0);
    if(std::abs(delta)<=10.0)return limiterTargetGreen;
    const auto edgeInk=delta<0?limiterTargetAmber:limiterTargetRed;
    const auto saturatedInk=delta<0?limiterDeepAmber:limiterDeepRed;
    const auto t=std::clamp((std::abs(delta)-11.0)/39.0,0.0,1.0);
    std::uint32_t ink=0xff000000;
    for(unsigned shift=0;shift<24;shift+=8){
        const double from=(edgeInk>>shift)&0xffu,to=(saturatedInk>>shift)&0xffu;
        ink|=static_cast<std::uint32_t>(std::lround(from+(to-from)*t))<<shift;
    }
    return ink;
}
} // namespace armix::lms
