#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace armix::soundpad {
// Borrowed immutable, finite, device-rate stereo PCM. The native owner must
// retain each clip until the render thread has retired it. No ownership or
// cross-thread publication is performed here. ALL methods are render-owner
// only (including status); configure/reset only at a quiescent boundary.
struct ClipView final {
    const float* left=nullptr;
    const float* right=nullptr;
    std::size_t frames=0;
    bool valid() const noexcept {return left && right && frames>=3;}
};

class PreparedSoundPad final {
public:
    static constexpr std::size_t pads=20;
    using ActiveMask=std::uint32_t;
    explicit PreparedSoundPad(unsigned fadeFrames=64) noexcept
        : fade_(std::clamp(fadeFrames,2u,2048u)) {}
    PreparedSoundPad(const PreparedSoundPad&)=delete;
    PreparedSoundPad& operator=(const PreparedSoundPad&)=delete;

    // Invalid commands leave the existing voice untouched. One voice per pad;
    // a retrigger replaces it with a bounded click-reduction transition.
    bool trigger(std::size_t pad, ClipView clip, float gain=1.f) noexcept {
        if(pad>=pads || !clip.valid() || !std::isfinite(gain) || gain<0.f || gain>1.f)
            return false;
        auto& v=voices_[pad];
        transition(v,static_cast<unsigned>(std::min<std::size_t>(fade_,clip.frames)));
        v.clip=clip; v.position=0; v.gain=gain;
        return true;
    }
    bool stop(std::size_t pad) noexcept {
        if(pad>=pads)return false;
        auto& v=voices_[pad];
        if(v.clip.valid()) {
            transition(v,fade_);
            v.clip={}; v.position=0;
        }
        return true;
    }
    void stopAll() noexcept {for(std::size_t i=0;i<pads;++i)stop(i);}
    void reset() noexcept {voices_={};} // quiescent device/epoch boundary only
    ActiveMask activeMask() const noexcept {
        ActiveMask mask=0;
        for(std::size_t i=0;i<pads;++i)
            if(voices_[i].clip.valid() || voices_[i].remaining)
                mask|=ActiveMask{1}<<i;
        return mask;
    }
    // Distinct caller-preallocated scratch; no allocation, locks, I/O, or
    // clipping here. Output headroom and final limiting belong to mixer.
    bool render(float* left,float* right,std::size_t frames) noexcept {
        if(!left || !right || left==right)return false;
        std::fill_n(left,frames,0.f); std::fill_n(right,frames,0.f);
        for(auto& v:voices_) {
            if(!v.clip.valid() && !v.remaining)continue;
            for(std::size_t i=0;i<frames;++i) {
                float l=0.f,r=0.f;
                if(v.clip.valid()) {
                    const auto available=v.clip.frames-v.position;
                    const auto endFade=std::min<std::size_t>(fade_,v.clip.frames);
                    const float envelope=available>=endFade?1.f:
                        static_cast<float>(available-1)/static_cast<float>(endFade-1);
                    l=v.clip.left[v.position]*v.gain*envelope;
                    r=v.clip.right[v.position]*v.gain*envelope;
                    if(++v.position==v.clip.frames) {v.clip={};v.position=0;}
                }
                if(v.remaining) {
                    const float t=v.total<=1?1.f:
                        static_cast<float>(v.total-v.remaining)/static_cast<float>(v.total-1);
                    l=v.fromL*(1.f-t)+l*t; r=v.fromR*(1.f-t)+r*t;
                    --v.remaining;
                }
                v.lastL=l; v.lastR=r;
                left[i]+=l; right[i]+=r;
                if(!v.clip.valid() && !v.remaining) {v.lastL=v.lastR=0.f;break;}
            }
        }
        return true;
    }
private:
    struct Voice final {
        ClipView clip{};
        std::size_t position=0;
        float gain=1.f,lastL=0.f,lastR=0.f,fromL=0.f,fromR=0.f;
        unsigned remaining=0,total=0;
    };
    static void transition(Voice& v,unsigned frames) noexcept {
        v.fromL=v.lastL;v.fromR=v.lastR;v.total=v.remaining=frames;
    }
    const unsigned fade_;
    std::array<Voice,pads> voices_{};
};
} // namespace armix::soundpad
