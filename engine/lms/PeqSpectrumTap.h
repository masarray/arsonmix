// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AfsAnalysis.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <new>
namespace armix::lms::afs {
// One selected display window; consumed on the existing AFS worker, never
// the audio callback. 0=off, 1=input PEQ post, 2..257=output physical pin.
template<template<class,std::size_t> class Queue>
class PeqSpectrumTap final {
public:
    using Clock=std::chrono::steady_clock;
    struct Snapshot {Analysis::Spectrum values{};std::uint64_t intent{},continuity{},sequence{};Clock::time_point received{};};
    static constexpr unsigned code(std::uint64_t v)noexcept{return unsigned(v&511u);}
private:
    struct Window {std::array<float,Analysis::size> l{},r{};std::uint64_t intent{},continuity{};bool stereo=false;};
    Queue<Window,3> queue_;
    Window building_{};
    std::atomic<std::uint64_t> requested_{0},continuity_{1};
    std::atomic<bool> active_{false};
    std::uint64_t audioIntent_=0;
    std::size_t fill_=0,skip_=0,spacing_;
    mutable std::mutex mutex_;
    Snapshot latest_{};
public:
    explicit PeqSpectrumTap(double rate)noexcept:spacing_(std::max(Analysis::size,std::size_t(rate/12.))){}
    std::uint64_t intent()const noexcept{return requested_.load(std::memory_order_acquire);}
    void request(unsigned c,bool invalidate=false)noexcept{
        const auto v=requested_.load(std::memory_order_relaxed);
        if(c<=257&&(code(v)!=c||(invalidate&&c)))requested_.store(((v&~511ULL)+512)|c,std::memory_order_release);
    }
    void gap()noexcept{
        if(active_.exchange(false,std::memory_order_acq_rel)){fill_=skip_=0;continuity_.fetch_add(1,std::memory_order_release);}
    }
    void capture(std::uint64_t key,const float* l,const float* r,int n)noexcept{
        if(!code(key)||key!=intent()||!l||n<=0){gap();return;}
        if(key!=audioIntent_){audioIntent_=key;fill_=skip_=0;}
        active_.store(true,std::memory_order_release);
        std::size_t offset=0,total=std::size_t(n);
        while(offset<total){
            if(skip_){const auto take=std::min(skip_,total-offset);skip_-=take;offset+=take;continue;}
            const auto take=std::min(Analysis::size-fill_,total-offset);
            std::copy_n(l+offset,take,building_.l.data()+fill_);
            if(r)std::copy_n(r+offset,take,building_.r.data()+fill_);
            fill_+=take;offset+=take;
            if(fill_==Analysis::size){
                building_.intent=key;building_.continuity=continuity_.load(std::memory_order_relaxed);building_.stereo=r!=nullptr;
                queue_.push(building_);fill_=0;skip_=spacing_-Analysis::size;
            }
        }
    }
    bool consume(std::unique_ptr<Analysis>& analyzer,double rate)noexcept{
        if(!queue_.ready())return false;
        Window p;if(!queue_.pop(p))return false;
        if(p.intent!=intent()||p.continuity!=continuity_.load(std::memory_order_acquire)||!active_.load(std::memory_order_acquire))return true;
        if(!analyzer){analyzer.reset(new(std::nothrow) Analysis);if(!analyzer)return true;analyzer->reset(rate);}
        auto values=analyzer->displayWindow(p.l,p.stereo?&p.r:nullptr);
        if(p.intent==intent()&&p.continuity==continuity_.load(std::memory_order_acquire)&&active_.load(std::memory_order_acquire)){
            std::lock_guard lock(mutex_);latest_={values,p.intent,p.continuity,latest_.sequence+1,Clock::now()};
        }return true;
    }
    std::optional<Snapshot> read()const{
        std::lock_guard lock(mutex_);
        if(!latest_.sequence||latest_.intent!=intent()||latest_.continuity!=continuity_.load(std::memory_order_acquire)||!active_.load(std::memory_order_acquire))return {};
        return latest_;
    }
};
}
