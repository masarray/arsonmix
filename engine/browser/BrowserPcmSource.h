// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../device/AdaptiveClockBridge.h"
#include "../device/ClockBridgeSizing.h"
#include <atomic>
#include <array>
#include <bit>
#include <algorithm>
#include <cstdint>
#include <cmath>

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
    // Browser-only, bounded concealment on a known stream gap; no extra
    // normal-path buffering or DSP in the render callback.
    static constexpr int maxConcealFrames=960;
    struct Continuity {std::uint64_t gaps=0,missingFrames=0,concealedFrames=0;};
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    bool prepare(double renderRate,int renderPeriod) {
        state_.store(0,std::memory_order_relaxed); generationStart_.store(0,std::memory_order_relaxed); observed_=0;
        targetFrames_.store(0,std::memory_order_relaxed);
        pendingGap_=false; starvationWrite_=0; burstFrames_=0;
        recoveryCredit_=0.; recoveryStarted_=false; noWriteFrames_=0.;
        recoveryGapFrames_=0.; lastObservedWrite_=0;
        continuity_={};haveTail_=false;tail_={};
        const auto sizing=device::ClockBridgeSizing::choose(captureRate,renderRate,
            capturePeriod,renderPeriod,device::AdaptiveClockBridge::taps,capacity,defaultTargetMs);
        prepared_=sizing.valid&&bridge_.prepare(captureRate,renderRate,2,capacity,sizing.targetMs);
        if(prepared_){
            targetFrames_.store(static_cast<std::uint64_t>(captureRate*sizing.targetMs/1000.),std::memory_order_relaxed);
            burstFrames_=3*std::max<std::uint64_t>(capturePeriod,sizing.renderSourceFrames);
            capturePerRender_=captureRate/renderRate;
        }
        return prepared_;
    }
    void start(int channels,int rate) noexcept {transition(prepared_&&channels==2&&rate==captureRate);}
    void stop() noexcept {transition(false);}
    int push(const float* const* pcm,int frames) noexcept {
        if(!(state_.load(std::memory_order_acquire)&1u)||!pcm||!pcm[0]||!pcm[1]||
           frames<=0||frames>8192)return 0;
        const auto accepted=bridge_.push(pcm,2,frames);
        if(accepted>0){tail_={finite(pcm[0][accepted-1]),finite(pcm[1][accepted-1])};haveTail_=true;}
        return accepted;
    }
    enum class PacketAdmission { Accepted, Backpressure, Inactive };
    PacketAdmission admitPacket(const float* const* pcm,int frames,std::uint32_t missing=0) noexcept {
        if(!(state_.load(std::memory_order_acquire)&1u)||!pcm||!pcm[0]||!pcm[1]||
           frames<=0||frames>8192)return PacketAdmission::Inactive;
        const int conceal=haveTail_?static_cast<int>(std::min<std::uint32_t>(missing,maxConcealFrames)):0;
        // Admit the entire transition and payload, or retain the mailbox
        // head. Only the consumer can free more space during this transaction.
        if(frames+conceal>bridge_.availableWriteFrames())return PacketAdmission::Backpressure;
        if(conceal){
            const int down=std::min(240,conceal/2),up=std::min(240,conceal-down);
            for(int c=0;c<2;++c){
                const float first=finite(pcm[c][0]);
                for(int i=0;i<conceal;++i){
                    if(conceal<16) {
                        const float t=float(i+1)/float(conceal+1);
                        gap_[c][i]=tail_[c]*(1.f-t)+first*t;
                    }else if(i<down) {
                        const float t=float(i+1)/float(down);
                        gap_[c][i]=tail_[c]*(1.f-smooth(t));
                    }else if(i>=conceal-up) {
                        const float t=float(i-(conceal-up)+1)/float(up);
                        gap_[c][i]=first*smooth(t);
                    }else gap_[c][i]=0.f;
                }
            }
            const float* quiet[]={gap_[0].data(),gap_[1].data()};
            if(bridge_.push(quiet,2,conceal)!=conceal)return PacketAdmission::Inactive;
        }
        if(push(pcm,frames)!=frames)return PacketAdmission::Inactive;
        if(missing){++continuity_.gaps;continuity_.missingFrames+=missing;continuity_.concealedFrames+=conceal;}
        return PacketAdmission::Accepted;
    }
    bool tryPushPacket(const float* const* pcm,int frames) noexcept {
        return admitPacket(pcm,frames)==PacketAdmission::Accepted;
    }
    void pull(float* left,float* right,int frames) noexcept {
        if(!left||!right||left==right||frames<=0)return;
        const auto state=state_.load(std::memory_order_acquire);
        // Freeze the readable frontier for this generation. A later
        // producer transition must not let this callback retire new PCM.
        const auto boundary=generationStart_.load(std::memory_order_acquire);
        const auto writeCeiling=bridge_.publishedWriteFrames();
        if((state&2u)||state!=state_.load(std::memory_order_acquire)){
            std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);return;}
        if(state!=observed_){bridge_.discardConsumerBefore(boundary);observed_=state;pendingGap_=false;
            lastObservedWrite_=boundary;noWriteFrames_=0.;}
        if(state&1u){
            float* output[]={left,right};
            // Grow only on confirmed catch-up after real starvation,
            // not on silence/pause or a mere receiver timing spike. Target
            // changes only before re-prime and are local to Browser.
            if(pendingGap_){
                const auto w=writeCeiling;
                const auto advance=w-starvationWrite_;
                // Catch-up need not arrive as one burst. Count only source
                // progress beyond nominal elapsed render demand, beginning
                // with the first recovered packet. A real pause followed by
                // normal cadence never earns three packets of credit.
                if(recoveryStarted_)
                    recoveryCredit_=std::max(0.,recoveryCredit_-frames*capturePerRender_);
                if(advance){
                    if(!recoveryStarted_)recoveryGapFrames_=noWriteFrames_;
                    recoveryStarted_=true;
                    recoveryCredit_+=static_cast<double>(advance);
                    starvationWrite_=w;
                }
                if(recoveryCredit_>=static_cast<double>(burstFrames_)){
                    const auto current=targetFrames_.load(std::memory_order_relaxed);
                    const auto needed=static_cast<std::uint64_t>(std::ceil((recoveryGapFrames_+
                        std::max(double(capturePeriod),frames*capturePerRender_)+2*device::AdaptiveClockBridge::taps)/
                        reserveStepFrames))*reserveStepFrames;
                    const auto next=std::min(maxReserveFrames,std::max(current+reserveStepFrames,needed));
                    if(bridge_.increaseUnprimedTarget(next))
                        targetFrames_.store(next,std::memory_order_relaxed);
                    pendingGap_=false;
                }
            }
            std::uint64_t snapshot=0;
            const bool starved=bridge_.pullWithReceipt(output,2,frames,&snapshot,writeCeiling);
            if(state==state_.load(std::memory_order_acquire)){
                if(snapshot==lastObservedWrite_)
                    noWriteFrames_=std::min<double>(maxReserveFrames,noWriteFrames_+frames*capturePerRender_);
                else {lastObservedWrite_=snapshot;noWriteFrames_=0.;}
                if(starved){pendingGap_=true;starvationWrite_=snapshot;recoveryCredit_=0.;recoveryStarted_=false;}
                else if(bridge_.consumerPrimed())pendingGap_=false;
                return;
            }
        }
        std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
    }
    double targetMs()const noexcept{return 1000.*targetFrames_.load(std::memory_order_relaxed)/captureRate;}
    device::AdaptiveClockBridge::Status status()const noexcept{return bridge_.status();}
    // Read by the worker/control diagnostic under its existing producer mutex.
    Continuity continuityStatus()const noexcept{return continuity_;}
