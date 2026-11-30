// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace armix::vst {
// Same-build x64 shared-memory ABI. Construct once in the parent before the
// worker maps it; never reset or recycle a mapping while a worker owns it.
// The host has exactly one RT caller; the worker has exactly one DSP caller.
// No pointers, handles, mutexes, allocations or waits cross the PCM boundary.
template<std::size_t MaxFrames>
struct RuntimeFxMailbox final {
    static_assert(MaxFrames>0 && MaxFrames<=8192);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    enum State : std::uint32_t { free, queued, processing, ready, failed };
    struct alignas(64) Slot final {
        std::atomic<std::uint32_t> state{free};
        std::uint32_t frames=0;
        std::uint64_t sequence=0;
        std::array<float,MaxFrames> left{},right{};
    };
    std::array<Slot,2> slots{};

    // Worker only. A hung DLL may retain this slot forever, but never owns
    // the parent PCM buffers. No exception crosses this process boundary.
    template<class Process>
    bool tryProcess(Process&& process) noexcept {
        for(auto& slot:slots) {
            auto expected=static_cast<std::uint32_t>(queued);
            if(!slot.state.compare_exchange_strong(expected,processing,
                    std::memory_order_acquire,std::memory_order_relaxed))continue;
            bool ok=slot.frames>0 && slot.frames<=MaxFrames && slot.sequence!=0;
            if(ok)try {process(slot.left.data(),slot.right.data(),slot.frames);}
            catch(...) {ok=false;}
            slot.state.store(ok?ready:failed,std::memory_order_release);
            return true;
        }
        return false;
    }
};

// Parent-only adapter; one fixed quantum of transport latency. Its prepared
// dry history is private to the parent, not trusted to the worker. Only the
// previous block's exact receipt may reach output. Late/missing/failed work
// never blocks the graph. Fallback is a prepared operator/host policy, not
// automatic permission to bypass a generator, gate or safety processor.
template<std::size_t MaxFrames>
class RuntimeFxHost final {
public:
    using Mailbox=RuntimeFxMailbox<MaxFrames>;
    enum class Fallback { silence, alignedDry };
    enum class Result { priming, wet, fallback, reprepareRequired };
    struct Receipt {Result result;bool submitted;};
    RuntimeFxHost(Mailbox& mailbox,std::uint32_t frames,Fallback fallback) noexcept
        : mailbox_(mailbox),frames_(frames),fallback_(fallback),
          invalid_(frames==0||frames>MaxFrames) {}
    RuntimeFxHost(const RuntimeFxHost&)=delete;
    RuntimeFxHost& operator=(const RuntimeFxHost&)=delete;
    std::uint32_t latencySamples() const noexcept {return frames_;}
    Receipt render(float* left,float* right,std::uint32_t frames) noexcept {
        if(invalid_||frames!=frames_||sequence_==std::numeric_limits<std::uint64_t>::max()) {
            invalid_=true;
            std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);
            return {Result::reprepareRequired,false};
        }
        const auto current=sequence_&1u;
        const auto previous=current^1u;
        std::copy_n(left,frames,dry_[current][0].data());
        std::copy_n(right,frames,dry_[current][1].data());
        bool wet=false;
        // Only this host changes READY/FAILED to FREE. A worker retains
        // exclusive access until it publishes completion. Cancel queued
        // work from old blocks with CAS; never steal a running slot.
        for(auto& slot:mailbox_.slots) {
            const auto state=slot.state.load(std::memory_order_acquire);
            if(state==Mailbox::ready||state==Mailbox::failed) {
                if(!wet&&state==Mailbox::ready&&sequence_>1&&
                    slot.sequence==sequence_-1&&slot.frames==frames) {
                    std::copy_n(slot.left.data(),frames,left);
                    std::copy_n(slot.right.data(),frames,right);
                    wet=true;
                }
                slot.state.store(Mailbox::free,std::memory_order_release);
            }else if(state==Mailbox::queued) {
                auto expected=static_cast<std::uint32_t>(Mailbox::queued);
                (void)slot.state.compare_exchange_strong(expected,Mailbox::free,
                    std::memory_order_acq_rel,std::memory_order_relaxed);
            }
        }
        bool submitted=false;
        for(auto& slot:mailbox_.slots) {
            if(slot.state.load(std::memory_order_acquire)!=Mailbox::free)continue;
            slot.frames=frames;slot.sequence=sequence_;
            std::copy_n(dry_[current][0].data(),frames,slot.left.data());
            std::copy_n(dry_[current][1].data(),frames,slot.right.data());
            slot.state.store(Mailbox::queued,std::memory_order_release);
            submitted=true;break;
        }
        const bool priming=sequence_==1;
        if(!wet) {
            if(!priming&&fallback_==Fallback::alignedDry) {
                std::copy_n(dry_[previous][0].data(),frames,left);
                std::copy_n(dry_[previous][1].data(),frames,right);
            }else {std::fill_n(left,frames,0.f);std::fill_n(right,frames,0.f);}
        }
        ++sequence_;
        return {priming?Result::priming:wet?Result::wet:Result::fallback,submitted};
    }
private:
    Mailbox& mailbox_;
    const std::uint32_t frames_;
    const Fallback fallback_;
    bool invalid_;
    std::uint64_t sequence_=1;
    std::array<std::array<std::array<float,MaxFrames>,2>,2> dry_{};
};
} // namespace armix::vst
