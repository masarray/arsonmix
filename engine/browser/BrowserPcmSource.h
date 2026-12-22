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
    static constexpr int captureRate=48000,capturePeriod=480,capacity=16384;
    // Browser-only scheduling reserve. A field receiver gap reached 81 ms;
    // 80 ms cannot cover that interval plus FIR/quantum headroom. Keep 100 ms
    // in the lower half of a larger ring so catch-up bursts have free space.
    // Do not change hardware block size or the direct microphone/monitor path.
    static constexpr double defaultTargetMs=100.;
    static constexpr std::uint64_t maxReserveFrames=7680, reserveStepFrames=960;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    bool prepare(double renderRate,int renderPeriod) {
        state_.store(0,std::memory_order_relaxed); observed_=0;
        targetFrames_.store(0,std::memory_order_relaxed);
        pendingGap_=false; starvationWrite_=0; burstFrames_=0;
        const auto sizing=device::ClockBridgeSizing::choose(captureRate,renderRate,
            capturePeriod,renderPeriod,device::AdaptiveClockBridge::taps,capacity,defaultTargetMs);
        prepared_=sizing.valid&&bridge_.prepare(captureRate,renderRate,2,capacity,sizing.targetMs);
        if(prepared_){
            targetFrames_.store(static_cast<std::uint64_t>(captureRate*sizing.targetMs/1000.),std::memory_order_relaxed);
            burstFrames_=3*std::max<std::uint64_t>(capturePeriod,sizing.renderSourceFrames);
        }
        return prepared_;
    }
    void start(int channels,int rate) noexcept {transition(prepared_&&channels==2&&rate==captureRate);}
    void stop() noexcept {transition(false);}
    int push(const float* const* pcm,int frames) noexcept {
        if(!(state_.load(std::memory_order_acquire)&1u)||!pcm||!pcm[0]||!pcm[1]||
           frames<=0||frames>8192)return 0;
        return bridge_.push(pcm,2,frames);
    }
    enum class PacketAdmission { Accepted, Backpressure, Inactive };
    PacketAdmission admitPacket(const float* const* pcm,int frames) noexcept {
        if(!(state_.load(std::memory_order_acquire)&1u)||!pcm||!pcm[0]||!pcm[1]||
           frames<=0||frames>8192)return PacketAdmission::Inactive;
        if(frames>bridge_.availableWriteFrames())return PacketAdmission::Backpressure;
        return push(pcm,frames)==frames?PacketAdmission::Accepted:PacketAdmission::Inactive;
    }
    bool tryPushPacket(const float* const* pcm,int frames) noexcept {
        return admitPacket(pcm,frames)==PacketAdmission::Accepted;
    }
    void pull(float* left,float* right,int frames) noexcept {
        if(!left||!right||left==right||frames<=0)return;
        const auto state=state_.load(std::memory_order_acquire);
        if(state!=observed_){bridge_.discardConsumer();observed_=state;pendingGap_=false;}
        if(state&1u){
            float* output[]={left,right};
            // Grow only on a confirmed catch-up burst after real starvation,
            // not on silence/pause or a mere receiver timing spike. Target
            // changes only before re-prime and are local to Browser.
            if(pendingGap_){
                const auto w=bridge_.publishedWriteFrames();
                if(w>starvationWrite_){
                    if(w-starvationWrite_>=burstFrames_){
                        const auto current=targetFrames_.load(std::memory_order_relaxed);
                        const auto next=std::min(maxReserveFrames,current+reserveStepFrames);
                        if(bridge_.increaseUnprimedTarget(next))
                            targetFrames_.store(next,std::memory_order_relaxed);
                    }
                    pendingGap_=false;
                }
            }
            std::uint64_t snapshot=0;
            const bool starved=bridge_.pullWithReceipt(output,2,frames,&snapshot);
            if(state==state_.load(std::memory_order_acquire)){
                if(starved){pendingGap_=true;starvationWrite_=snapshot;}
                return;
            }
        }
        std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
    }
    double targetMs()const noexcept{return 1000.*targetFrames_.load(std::memory_order_relaxed)/captureRate;}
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
    std::atomic<std::uint64_t> targetFrames_{0};
    std::uint64_t starvationWrite_=0,burstFrames_=0;
    bool pendingGap_=false;
};
}

