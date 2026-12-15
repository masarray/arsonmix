// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <cstdint>

namespace armix::rt {
// The clock decision and the in-flight bit must change as one word. A
// publisher mutex alone excludes overlapping blocks, not alternating ones.
// This arbiter does not authorize any device, output, or standby worker.
class PrimaryRenderClock final {
    static constexpr std::uint64_t busy=1, standby=2, generationStep=4;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
public:
    class Lease final {
    public:
        explicit Lease(PrimaryRenderClock& clock) noexcept
            : clock_(clock), held_(clock.acquire(0)) {}
        Lease(PrimaryRenderClock& clock,std::uint64_t standbyTicket) noexcept
            : clock_(clock), held_(standbyTicket!=0&&clock.acquire(standbyTicket)) {}
        ~Lease(){if(held_)clock_.word_.fetch_and(~busy,std::memory_order_release);}
        Lease(const Lease&)=delete;
        Lease& operator=(const Lease&)=delete;
        explicit operator bool() const noexcept{return held_;}
    private:
        PrimaryRenderClock& clock_;
        bool held_;
    };

    // CONTROL only, after confirmed loss and no healthy alternative clock.
    // Zero means unchanged; callers must not start a worker on failure.
    std::uint64_t tryStandby() noexcept {
        auto old=word_.load(std::memory_order_acquire);
        if(old&(standby|busy))return 0;
        const auto next=(old+generationStep)|standby;
        return word_.compare_exchange_strong(old,next,std::memory_order_acq_rel,
                                             std::memory_order_relaxed)?next:0;
    }
    // CONTROL only: cancel the old worker/timer first, then switch once the
    // last block has exited. A stale ticket cannot revoke a newer episode.
    bool tryReturnToHardware(std::uint64_t ticket) noexcept {
        if((ticket&(standby|busy))!=standby)return false;
        return word_.compare_exchange_strong(ticket,ticket&~standby,
                                             std::memory_order_acq_rel,
                                             std::memory_order_relaxed);
    }
    bool hardwareInFlight() const noexcept {
        return (word_.load(std::memory_order_acquire)&(standby|busy))==busy;
    }

private:
    bool acquire(std::uint64_t ticket) noexcept {
        auto old=word_.load(std::memory_order_relaxed);
        if(ticket ? (old!=ticket||(ticket&(standby|busy))!=standby)
                  : (old&(standby|busy))!=0)return false;
        return word_.compare_exchange_strong(old,old|busy,std::memory_order_acquire,
                                             std::memory_order_relaxed);
    }
    std::atomic<std::uint64_t> word_{0};
};
}
