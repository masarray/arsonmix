// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ParameterPort.h"
#include <cmath>
namespace rappson::dsp {
inline int nearestNote(float midi,unsigned mask) noexcept {
    if(!mask)mask=0xfff;
    const int center=static_cast<int>(std::floor(midi+.5f));
    int best=center;float distance=100.f;
    for(int n=center-12;n<=center+12;++n){
        const auto pitch=static_cast<unsigned>((n%12+12)%12);
        const float d=std::abs(midi-static_cast<float>(n));
        if((mask&(1u<<pitch))&&d<distance){distance=d;best=n;}
    }
    return best;
}
}
