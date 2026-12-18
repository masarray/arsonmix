// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <atomic>
#include <cstdint>

namespace armix::rt {
// One in-flight render (or quiescent CONTROL lease) across all clock roles.
// The hardware STOP proof and the associated standby ticket are generations
// of this same word, so a delayed CONTROL decision cannot steal a new device.
class PrimaryRenderClock final {
    static constexpr std::uint64_t busy=1, standby=2, stopped=4, softwareBusy=8, generationStep=16;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
public:
    enum class Role {hardware,quiescentControl};
    class Lease final {
    public:
        explicit Lease(PrimaryRenderClock& clock,Role role=Role::hardware) noexcept
            : clock_(clock), held_(clock.acquire(0,role)) {}
        Lease(PrimaryRenderClock& clock,std::uint64_t standbyTicket) noexcept
            : clock_(clock), held_(standbyTicket!=0&&clock.acquire(standbyTicket,Role::hardware)) {}
        ~Lease(){if(held_)clock_.word_.fetch_and(~(busy|softwareBusy),std::memory_order_release);}
        Lease(const Lease&)=delete;
        Lease& operator=(const Lease&)=delete;
        explicit operator bool() const noexcept{return held_;}
    private:
        PrimaryRenderClock& clock_;
        bool held_;
    };

    // Device lifecycle only. START revokes a standby ticket even if its last
    // block still owns the lease. It neither waits nor clears that lease.
    void hardwareStarting() noexcept {transition(0);}
    void hardwareStopped() noexcept {transition(stopped);}

    std::uint64_t stoppedProof() const noexcept {
        const auto w=word_.load(std::memory_order_acquire);
        return (w&(busy|standby|stopped))==stopped?w:0;
    }
    std::uint64_t tryStandby(std::uint64_t proof) noexcept {
        if((proof&(busy|standby|stopped))!=stopped)return 0;
        const auto next=(proof+generationStep)|standby;
        return word_.compare_exchange_strong(proof,next,std::memory_order_acq_rel,
                                             std::memory_order_relaxed)?next:0;
    }
    // CONTROL cancels this exact worker without waiting for its last block.
    // Preserve STOP proof, and never revoke a newer episode.
    void cancelStandby(std::uint64_t ticket) noexcept {
        if((ticket&(busy|standby|stopped))!=(standby|stopped))return;
        auto old=word_.load(std::memory_order_acquire);
        while((old&~(busy|softwareBusy))==ticket){
            const auto next=((old+generationStep)&~standby);
            if(word_.compare_exchange_weak(old,next,std::memory_order_acq_rel,
                                          std::memory_order_acquire))return;
        }
    }
    bool standbyCurrent(std::uint64_t ticket) const noexcept {
        return ticket&&(word_.load(std::memory_order_acquire)&~(busy|softwareBusy))==ticket;
    }
    bool hardwareInFlight() const noexcept {
        return (word_.load(std::memory_order_acquire)&(softwareBusy|busy))==busy;
    }

private:
    void transition(std::uint64_t role) noexcept {
        auto old=word_.load(std::memory_order_relaxed);
        while(!word_.compare_exchange_weak(old,((old&~(standby|stopped))+generationStep)|role,
                     std::memory_order_acq_rel,std::memory_order_relaxed)){}
    }
    bool acquire(std::uint64_t ticket,Role role) noexcept {
        auto old=word_.load(std::memory_order_relaxed);
        const auto excluded=role==Role::hardware?(busy|standby|stopped):(busy|standby);
        if(ticket ? (old!=ticket||(ticket&(stopped|standby|busy))!=(stopped|standby))
                  : (old&excluded)!=0)return false;
        return word_.compare_exchange_strong(old,old|busy|(ticket?softwareBusy:0),std::memory_order_acquire,
                                             std::memory_order_relaxed);
    }
    std::atomic<std::uint64_t> word_{0};
};
}
