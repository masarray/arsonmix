// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace armix::rt {
// Single standby-render writer, CONTROL reader; never physical PCM proof.
// An unstable read merely drops an optional presentation frame.
class StandbyMeterMailbox final {
public:
    static constexpr std::size_t capacity=128;
    struct Frame final {
        std::uint64_t ticket=0,epoch=0,revision=0;
        std::size_t count=0;
        std::array<float,capacity> left{},right{};
    };
    void publish(const Frame& frame) noexcept {
        if(!frame.ticket||!frame.epoch||!frame.revision||!frame.count||frame.count>capacity)return;
        sequence_.fetch_add(1,std::memory_order_acq_rel);
        ticket_.store(frame.ticket,std::memory_order_relaxed);
        epoch_.store(frame.epoch,std::memory_order_relaxed);
        revision_.store(frame.revision,std::memory_order_relaxed);
        count_.store(frame.count,std::memory_order_relaxed);
        for(std::size_t i=0;i<frame.count;++i){
            left_[i].store(frame.left[i],std::memory_order_relaxed);
            right_[i].store(frame.right[i],std::memory_order_relaxed);
        }
        sequence_.fetch_add(1,std::memory_order_release);
    }
    bool read(std::uint64_t ticket,Frame& out) const noexcept {
        if(!ticket)return false;
        const auto sequence=sequence_.load(std::memory_order_acquire);
        if(!sequence||(sequence&1)||ticket_.load(std::memory_order_relaxed)!=ticket)return false;
        Frame frame{};
        frame.ticket=ticket;
        frame.epoch=epoch_.load(std::memory_order_relaxed);
        frame.revision=revision_.load(std::memory_order_relaxed);
        frame.count=count_.load(std::memory_order_relaxed);
        if(!frame.count||frame.count>capacity)return false;
        for(std::size_t i=0;i<frame.count;++i){
            frame.left[i]=left_[i].load(std::memory_order_relaxed);
            frame.right[i]=right_[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if(sequence!=sequence_.load(std::memory_order_relaxed))return false;
        out=frame;
        return true;
    }
private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free&&
                  std::atomic<std::size_t>::is_always_lock_free&&
                  std::atomic<float>::is_always_lock_free);
    std::atomic<std::uint64_t> sequence_{0},ticket_{0},epoch_{0},revision_{0};
    std::atomic<std::size_t> count_{0};
    std::array<std::atomic<float>,capacity> left_{},right_{};
};
} // namespace armix::rt
