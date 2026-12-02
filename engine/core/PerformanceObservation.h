// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
namespace armix::rt {
// One CONTROL-owned observation generation; one AUDIO writer per lease.
// No clock, allocation, lock or percentile computation on AUDIO.
class PerformanceObservation final {
public:
    static constexpr std::array<std::uint64_t,49> ceilingsUs{
        1,2,3,4,5,6,8,10,12,16,20,25,32,40,50,64,80,100,125,160,
        200,250,320,400,500,640,800,1000,1250,1600,2000,2500,3200,4000,
        5000,6400,8000,10000,12500,16000,20000,25000,32000,40000,
        50000,64000,80000,100000,125000};
    static constexpr auto bins=ceilingsUs.size()+1;
    struct Snapshot {
        bool coherent=false;
        std::uint64_t calls=0,totalNs=0,budgetNs=0,peakNs=0,over=0,p95Ns=0,p99Ns=0,frames=0;
    };
    static std::uint64_t active() noexcept {return active_.load(std::memory_order_seq_cst);}
    // One native render owner; latch epoch once per callback. Stop prevents new
    // admission; CONTROL polls admitted callback completion without waiting on AUDIO.
    class CallbackScope final {
    public:
        explicit CallbackScope(bool eligible,std::uint64_t frames) noexcept {
            scoped_=true;callbackFrames_=frames;
            if(eligible){
                const auto t=active();
                if(t){
                    inFlight_.store(t,std::memory_order_seq_cst);
                    if(active()==t)callbackToken_=t;
                    else inFlight_.store(0,std::memory_order_seq_cst);
                }
            }
        }
        ~CallbackScope() noexcept {
            if(callbackToken_){
                if(!complete_)incomplete_.store(callbackToken_,std::memory_order_release);
                inFlight_.store(0,std::memory_order_seq_cst);
            }
            callbackToken_=0;callbackFrames_=0;scoped_=false;
        }
        CallbackScope(const CallbackScope&)=delete;
        CallbackScope& operator=(const CallbackScope&)=delete;
        void complete() noexcept {complete_=true;}
    private:bool complete_=false;
    };
    static std::uint64_t current() noexcept {return scoped_?callbackToken_:active();}
    static std::uint64_t currentFrames() noexcept {return callbackFrames_;}
    static bool busy(std::uint64_t t) noexcept {return t&&inFlight_.load(std::memory_order_seq_cst)==t;}
    static bool quiescent() noexcept {return !active()&&!inFlight_.load(std::memory_order_seq_cst);}
    static bool incomplete(std::uint64_t t) noexcept {return t&&incomplete_.load(std::memory_order_acquire)==t;}
    static std::uint64_t begin() noexcept {
        if(active()||inFlight_.load(std::memory_order_seq_cst)||next_==std::numeric_limits<std::uint64_t>::max())return 0;
        const auto t=++next_;active_.store(t,std::memory_order_seq_cst);return t;
    }
    static void stop(std::uint64_t t) noexcept {
        if(t)active_.compare_exchange_strong(t,0,std::memory_order_seq_cst);
    }
    void observe(std::uint64_t t,std::uint64_t ns,std::uint64_t budgetNs,std::uint64_t frames=0) noexcept {
        if(!t||!budgetNs||t!=current())return;
        version_.fetch_add(1,std::memory_order_acq_rel);
        if(t!=generation_.load(std::memory_order_relaxed)){
            for(auto& n:hist_)n.store(0,std::memory_order_relaxed);
            calls_.store(0,std::memory_order_relaxed);total_.store(0,std::memory_order_relaxed);
            budget_.store(0,std::memory_order_relaxed);peak_.store(0,std::memory_order_relaxed);
            over_.store(0,std::memory_order_relaxed);frames_.store(0,std::memory_order_relaxed);generation_.store(t,std::memory_order_relaxed);
        }
        const auto us=ns/1000+(ns%1000!=0);
        const auto bin=static_cast<std::size_t>(std::lower_bound(ceilingsUs.begin(),ceilingsUs.end(),us)-ceilingsUs.begin());
        hist_[bin].store(hist_[bin].load(std::memory_order_relaxed)+1,std::memory_order_relaxed);
        calls_.store(calls_.load(std::memory_order_relaxed)+1,std::memory_order_relaxed);
        total_.store(add(total_.load(std::memory_order_relaxed),ns),std::memory_order_relaxed);
        frames_.store(add(frames_.load(std::memory_order_relaxed),frames),std::memory_order_relaxed);
        budget_.store(add(budget_.load(std::memory_order_relaxed),budgetNs),std::memory_order_relaxed);
        if(ns>peak_.load(std::memory_order_relaxed))peak_.store(ns,std::memory_order_relaxed);
        if(ns>budgetNs)over_.store(over_.load(std::memory_order_relaxed)+1,std::memory_order_relaxed);
        version_.fetch_add(1,std::memory_order_release);
    }
    Snapshot snapshot(std::uint64_t t) const noexcept {
        if(!t)return {};
        for(int retry=0;retry<4;++retry){
            const auto first=version_.load(std::memory_order_acquire);
            if(first&1)continue;
            if(generation_.load(std::memory_order_relaxed)!=t)return {};
            Snapshot s;
            s.calls=calls_.load(std::memory_order_relaxed);s.totalNs=total_.load(std::memory_order_relaxed);
            s.budgetNs=budget_.load(std::memory_order_relaxed);s.peakNs=peak_.load(std::memory_order_relaxed);
            s.over=over_.load(std::memory_order_relaxed);s.frames=frames_.load(std::memory_order_relaxed);
            std::array<std::uint64_t,bins> histogram{};
            for(std::size_t i=0;i<bins;++i)histogram[i]=hist_[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if(first!=version_.load(std::memory_order_acquire))continue;
            s.coherent=true;
            const auto percentile=[&](unsigned pct){
                const auto rank=s.calls/100*pct+(s.calls%100*pct+99)/100;
                std::uint64_t cumulative=0;
                for(std::size_t i=0;i<bins;++i){
                    cumulative+=histogram[i];
                    if(cumulative>=rank)return i<ceilingsUs.size()?std::min(s.peakNs,ceilingsUs[i]*1000):s.peakNs;
                }
                return s.peakNs;
            };
            if(s.calls){s.p95Ns=percentile(95);s.p99Ns=percentile(99);}
            return s;
        }
        return {}; // contested reads are unavailable, not zero.
    }
private:
    static std::uint64_t add(std::uint64_t a,std::uint64_t b) noexcept {
        return b>std::numeric_limits<std::uint64_t>::max()-a?std::numeric_limits<std::uint64_t>::max():a+b;
    }
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    inline static std::atomic<std::uint64_t> active_{0},inFlight_{0},incomplete_{0};
    inline static thread_local bool scoped_=false;
    inline static thread_local std::uint64_t callbackToken_=0,callbackFrames_=0;
    inline static std::uint64_t next_=0;
    std::atomic<std::uint64_t> version_{0},generation_{0},calls_{0},total_{0},budget_{0},peak_{0},over_{0},frames_{0};
    std::array<std::atomic<std::uint64_t>,bins> hist_{};
};
} // namespace armix::rt
