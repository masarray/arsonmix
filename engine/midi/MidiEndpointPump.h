// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiLearnCoordinator.h"
#include <chrono>
#include <memory>
namespace armix::midi {
// One immutable identity per opened endpoint. Callback keeps its own
// lifetime lease; control owns only a shared inbox, never a driver handle.
// No allocation, locks, callback scheduling, arbitrary SysEx copy or
// mixer calls on the callback path.
class EndpointInbox final {
    static_assert(std::atomic<uint64_t>::is_always_lock_free,
                  "Native MIDI inbox requires lock-free 64-bit counters");
    Ingress<4096> ingress_;
    const uint64_t binding_,generation_;
    std::atomic<uint64_t> sequence_{0};
    std::atomic<bool> accepting_{true},poisoned_{false};
    std::atomic_flag producer_=ATOMIC_FLAG_INIT;
public:
    EndpointInbox(uint64_t binding,uint64_t generation)noexcept
      :binding_(binding),generation_(generation){
        if(!binding||!generation)accepting_.store(false,std::memory_order_relaxed);
    }
    uint64_t binding()const noexcept{return binding_;}
    uint64_t generation()const noexcept{return generation_;}
    uint64_t watermark()const noexcept{return sequence_.load(std::memory_order_acquire);}
    bool poisoned()const noexcept{return poisoned_.load(std::memory_order_acquire);}
    bool ready()const noexcept{return accepting_.load(std::memory_order_acquire)&&!poisoned();}
    void closeAdmission()noexcept{accepting_.store(false,std::memory_order_release);}
    void poison()noexcept{poisoned_.store(true,std::memory_order_release);}
    // Return false on unsupported/closed/overload. Overflow or concurrent
    // producer contention poisons this generation; no guessed lost edges.
    // Sequence allocation and queue publication share one producer gate,
    // so competing callback invocations cannot invert event ordering.
    bool capture(const uint8_t* bytes,int size)noexcept{
        if(!bytes||size!=3||!ready())return false;
        const auto kind=bytes[0]&0xf0;
        if((kind!=0xb0&&kind!=0x90&&kind!=0x80&&kind!=0xe0)||bytes[1]>127||bytes[2]>127||
           (kind==0xb0&&bytes[1]>=120))return false;
        if(producer_.test_and_set(std::memory_order_acquire)){
            poisoned_.store(true,std::memory_order_release);return false;
        }
        bool ok=false;
        const auto last=sequence_.load(std::memory_order_relaxed);
        if(ready()&&last!=UINT64_MAX){
            sequence_.store(last+1,std::memory_order_release);
            ok=ingress_.push({binding_,generation_,last+1,bytes[0],bytes[1],bytes[2]});
        }
        if(!ok&&accepting_.load(std::memory_order_relaxed))poisoned_.store(true,std::memory_order_release);
        producer_.clear(std::memory_order_release);return ok;
    }
    std::optional<Packet> pop()noexcept{return ready()?ingress_.pop():std::nullopt;}
};

// One control owner. Fair round-robin across ready endpoints, bounded event
// count and time slice; check generation loss before final scalar flush.
// Port operations are required to be bounded/cheap; a blocking native
// dispatcher would violate the host integration contract.
template<class P,class=void>struct HasSurfacePacket:std::false_type{};
template<class P>struct HasSurfacePacket<P,std::void_t<decltype(std::declval<P&>().surfacePacket(std::declval<const Packet&>(),uint64_t{}))>>:std::true_type{};
class EndpointPump final {
    std::array<std::shared_ptr<EndpointInbox>,16> ports_{};
    size_t cursor_=0;
    LearnCoordinator& coordinator_;
    size_t fenceBad()noexcept{
        size_t count=0;
        for(auto& p:ports_)if(p&&!p->ready()){
            p->closeAdmission();(void)coordinator_.detach(p->binding(),p->generation());
            p.reset();++count;
        }
        return count;
    }
public:
    explicit EndpointPump(LearnCoordinator& c)noexcept:coordinator_(c){}
    struct Drain {size_t events=0,fenced=0;};
    bool active()const noexcept{
        return std::any_of(ports_.begin(),ports_.end(),[](const auto& p){return bool(p);});
    }
    bool attach(std::shared_ptr<EndpointInbox> inbox)noexcept{
        if(!inbox||!inbox->ready())return false;
        auto it=std::find_if(ports_.begin(),ports_.end(),[&](const auto& p){
            return p&&p->binding()==inbox->binding();});
        if(it==ports_.end())it=std::find(ports_.begin(),ports_.end(),nullptr);
        if(it==ports_.end()||!coordinator_.attach(inbox->binding(),inbox->generation()))return false;
        if(*it)(*it)->closeAdmission();
        *it=std::move(inbox);return true;
    }
    bool detach(uint64_t binding,uint64_t generation)noexcept{
        for(auto& p:ports_)if(p&&p->binding()==binding&&p->generation()==generation){
            p->closeAdmission();(void)coordinator_.detach(binding,generation);p.reset();return true;
        }
        return false;
    }
    std::vector<LearnCoordinator::Fence> watermarks()const{
        std::vector<LearnCoordinator::Fence> result;result.reserve(16);
        for(const auto& p:ports_)if(p&&p->ready())
            result.push_back({p->binding(),p->generation(),p->watermark()});
        return result;
    }
    Drain discard(uint64_t monotonicMs) {
        Drain result;coordinator_.tick(monotonicMs);
        coordinator_.fenceQueued(watermarks());
        result.fenced=fenceBad();
        // Drain without interpreting old gestures during an unavailable
        // mixer epoch. Keep a healthy connected MIDI device open.
        size_t empty=0;
        while(result.events<256&&empty<ports_.size()){
            auto& p=ports_[cursor_];cursor_=(cursor_+1)%ports_.size();
            if(p&&p->pop()){++result.events;empty=0;}else ++empty;
        }
        result.fenced+=fenceBad();return result;
    }
    template<class Port> Drain drain(uint64_t context,uint64_t monotonicMs,Port& port,
                                     size_t maxEvents=256,
                                     std::chrono::microseconds budget=std::chrono::microseconds{1000},int feedbackChannel=-1){
        Drain result;coordinator_.tick(monotonicMs);
        if(!active())return result;
        result.fenced=fenceBad();
        const auto start=std::chrono::steady_clock::now();
        size_t empty=0;maxEvents=std::min(maxEvents,size_t{256});
        while(result.events<maxEvents&&empty<ports_.size()&&
              std::chrono::steady_clock::now()-start<budget){
            auto& p=ports_[cursor_];cursor_=(cursor_+1)%ports_.size();
            auto packet=p?p->pop():std::nullopt;
            if(!packet){++empty;continue;}
            empty=0;++result.events;
            if(!p->ready())continue;
            if constexpr(HasSurfacePacket<Port>::value)if(port.surfacePacket(*packet,monotonicMs))continue;
            // Explicit feedback-only channel is not a performance or Learn
            // input. No echo can mutate a target through this channel.
            if(feedbackChannel>=0&&int(packet->status&15)==feedbackChannel)continue;
            if(auto event=decode(*packet))
                (void)coordinator_.receive(*event,context,monotonicMs,port);
        }
        result.fenced+=fenceBad();
        // Completion flush is bounded by this drain's admitted event count
        // (and the core's fixed mapping ceiling). Never wait for driver I/O.
        coordinator_.flush(port);return result;
    }
};
} // namespace armix::midi
