#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "SoundPadStreamCache.h"

namespace armix::soundpad {
// Linear trim; old saved values remain bit-for-bit compatible.
inline constexpr float maxPadGain=4.f;
// Numeric assignments are persisted by BankCodec. Legacy files imply Replay.
enum class PlaybackStyle : unsigned char {latch=0,pause=1,replay=2,play=3};
inline constexpr bool validPlaybackStyle(int n)noexcept{return n>=0&&n<=3;}
// Borrowed immutable, finite, device-rate stereo PCM. The native owner must
// retain each clip until the render thread has retired it. No ownership or
// cross-thread publication is performed here. ALL methods are render-owner
// only (including status); configure/reset only at a quiescent boundary.
struct ClipView final {
    const float* left=nullptr;
    const float* right=nullptr;
    std::size_t frames=0;
    StreamCache* stream=nullptr;
    bool valid() const noexcept {return frames>=3&&(stream?stream->frames()==frames:(left&&right));}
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
    bool trigger(std::size_t pad, ClipView clip, float gain=1.f, bool loop=false, PlaybackStyle style=PlaybackStyle::replay) noexcept {
        if(pad>=pads || !clip.valid() || !std::isfinite(gain) || gain<0.f || gain>maxPadGain)
            return false;
        auto& v=voices_[pad];
        // All repeat-press decisions run at the voice owner, not on
        // possibly stale GUI state. Loop retains its existing press-to-stop.
        if(v.clip.valid()){
            if((loop&&v.loop)||(style==PlaybackStyle::latch&&!v.paused))return stop(pad);
            if(style==PlaybackStyle::pause&&!loop){
                transition(v,fade_);v.paused=!v.paused;
                // Keep cached stream tail at the current cursor. The worker
                // has no more work once this window is ready, and resume
                // never seeks or blocks the primary callback.
                return true;
            }
            if(style==PlaybackStyle::play&&!v.paused)return true;
        }
        if(clip.stream&&clip.stream->failed())return false;
        if(v.clip.stream)v.clip.stream->deactivate();
        faults_&=~(ActiveMask{1}<<pad);
        if(clip.stream)clip.stream->request(0);
        transition(v,static_cast<unsigned>(std::min<std::size_t>(fade_,clip.frames)));
        v.clip=clip; v.position=0; v.gain=v.gainTarget=gain; v.gainRemaining=0; v.loop=loop; v.paused=false;
        return true;
    }
    void setGain(std::size_t pad,float gain) noexcept {
        if(pad>=pads||!std::isfinite(gain)||gain<0.f||gain>maxPadGain)return;
        auto& v=voices_[pad];
        if(!v.clip.valid()||v.gainTarget==gain)return;
        v.gainTarget=gain;v.gainRemaining=64;v.gainStep=(gain-v.gain)/64.f;
    }
    bool stop(std::size_t pad) noexcept {
        if(pad>=pads)return false;
        auto& v=voices_[pad];
        if(v.clip.valid()) {
            transition(v,fade_);
            if(v.clip.stream)v.clip.stream->deactivate();
            v.clip={}; v.position=0; v.loop=false;v.paused=false;
        }
        return true;
    }
    void stopAll() noexcept {for(std::size_t i=0;i<pads;++i)stop(i);}
    void reset() noexcept {
        for(auto& v:voices_)if(v.clip.stream)v.clip.stream->deactivate();
        voices_={};faults_=0;
    } // render-owner device/epoch boundary
    ActiveMask streamFaults()const noexcept{return faults_;}
    void clearFault(std::size_t pad)noexcept{if(pad<pads)faults_&=~(ActiveMask{1}<<pad);}
    ActiveMask activeMask() const noexcept {
        ActiveMask mask=0;
        for(std::size_t i=0;i<pads;++i)
            if((voices_[i].clip.valid()&&!voices_[i].paused)||voices_[i].remaining)
                mask|=ActiveMask{1}<<i;
        return mask;
    }
    // Distinct caller-preallocated scratch; no allocation, locks, I/O, or
    // clipping here. Output headroom and final limiting belong to mixer.
    bool render(float* left,float* right,std::size_t frames) noexcept {
        if(!left || !right || left==right)return false;
        std::fill_n(left,frames,0.f); std::fill_n(right,frames,0.f);
        for(std::size_t pad=0;pad<pads;++pad) {
            auto& v=voices_[pad];
            if((!v.clip.valid()||v.paused)&&!v.remaining)continue;
            StreamCache::Cursor reader;
            if(v.clip.stream&&!v.paused)v.clip.stream->request(v.position);
            for(std::size_t i=0;i<frames;++i) {
                float l=0.f,r=0.f; bool wrapped=false;
                if(v.clip.valid()&&!v.paused) {
                    const auto available=v.clip.frames-v.position;
                    const auto endFade=std::min<std::size_t>(fade_,v.clip.frames);
                    const float envelope=v.loop||available>=endFade?1.f:
                        static_cast<float>(available-1)/static_cast<float>(endFade-1);
                    StreamCache::Frame sample;
                    const bool ok=v.clip.stream?
                        (!v.clip.stream->failed()&&reader.read(*v.clip.stream,v.position,sample)):
                        (sample={v.clip.left[v.position],v.clip.right[v.position]},true);
                    if(!ok){
                        // Fail only this voice. Never wait for disk or stall the graph.
                        faults_|=ActiveMask{1}<<pad;stop(pad);
                    }else{
                        if(v.gainRemaining){
                            v.gain+=v.gainStep;
                            if(!--v.gainRemaining)v.gain=v.gainTarget;
                        }
                        l=sample.l*v.gain*envelope;r=sample.r*v.gain*envelope;
                        if(++v.position==v.clip.frames) {
                            v.position=0;
                            if(v.loop)wrapped=true;else {
                                if(v.clip.stream)v.clip.stream->deactivate();
                                v.clip={};
                            }
                        }
                    }
                }
                if(v.remaining) {
                    const float t=v.total<=1?1.f:
                        static_cast<float>(v.total-v.remaining)/static_cast<float>(v.total-1);
                    l=v.fromL*(1.f-t)+l*t; r=v.fromR*(1.f-t)+r*t;
                    --v.remaining;
                }
                v.lastL=l; v.lastR=r;
                // Smooth the discontinuity without skipping samples, padding
                // silence, changing the loop period or allocating another voice.
                if(wrapped)transition(v,static_cast<unsigned>(std::min<std::size_t>(fade_,std::max<std::size_t>(2,v.clip.frames/4))));
                left[i]+=l; right[i]+=r;
                if((!v.clip.valid()||v.paused)&&!v.remaining) {v.lastL=v.lastR=0.f;break;}
            }
            if(v.clip.stream&&!v.paused)v.clip.stream->request(v.position);
        }
        return true;
    }
private:
    struct Voice final {
        ClipView clip{};
        std::size_t position=0;
        float gain=1.f,gainTarget=1.f,gainStep=0.f,lastL=0.f,lastR=0.f,fromL=0.f,fromR=0.f;
        unsigned remaining=0,total=0,gainRemaining=0;
        bool loop=false,paused=false;
    };
    static void transition(Voice& v,unsigned frames) noexcept {
        v.fromL=v.lastL;v.fromR=v.lastR;v.total=v.remaining=frames;
    }
    const unsigned fade_;
    std::array<Voice,pads> voices_{};
    ActiveMask faults_=0;
};
} // namespace armix::soundpad
