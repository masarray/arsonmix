// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <string>
namespace arsonmix::harmony_v2 {
// Quantize BEFORE formatting: no negative zero, scientific notation or locale.
inline std::string fixedDial(double value,int decimals) {
    if(!std::isfinite(value))return "--";
    const long scale=decimals==1?10:1;
    const long q=std::lround(value*double(scale));
    const auto magnitude=std::abs(q);
    std::string s=q<0?"-":"";
    s+=std::to_string(magnitude/scale);
    if(decimals==1){s+=".";s+=std::to_string(magnitude%scale);}
    return s;
}
}
