// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../core/NativePcmSourceIdentity.h"
#include "AdaptiveClockBridge.h"
#include "ClockBridgeSizing.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace armix::device {
inline constexpr auto applicationSourceId=armix::mixer::applicationPcmSourceId;

// One selected app writer, one render reader, independent device clocks.
// Worker/CONTROL serialize preparation with push; AUDIO never touches the
// mutex. The host must call prepareDevice/deviceStopped between callbacks.
class ApplicationPcmIngress final {
public:
    static constexpr int rate=48000,period=480,capacity=8192;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    bool prepareDevice(double renderRate,int renderPeriod) {
        std::lock_guard lock(producer_);
        publish(false);
        const auto sizing=ClockBridgeSizing::choose(rate,renderRate,period,renderPeriod,
                                                    AdaptiveClockBridge::taps,capacity,50.);
        ready_=sizing.valid&&bridge_.prepare(rate,renderRate,2,capacity,sizing.targetMs);
        publish(ready_&&armed_);
        observed_=generation_.load(std::memory_order_relaxed); // empty freshly prepared ring
        return ready_;
    }
    void deviceStopped() noexcept {
        std::lock_guard lock(producer_);
        ready_=false;
        publish(false);
    }
    bool ready() noexcept {
        std::lock_guard lock(producer_);
        return ready_;
    }
    bool start() noexcept {
        std::lock_guard lock(producer_);
        armed_=ready_;
        publish(armed_);
        return ready_;
    }
    void stop() noexcept {
        std::lock_guard lock(producer_);
        armed_=false;
        publish(false);
    }
    bool active() const noexcept {
        return (generation_.load(std::memory_order_acquire)&1u)!=0;
    }
    int push(const float* left,const float* right,int frames) noexcept {
        if(!left||!right||frames<=0||frames>capacity)return 0;
        std::lock_guard lock(producer_);
        if(!active())return 0;
        const float* channels[]{left,right};
        return bridge_.push(channels,2,frames);
    }
    bool pull(float* left,float* right,int frames) noexcept {
        if(!left||!right||left==right||frames<=0)return false;
        const auto state=generation_.load(std::memory_order_acquire);
        if(state!=observed_){bridge_.discardConsumer();observed_=state;}
        if(!(state&1u))return false; // caller supplies no block; renderer advances PDC with silence
        float* channels[]{left,right};
        bridge_.pull(channels,2,frames);
        if(state==generation_.load(std::memory_order_acquire))return true;
        // The source was revoked concurrently: never present old-process
        // PCM as part of a newly selected/stopped application generation.
        std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
        return false;
    }
private:
    void publish(bool running) noexcept { // producer_ serializes all transitions
        const auto previous=generation_.load(std::memory_order_relaxed);
        generation_.store(((previous+2u)&~std::uint64_t{1})|std::uint64_t(running),
                          std::memory_order_release);
    }
    AdaptiveClockBridge bridge_;
    std::mutex producer_;
    std::atomic<std::uint64_t> generation_{0};
    std::uint64_t observed_=0; // AUDIO only except between callbacks
    bool ready_=false,armed_=false; // protected by producer_
};
}
