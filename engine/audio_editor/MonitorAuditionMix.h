// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace armix::editor {
// A private audition replacement (not additive clipping of live MON).
// Only the existing verified MON destination is ever passed by the host.
// 64 sample fade into/out of the audition; discard tail on route change.
class MonitorAuditionMix final{
public:
    void reset()noexcept{key_=0;blend_=lastL_=lastR_=0;}
    void apply(std::uint64_t key,float* l,float* r,int count,
               const float* previewL,const float* previewR,int available)noexcept{
        if(!key||!l||!r||l==r||count<=0){reset();return;}
        if(key!=key_){reset();key_=key;}
        available=std::clamp(available,0,count);
        constexpr float step=1.f/64.f;
        for(int i=0;i<count;++i){
            const bool have=i<available&&previewL&&previewR;
            if(have){
                lastL_=safe(previewL[i]);lastR_=safe(previewR[i]);
                blend_=std::min(1.f,blend_+step);
            }else blend_=std::max(0.f,blend_-step);
            if(blend_>0){
                l[i]=l[i]*(1.f-blend_)+lastL_*blend_;
                r[i]=r[i]*(1.f-blend_)+lastR_*blend_;
            }
        }
    }
    bool active()const noexcept{return blend_>0;}
private:
    static float safe(float v)noexcept{return std::isfinite(v)?std::clamp(v*.25f,-.5f,.5f):0.f;}
    std::uint64_t key_{};float blend_{},lastL_{},lastR_{};
};
} // namespace armix::editor
