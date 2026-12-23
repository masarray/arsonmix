// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/browser/BrowserSourceIdentity.h"

#include "../engine/core/DeviceIndependentMixerSession.h"
#include "NativeMixerSessionDocument.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <span>
#include <set>
#include <tuple>
#include <string>
#include <utility>
#include <vector>

// CONTROL-thread-only view and editor for the existing mixer session document.
// Its readback is explicitly LOGICAL: no PCM callback, output admission,
// fake meter, audio device open, or second DSP graph.
namespace armix::session {
class NativeLogicalMixerWorkspace final {
public:
    using Role=armix::mixer::ChannelRole;
    using ChannelId=armix::mixer::ChannelId;
    using ChannelEdit=armix::mixer::ChannelEdit;
    using WireChange=armix::mixer::WireChange;

    NativeLogicalMixerWorkspace() {
        document_.id=juce::Uuid().toDashedString().toLowerCase();
        document_.logicalOnly=true;
        document_.binding.inputMask="0";
        document_.binding.outputMask="0";
        document_.request.maxFrames=256; // offline preparation hint, NOT a device
        document_.request.physicalInputs=0;
        document_.savedMs=juce::Time::currentTimeMillis();
        for(std::size_t i=0;i<document_.legacyIds.inputs.size();++i)
            document_.legacyIds.inputs[i]={i+1};
        for(std::size_t i=0;i<document_.legacyIds.aux.size();++i)
            document_.legacyIds.aux[i]={i+11};
        document_.legacyIds.main={15};
        sync();
    }
    bool load(MixerSessionDocument document,
              std::vector<armix::shows::BinaryState> states={}) {
        if(!editor_.restore(document.roster))return false;
        // A physically bound historical .smix keeps its exact old binding
        // metadata and verified vendor binary states. Offline UI editing
        // never uses that metadata to route sound or open a device.
        workspaceToken_=juce::Uuid().toDashedString().toLowerCase();
        document_=std::move(document);
        states_=std::move(states);
        return true;
    }
    bool isLogicalOnly() const noexcept {return document_.logicalOnly;}
    const MixerSessionDocument& document() const noexcept {return document_;}
    const std::vector<armix::shows::BinaryState>& states() const noexcept {
        return states_;
    }
    std::uint64_t revision() const noexcept {return editor_.revision();}
    const juce::String& workspaceToken() const noexcept {return workspaceToken_;}

    juce::String fxToken(ChannelId id,std::size_t slot) const {
        return "logical:"+workspaceToken_+":"+str(revision())+":"+str(id.value)+":"+str(slot);
    }

    const StoredInsert* storedFx(ChannelId id,std::size_t slot) const {
        const auto& inserts=document_.inserts;
        const auto it=std::find_if(inserts.begin(),inserts.end(),[&](const auto& fx){
            return fx.channel==id && fx.slot==slot;
        });
        return it==inserts.end()?nullptr:&*it;
    }

    // Same accepted state for the rack projection and detached FX views.
    bool slotFxBypassed(ChannelId id,std::size_t slot,const StoredInsert* stored) const {
        return (stored&&stored->bypass)||std::any_of(document_.plannedSlotBypassed.begin(),
            document_.plannedSlotBypassed.end(),
            [&](const auto& planned){return planned.channel==id&&planned.slot==slot;});
    }
    bool rackFxBypassed(ChannelId id) const {
        return std::find(document_.rackBypassed.begin(),document_.rackBypassed.end(),id)
                !=document_.rackBypassed.end();
    }
    // Saved physical binding metadata is not editor authority. The host
    // grants logical access separately; this guard only validates its owner.
    bool matchesStoredFxOwner(const juce::String& workspace,
                             const StoredInsert& owner) const {
        if(workspace!=workspaceToken_)return false;
        const auto* row=document_.roster.find(owner.channel);
        if(!row||owner.slot>=row->insertCatalogIds.size()||
           row->insertCatalogIds[owner.slot]!=owner.catalogId.toStdString())return false;
        const auto* current=storedFx(owner.channel,owner.slot);
        return !current?owner.sha256.isEmpty():
            !current->stateUnavailable&&!owner.stateUnavailable&&current->catalogId==owner.catalogId&&current->sha256==owner.sha256&&
            current->path==owner.path&&current->uid==owner.uid&&
            current->instanceId==owner.instanceId;
    }

    bool saveFx(StoredInsert insert,juce::MemoryBlock bytes) {
        const auto* row=document_.roster.find(insert.channel);
        if(insert.stateUnavailable)return false;
        if(const auto* old=storedFx(insert.channel,insert.slot);old&&old->stateUnavailable)return false;
        if(!row || insert.slot>=row->insertCatalogIds.size() ||
           insert.catalogId.toStdString()!=row->insertCatalogIds[insert.slot] ||
           bytes.getSize()>8U*1024U*1024U)
            return false;
        insert.sha256=juce::SHA256(bytes).toHexString();
        const auto id=insert.channel;
        const auto slot=insert.slot;
        if(const auto* old=storedFx(id,slot))insert.bypass=old->bypass;
        auto& planned=document_.plannedSlotBypassed;
        if(std::erase_if(planned,[&](const auto& fx){return fx.channel==id&&fx.slot==slot;}))
            insert.bypass=true;
        auto& inserts=document_.inserts;
        std::erase_if(inserts,[&](const auto& fx){return fx.channel==id&&fx.slot==slot;});
        if(std::none_of(states_.begin(),states_.end(),
                [&](const auto& state){return state.sha256==insert.sha256;}))
            states_.push_back({insert.sha256,std::move(bytes)});
        inserts.push_back(std::move(insert));
        std::sort(inserts.begin(),inserts.end(),[](const auto& a,const auto& b){
            return std::tie(a.channel.value,a.slot)<std::tie(b.channel.value,b.slot);
        });
        pruneFxStates();
        document_.savedMs=juce::Time::currentTimeMillis();
        return true;
    }

