// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>

namespace armix::editor {
// Callback-local logical MAIN receipt. Owner keeps the underlying scratch
// alive through publication and never exposes driver/pin authority here.
struct LogicalMainTap {
    const float* left{};
    const float* right{};
    std::uint64_t epoch{};
    int frames{};
    bool valid()const noexcept{return left&&right&&epoch&&frames>0;}
};
// Existing native metering-only render already computes real MAIN in a
// private scratch buffer. Apply the same logical gain/mono/intentional
// MAIN mute without enabling any physical sink or advancing its ramps.
inline void copyDisarmedLogicalMain(const float* inL,const float* inR,float* outL,float* outR,
                                    int n,float masterGain,bool mainMuted,bool mono)noexcept{
    const float g=mainMuted?0.f:std::clamp(masterGain,0.f,2.f);
    for(int i=0;i<n;++i){
        float l=inL[i]*g,r=inR[i]*g;
        if(mono){const float mid=(l+r)*0.5f;l=mid;r=mid;}
        outL[i]=l;outR[i]=r;
    }
}
} // namespace armix::editor
