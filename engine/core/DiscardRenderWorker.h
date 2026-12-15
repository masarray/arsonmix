// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DiscardClockCadence.h"
#include "PrimaryRenderClock.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>

namespace armix::rt {
// CONTROL owns the thread. Sleeping/waking/allocating occurs outside a render
// block; neither device START/STOP nor the device callback calls this owner.
class DiscardRenderWorker final {
    using Time=std::chrono::steady_clock;
    static_assert(Time::is_steady);
    static std::uint64_t nsec() noexcept{
        using namespace std::chrono;
        static const auto origin=Time::now();
        return static_cast<std::uint64_t>(duration_cast<nanoseconds>(Time::now()-origin).count());
    }
public:
    template<class Render>
    bool start(PrimaryRenderClock& clock,std::uint64_t ticket,unsigned rate,
               unsigned frames,Render render){
        static_assert(std::is_nothrow_invocable_r_v<bool,Render&,int>);
        reap();
        if(worker_.joinable()||!clock.standbyCurrent(ticket))return false;
        DiscardClockCadence cadence;
        if(!cadence.start(nsec(),rate,frames))return false;
        done_.store(false,std::memory_order_release);
        try{
            worker_=std::jthread([&,ticket,cadence,render=std::move(render)](std::stop_token stop) mutable noexcept {
                while(!stop.stop_requested()&&clock.standbyCurrent(ticket)){
                    auto now=nsec();
                    if(const auto count=cadence.take(now)){
                        PrimaryRenderClock::Lease lease(clock,ticket);
                        if(!lease||!render(static_cast<int>(count)))break;
                    }else{
                        using namespace std::chrono;
                        std::unique_lock lock(waitMutex_);
                        wait_.wait_for(lock,stop,nanoseconds(cadence.nextDeadline()-now),[] {return false;});
                    }
                }
                clock.cancelStandby(ticket);
                done_.store(true,std::memory_order_release);
            });
            return true;
        }catch(...){
            done_.store(true,std::memory_order_release);
            return false;
        }
    }
    bool running() const noexcept {return !done_.load(std::memory_order_acquire);}
    void reap(){if(worker_.joinable()&&!running())worker_.join();}
    void requestStop() noexcept {worker_.request_stop();}
    void stopAndJoin(){
        requestStop();
        if(worker_.joinable())worker_.join();
    }
    ~DiscardRenderWorker(){stopAndJoin();}
private:
    std::atomic<bool> done_{true};
    std::mutex waitMutex_;
    std::condition_variable_any wait_;
    std::jthread worker_;
};
}