    struct Ack final {
        bool accepted=false;
        juce::String error;
        juce::String createdId;
        std::uint64_t revision=0;
    };
    // Finalize an explicit retained remove before committing the new .smix.
    // Reuse the ordinary logical remove reducer: wet-return rules, slot
    // compaction, bypass references and binary-state pruning remain identical.
    static juce::String removeCapturedFx(MixerSessionDocument& document,
            std::vector<armix::shows::BinaryState>& states,ChannelId channel,std::size_t slot) {
        NativeLogicalMixerWorkspace workspace;
        if(!workspace.load(std::move(document),std::move(states)))return "Invalid retained mixer graph";
        auto request=object(),payload=object();
        set(payload,"slot",static_cast<int>(slot));
        set(request,"workspaceToken",workspace.workspaceToken());
        set(request,"baseRevision",str(workspace.revision()));
        set(request,"operation","REMOVE_FX_REFERENCE");
        set(request,"channelId",str(channel.value));set(request,"payload",payload);
        const auto ack=workspace.apply(request);
        if(!ack.accepted)return ack.error;
        document=std::move(workspace.document_);
        states=std::move(workspace.states_);
        return {};
    }

    // Decode one homogeneous selected-strip intent, then commit one typed
    // roster edit and one document revision (no N-fold document clone).
    Ack applyLinkedScalar(const juce::var& request){
        Ack ack;ack.revision=revision();
        const auto bad=[&](const char* reason){ack.error=reason;return ack;};
        const auto changes=request.getProperty("changes",{});
        const auto* rows=changes.getArray();
        std::uint64_t expected=0;
        if(!rows||rows->isEmpty()||rows->size()>1024||
           request.getProperty("workspaceToken",{}).toString()!=workspaceToken_||
           request.getProperty("channelId",{})!=(*rows)[0].getProperty("channelId",{})||
           !parseDecimal(request.getProperty("baseRevision",{}),expected)||expected!=revision())
            return bad("STALE_LOGICAL_LINKED_SCALAR");
        const auto op=(*rows)[0].getProperty("operation",{}).toString();
        std::vector<ChannelEdit> edits;edits.reserve(static_cast<std::size_t>(rows->size()));
        std::set<std::uint64_t> members;
        std::uint64_t sendDestination=0;
        for(const auto& row:*rows){
            std::uint64_t id=0;
            if(!parseDecimal(row.getProperty("channelId",{}),id)||!members.insert(id).second||
               row.getProperty("operation",{}).toString()!=op||
               row.getProperty("workspaceToken",{})!=request.getProperty("workspaceToken",{})||
               row.getProperty("baseRevision",{})!=request.getProperty("baseRevision",{}))
                return bad("LINKED_SCALAR_CONTEXT_CHANGED");
            const auto* channel=editor_.roster().find({id});
            if(!channel||(channel->role!=Role::input&&channel->role!=Role::group&&channel->role!=Role::fxReturn))
                return bad("LINKED_SCALAR_ROLE_NOT_MUTABLE");
            ChannelEdit edit;edit.id={id};
            const auto value=row.getProperty("value",{});
            if(op=="SET_WIRE_GAIN"){
                const auto payload=row.getProperty("payload",{});
                std::uint64_t edgeId=0;
                const auto gain=payload.getProperty("gainLinear",{});
                if(!parseDecimal(payload.getProperty("edgeId",{}),edgeId)||!edgeId||
                   !(gain.isDouble()||gain.isInt()))return bad("INVALID_SEND_GAIN");
                const auto linear=double(gain);
                if(!std::isfinite(linear)||linear<0.||linear>2.)return bad("INVALID_SEND_GAIN");
                const auto it=std::find_if(channel->sends.begin(),channel->sends.end(),
                    [edgeId](const auto& e){return e.edgeId==edgeId&&!e.primaryOutput;});
                if(it==channel->sends.end()||(sendDestination&&sendDestination!=it->destination.value))
                    return bad("LINKED_SEND_CONTEXT_CHANGED");
                sendDestination=it->destination.value;
                edit.kind=ChannelEdit::Kind::setSendGain;edit.sendEdgeId=edgeId;edit.value=static_cast<float>(linear);
            }else if(op=="SET_MUTE"||op=="SET_SOLO"||op=="SET_INPUT_POLARITY"){
                if(!value.isBool()||(op=="SET_INPUT_POLARITY"&&channel->role!=Role::input))
                    return bad("INVALID_LINKED_BOOLEAN");
                edit.kind=op=="SET_MUTE"?ChannelEdit::Kind::setMute:
                    op=="SET_SOLO"?ChannelEdit::Kind::setSolo:ChannelEdit::Kind::setPolarity;
                edit.enabled=bool(value);
            }else if(op=="SET_FADER"||op=="SET_PAN"||op=="SET_INPUT_GAIN"){
                if(!(value.isDouble()||value.isInt()||value.isInt64()))return bad("INVALID_LINKED_SCALAR");
                const double n=double(value);
                const double lo=op=="SET_PAN"?-1.:op=="SET_INPUT_GAIN"?-24.:-60.;
                const double hi=op=="SET_PAN"?1.:op=="SET_INPUT_GAIN"?24.:10.;
                if(!std::isfinite(n)||n<lo||n>hi||(op=="SET_INPUT_GAIN"&&channel->role!=Role::input))
                    return bad("INVALID_LINKED_SCALAR");
                edit.kind=op=="SET_PAN"?ChannelEdit::Kind::setPan:
                    op=="SET_INPUT_GAIN"?ChannelEdit::Kind::setInputGain:ChannelEdit::Kind::setFader;
                edit.value=static_cast<float>(op=="SET_PAN"?n:std::pow(10.,n/20.));
            }else return bad("INVALID_LINKED_SCALAR_OPERATION");
            edits.push_back(edit);
        }
        const auto result=editor_.edit(expected,std::span<const ChannelEdit>{edits});
        if(!result.accepted())return bad("LOGICAL_LINKED_EDIT_REJECTED");
        sync();ack.accepted=true;ack.revision=revision();return ack;
    }

