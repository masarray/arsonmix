// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "../core/DynamicChannelRoster.h"
#include <algorithm>
#include <cstdint>
#include <span>
#include <variant>

namespace armix::remote {
// CONTROL-thread-only policy. A future authenticated transport supplies typed
// intents; the local owner supplies the grant, revision and qualified sink.
// This does not open a socket, authenticate a device, mutate the mixer or
// claim PCM admission. The canonical native translator still checks capability
// and callback ACK/readback after this permission check.
using mixer::ChannelId;
using mixer::ChannelRole;
using mixer::ChannelStripDefinition;
enum class Role : std::uint8_t { view, mix, personalMonitor };
enum class Operation : std::uint8_t { faderDb, pan, mute, solo, sendGain, sendEnabled };
enum class Fault : std::uint8_t {
    none, inactiveLease, staleRevision, replay, denied, invalidTarget, invalidValue,
    staleControl, localOwner
};

struct Revision final {
    std::uint64_t workspace=0, device=0, graph=0, roster=0;
    friend bool operator==(Revision,Revision)=default;
    constexpr bool valid() const noexcept {
        // ConsoleWindow starts workspaceGeneration_ at zero; its first live
        // restored mixer is valid. The grant still must match it exactly.
        return device!=0 && graph!=0 && roster!=0;
    }
};
struct Intent final {
    Revision observed{};
    std::uint64_t lease=0, sequence=0;
    Operation operation{};
    ChannelId channel{};
    std::uint64_t edge=0;
    std::variant<double,bool> value=0.;
    // Echo of a host-issued parameter-local fence from accepted readback,
    // never an authorization source. Zero means missing/unadmitted.
    std::uint64_t observedControlGeneration=0;
};
struct ControlTarget final {
    Operation operation{};
    ChannelId channel{};
    std::uint64_t edge=0;
    friend bool operator==(ControlTarget,ControlTarget)=default;
};
struct LocalControlFence final {
    Revision revision{};
    ControlTarget target{};
    std::uint64_t generation=0;
    bool localEditing=false;
};
struct MonitorProof final {
    ChannelId sink{};
    Revision revision{};
    // Minted by the local output admission owner, separate from mixer
    // topology/roster revisions. Never derived from a client prediction.
    std::uint64_t outputBindingGeneration=0;
};
// Borrowed local grant, never reconstructed from a remote message.
struct Grant final {
    Role role=Role::view;
    std::uint64_t workspace=0, lease=0, expiresAt=0;
    std::span<const ChannelId> channels{}; // explicitly granted source/strip IDs
    ChannelId monitor{};
    bool allowSolo=false;
    bool allowMain=false; // explicit narrower physical MAIN capability, not full mixer control
};
// Borrow the current accepted canonical strip/sends inventory; retain no copy.
// The selected sink must have native independent-monitor proof from this exact
// revision, not just a matching label/role or a client-supplied boolean.
struct AcceptedFrame final {
    Revision revision{};
    std::span<const ChannelStripDefinition> channels{};
    std::uint64_t activeLease=0, lastConsumedSequence=0, now=0;
    MonitorProof independentMonitor{};
    std::uint64_t admittedOutputBindingGeneration=0;
    // Looked up by the host at dispatch for this exact target. The native
    // owner rotates it before a local edit and on local gesture completion.
    LocalControlFence localControl{};
};

constexpr const ChannelStripDefinition* findChannel(
    std::span<const ChannelStripDefinition> channels,ChannelId id) noexcept {
    if(!id.value)return nullptr;
    const ChannelStripDefinition* found=nullptr;
    for(const auto& channel:channels)if(channel.id==id){
        if(found)return nullptr; // ambiguous accepted identity is never a target
        found=&channel;
    }
    return found;
}

constexpr bool inScope(const Grant& grant,ChannelId id) noexcept {
    return id.value && std::find(grant.channels.begin(),grant.channels.end(),id)!=grant.channels.end();
}
constexpr bool mixRole(ChannelRole role) noexcept {
    return role==ChannelRole::input||role==ChannelRole::fxReturn||role==ChannelRole::group;
}
constexpr bool scalarInRange(const Intent& intent,double lo,double hi) noexcept {
    const auto* value=std::get_if<double>(&intent.value);
    return value && *value>=lo && *value<=hi; // rejects NaN and infinities
}
constexpr bool sendOperation(Operation op) noexcept {
    return op==Operation::sendGain||op==Operation::sendEnabled;
}

// Call only on the same serialized control owner immediately before canonical
// translation. Lease expiry/revocation, sequence consumption and accepted
// snapshot lifetime are responsibilities of that owner, not this pure policy.
namespace detail {
constexpr Fault authorizeTargetMutation(const Grant& grant,const AcceptedFrame& frame,
                                        const Intent& intent) noexcept {
    if(!grant.lease||grant.lease!=frame.activeLease||grant.lease!=intent.lease||
       !grant.expiresAt||frame.now>=grant.expiresAt)
        return Fault::inactiveLease;
    if(!frame.revision.valid()||grant.workspace!=frame.revision.workspace||
       intent.observed!=frame.revision)
        return Fault::staleRevision;
    if(!intent.sequence||intent.sequence<=frame.lastConsumedSequence)
        return Fault::replay;
    if(grant.role!=Role::mix&&grant.role!=Role::personalMonitor)return Fault::denied;
    const auto* source=findChannel(frame.channels,intent.channel);
    if(!source)return Fault::invalidTarget;

    if(grant.role==Role::personalMonitor){
        const auto* monitor=findChannel(frame.channels,grant.monitor);
        // Only an admitted isolated sink may be granted. A generic Group or
        // MAIN-copy MON is insufficient. No outgoing graph routes permitted.
        if(!monitor||grant.monitor!=frame.independentMonitor.sink||
           frame.independentMonitor.revision!=frame.revision||
           !frame.admittedOutputBindingGeneration||
           frame.independentMonitor.outputBindingGeneration!=frame.admittedOutputBindingGeneration||
           (monitor->role!=ChannelRole::group&&monitor->role!=ChannelRole::monitor)||
           !monitor->sends.empty())return Fault::denied;
        if(!sendOperation(intent.operation)){
            if(intent.operation!=Operation::faderDb||source!=monitor)return Fault::denied;
            if(intent.edge)return Fault::invalidTarget;
            return scalarInRange(intent,-60.,0.)?Fault::none:Fault::invalidValue;
        }
        if(source==monitor||!inScope(grant,source->id)||!mixRole(source->role))
            return Fault::denied;
    }else if(source->role==ChannelRole::main){
        if(!grant.allowMain||!inScope(grant,source->id)||intent.edge)return Fault::denied;
        if(intent.operation==Operation::faderDb)return scalarInRange(intent,-60.,10.)?Fault::none:Fault::invalidValue;
        if(intent.operation==Operation::mute)return std::holds_alternative<bool>(intent.value)?Fault::none:Fault::invalidValue;
        return Fault::denied;
    }else if(!inScope(grant,source->id)||!mixRole(source->role)){
        return Fault::denied; // MON never controlled through the mix grant
    }

    if(sendOperation(intent.operation)){
        if(!intent.edge)return Fault::invalidTarget;
        // Stable EdgeId is global. Match exactly once across accepted rows,
        // then require its canonical source/destination instead of trusting
        // a destination supplied by the client. No primary output edits.
        const ChannelStripDefinition* owner=nullptr;
        const mixer::ChannelSendRef* edge=nullptr;
        for(const auto& row:frame.channels)for(const auto& send:row.sends)
            if(send.edgeId==intent.edge){
                if(edge)return Fault::invalidTarget;
                edge=&send;owner=&row;
            }
        if(!edge||owner!=source||edge->primaryOutput)return Fault::invalidTarget;
        const auto* destination=findChannel(frame.channels,edge->destination);
        if(!destination||destination==source)return Fault::invalidTarget;
        if(grant.role==Role::personalMonitor){
            if(destination->id!=grant.monitor)return Fault::denied;
        }else if(!inScope(grant,destination->id)||!mixRole(destination->role)){
            return Fault::denied;
        }
        if(intent.operation==Operation::sendEnabled)
            return std::holds_alternative<bool>(intent.value)?Fault::none:Fault::invalidValue;
        // Match conservative UI scale, with monitor boost disabled by default.
        return scalarInRange(intent,0.,grant.role==Role::personalMonitor?1.:2.)?
            Fault::none:Fault::invalidValue;
    }

    if(intent.edge)return Fault::invalidTarget;
    switch(intent.operation){
        case Operation::faderDb:return scalarInRange(intent,-60.,source->role==ChannelRole::group||source->role==ChannelRole::fxReturn?12.:10.)?Fault::none:Fault::invalidValue;
        case Operation::pan:return scalarInRange(intent,-1.,1.)?Fault::none:Fault::invalidValue;
        case Operation::mute:return std::holds_alternative<bool>(intent.value)?Fault::none:Fault::invalidValue;
        case Operation::solo:
            if(!grant.allowSolo)return Fault::denied;
            return std::holds_alternative<bool>(intent.value)?Fault::none:Fault::invalidValue;
        default:return Fault::denied;
    }
}
} // namespace detail
// Final dispatch fence: native graph revisions do not change for scalar
// modifications. Enforce only the affected parameter so an active local drag
// never locks an unrelated strip or send. The host supplies a fresh fence;
// remote clients merely echo the generation from their last accepted view.
constexpr Fault authorizeMutation(const Grant& grant,const AcceptedFrame& frame,
                                  const Intent& intent) noexcept {
    const auto targetResult=detail::authorizeTargetMutation(grant,frame,intent);
    if(targetResult!=Fault::none)return targetResult;
    const auto& local=frame.localControl;
    if(!local.generation||local.revision!=frame.revision||
       local.target!=ControlTarget{intent.operation,intent.channel,intent.edge})
        return Fault::staleControl;
    if(local.localEditing)return Fault::localOwner;
    if(intent.observedControlGeneration!=local.generation)
        return Fault::staleControl;
    return Fault::none;
}
} // namespace armix::remote
