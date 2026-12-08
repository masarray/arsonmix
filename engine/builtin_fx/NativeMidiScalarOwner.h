// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>
#include "../midi/MidiRuntime.h"

namespace armix::builtin_fx {
// CONTROL only. One prepared packet in flight per native instance; every
// parameter retains its own latest intent and correlated terminal receipt.
// AUDIO never touches this object. It reads only the retained atomic fence
// in the existing trivially-copyable DSP mailbox packet.
struct MidiScalarSpec {
    std::string_view id,label;
    double low,high;
    bool logarithmic=false;
    int steps=0;
    double normalize(double v)const noexcept{
        v=std::clamp(v,low,high);
        return logarithmic?std::log(v/low)/std::log(high/low):(v-low)/(high-low);
    }
    double physical(double v)const noexcept{
        return logarithmic?low*std::pow(high/low,v):low+(high-low)*v;
    }
};
class NativeMidiScalarOwner {
public:
    explicit NativeMidiScalarOwner(size_t slots=40):slots_(slots){}
    virtual ~NativeMidiScalarOwner()=default;
    virtual std::optional<MidiScalarSpec> midiSpec(size_t)const noexcept=0;
    virtual size_t midiCount()const noexcept=0;
    virtual bool midiNativeReady()const noexcept=0;
    virtual bool midiNativeQuiescent()const noexcept=0;
    virtual double midiRaw(size_t)const noexcept=0;
    virtual void serviceMidiScalar()noexcept=0;
    bool midiPending()const noexcept{return flight_!=0;}
    std::optional<size_t> midiIndex(std::string_view id,bool toggle)const noexcept{
        for(size_t i=0;i<midiCount();++i)if(auto spec=midiSpec(i);spec&&spec->id==id&&(spec->steps==2)==toggle)return i;
        return {};
    }
    std::optional<armix::midi::Accepted> midiRead(size_t i)const noexcept{
        const auto epoch=midiBindingEpoch();
        if(i>=slots_.size()||!midiNativeReady()||(!midiPending()&&!midiNativeQuiescent())||epoch!=midiBindingEpoch())return {};
        const auto spec=midiSpec(i);if(!spec)return {};
        const auto raw=midiRaw(i);
        if(!std::isfinite(raw)||raw<spec->low-1e-5||raw>spec->high+1e-5)return {};
        const auto& slot=slots_[i];
        return armix::midi::Accepted{spec->normalize(raw),1,slot.pending,slot.settled,
            slot.desired,slot.settledValue,slot.ok,spec->steps};
    }
    bool queueMidiScalar(size_t i,double value,const std::shared_ptr<std::atomic<uint64_t>>& fence,uint64_t generation)noexcept{
        const auto epoch=midiBindingEpoch();
        if(i>=slots_.size()||!midiSpec(i)||!midiNativeReady()||!std::isfinite(value)||value<0||value>1||
           !fence||fence->load(std::memory_order_acquire)!=generation)return false;
        if(midiPending()){
            if(fence!=fence_||generation!=generation_)return false;
        }else{
            if(!midiNativeQuiescent()||epoch!=midiBindingEpoch()||!midiSpec(i))return false;
            fence_=fence;generation_=generation;
        }
        auto& slot=slots_[i];
        if(!slot.pending||slot.desired!=value){
            slot.desired=value;slot.pending=++serial_;
        }
        if(!flight_)pump();
        return slot.pending||slot.ok;
    }
protected:
    virtual uint64_t midiBindingEpoch()const noexcept{return 0;}
    // CONTROL only, after topology ACK, never during a MIDI flight.
    void resetMidiBindingSlot(size_t i)noexcept{if(i<slots_.size()&&!midiPending())slots_[i]={};}
    // Only after the device is stopped AND its old mailbox discarded.
    void abandonMidiScalarStopped()noexcept{
        flight_=0;
        for(size_t i=0;i<slots_.size();++i)if(slots_[i].pending)finish(i,false);
        fence_.reset();
    }
    virtual bool midiSubmit(size_t index,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept=0;
    // Called AFTER the native owner updates its accepted state, through
    // its existing completion consumer. GUI requests are never intercepted.
    bool settleMidiScalar(uint64_t request,bool applied)noexcept{
        if(!flight_||request!=flight_)return false;
        auto& slot=slots_[flightIndex_];
        const bool current=fence_&&fence_->load(std::memory_order_acquire)==generation_;
        if(slot.pending==flight_||!current||!applied)
            finish(flightIndex_,current&&applied&&slot.pending==flight_);
        flight_=0;
        pump();
        return true;
    }
private:
    struct Slot {double desired=0,settledValue=0;uint64_t pending=0,settled=0;bool ok=false;};
    std::vector<Slot> slots_; // fixed capacity established once at owner construction, CONTROL only
    std::shared_ptr<std::atomic<uint64_t>> fence_;
    uint64_t generation_=0,serial_=0,flight_=0;
    size_t flightIndex_=0,cursor_=0;
    void finish(size_t i,bool ok)noexcept{
        auto& slot=slots_[i];
        const auto spec=midiSpec(i);
        slot.settledValue=spec?spec->normalize(midiRaw(i)):0;
        slot.settled=slot.pending;slot.pending=0;slot.ok=ok;
    }
    void pump()noexcept{
        if(flight_)return;
        const auto count=std::min(midiCount(),slots_.size());
        const bool current=fence_&&fence_->load(std::memory_order_acquire)==generation_;
        for(size_t n=0;n<count;++n){
            const auto i=(cursor_+n)%count;
            auto& slot=slots_[i];if(!slot.pending)continue;
            const auto spec=midiSpec(i);
            if(!current||!spec||!midiNativeReady()){finish(i,false);continue;}
            const auto raw=spec->physical(slot.desired);
            if(std::abs(spec->normalize(midiRaw(i))-slot.desired)<1e-7){finish(i,true);continue;}
            if(midiSubmit(i,raw,slot.pending,fence_.get(),generation_)){
                flight_=slot.pending;flightIndex_=i;cursor_=(i+1)%count;return;
            }
            finish(i,false);
        }
        fence_.reset();
    }
};
} // namespace armix::builtin_fx
