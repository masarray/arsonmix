// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MasterAnalysisQueue.h"
#include "NativeProgramLoudness.h"
#include <chrono>
#include <mutex>

namespace armix::dsp {
// One bounded insert-analysis admission per direct renderer. MAIN still has
// its own existing priority queue. Stable lifetime is owned by the engine;
// control/editor may retain a shared reference, never the render callback.
// Single CONTROL producer of selection/reset/device epochs, single DIRECT
// audio producer of PCM, single existing MAIN analysis worker consumer.
class NativeInsertAnalysisSlot final {
public:
    using Clock=std::chrono::steady_clock;
    enum class State { unavailable,warming,measured,stale,gap };
    struct Reading : NativeProgramLoudness::Reading {
        State state=State::unavailable;
        std::uint64_t droppedFrames=0;
        unsigned pendingBlocks=0;
    };
    static constexpr unsigned capacity=64;
    static_assert(std::atomic<const void*>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free&&std::atomic<unsigned>::is_always_lock_free);
    // CONTROL only; never replace a different admitted/pinned stream.
    bool claim(const void* owner) noexcept {
        if(!owner||!workerAvailable_.load(std::memory_order_acquire))return false;
        const auto old=owner_.load(std::memory_order_relaxed);
        if(old==owner)return true;
        if(old)return false;
        beginChange();owner_.store(owner,std::memory_order_relaxed);endChange();return true;
    }
    void release(const void* owner) noexcept {
        if(!owner||owner_.load(std::memory_order_relaxed)!=owner)return;
        beginChange();owner_.store(nullptr,std::memory_order_relaxed);endChange();
    }
    bool reset(const void* owner) noexcept {
        if(!owner||owner_.load(std::memory_order_relaxed)!=owner)return false;
        beginChange();endChange();return true;
    }
    void prepare(double rate) noexcept {
        const unsigned supported=(rate==44100||rate==48000||rate==88200||rate==96000||rate==176400||rate==192000)?static_cast<unsigned>(rate):0;
        beginChange();rate_.store(supported,std::memory_order_relaxed);endChange();
    }
    bool active() const noexcept {return owner_.load(std::memory_order_acquire)!=nullptr&&rate_.load(std::memory_order_relaxed)!=0;}
    void setWorkerAvailable(bool b) noexcept {workerAvailable_.store(b,std::memory_order_release);}
    // DIRECT AUDIO only, no queue allocation, no locks, no ownership changes.
    void publish(const void* owner,const float* l,const float* r,int n) noexcept {
        const auto e=epoch_.load(std::memory_order_acquire);
        if(!owner||n<=0||!l||!r||(e&1)||owner_.load(std::memory_order_relaxed)!=owner||
           rate_.load(std::memory_order_relaxed)==0||e!=epoch_.load(std::memory_order_acquire)||
           !workerAvailable_.load(std::memory_order_relaxed))return;
        beginProducerEpoch(e);
        for(int offset=0;offset<n;){
            const int count=std::min(256,n-offset);
            const float* pcm[]{l+offset,r+offset};
            if(!queue_.push(e,pcm,2,count,position_+static_cast<unsigned>(offset))){
                dropped_.fetch_add(static_cast<std::uint64_t>(n-offset),std::memory_order_relaxed);
                markGap(e,position_+static_cast<unsigned>(n));break;
            }
            offset+=count;
        }
        position_+=static_cast<unsigned>(n);
    }
    // AUDIO: bypass is a discontinuity in the measured insert scope.
    // No synthetic silent PCM; force next packet to carry a position gap.
    void discontinuity(const void* owner) noexcept {
        const auto e=epoch_.load(std::memory_order_acquire);
        if(!owner||(e&1)||owner_.load(std::memory_order_relaxed)!=owner||e!=epoch_.load(std::memory_order_acquire))return;
        beginProducerEpoch(e);++position_;markGap(e,position_);
    }
    // WORKER only; fixed bounded service, no extra worker or scheduler.
    bool service(Clock::time_point now) noexcept {
        const auto e=epoch_.load(std::memory_order_acquire);
        if(!(e&1))activate(e);
        for(unsigned i=0;i<32;++i) {
            if(!queue_.consume([&](const auto& b) noexcept {
                const auto live=epoch_.load(std::memory_order_acquire);
                if(b.generation!=live||(live&1))return;
                activate(live);
                if(currentEpoch_!=live)return;
                (void)meter_.process(b.pcm[0].data(),b.pcm[1].data(),static_cast<unsigned>(b.frames),b.firstFrame);
                processedUntil_=b.firstFrame+static_cast<unsigned>(b.frames);
                dirty_=true;lastProcessed_=Clock::now();
            }))break;
        }
        if(dirty_&&now-lastPublish_>=std::chrono::milliseconds(25)){
            const auto v=meter_.read();
            std::lock_guard<std::mutex> guard(snapshotMutex_);
            snapshot_=v;snapshotEpoch_=currentEpoch_;snapshotUntil_=processedUntil_;snapshotAt_=lastProcessed_;
            lastPublish_=now;dirty_=false;
        }
        return queue_.pending()!=0;
    }
    // CONTROL readback; stale and gap are explicit, not fabricated zeros.
    Reading read(const void* owner) const {
        Reading out;
        const auto e=epoch_.load(std::memory_order_acquire);
        if((e&1)||owner_.load(std::memory_order_relaxed)!=owner||
           !workerAvailable_.load(std::memory_order_acquire)||rate_.load(std::memory_order_relaxed)==0)return out;
        out.pendingBlocks=queue_.pending();out.droppedFrames=dropped_.load(std::memory_order_relaxed);
        std::lock_guard<std::mutex> guard(snapshotMutex_);
        if(e!=epoch_.load(std::memory_order_acquire))return {};
        if(gapEpoch_.load(std::memory_order_acquire)==e&&snapshotUntil_<gapUntil_.load(std::memory_order_acquire)){
            out.state=State::gap;return out;
        }
        if(snapshotEpoch_!=e||!snapshot_.frames){out.state=State::warming;return out;}
        if(Clock::now()-snapshotAt_>std::chrono::milliseconds(250)){out.state=State::stale;return out;}
        static_cast<NativeProgramLoudness::Reading&>(out)=snapshot_;out.state=State::measured;return out;
    }
private:
    void beginChange() noexcept {epoch_.fetch_add(1,std::memory_order_acq_rel);}
    void endChange() noexcept {epoch_.fetch_add(1,std::memory_order_release);}
    void beginProducerEpoch(std::uint64_t e) noexcept {if(producerEpoch_!=e){producerEpoch_=e;position_=0;}}
    void markGap(std::uint64_t e,std::uint64_t until) noexcept {
        gapUntil_.store(until,std::memory_order_release);gapEpoch_.store(e,std::memory_order_release);
    }
    void activate(std::uint64_t e) noexcept {
        if(e==currentEpoch_)return;
        const auto rate=rate_.load(std::memory_order_relaxed);
        if(e!=epoch_.load(std::memory_order_acquire))return;
        currentEpoch_=e;processedUntil_=0;dirty_=false;
        meter_.prepare(rate,2,e/2);
        std::lock_guard<std::mutex> guard(snapshotMutex_);
        snapshot_={};snapshotEpoch_=e;snapshotUntil_=0;
    }
    MasterAnalysisQueue<capacity,256> queue_{};
    NativeProgramLoudness meter_{};
    std::atomic<const void*> owner_{nullptr};
    std::atomic<unsigned> rate_{0};
    std::atomic<std::uint64_t> epoch_{2},gapEpoch_{0},gapUntil_{0},dropped_{0};
    std::atomic<bool> workerAvailable_{false};
    std::uint64_t producerEpoch_=0,position_=0; // AUDIO only
    std::uint64_t currentEpoch_=0,processedUntil_=0; // WORKER only
    bool dirty_=false;
    Clock::time_point lastPublish_{},lastProcessed_{};
    mutable std::mutex snapshotMutex_;
    NativeProgramLoudness::Reading snapshot_{};
    std::uint64_t snapshotEpoch_=0,snapshotUntil_=0;
    Clock::time_point snapshotAt_{};
};
// Exactly one scope on the existing DIRECT mixer render. No per-instance
// pointer lifetime or worker handoff in the callback. No independent-clock
// support until the host supplies a proven single-producer scope.
class NativeInsertAnalysisScope final {
public:
    explicit NativeInsertAnalysisScope(NativeInsertAnalysisSlot* slot) noexcept : previous_(current_){current_=slot;}
    ~NativeInsertAnalysisScope(){current_=previous_;}
    NativeInsertAnalysisScope(const NativeInsertAnalysisScope&)=delete;
    NativeInsertAnalysisScope& operator=(const NativeInsertAnalysisScope&)=delete;
    static void publish(const void* owner,const float* l,const float* r,int frames) noexcept {
        if(current_)current_->publish(owner,l,r,frames);
    }
    static void discontinuity(const void* owner) noexcept {if(current_)current_->discontinuity(owner);}
private:
    NativeInsertAnalysisSlot* previous_;
    inline static thread_local NativeInsertAnalysisSlot* current_=nullptr;
};
} // namespace armix::dsp