    Ack apply(const juce::var& request) {
        Ack ack;ack.revision=revision();
        const auto value=request.getProperty("baseRevision",{});
        std::uint64_t expected=0;
        if(request.getProperty("workspaceToken","").toString()!=workspaceToken_ ||
           !armix::session::parseDecimal(value,expected) ||
           expected!=revision()) {
            ack.error="STALE_LOGICAL_REVISION";return ack;
        }
        const auto operation=request.getProperty("operation","").toString();
        const auto rawId=request.getProperty("channelId",{});
        std::uint64_t idValue=0;
        if(operation!="CREATE_CHANNEL" && operation!="CREATE_GROUP" &&
           !armix::session::parseDecimal(rawId,idValue)) {
            ack.error="INVALID_LOGICAL_CHANNEL";return ack;
        }
        const ChannelId id{idValue};
        ChannelEdit edit;
        edit.id=id;
        const auto number=request.getProperty("value",{});
        const auto payload=request.getProperty("payload",{});
        const auto text=payload.getProperty("name","").toString();
        auto bad=[&](const juce::String& reason)->Ack {
            ack.error=reason;return ack;
        };
        armix::mixer::DeviceIndependentMixerSession::Result result;
        std::vector<ChannelId> removedChannels;
        if(operation=="CREATE_CHANNEL") {
            edit.kind=ChannelEdit::Kind::add;
            edit.role=Role::input;
            edit.format=armix::mixer::ProcessingFormat::stereo;
            edit.connectMainOnCreate=true;
            const auto& rows=editor_.roster().channels();
            edit.position=rows.size()-1;
            edit.text=text.isNotEmpty()?text.toStdString():
                ("Track "+std::to_string(rows.size()+1));
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="CREATE_GROUP") {
            const auto name=text.isNotEmpty()?text.toStdString():
                ("Bus "+std::to_string(editor_.roster().size()));
            const auto rawSelection=payload.getProperty("selection",{});
            const auto connectMain=payload.getProperty("connectMain",juce::var(true));
            if(!connectMain.isBool())return bad("INVALID_GROUP_OUTPUT");
            const auto purpose=payload.getProperty("purpose","").toString();
            if(purpose=="FX"){
                if(!rawSelection.isVoid()||!static_cast<bool>(connectMain))return bad("INVALID_FX_RETURN_REQUEST");
                result=editor_.createReverbReturn(expected,name);
            } else if(rawSelection.isVoid())result=editor_.createBus(expected,name,Role::group,static_cast<bool>(connectMain));
            else {
                const auto* ids=rawSelection.getArray();
                if(!static_cast<bool>(connectMain)||!ids||ids->isEmpty()||static_cast<std::size_t>(ids->size())>editor_.roster().size())
                    return bad("INVALID_GROUP_SELECTION");
                std::vector<ChannelId> selected;
                for(const auto& raw:*ids){
                    std::uint64_t id=0;
                    if(!armix::session::parseDecimal(raw,id)||!id||
                       std::find(selected.begin(),selected.end(),ChannelId{id})!=selected.end())
                        return bad("INVALID_GROUP_SELECTION");
                    selected.push_back({id});
                }
                result=editor_.createGroupForSelected(expected,std::span<const ChannelId>{selected},name);
            }
        } else if(operation=="REMOVE_BUS") {
            removedChannels.push_back(id);
            result=editor_.removeBus(expected,id);
        } else if(operation=="DELETE_CHANNEL") {
            const auto rawIds=payload.getProperty("channelIds",{});
            if(rawIds.isVoid())removedChannels.push_back(id);
            else {
                const auto* ids=rawIds.getArray();
                if(!ids||ids->size()<2||std::size_t(ids->size())>editor_.roster().size()||(*ids)[0]!=rawId)
                    return bad("INVALID_LOGICAL_CHANNEL_SELECTION");
                removedChannels.reserve(ids->size());
                for(const auto& raw:*ids){
                    std::uint64_t channel=0;
                    if(!armix::session::parseDecimal(raw,channel)||!channel)
                        return bad("INVALID_LOGICAL_CHANNEL_SELECTION");
                    removedChannels.push_back({channel});
                }
            }
            if(!document_.logicalOnly&&std::any_of(removedChannels.begin(),removedChannels.end(),[&](auto target){
                return std::find(document_.legacyIds.inputs.begin(),document_.legacyIds.inputs.end(),target)
                       !=document_.legacyIds.inputs.end();
            }))return bad("LEGACY_INPUT_REQUIRED");
            result=editor_.removeInputs(expected,removedChannels);
        } else if(operation=="RENAME_CHANNEL") {
            edit.kind=ChannelEdit::Kind::rename;
            edit.text=text.toStdString();
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_PROCESSING_FORMAT") {
            const auto target=payload.getProperty("format","").toString();
            if(target!="MONO" && target!="STEREO")
                return bad("INVALID_FORMAT");
            edit.kind=ChannelEdit::Kind::setFormat;
            edit.format=target=="MONO"?
                armix::mixer::ProcessingFormat::mono:
                armix::mixer::ProcessingFormat::stereo;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_INPUT_POLARITY") {
            if(!number.isBool())return bad("INVALID_INPUT_POLARITY");
            edit.kind=ChannelEdit::Kind::setPolarity;
            edit.enabled=static_cast<bool>(number);
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_INPUT_GAIN") {
            if(!(number.isDouble() || number.isInt() || number.isInt64()))
                return bad("INVALID_INPUT_GAIN");
            const auto n=static_cast<double>(number);
            const auto* owner=editor_.roster().find(id);
            if(!owner || owner->role!=Role::input || !std::isfinite(n) ||
               n< -24. || n>24.)return bad("INVALID_INPUT_GAIN");
            edit.kind=ChannelEdit::Kind::setInputGain;
            edit.value=static_cast<float>(std::pow(10.,n/20.));
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_WIRE_SUM_GAIN") {
            if(!(number.isDouble() || number.isInt() || number.isInt64()))
                return bad("INVALID_WIRE_SUM_GAIN");
            const auto n=static_cast<double>(number);
            const auto* owner=editor_.roster().find(id);
            if(!owner || (owner->role!=Role::input && owner->role!=Role::group && owner->role!=Role::fxReturn) || !std::isfinite(n) ||
               n< -60. || n>6.)return bad("INVALID_WIRE_SUM_GAIN");
            edit.kind=ChannelEdit::Kind::setWireSumGain;
            edit.value=static_cast<float>(n<=-60.?0.:std::pow(10.,n/20.));
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_FADER" || operation=="SET_PAN") {
            if(!(number.isDouble() || number.isInt() || number.isInt64()))
                return bad("INVALID_CONTROL_VALUE");
            const auto n=static_cast<double>(number);
            if(!std::isfinite(n))return bad("INVALID_CONTROL_VALUE");
            if(operation=="SET_FADER") {
                if(n< -60. || n>10.)return bad("INVALID_FADER_DB");
                edit.kind=ChannelEdit::Kind::setFader;
                edit.value=static_cast<float>(std::pow(10.,n/20.));
            } else {
                if(n< -1. || n>1.)return bad("INVALID_PAN");
                edit.kind=ChannelEdit::Kind::setPan;
                edit.value=static_cast<float>(n);
            }
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_WIRE_GAIN") {
            std::uint64_t edgeId=0;
            const auto gain=payload.getProperty("gainLinear",{});
            if(!armix::session::parseDecimal(payload.getProperty("edgeId",{}),edgeId)||!edgeId||
               !(gain.isDouble()||gain.isInt()))return bad("INVALID_SEND_GAIN");
            const auto linear=static_cast<double>(gain);
            if(!std::isfinite(linear)||linear<0.||linear>2.)return bad("INVALID_SEND_GAIN");
            edit.kind=ChannelEdit::Kind::setSendGain;
            edit.sendEdgeId=edgeId;
            edit.value=static_cast<float>(linear);
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_SEND_TAP") {
            const auto raw=payload.getProperty("edgeId",{});
            std::uint64_t edgeId=0;
            if(!armix::session::parseDecimal(raw,edgeId)||!edgeId)
                return bad("INVALID_SEND_TAP_EDGE");
            const auto tap=payload.getProperty("tap","").toString();
            if(tap!="PRE_FADER" && tap!="POST_FADER")
                return bad("INVALID_SEND_TAP_STAGE");
            edit.kind=ChannelEdit::Kind::setSendTap;
            edit.sendEdgeId=edgeId;
            edit.preFader=tap=="PRE_FADER";
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_SEND_ENABLED") {
            // Document-only operation: never impersonate installed ASIO PCM.
            const auto raw=payload.getProperty("edgeId",{});
            const auto enabled=payload.getProperty("enabled",{});
            std::uint64_t edgeId=0;
            if(!armix::session::parseDecimal(raw,edgeId)||!edgeId||
               !enabled.isBool())return bad("INVALID_SEND_ENABLED");
            edit.kind=ChannelEdit::Kind::setSendEnabled;
            edit.sendEdgeId=edgeId;
            edit.enabled=static_cast<bool>(enabled);
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_MUTE" || operation=="SET_SOLO") {
            if(!number.isBool())return bad("INVALID_BOOLEAN_CONTROL");
            edit.kind=operation=="SET_MUTE"?
                ChannelEdit::Kind::setMute:ChannelEdit::Kind::setSolo;
            edit.enabled=static_cast<bool>(number);
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_INTERNAL_SOURCE") {
            const auto* row=editor_.roster().find(id);
            const auto mode=payload.getProperty("mode","").toString();
            const auto deck=payload.getProperty("deckId","").toString();
            if(!row||row->role!=Role::input||
               !((mode=="NONE"&&deck.isEmpty())||
                 (mode=="PLAYER"&&(deck=="1"||deck=="2"))||(mode=="BROWSER"&&deck.isEmpty())))
                return bad("INVALID_LOGICAL_INTERNAL_SOURCE");
            edit.kind=ChannelEdit::Kind::touchDocumentRevision;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="MOVE_FX_REFERENCE") {
            const auto* from=editor_.roster().find(id);
            const auto slot=payload.getProperty("slot",{}),position=payload.getProperty("toSlot",{});
            std::uint64_t target=0;
            if(!slot.isInt()||int(slot)<0||!position.isInt()||int(position)<0||
               !armix::session::parseDecimal(payload.getProperty("toChannelId",{}),target)||!target)
                return bad("INVALID_LOGICAL_FX_DESTINATION");
            const auto* to=editor_.roster().find({target});
            const auto sourceSlot=std::size_t(int(slot)),targetSlot=std::size_t(int(position));
            if(!from||!to||from->role==Role::monitor||to->role==Role::monitor||
                sourceSlot>=from->insertCatalogIds.size()||
                payload.getProperty("instanceId",{})!=juce::var(fxToken(id,sourceSlot)))
                return bad("STALE_LOGICAL_FX_INSTANCE");
            const bool same=target==id.value;
            if((same&&sourceSlot==targetSlot)||targetSlot>to->insertCatalogIds.size()-(same?1u:0u)||
               (!same&&to->insertCatalogIds.size()>=8))
                return bad("INVALID_LOGICAL_FX_DESTINATION");
            const bool wet=armix::mixer::isWetReturnCatalog(from->insertCatalogIds[sourceSlot]);
            if(wet&&!same&&(to->role!=Role::fxReturn||
               std::count_if(from->insertCatalogIds.begin(),from->insertCatalogIds.end(),
                             armix::mixer::isWetReturnCatalog)==1))
                return bad("FX_RETURN_REQUIRES_WET_PROCESSOR");
            edit.kind=ChannelEdit::Kind::moveInsertReference;
            edit.position=sourceSlot;edit.target={target};edit.insertPosition=targetSlot;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="REMOVE_FX_REFERENCE") {
            const auto* row=editor_.roster().find(id);
            const auto v=payload.getProperty("slot",{});
            if(!v.isInt() || !row || static_cast<int>(v)<0 ||
               static_cast<std::size_t>(static_cast<int>(v))>=row->insertCatalogIds.size())
                return bad("INVALID_LOGICAL_FX_SLOT");
            const auto index=static_cast<std::size_t>(static_cast<int>(v));
            if(armix::mixer::isWetReturnCatalog(row->insertCatalogIds[index])&&
               std::count_if(row->insertCatalogIds.begin(),row->insertCatalogIds.end(),
                             armix::mixer::isWetReturnCatalog)==1)
                return bad("FX_RETURN_REQUIRES_WET_PROCESSOR");
            edit.kind=ChannelEdit::Kind::removeInsertReference;
            edit.position=index;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_FX_SLOT_BYPASS") {
            const auto* row=editor_.roster().find(id);
            const auto v=payload.getProperty("slot",{}),enabled=payload.getProperty("enabled",{});
            if(!v.isInt() || !enabled.isBool() || !row || static_cast<int>(v)<0 ||
               static_cast<std::size_t>(static_cast<int>(v))>=row->insertCatalogIds.size())
                return bad("INVALID_LOGICAL_FX_SLOT");
            edit.kind=ChannelEdit::Kind::touchDocumentRevision;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="SET_FX_RACK_BYPASS") {
            if(!number.isBool() || !editor_.roster().find(id))
                return bad("INVALID_LOGICAL_RACK");
            // Bypass lives in .smix metadata. Bump the authoritative
            // revision explicitly, never rewrite a live DSP parameter.
            edit.kind=ChannelEdit::Kind::touchDocumentRevision;
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="ADD_FX_REFERENCE") {
            const auto catalog=payload.getProperty("catalogId","").toString();
            // The JUCE host verifies every external identity against its
            // actual installed catalog before calling this editor. Here we
            // store only an opaque reference, never load a vendor DLL.
            if(catalog.isEmpty() || catalog.getNumBytesAsUTF8()>256 ||
               catalog.containsChar('\n') || catalog.containsChar('\r'))
                return bad("INVALID_OFFLINE_FX_CATALOG");
            const auto* row=editor_.roster().find(id);
            if(armix::mixer::isWetReturnCatalog(catalog.toStdString())&&
               (!row||row->role!=ChannelRole::fxReturn))
                return bad("WET_RETURN_REQUIRES_FX_RETURN_CHANNEL");
            edit.kind=ChannelEdit::Kind::addInsertReference;
            edit.text=catalog.toStdString();
            result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
        } else if(operation=="WIRE_TRANSACTION") {
            const auto changes=payload.getProperty("changes",{});
            const auto* ops=changes.getArray();
            if(!ops || ops->size()!=1)return bad("INVALID_WIRE_BATCH");
            const auto& change=ops->getReference(0);
            const auto type=change.getProperty("op","").toString();
            std::uint64_t from=0,to=0,edgeId=0;
            if(!armix::session::parseDecimal(change.getProperty("from",{}),from) || !from)
                return bad("INVALID_WIRE_SOURCE");
            // Intent target and WIRE payload must identify the SAME stable
            // ChannelId. A stale UI edge/ordinal must never mutate another
            // channel's saved routes under a legitimate request envelope.
            // Validate before edit() or wire(): rejected intents must not
            // advance the logical revision or persist an incorrect .smix.
            if(from!=idValue)return bad("WIRE_CHANNEL_ID_MISMATCH");
            if(type=="DISCONNECT") {
                edit.kind=ChannelEdit::Kind::setPrimaryOutput;
                edit.id={from};edit.target={};
                result=editor_.edit(expected,std::span<const ChannelEdit>{&edit,1});
            } else {
                WireChange wire;
                wire.from={from};
                if(type=="REMOVE") {
                    wire.kind=WireChange::Kind::remove;
                    if(!armix::session::parseDecimal(change.getProperty("edgeId",{}),edgeId))
                        return bad("INVALID_WIRE_EDGE");
                    wire.edgeId=edgeId;
                } else {
                    if(!armix::session::parseDecimal(change.getProperty("to",{}),to))
                        return bad("INVALID_WIRE_DESTINATION");
                    wire.to={to};
                    wire.kind=type=="ROUTE_ONLY"?WireChange::Kind::routeOnly:
                        type=="CONNECT"?WireChange::Kind::connect:
                        WireChange::Kind::retarget;
                    if(type!="ROUTE_ONLY"&&type!="CONNECT"&&type!="RETARGET")
                        return bad("INVALID_WIRE_OPERATION");
                    if(type=="RETARGET") {
                        if(!armix::session::parseDecimal(change.getProperty("edgeId",{}),edgeId))
                            return bad("INVALID_WIRE_EDGE");
                        wire.edgeId=edgeId;
                    }
                    const auto gain=change.getProperty("gainLinear",juce::var(1.0));
                    if(!(gain.isDouble()||gain.isInt()))
                        return bad("INVALID_SEND_GAIN");
                    wire.gain=static_cast<float>(static_cast<double>(gain));
                    if(type=="CONNECT"&&change.getDynamicObject()->hasProperty("tap")) {
                        const auto tap=change.getProperty("tap","").toString();
                        if(tap!="PRE_FADER"&&tap!="POST_FADER")return bad("INVALID_SEND_TAP_STAGE");
                        wire.preFader=tap=="PRE_FADER";
                    }
                }
                result=editor_.wire(expected,std::span<const WireChange>{&wire,1});
            }
        } else return bad("UNSUPPORTED_LOGICAL_OPERATION");
        if(!result.accepted()){
            ack.error="LOGICAL_EDIT_REJECTED";
            return ack;
        }
        sync();
        if(operation=="SET_INTERNAL_SOURCE") {
            const auto mode=payload.getProperty("mode","").toString();
            const auto deck=mode=="BROWSER"?armix::browser::sourceId:mode=="PLAYER"?
                (payload.getProperty("deckId","").toString()=="2"?2u:1u):0u;
            // Persist the same unique virtual deck ownership as the live
            // patch. No device ordinal or audio admission is fabricated.
            auto& sources=document_.request.sources;
            std::erase_if(sources,[&](const auto& source){
                return source.id==id||(deck&&source.kind==DynamicSourceKind::playerDeck&&source.deckId==deck);
            });
            std::erase_if(document_.waitingAsioInputs,[&](const auto& source){return source.id==id;});
            (void)document_.logicalInputs.assign(id.value,0);
            if(deck)sources.push_back({id,-1,-1,true,DynamicSourceKind::playerDeck,deck});
        }
        if(operation=="MOVE_FX_REFERENCE") {
            // Apply the same remove/insert ordinals to stored binary states
            // and planned bypasses. A digest belongs to the FX, not its slot.
            const auto remap=[&](auto& fx){
                if(fx.channel==id&&fx.slot==edit.position){
                    fx.channel=edit.target;fx.slot=edit.insertPosition;return;
                }
                if(fx.channel==id&&fx.slot>edit.position)--fx.slot;
                if(fx.channel==edit.target&&fx.slot>=edit.insertPosition)++fx.slot;
            };
            for(auto& item:document_.inserts)remap(item);
            for(auto& bypass:document_.plannedSlotBypassed)remap(bypass);
            auto& inserts=document_.inserts;
            std::sort(inserts.begin(),inserts.end(),[](const auto& a,const auto& b){
                return std::tie(a.channel.value,a.slot)<std::tie(b.channel.value,b.slot);
            });
        }
        if(operation=="REMOVE_FX_REFERENCE") {
            const auto erased=static_cast<std::size_t>(static_cast<int>(
                payload.getProperty("slot",0)));
            auto& inserts=document_.inserts;
            std::erase_if(inserts,[&](const auto& fx){return fx.channel==id&&fx.slot==erased;});
            for(auto& fx:inserts)
                if(fx.channel==id && fx.slot>erased)--fx.slot;
            pruneFxStates();
            auto& planned=document_.plannedSlotBypassed;
            planned.erase(std::remove_if(planned.begin(),planned.end(),
                [&](const auto& p){return p.channel==id && p.slot==erased;}),
                planned.end());
            for(auto& p:planned)
                if(p.channel==id && p.slot>erased)--p.slot;
        }
        if(operation=="SET_FX_SLOT_BYPASS") {
            auto& planned=document_.plannedSlotBypassed;
            const auto slot=static_cast<std::size_t>(static_cast<int>(
                payload.getProperty("slot",0)));
            planned.erase(std::remove_if(planned.begin(),planned.end(),
                [&](const auto& p){return p.channel==id && p.slot==slot;}),
                planned.end());
            const auto enabled=static_cast<bool>(payload.getProperty("enabled",false));
            auto stored=std::find_if(document_.inserts.begin(),document_.inserts.end(),
                [&](const auto& fx){return fx.channel==id && fx.slot==slot;});
            if(stored!=document_.inserts.end())stored->bypass=enabled;
            else if(enabled)planned.push_back({id,slot});
        }
        if(operation=="SET_FX_RACK_BYPASS") {
            const bool bypass=static_cast<bool>(number);
            auto& racks=document_.rackBypassed;
            racks.erase(std::remove(racks.begin(),racks.end(),id),racks.end());
            if(bypass)racks.push_back(id);
        }
        // Delete never keeps a dangling native insert/preset from the removed
        // ChannelId; no vendor destructors or PCM are touched here.
        if(operation=="DELETE_CHANNEL" || operation=="REMOVE_BUS") {
            const auto absent=[&](ChannelId target){
                return std::find(removedChannels.begin(),removedChannels.end(),target)!=removedChannels.end();
            };
            std::erase_if(document_.request.sources,[&](const auto& source){return absent(source.id);});
            for(const auto removed:removedChannels){
                (void)document_.logicalInputs.assign(removed.value,0);
                (void)document_.logicalOutputs.clear(removed.value);
            }
            std::erase_if(document_.externalOutputs,[&](const auto& patch){return absent(patch.channel);});
            std::erase_if(document_.wasapiExternalOutputs,[&](const auto& patch){return absent(patch.channel);});
            std::erase_if(document_.waitingAsioInputs,[&](const auto& source){return absent(source.id);});
            document_.inserts.erase(std::remove_if(
                document_.inserts.begin(),document_.inserts.end(),
                [&](const auto& fx){return !editor_.roster().find(fx.channel);}),
                document_.inserts.end());
            document_.plannedSlotBypassed.erase(std::remove_if(
                document_.plannedSlotBypassed.begin(),document_.plannedSlotBypassed.end(),
                [&](const auto& fx){return !editor_.roster().find(fx.channel);}),
                document_.plannedSlotBypassed.end());
            document_.rackBypassed.erase(std::remove_if(
                document_.rackBypassed.begin(),document_.rackBypassed.end(),
                [&](auto channel){return !editor_.roster().find(channel);}),
                document_.rackBypassed.end());
            std::vector<armix::shows::BinaryState> retained;
            for(const auto& state:states_) {
                if(std::any_of(document_.inserts.begin(),document_.inserts.end(),
                     [&](const auto& fx){return fx.sha256==state.sha256;}))
                    retained.push_back(state);
            }
            states_=std::move(retained);
        }
        ack.accepted=true;ack.revision=revision();
        if(!result.createdIds.empty())
            ack.createdId=juce::String(std::to_string(result.createdIds[0].value));
        return ack;
    }