private:
    static float finite(float v) noexcept {
        return (std::bit_cast<std::uint32_t>(v)&0x7f800000u)==0x7f800000u?0.f:v;
    }
    static float smooth(float t) noexcept {return t*t*(3.f-2.f*t);}
    // Non-render lifecycle events; each transition invalidates previous PCM.
    void transition(bool active)noexcept {
        haveTail_=false;tail_={};
        // Lifecycle and push share one serialized producer. While the
        // boundary is changing, render returns silence without touching the
        // read cursor. The acquire boundary + second state check prevents
        // observing an old epoch with a new cursor (or vice versa).
        const auto old=state_.load(std::memory_order_relaxed);
        state_.store((old&~std::uint64_t{3})|2u,std::memory_order_release);
        generationStart_.store(bridge_.publishedWriteFrames(),std::memory_order_release);
        state_.store(((old+4u)&~std::uint64_t{3})|std::uint64_t(active),std::memory_order_release);
    }
    device::AdaptiveClockBridge bridge_;
    std::array<std::array<float,maxConcealFrames>,2> gap_{};
    std::array<float,2> tail_{};
    Continuity continuity_{};
    bool haveTail_=false;
    std::atomic<std::uint64_t> state_{0}, generationStart_{0};
    std::uint64_t observed_=0;
    bool prepared_=false;
    std::atomic<std::uint64_t> targetFrames_{0};
    std::uint64_t starvationWrite_=0,burstFrames_=0;
    double recoveryCredit_=0.,capturePerRender_=1.,noWriteFrames_=0.,recoveryGapFrames_=0.;
    std::uint64_t lastObservedWrite_=0;
    bool pendingGap_=false,recoveryStarted_=false;
};
}


