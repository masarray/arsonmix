// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../device/AdaptiveClockBridge.h"
#include "../device/ClockBridgeSizing.h"
#include <atomic>
#include <algorithm>
#include <cstdint>

namespace armix::browser {
// One browser capture writer and one render reader. Prepare/destroy only
// while both are quiescent. Lifecycle events obey ordered start/packet/stop.
// Always drain once per primary block, even when no channel selects Browser.
class BrowserPcmSource final {
public:
    static constexpr int captureRate=48000,capturePeriod=480,capacity=8192;
    // Browser-only scheduling reserve. Do not change ASIO block size or
    // place this FIFO in the direct microphone/monitor path.
    static constexpr double defaultTargetMs=80.;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    bool prepare(double renderRate,int renderPeriod) {
        state_.store(0,std::memory_order_relaxed); observed_=0;
        targetMs_=0.;
        const auto sizing=device::ClockBridgeSizing::choose(captureRate,renderRate,
            capturePeriod,renderPeriod,device::AdaptiveClockBridge::taps,capacity,defaultTargetMs);
        prepared_=sizing.valid&&bridge_.prepare(captureRate,renderRate,2,capacity,sizing.targetMs);
        if(prepared_)targetMs_=sizing.targetMs;
        return prepared_;
    }
    void start(int channels,int rate) noexcept {transition(prepared_&&channels==2&&rate==captureRate);}
    void stop() noexcept {transition(false);}
    int push(const float* const* pcm,int frames) noexcept {
        if(!(state_.load(std::memory_order_acquire)&1u)||!pcm||!pcm[0]||!pcm[1]||
           frames<=0||frames>8192)return 0;
        return bridge_.push(pcm,2,frames);
    }
    void pull(float* left,float* right,int frames) noexcept {
        if(!left||!right||left==right||frames<=0)return;
        const auto state=state_.load(std::memory_order_acquire);
        if(state!=observed_){bridge_.discardConsumer();observed_=state;}
        if(state&1u){
            float* output[]={left,right};
            bridge_.pull(output,2,frames);
            if(state==state_.load(std::memory_order_acquire))return;
        }
        std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
    }
    double targetMs()const noexcept{return targetMs_;}
    device::AdaptiveClockBridge::Status status()const noexcept{return bridge_.status();}
private:
    // Non-render lifecycle events; each transition invalidates previous PCM.
    void transition(bool active)noexcept {
        auto old=state_.load(std::memory_order_relaxed);
        while(!state_.compare_exchange_weak(old,((old+2u)&~std::uint64_t{1})|
            std::uint64_t(active),std::memory_order_release,std::memory_order_relaxed)){}
    }
    device::AdaptiveClockBridge bridge_;
    std::atomic<std::uint64_t> state_{0};
    std::uint64_t observed_=0;
    bool prepared_=false;
    double targetMs_=0.;
};
}
