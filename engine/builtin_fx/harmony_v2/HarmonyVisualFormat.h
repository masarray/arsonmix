// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cmath>
#include <string>
namespace arsonmix::harmony_v2 {
inline int displayMidi(float hz) noexcept {
    if(!std::isfinite(hz)||hz<=0.f)return -1;
    const double midi=69.+12.*std::log2(double(hz)/440.);
    if(midi<-.5||midi>127.49)return -1;
    return static_cast<int>(std::lround(midi));
}
inline constexpr const char* pitchClassNames[]{"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
inline std::string noteName(int midi){
    if(midi<0||midi>127)return "--";
    return std::string(pitchClassNames[midi%12])+std::to_string(midi/12-1);
}
// Quantize BEFORE formatting: no negative zero, scientific notation or locale.
inline std::string fixedDial(double value,int decimals) {
    if(!std::isfinite(value))return "--";
    const long scale=decimals>=2?100:decimals==1?10:1;
    const long q=std::lround(value*double(scale));
    const auto magnitude=std::abs(q);
    std::string s=q<0?"-":"";
    s+=std::to_string(magnitude/scale);
    if(scale>1){
        s+=".";if(scale==100&&magnitude%scale<10)s+="0";
        s+=std::to_string(magnitude%scale);
    }
    return s;
}
}
