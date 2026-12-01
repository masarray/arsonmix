// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiControlCore.h"
#include <tuple>
#include <utility>
namespace armix::midi {
// Control-owner runtime. The target port MUST provide cheap readback, never
// build the entire mixer snapshot for each event. apply() is synchronous
// admission/readback at the existing native control owner; no PCM API here.
// Async operations expose a separate queued intent and correlated receipt.
// value is always actual accepted readback.
struct Accepted {
    double value=0;
    uint64_t revision=0;
    uint64_t pendingTicket=0,settledTicket=0;
    double pendingValue=0,settledValue=0;
    bool settledOk=false;
    int steps=0;
};
inline bool valid(Accepted a) noexcept {
    return a.revision&&std::isfinite(a.value)&&a.value>=0&&a.value<=1&&(!a.pendingTicket||(std::isfinite(a.pendingValue)&&a.pendingValue>=0&&a.pendingValue<=1));
}
struct ControlWrite {
    Target target;
    uint64_t context,expectedRevision,binding,generation;
    double value;
};
template<class P,class=void> struct HasTrigger:std::false_type{};
template<class P> struct HasTrigger<P,std::void_t<decltype(std::declval<P&>().trigger(std::declval<Target>()))>>:std::true_type{};
class Runtime {
    struct Slot {
        Mapping map;
        Pickup pickup{};
        Toggle toggle{};
        uint64_t revision=0,asyncTicket=0;
        std::optional<ControlWrite> pending{};
        bool queued=false;
        uint8_t msb=0,lsb=0;bool haveMsb=false,haveLsb=false;
    };
    struct Endpoint {uint64_t binding=0,generation=0,lastSequence=0;};
    std::vector<Slot> slots_;
    std::vector<size_t> dirty_;
    std::array<Endpoint,16> endpoints_{};
    uint64_t session_=0,context_=0,highestGeneration_=0,statusRevision_=0;
    std::optional<Source> suppressed_;
    Layer layer_=Layer::fixed;
    bool enabled(const Target& t)const noexcept{return layer(t)==Layer::fixed||layer(t)==layer_;}
    static auto key(Source s) noexcept {
        return std::make_tuple(s.binding,s.channel,s.family,s.number);
    }
    Endpoint* endpoint(uint64_t binding) noexcept {
        for(auto& e:endpoints_)if(e.binding==binding)return &e;
        return nullptr;
    }
    void resetPickup(Slot& s) noexcept {
        if(s.pickup.tracking())++statusRevision_;
        s.pickup.reset();
    }
    void reset(Slot& s) noexcept {
        resetPickup(s);s.toggle.reset();s.revision=0;s.asyncTicket=0;s.pending.reset();s.haveMsb=s.haveLsb=false;
    }
    void clearPending() noexcept {
        for(auto& s:slots_){reset(s);s.queued=false;}
        dirty_.clear();
    }
    void resetEndpoint(uint64_t binding) noexcept {
        for(auto& s:slots_)if(s.map.source.binding==binding){reset(s);s.queued=false;}
        dirty_.erase(std::remove_if(dirty_.begin(),dirty_.end(),[&](size_t i){
            return slots_[i].map.source.binding==binding;}),dirty_.end());
    }
    void resetSource(Source source) noexcept {
        for(auto& s:slots_)if(s.map.source==source){reset(s);s.queued=false;}
        dirty_.erase(std::remove_if(dirty_.begin(),dirty_.end(),[&](size_t i){
            return slots_[i].map.source==source;}),dirty_.end());
    }
    template<class Port> void write(Slot& s,ControlWrite cmd,Port& port){
        const auto* ep=endpoint(cmd.binding);
        if(!ep||ep->generation!=cmd.generation||context_!=cmd.context||
           session_!=cmd.target.session){reset(s);return;}
        auto applied=port.apply(cmd);
        if(!applied||!valid(*applied)||applied->revision<cmd.expectedRevision){
            reset(s);return;
        }
        s.revision=applied->revision;
        if(applied->pendingTicket){s.asyncTicket=applied->pendingTicket;return;}
        s.asyncTicket=0;
        if(std::abs(applied->value-cmd.value)>1e-6)resetPickup(s);
    }
public:
    Runtime(){slots_.reserve(2048);dirty_.reserve(2048);}
    uint64_t context()const noexcept{return context_;}
    void setLayer(Layer next)noexcept{if(layer_!=next){layer_=next;clearPending();}}
    uint64_t statusRevision()const noexcept{return statusRevision_;}
    bool tracking(Source s)const noexcept{
        const auto it=std::lower_bound(slots_.begin(),slots_.end(),key(s),
            [](const Slot& a,const auto& k){return key(a.map.source)<k;});
        for(auto i=it;i!=slots_.end()&&i->map.source==s;++i)if(enabled(i->map.target))
            return binary(i->map.target.param)||relative(i->map.mode)||i->pickup.tracking();
        return false;
    }
    // Host supplies opaque runtime session token for the real native UUID.
    // A change invalidates pending events; persistent IDs are not guessed.
    bool setContext(uint64_t session,uint64_t context) noexcept {
        if(!session||!context||context<context_)return false;
        if(session!=session_&&context==context_)return false;
        if(session!=session_||context!=context_){
            if(session!=session_)slots_.clear();
            session_=session;context_=context;suppressed_.reset();clearPending();
        }
        return true;
    }
    // Call ONLY after durable mapping commit, under current session/context.
    // Staged registry edits do not mutate running assignments.
    bool publish(const Registry& registry,uint64_t session,uint64_t context){
        if(!session||session!=session_||context!=context_)return false;
        std::vector<Slot> next;next.reserve(registry.entries().size());
        for(const auto& m:registry.entries()){
            if(!valid(m)||m.target.session!=session)return false;
            const auto it=std::lower_bound(slots_.begin(),slots_.end(),key(m.source),
                [](const Slot& a,const auto& k){return key(a.map.source)<k;});
            // Preserve unrelated controls across a mapping transaction.
            // No reset or loss of a queued final value for unchanged targets.
            auto found=it;
            for(;found!=slots_.end()&&found->map.source==m.source;++found)if(found->map.id==m.id)break;
            if(found!=slots_.end()&&found->map.source==m.source&&
               found->map.id==m.id&&found->map.target==m.target&&found->map.mode==m.mode&&found->map.response==m.response)
                next.push_back(*found);
            else next.push_back(Slot{m});
        }
        std::sort(next.begin(),next.end(),[](const Slot& a,const Slot& b){
            return key(a.map.source)<key(b.map.source);});
        slots_.swap(next);dirty_.clear();
        for(size_t i=0;i<slots_.size();++i){slots_[i].queued=slots_[i].pending.has_value();if(slots_[i].queued)dirty_.push_back(i);}
        return true;
    }
    // A single endpoint owner allocates globally increasing generations.
    // Its high-water mark survives detach/context changes; 16 slots bound
    // concurrent devices, not the lifetime number of controllers connected.
    bool connect(uint64_t binding,uint64_t generation) noexcept {
        if(!binding||!generation||generation<=highestGeneration_)return false;
        auto* ep=endpoint(binding);
        if(!ep)for(auto& e:endpoints_)if(!e.binding){ep=&e;break;}
        if(!ep)return false;
        resetEndpoint(binding);*ep={binding,generation,0};
        highestGeneration_=generation;return true;
    }
    bool fenceEndpoint(uint64_t binding,uint64_t generation) noexcept {
        auto* ep=endpoint(binding);
        if(!ep||ep->generation!=generation)return false;
        resetEndpoint(binding);*ep={};return true;
    }
    void invalidate(Source source) noexcept {resetSource(source);}
    void primeReleased(Source source) noexcept {
        const auto it=std::lower_bound(slots_.begin(),slots_.end(),key(source),
            [](const Slot& a,const auto& k){return key(a.map.source)<k;});
        for(auto i=it;i!=slots_.end()&&i->map.source==source;++i)
            if(binary(i->map.target.param))(void)i->toggle.feed(0,source.family);
    }
    // Learn coordinator uses suppression until gesture release/settle.
    void suppress(std::optional<Source> s) noexcept {
        if(suppressed_)resetSource(*suppressed_);
        suppressed_=s;
        if(suppressed_)resetSource(*suppressed_);
    }
    template<class Port> void flush(Port& port){
        for(auto i:dirty_){
            auto& s=slots_[i];s.queued=false;
            if(s.pending){const auto cmd=*s.pending;s.pending.reset();write(s,cmd,port);}
        }
        dirty_.clear();
    }
    template<class Port> void receive(Event e,uint64_t context,Port& port){
        if(context!=context_||!valid(e.source)||e.value>maximum(e.source.family))return;
        auto* ep=endpoint(e.source.binding);
        if(!ep||ep->generation!=e.generation||e.sequence<=ep->lastSequence)return;
        ep->lastSequence=e.sequence;
        if(suppressed_&&*suppressed_==e.source)return;
        const auto active=[&](Source src,bool highResolution){
            auto i=std::lower_bound(slots_.begin(),slots_.end(),key(src),
                [](const Slot& a,const auto& k){return key(a.map.source)<k;});
            for(;i!=slots_.end()&&i->map.source==src;++i)
                if(enabled(i->map.target)&&(!highResolution||i->map.mode==Mode::cc14))return i;
            return slots_.end();
        };
        auto it=active(e.source,false);
        bool low=false;
        if(it==slots_.end()){
            if(e.source.family!=Family::cc||e.source.number<32||e.source.number>=64)return;
            auto high=e.source;high.number-=32;
            it=active(high,true);
            if(it==slots_.end())return;
            low=true;
        }
        auto& s=*it;
        uint16_t travel=e.value,max=maximum(e.source.family);
        if(s.map.mode==Mode::cc14){
            if(low){s.lsb=static_cast<uint8_t>(e.value);s.haveLsb=true;}
            else{s.msb=static_cast<uint8_t>(e.value);s.haveMsb=true;}
            if(!s.haveMsb||!s.haveLsb)return;
            travel=static_cast<uint16_t>((uint16_t(s.msb)<<7)|s.lsb);max=16383;
        }
        // Discrete actions are ordered barriers; their readback is after
        // earlier continuous writes. No toggle computed from stale state.
        if(binary(s.map.target.param))flush(port);
        if(triggerParam(s.map.target.param)){
            if(s.toggle.feed(static_cast<uint8_t>(e.value),e.source.family)){
                if constexpr(HasTrigger<Port>::value)(void)port.trigger(s.map.target);
            }
            return;
        }
        auto accepted=port.read(s.map.target);
        if(!accepted||!valid(*accepted)){reset(s);return;}
        const bool ownPending=s.asyncTicket&&accepted->pendingTicket==s.asyncTicket;
        const bool ownSettled=s.asyncTicket&&accepted->settledTicket==s.asyncTicket&&accepted->settledOk&&std::abs(accepted->settledValue-accepted->value)<1e-6;
        if(accepted->pendingTicket&&!ownPending){reset(s);return;}
        if((s.asyncTicket&&!ownPending&&!ownSettled)||(s.revision&&s.revision!=accepted->revision&&!ownPending&&!ownSettled)){
            // Another control owner (mouse/scene/etc.) moved the target.
            // Discard staged write, re-arm pickup, preserve binary edge state.
            s.pending.reset();resetPickup(s);
        }
        if(!ownPending)s.asyncTicket=0;
        s.revision=accepted->revision;
        const auto effective=ownPending?accepted->pendingValue:accepted->value;
        ControlWrite cmd{s.map.target,context_,accepted->revision,e.source.binding,e.generation,0};
        if(binary(s.map.target.param)){
            if(s.toggle.feed(e.value,e.source.family)){
                cmd.value=effective>=.5?0.:1.;write(s,cmd,port);
            }
            return;
        }
        if(relative(s.map.mode)){
            const auto delta=relativeDelta(s.map.mode,static_cast<uint8_t>(e.value));if(!delta)return;
            // Accumulate all encoder increments in this drain interval.
            // External changes above invalidate the previous pending anchor.
            const double base=s.pending?s.pending->value:effective;
            const auto r=s.map.response;
            cmd.value=std::clamp(base+(r.inverted?-1.:1.)*double(delta)*(accepted->steps>1&&accepted->steps<100000?1./(accepted->steps-1):r.span()/127.),r.lower(),r.upper());
        }else{
            const auto r=s.map.response;
            // If another owner put the value outside the selected range,
            // do not jump on pickup. Require that owner to return in range.
            if(effective<r.lower()-1e-7||effective>r.upper()+1e-7){resetPickup(s);return;}
            const bool wasTracking=s.pickup.tracking();
            const auto v=s.pickup.feed(r.inverted?uint16_t(max-travel):travel,
                std::clamp((effective-r.lower())/r.span(),0.,1.),max);
            if(wasTracking!=s.pickup.tracking())++statusRevision_;
            if(!v)return;
            cmd.value=std::clamp(r.lower()+*v*r.span(),r.lower(),r.upper());
        }
        // Preserve pickup for native stepped parameters and keep every
        // transmitted value representable within the configured range.
        if(accepted->steps>1&&accepted->steps<100000){
            const auto n=double(accepted->steps-1);
            const auto lo=std::ceil(s.map.response.lower()*n-1e-8);
            const auto hi=std::floor(s.map.response.upper()*n+1e-8);
            if(lo>hi)return;
            cmd.value=std::clamp(std::round(cmd.value*n),lo,hi)/n;
        }
        const auto index=static_cast<size_t>(it-slots_.begin());
        // dirty list is bounded and unique even when an external change
        // invalidated pending after this slot was enqueued.
        if(!s.queued){s.queued=true;dirty_.push_back(index);}
        s.pending=cmd;
    }
};
} // namespace armix::midi
