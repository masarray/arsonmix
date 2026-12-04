// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace armix::dsp {
// CONTROL prepares storage; AUDIO owns the cursor. Zero delay is a true
// passthrough. No allocation, interpolation, lock or modulo in the sample path.
class StereoLatencyDelay final {
public:
    static constexpr int maximumSamples=131072;
    bool prepare(int samples) {
        if(samples<0 || samples>maximumSamples)return false;
        data_.assign(static_cast<std::size_t>(samples)*2,0.f);cursor_=0;
        return true;
    }
    [[nodiscard]] bool active() const noexcept {return !data_.empty();}
    [[nodiscard]] std::size_t samples() const noexcept {return data_.size()/2;}
    // AUDIO only, at a single-render graph handoff. Both rings are preallocated.
    void swapHistory(StereoLatencyDelay& previous) noexcept {
        data_.swap(previous.data_);std::swap(cursor_,previous.cursor_);
    }
    // Disconnected tap: retain the exact chronological delay history,
    // without reading discarded samples or running per-sample route logic.
    // If a block replaces the whole ring, only its last delay-length
    // frames matter; normalize the cursor to the oldest retained frame.
    void advanceHistory(const float* left,const float* right,int frames) noexcept {
        if(!active()||frames<=0)return;
        const auto length=data_.size()/2;
        auto count=static_cast<std::size_t>(frames);
        if(count>=length){
            left+=count-length;right+=count-length;
            count=length;cursor_=0;
        }
        const auto first=std::min(count,(data_.size()-cursor_)/2);
        for(std::size_t i=0;i<first;++i){
            data_[cursor_+2*i]=left[i];data_[cursor_+2*i+1]=right[i];
        }
        cursor_+=2*first;
        if(cursor_==data_.size())cursor_=0;
        const auto rest=count-first;
        if(rest){
            for(std::size_t i=0;i<rest;++i){
                data_[2*i]=left[first+i];data_[2*i+1]=right[first+i];
            }
            cursor_=2*rest;
        }
    }
    void process(float& left,float& right) noexcept {
        if(data_.empty())return;
        const float l=data_[cursor_],r=data_[cursor_+1];
        data_[cursor_]=left;data_[cursor_+1]=right;
        left=l;right=r;cursor_+=2;
        if(cursor_==data_.size())cursor_=0;
    }
private:
    std::vector<float> data_;
    std::size_t cursor_=0;
};

// Graph PDC only: prepare a new ring on CONTROL, transfer the exact old
// history at the existing single-render handoff, fill the new ring while
// the old timeline keeps playing, then use a bounded convex crossfade.
// The displaced ring stays owned until CONTROL retires this graph.
// No RT allocation, history copy, destruction or second FX render.
class StereoRetimeDelay final {
public:
    static constexpr int fadeFrames=64;
    bool prepare(int samples){return current_.prepare(samples);}
    [[nodiscard]] std::size_t samples() const noexcept{return current_.samples();}
    [[nodiscard]] bool transitioning() const noexcept{return warmup_>0||fade_>0;}
    [[nodiscard]] bool active() const noexcept{return current_.active()||transitioning();}
    void adoptHistory(StereoRetimeDelay& previous,int commonWarmup) noexcept {
        // Only a settled predecessor and an unpublished fresh destination
        // reach this boundary. Equal lengths keep bit-exact history.
        if(samples()==previous.samples()){
            current_.swapHistory(previous.current_);return;
        }
        predecessor_.swapHistory(previous.current_);
        warmup_=commonWarmup;fade_=fadeFrames;
    }
    void process(float& left,float& right) noexcept {
        if(!transitioning()){current_.process(left,right);return;}
        float oldL=left,oldR=right;
        predecessor_.process(oldL,oldR);
        current_.process(left,right);
        if(warmup_>0){--warmup_;left=oldL;right=oldR;return;}
        const float alpha=static_cast<float>(fadeFrames-fade_+1)/static_cast<float>(fadeFrames);
        left=oldL*(1.f-alpha)+left*alpha;
        right=oldR*(1.f-alpha)+right*alpha;
        --fade_;
    }
    void advanceHistory(const float* left,const float* right,int frames) noexcept {
        int i=0;
        for(;i<frames&&transitioning();++i){float l=left[i],r=right[i];process(l,r);}
        if(i<frames)current_.advanceHistory(left+i,right+i,frames-i);
    }
    void advanceSilence(int frames) noexcept {
        for(int i=0;i<frames&&active();++i){float l=0.f,r=0.f;process(l,r);}
    }
private:
    StereoLatencyDelay current_,predecessor_;
    int warmup_=0,fade_=0;
};
}
