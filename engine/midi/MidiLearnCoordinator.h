// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiMappingTransaction.h"
namespace armix::midi {
// Unified native CONTROL-side Learn + durable transaction + performance
// runtime. Endpoint adapter supplies per-port generation and sequence,
// admitted target port and immutable asynchronous persistence work. No GUI,
// disk, JUCE, PCM or blocking operation in this class.
class LearnCoordinator {
public:
    enum class Result { ignored, performed, observing, captured, conflict, pending, rejected };
    struct Fence {uint64_t binding=0,generation=0,sequence=0;};
private:
    struct Endpoint {uint64_t binding=0,generation=0,last=0,floor=0;bool online=false,learnEligible=false;};
    std::array<Endpoint,16> endpoints_{};
    Learn learn_;
    Response response_{};
    Runtime runtime_;
    MappingTransaction mappings_;
    std::optional<MappingTicket> ticket_;
    std::optional<Source> quarantine_;
    uint64_t quarantineGeneration_=0,lastGestureMs_=0;
    uint64_t session_=0,context_=0,serial_=0,learnSerial_=0,replacing_=0;
    bool needsReconcile_=false,releaseObserved_=false;
    Endpoint* endpoint(uint64_t binding)noexcept{
        for(auto& p:endpoints_)if(p.binding==binding)return &p;
        return nullptr;
    }
    void cancelIfNoEligibleEndpoint()noexcept{
        if(!ticket_&&learn_.phase()==LearnPhase::armed&&
           std::none_of(endpoints_.begin(),endpoints_.end(),[](const Endpoint& e){return e.online&&e.learnEligible;}))
            learn_.cancel();
    }
    void release()noexcept{
        quarantine_.reset();quarantineGeneration_=0;releaseObserved_=false;runtime_.suppress({});
    }
    bool compatible(const Event& e)const noexcept{
        if(e.source.family==Family::pitchBend)return !binary(learn_.target().param)&&learn_.mode()==Mode::pickup;
        return e.source.family==Family::cc||binary(learn_.target().param);
    }
    // Only intended CC/Note candidates are intercepted during armed Learn.
    // When no source has been identified yet, compatible messages are
    // learning traffic, not performance input; unrelated incompatible notes
    // remain live. After capture only the exact source is quarantined.
    Result stage(Conflict policy){
        auto captured=learn_.candidate();
        if(!captured||learn_.phase()!=LearnPhase::candidate||ticket_)return Result::rejected;
        const auto id=replacing_?replacing_:serial_==UINT64_MAX?0:++serial_;
        if(!id)return Result::rejected;
        Mapping m{id,captured->source,learn_.target(),learn_.mode(),response_};
        const auto& accepted=mappings_.accepted().entries();
        if(policy==Conflict::reject&&std::any_of(accepted.begin(),accepted.end(),[&](const Mapping& x){
            auto l=m.source;l.number=static_cast<uint8_t>(l.number+32);auto h=x.source;h.number=static_cast<uint8_t>(h.number+32);
            return x.id!=m.id&&(x.source==m.source||x.target==m.target||(m.mode==Mode::cc14&&l==x.source)||(x.mode==Mode::cc14&&h==m.source));
        }))return Result::conflict;
        auto ticket=mappings_.stageUpsert(m,mappings_.revision(),policy);
        if(!ticket)return Result::rejected;
        ticket_=ticket;
        if(!learn_.beginCommit())return Result::rejected;
        return Result::pending;
    }
public:
    const Registry& accepted()const noexcept{return mappings_.accepted();}
    uint64_t revision()const noexcept{return mappings_.revision();}
    LearnPhase phase()const noexcept{return learn_.phase();}
    std::optional<MappingTicket> ticket()const noexcept{return ticket_;}
    const Registry* candidate(MappingTicket t)const noexcept{return mappings_.candidate(t);}
    bool needsReconcile()const noexcept{return needsReconcile_;}
    bool activate(uint64_t session,uint64_t context,uint64_t revision,const Registry& restored){
        if(ticket_||!session||!context||context<context_||
           (context==context_&&session!=session_))return false;
        if(!mappings_.activate(session,context,revision,restored))return false;
        if(!runtime_.setContext(session,context))return false;
        learn_.cancel();release();session_=session;context_=context;
        serial_=0;for(const auto& m:restored.entries())serial_=std::max(serial_,m.id);
        needsReconcile_=false;return runtime_.publish(mappings_.accepted(),session_,context_);
    }
    bool changeContext(uint64_t context)noexcept{
        if(!session_||context<=context_)return false;
        if(!mappings_.changeContext(context)||!runtime_.setContext(session_,context))return false;
        context_=context;if(!ticket_){learn_.cancel();release();}
        return true;
    }
    bool attach(uint64_t binding,uint64_t generation)noexcept{
        if(!binding||!generation)return false;
        auto* p=endpoint(binding);
        if(!p)for(auto& x:endpoints_)if(!x.binding){p=&x;break;}
        if(!p||generation<=p->generation||!runtime_.connect(binding,generation))return false;
        if(quarantine_&&quarantine_->binding==binding){if(!ticket_)learn_.cancel();release();}
        *p={binding,generation,0,0,true,false};
        cancelIfNoEligibleEndpoint();return true;
    }
    // Context/STOP boundary: packets already queued under the old authority
    // are never replayed into a new session or device/graph context.
    void fenceQueued(const std::vector<Fence>& floors)noexcept{
        for(const auto& f:floors)if(auto* p=endpoint(f.binding);p&&p->generation==f.generation)
            p->last=std::max(p->last,f.sequence);
    }
    Target learningTarget()const noexcept{return learn_.target();}
    bool tracking(Source source)const noexcept{return runtime_.tracking(source);}
    void invalidateBankedSources()noexcept{for(const auto& m:accepted().entries())if(surfaceRelative(m.target))runtime_.invalidate(m.source);}
    uint64_t statusRevision()const noexcept{return runtime_.statusRevision();}
    bool detach(uint64_t binding,uint64_t generation)noexcept{
        auto* p=endpoint(binding);
        if(!p||!p->online||p->generation!=generation||!runtime_.fenceEndpoint(binding,generation))return false;
        *p={};
        if(quarantine_&&quarantine_->binding==binding){if(!ticket_)learn_.cancel();release();}
        cancelIfNoEligibleEndpoint();
        return true;
    }
    // The endpoint owner takes the sequence watermark at the user's arm
    // request, so already-queued pre-Learn input cannot become a mapping.
    bool arm(Target target,const std::vector<Fence>& floors,uint64_t replaceId=0,uint64_t selectedBinding=0,Mode mode=Mode::pickup,Response response={})noexcept{
        if(ticket_||needsReconcile_||quarantine_||learn_.phase()!=LearnPhase::idle||
           target.session!=session_||!valid(target)||floors.size()>16)return false;
        // Snapshot eligible endpoint generations at arm time. A device
        // connected/reopened later cannot steal a capture already in flight.
        // Zero means any currently enabled controller (context menu).
        bool any=false;
        for(const auto& p:endpoints_)if(p.online&&(!selectedBinding||p.binding==selectedBinding)){
            const auto it=std::find_if(floors.begin(),floors.end(),[&](const Fence& f){return f.binding==p.binding&&f.generation==p.generation;});
            if(it==floors.end())return false;
            any=true;
        }
        if(!any)return false;
        if(replaceId&&std::none_of(accepted().entries().begin(),accepted().entries().end(),[&](const Mapping& m){
            return m.id==replaceId&&m.target==target;}))return false;
        if(!valid(response)||(binary(target.param)&&response!=Response{})||!learn_.arm(target,context_,learnSerial_,mode))return false;
        response_=response;
        for(auto& p:endpoints_){
            p.learnEligible=p.online&&(!selectedBinding||p.binding==selectedBinding);
            if(p.learnEligible){
                const auto it=std::find_if(floors.begin(),floors.end(),[&](const Fence& f){return f.binding==p.binding&&f.generation==p.generation;});
                p.floor=std::max(p.last,it->sequence);
            }
        }
        replacing_=replaceId;return true;
    }
    bool cancel()noexcept{
        if(ticket_||!learn_.cancel())return false;
        // Continue quarantine until release/quiet; cancellation cannot let the
        // same hardware gesture jump an old mapping into performance.
        replacing_=0;
        if(releaseObserved_&&quarantine_){auto s=*quarantine_;release();runtime_.primeReleased(s);}
        return true;
    }
    Result replaceConflict(){return stage(Conflict::replace);}
    std::optional<MappingTicket> remove(uint64_t id,uint64_t expected){
        if(ticket_||needsReconcile_||learn_.phase()!=LearnPhase::idle)return {};
        ticket_=mappings_.stageRemove(id,expected);return ticket_;
    }
    std::optional<MappingTicket> configure(uint64_t id,uint64_t expected,Mode mode,Response response){
        if(ticket_||needsReconcile_||quarantine_||learn_.phase()!=LearnPhase::idle)return {};
        for(auto m:accepted().entries())if(m.id==id){
            m.mode=mode;m.response=response;
            ticket_=mappings_.stageUpsert(m,expected,Conflict::reject);return ticket_;
        }
        return {};
    }
    std::optional<MappingTicket> applyProfile(const std::vector<Mapping>& rows,uint64_t binding,uint64_t expected){
        if(ticket_||needsReconcile_||quarantine_||learn_.phase()!=LearnPhase::idle||!binding||rows.empty()||rows.size()>32)return {};
        Registry candidate=accepted();std::vector<uint64_t> removeIds;
        for(const auto& m:candidate.entries())if(surfaceRelative(m.target)&&m.source.binding==binding)removeIds.push_back(m.id);
        for(auto id:removeIds)if(candidate.erase(id)!=Edit::ok)return {};
        auto next=serial_;
        for(auto m:rows){
            if(!surfaceRelative(m.target)||next==UINT64_MAX)return {};
            m.id=++next;m.source.binding=binding;m.target.session=session_;
            if(candidate.upsert(m,Conflict::reject)!=Edit::ok)return {};
        }
        ticket_=mappings_.stageRegistry(std::move(candidate),expected);
        if(ticket_)serial_=next;
        return ticket_;
    }
    CommitResult complete(MappingTicket t,bool durable){
        if(!ticket_||!(*ticket_==t))return CommitResult::unknown;
        const auto result=mappings_.complete(t,durable);
        ticket_.reset();if(learn_.phase()==LearnPhase::pending)learn_.finish();
        replacing_=0;
        if(result==CommitResult::applied)
            needsReconcile_=!runtime_.publish(accepted(),session_,context_);
        else if(result==CommitResult::stale)needsReconcile_=true;
        if(releaseObserved_&&quarantine_){auto s=*quarantine_;release();if(!needsReconcile_)runtime_.primeReleased(s);}
        return result;
    }
    // Explicit host reconciliation after a durable receipt in a stale
    // context. Old pending performance events remain invalidated.
    bool reconcile(uint64_t session,uint64_t context){
        if(ticket_||session!=session_||context!=context_)return false;
        needsReconcile_=!runtime_.publish(accepted(),session_,context_);return !needsReconcile_;
    }
    // Host uses monotonic clock. Absolute capture is quarantined until
    // 180 ms of quiet; binary note/CC until release. No idle polling work
    // except a constant-time check by existing control owner.
    void tick(uint64_t nowMs)noexcept{
        if(quarantine_&&quarantine_->family!=Family::note&&
           !binary(learn_.target().param)&&nowMs>=lastGestureMs_&&
           nowMs-lastGestureMs_>=180&&learn_.phase()==LearnPhase::idle)release();
    }
    template<class Port> Result receive(Event e,uint64_t context,uint64_t nowMs,Port& port){
        auto* p=endpoint(e.source.binding);
        if(context!=context_||!valid(e.source)||e.value>maximum(e.source.family)||!p||!p->online||
           p->generation!=e.generation||e.sequence<=p->last)return Result::ignored;
        p->last=e.sequence;
        auto quarantined=quarantine_&&*quarantine_==e.source;
        if(quarantine_&&learn_.mode()==Mode::cc14){auto low=*quarantine_;low.number=static_cast<uint8_t>(low.number+32);quarantined|=low==e.source;}
        if(quarantined&&quarantineGeneration_==e.generation){
            if(releaseObserved_&&learn_.phase()==LearnPhase::idle){
                // A genuine release was observed during commit. Prime only
                // the matching edge detector, then process the next event.
                release();runtime_.primeReleased(e.source);
                if(!needsReconcile_)runtime_.receive(e,context_,port);
                return Result::performed;
            }
            lastGestureMs_=nowMs;
            if(binary(learn_.target().param)){
                const auto low=e.source.family==Family::note?0:32;
                const auto high=e.source.family==Family::note?1:64;
                if(e.value<=low){
                    // A genuine release re-arms the new mapping, but only
                    // if it remains released through durable completion.
                    releaseObserved_=true;
                    if(learn_.phase()==LearnPhase::idle){release();runtime_.receive(e,context_,port);}
                }else if(e.value>=high)releaseObserved_=false;
            }
            return Result::ignored;
        }
        if(needsReconcile_)return Result::ignored;
        if(learn_.phase()==LearnPhase::armed&&p->learnEligible&&compatible(e)){
            if(e.sequence<=p->floor||learnSerial_==UINT64_MAX)return Result::ignored;
            auto learned=e;learned.sequence=++learnSerial_;
            if(!learn_.observe(learned,context_))return Result::observing;
            quarantine_=e.source;quarantineGeneration_=e.generation;lastGestureMs_=nowMs;
            runtime_.suppress(quarantine_);
            return stage(Conflict::reject);
        }
        runtime_.receive(e,context_,port);return Result::performed;
    }
    template<class Port> void flush(Port& port){if(!needsReconcile_)runtime_.flush(port);}
};
} // namespace armix::midi
