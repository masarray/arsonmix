// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace armix::editor {
// Local audition overlay on the already verified device MAIN pair.
// The host applies it after capture, crossover and secondary publication.
// 64 sample fade into/out of the audition; discard tail on route change.
class MainAuditionMix final{
public:
    void reset()noexcept{key_=epoch_=0;blend_=lastL_=lastR_=0;}
    void apply(std::uint64_t epoch,std::uint64_t key,float* l,float* r,int count,
               const float* previewL,const float* previewR,int available)noexcept{
        if(!epoch||!key||!l||!r||l==r||count<=0){reset();return;}
        if(epoch!=epoch_||key!=key_){reset();epoch_=epoch;key_=key;}
        available=std::clamp(available,0,count);
        constexpr float step=1.f/64.f;
        for(int i=0;i<count;++i){
            const bool have=i<available&&previewL&&previewR;
            if(have){
                lastL_=safe(previewL[i]);lastR_=safe(previewR[i]);
                blend_=std::min(1.f,blend_+step);
            }else blend_=std::max(0.f,blend_-step);
            if(blend_>0){
                const float left=lastL_*blend_,right=lastR_*blend_;
                const float gain=std::min(headroom(l[i],left),headroom(r[i],right));
                l[i]+=left*gain;r[i]+=right*gain;
            }
        }
    }
    bool active()const noexcept{return blend_>0;}
private:
    static float safe(float v)noexcept{return std::isfinite(v)?std::clamp(v*.25f,-.5f,.5f):0.f;}
    static float headroom(float live,float preview)noexcept{
        if(!std::isfinite(live))return 0.f;
        const float room=preview>=0.f?1.f-live:1.f+live;
        const float magnitude=std::abs(preview);
        return magnitude<=room||magnitude==0.f?1.f:std::max(0.f,room)/magnitude;
    }
    std::uint64_t key_{},epoch_{};float blend_{},lastL_{},lastR_{};
};
} // namespace armix::editor
