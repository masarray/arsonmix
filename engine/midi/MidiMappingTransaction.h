// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiRuntime.h"
#include <limits>
namespace armix::midi {
// Native control-owner transaction boundary. Store worker owns I/O and
// returns exact ticket. Candidate is immutable while in flight. No GUI or
// callback access; commit receipt is not an optimistic mapping publication.
struct MappingTicket {
    uint64_t id=0,session=0,context=0,baseRevision=0;
    bool operator==(const MappingTicket& b)const noexcept {
        return id==b.id&&session==b.session&&context==b.context&&baseRevision==b.baseRevision;
    }
};
enum class CommitResult { applied, failed, stale, unknown };
class MappingTransaction {
    struct Pending {MappingTicket ticket;Registry candidate;};
    Registry accepted_;
    std::optional<Pending> pending_;
    uint64_t session_=0,context_=0,revision_=0,serial_=0;
public:
    const Registry& accepted()const noexcept{return accepted_;}
    uint64_t revision()const noexcept{return revision_;}
    bool busy()const noexcept{return pending_.has_value();}
    bool activate(uint64_t session,uint64_t context,uint64_t revision,const Registry& restored){
        if(!session||!context||context<context_||pending_)return false;
        if(context==context_&&session!=session_)return false;
        if(session==session_&&revision<revision_)return false;
        for(const auto& m:restored.entries())if(!valid(m)||m.target.session!=session)return false;
        accepted_=restored;session_=session;context_=context;revision_=revision;return true;
    }
    bool changeContext(uint64_t context)noexcept{
        if(!context||context<=context_)return false;
        context_=context;return true;
    }
    // The store must CAS the durable revision of this session, independent
    // of the current editor. New session activation waits for completion.
    // If context changes, successful durable edit stays in its original
    // session; runtime must reconcile/reload before new context admission.
    std::optional<MappingTicket> stageUpsert(Mapping m,uint64_t expected,Conflict conflict=Conflict::reject){
        if(pending_||!session_||m.target.session!=session_||expected!=revision_||
           serial_==UINT64_MAX||revision_==UINT64_MAX)return {};
        Registry candidate=accepted_;
        if(candidate.upsert(m,conflict)!=Edit::ok)return {};
        return stage(std::move(candidate));
    }
    std::optional<MappingTicket> stageRegistry(Registry candidate,uint64_t expected){
        if(pending_||!session_||expected!=revision_||serial_==UINT64_MAX||revision_==UINT64_MAX)return {};
        for(const auto& m:candidate.entries())if(!valid(m)||m.target.session!=session_)return {};
        return stage(std::move(candidate));
    }
    std::optional<MappingTicket> stageRemove(uint64_t id,uint64_t expected){
        if(pending_||!session_||expected!=revision_||serial_==UINT64_MAX||revision_==UINT64_MAX)return {};
        Registry candidate=accepted_;
        if(candidate.erase(id)!=Edit::ok)return {};
        return stage(std::move(candidate));
    }
    const Registry* candidate(MappingTicket t)const noexcept{
        return pending_&&pending_->ticket==t?&pending_->candidate:nullptr;
    }
    CommitResult complete(MappingTicket t,bool durable){
        if(!pending_||!(pending_->ticket==t))return CommitResult::unknown;
        auto edit=std::move(*pending_);pending_.reset();
        if(!durable)return CommitResult::failed;
        // Preserve durable truth even when the GUI context moved. A stale
        // result is never permission to dispatch a physical control.
        accepted_=std::move(edit.candidate);++revision_;
        return t.context==context_?CommitResult::applied:CommitResult::stale;
    }
private:
    MappingTicket stage(Registry candidate){
        MappingTicket t{++serial_,session_,context_,revision_};
        pending_.emplace(Pending{t,std::move(candidate)});return t;
    }
};
} // namespace armix::midi