    juce::var snapshot() const {
        auto graph=object(),cap=object();
        set(cap,"callbackOwnsChannelIds",false);
        juce::Array<juce::var> operations;
        for(const char* op:{"CREATE_CHANNEL","DELETE_CHANNEL","CREATE_GROUP",
            "REMOVE_BUS","RENAME_CHANNEL","SET_FADER","SET_INPUT_GAIN","SET_INPUT_POLARITY","SET_WIRE_SUM_GAIN","SET_PAN","SET_MUTE",
            "SET_SOLO","SET_PROCESSING_FORMAT","WIRE_TRANSACTION",
            "SET_SEND_ENABLED","SET_SEND_TAP","SET_WIRE_GAIN",
            "ADD_FX_REFERENCE","REMOVE_FX_REFERENCE","MOVE_FX_REFERENCE","SET_INTERNAL_SOURCE",
            "SET_FX_SLOT_BYPASS","SET_FX_RACK_BYPASS"})operations.add(juce::String(op));
        set(cap,"supportedOps",juce::var(operations));
        set(cap,"dynamicChannels",true);set(cap,"groups",true);
        set(cap,"fxReturns",true);set(cap,"monitor",false);
        juce::Array<juce::var> rows,edges,destinations;
        for(const auto& row:editor_.roster().channels()) {
            auto channel=object(),controls=object();
            set(channel,"id",str(row.id.value));
            set(channel,"name",juce::String::fromUTF8(row.name.c_str()));
            const char* role=row.role==Role::main?"MAIN":
                row.role==Role::group?"GROUP":
                row.role==Role::fxReturn?"FX_RETURN":
                row.role==Role::monitor?"MONITOR":"INPUT";
            set(channel,"role",role);
            set(channel,"processingFormat",row.format==armix::mixer::ProcessingFormat::stereo?
                "STEREO":"MONO");
            if(row.role==Role::input)set(controls,"polarityInverted",row.polarityInverted);
            if(row.role==Role::input)set(controls,"inputGainDb",row.inputGainLinear>0.f?
                20.*std::log10(static_cast<double>(row.inputGainLinear)):-144.);
            if(!(row.role!=Role::input && row.role!=Role::group && row.role!=Role::fxReturn))set(controls,"wireSumGainDb",row.wireSumGainLinear>0.f?
                std::max(-60.,20.*std::log10(static_cast<double>(row.wireSumGainLinear))):-60.);
            set(controls,"faderDb",row.faderLinear>0.f?
                std::max(-60.,20.*std::log10(static_cast<double>(row.faderLinear))):-60.);
            set(controls,"pan",static_cast<double>(row.pan));
            set(controls,"mute",row.mute);set(controls,"solo",row.solo);
            set(channel,"controls",controls);
            auto source=object();
            set(source,"sourceFormat","NONE");
            for(const auto& patch:document_.request.sources)
                if(patch.id==row.id&&patch.kind==DynamicSourceKind::playerDeck&&
                   (patch.deckId==1||patch.deckId==2||patch.deckId==armix::browser::sourceId)){
                    const bool browserSource=patch.deckId==armix::browser::sourceId;
                    set(source,"sourceFormat",browserSource?"BROWSER":"PLAYER");
                    set(source,browserSource?"sourceId":"playerDeckId",str(patch.deckId));
                    break;
                }
            set(channel,"source",source);
            juce::Array<juce::var> inserts,sends;
            for(std::size_t slot=0;slot<row.insertCatalogIds.size();++slot) {
                const auto& catalog=row.insertCatalogIds[slot];
                const auto id=juce::String::fromUTF8(catalog.c_str());
                auto fx=object();
                set(fx,"id",fxToken(row.id,slot));
                set(fx,"catalogId",id);
                const auto stored=std::find_if(document_.inserts.begin(),
                    document_.inserts.end(),[&](const auto& insert){
                        return insert.channel==row.id && insert.slot==slot;
                    });
                const auto label=id=="armix.builtin.arson-harmony.v1"?"Harmonice":
                    stored!=document_.inserts.end() && stored->name.isNotEmpty()?stored->name:
                    id=="armix.builtin.channel-compressor.v1"?"Compressor":
                    id=="armix.builtin.limiter.v1"?"Limiter":
                    id=="armix.builtin.auto-ducker.v1"?"Auto Ducker":
                    id=="armix.builtin.channel-eq.v1"?"Parametric EQ":id;
                const bool unavailable=stored!=document_.inserts.end()&&stored->stateUnavailable;
                set(fx,"name",unavailable?juce::String(label)+" [state unavailable]":juce::String(label));
                set(fx,"stateUnavailable",unavailable);
                set(fx,"bypassed",slotFxBypassed(row.id,slot,
                    stored==document_.inserts.end()?nullptr:&*stored));
                inserts.add(fx);
            }
            for(const auto& send:row.sends) {
                auto edge=object();
                set(edge,"edgeId",str(send.edgeId));
                set(edge,"from",str(row.id.value));
                set(edge,"to",str(send.destination.value));
                set(edge,"signalKind","AUDIO");set(edge,"enabled",true);
                // The wire remains present; SEND ON is an independent audio gate.
                set(edge,"sendEnabled",send.enabled);
                set(edge,"gainLinear",static_cast<double>(send.gain));
                set(edge,"primaryOutput",send.primaryOutput);
                set(edge,"tap",send.preFader?"SPLIT_PRE":"POST_FADER");
                // Never confuse the modern post-FX PRE_FADER tap with PRE_FX.
                set(edge,"tapStage",send.preFader?"PRE_FADER":"POST_FADER");
                edges.add(edge);
                sends.add(edge);
                if(send.primaryOutput)set(channel,"primaryOutId",str(send.destination.value));
            }
            set(channel,"sends",juce::var(sends));
            set(channel,"inserts",juce::var(inserts));
            set(channel,"fxRackBypassed",rackFxBypassed(row.id));
            rows.add(channel);
        }
        set(graph,"channels",juce::var(rows));set(graph,"edges",juce::var(edges));
        set(graph,"destinations",juce::var(destinations));
        set(graph,"mainChannelId",str(editor_.mainId().value));
        set(graph,"revision",str(revision()));
        set(graph,"rosterRevision",str(revision()));
        set(graph,"capabilities",cap);
        auto result=object();
        set(result,"schema","arsonmix.native.logical-mixer.v1");
        set(result,"authority","LOGICAL_ONLY");
        set(result,"workspaceToken",workspaceToken_);
        set(result,"revision",str(revision()));
        set(result,"graph",graph);
        set(result,"physicalOutputAdmitted",false);
        set(result,"outputArmed",false);
        return result;
    }

private:
    armix::mixer::DeviceIndependentMixerSession editor_;
    MixerSessionDocument document_;
    juce::String workspaceToken_=juce::Uuid().toDashedString().toLowerCase();
    std::vector<armix::shows::BinaryState> states_;

    void pruneFxStates() {
        std::erase_if(states_,[&](const auto& state){
            return std::none_of(document_.inserts.begin(),document_.inserts.end(),
                [&](const auto& fx){return fx.sha256==state.sha256;});
        });
    }

    void sync() {
        document_.roster=editor_.roster();
        document_.acceptedRevision=editor_.revision();
        document_.savedMs=juce::Time::currentTimeMillis();
    }
    static juce::var object() {return juce::var(new juce::DynamicObject());}
    static juce::String str(std::uint64_t v) {
        return juce::String(std::to_string(v));
    }
    static void set(juce::var& dst,const char* key,const juce::var& value) {
        dst.getDynamicObject()->setProperty(key,value);
    }
};
} // namespace armix::session
