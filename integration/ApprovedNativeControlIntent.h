// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <functional>
#include "ApprovedNativeV8Projection.h"
#include "../engine/core/DynamicChannelRoster.h"
#include "../engine/core/LinkedScalarPlan.h"
#include <set>
#include <charconv>
#include <system_error>
#include <juce_core/juce_core.h>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <span>
#include <vector>

// INTEGRATOR M3-B: bridge the approved /preview/ control ABI to the ONE
// native ChannelId PCM owner from ENGINE #266. Translation is CONTROL-thread
// only and has NO side effects. It does not install, drive or claim audio.
// Real JUCE nativeBus/callback admission and genuine mutating operation
// support must be independently established by the producer before use.
//
// The public UI submits SET_FADER/PAN/MUTE/SOLO; native PCM currently uses
// NATIVE_SET_CHANNEL_MIX / NATIVE_SET_CHANNEL_MUTE_SOLO / NATIVE_SET_BUS_MIX.
// This translator NEVER fabricates capability support or stable ChannelIds.
namespace armix::console {
struct ApprovedNativeControlIntent {
    juce::var translated;
    juce::String error;
    bool ok() const noexcept { return translated.isObject() && error.isEmpty(); }
};

inline bool approvedHasOperation(const juce::var& list,const char* name) {
    const auto* values=list.getArray();
    return values && values->contains(juce::var(juce::String(name)));
}

inline ApprovedNativeControlIntent translateApprovedNativeControl(
    const juce::var& publicIntent,
    const juce::var& acceptedSnapshot,
    const juce::var& installedBus) {
    const auto reject=[](const char* code)->ApprovedNativeControlIntent {
        return {{},juce::String(code)};
    };
    if(!publicIntent.isObject() || !acceptedSnapshot.isObject() ||
       !installedBus.isObject())return reject("NATIVE_READBACK_UNAVAILABLE");
    const auto device=acceptedSnapshot.getProperty("device",{});
    const auto graph=acceptedSnapshot.getProperty("graph",{});
    const auto caps=graph.getProperty("capabilities",{});
    const auto rows=graph.getProperty("channels",{});
    const auto nativeRows=installedBus.getProperty("channels",{});
    const auto& ids=publicIntent.getProperty("targetChannelId",{});
    const auto& request=publicIntent.getProperty("requestId",{});
    const auto op=publicIntent.getProperty("operation",{}).toString();
    const auto epoch=device.getProperty("epoch",{});
    const auto revision=graph.getProperty("revision",{});
    const auto roster=graph.getProperty("rosterRevision",{});
    if(!device.isObject() || !graph.isObject() || !caps.isObject() ||
       !rows.isArray() || !nativeRows.isArray() ||
       !static_cast<bool>(caps.getProperty("callbackOwnsChannelIds",false)) ||
       !nativeV8Decimal(epoch) || epoch.toString()=="0" ||
       !nativeV8Decimal(revision) || revision.toString()=="0" ||
       !nativeV8Decimal(roster) || roster.toString()=="0" ||
       !nativeV8Decimal(ids) || ids.toString()=="0")
        return reject("CHANNELID_CALLBACK_NOT_ADMITTED");
    // Reject cross-device / cross-graph commands BEFORE any conversion.
    if(publicIntent.getProperty("deviceEpoch",{}).toString()!=epoch.toString() ||
       publicIntent.getProperty("baseGraphRevision",{}).toString()!=revision.toString() ||
       publicIntent.getProperty("baseRosterRevision",{}).toString()!=roster.toString() ||
       installedBus.getProperty("graphRevision",{}).toString()!=revision.toString() ||
       installedBus.getProperty("rosterRevision",{}).toString()!=roster.toString())
        return reject("STALE_NATIVE_CONTROL_REVISION");
    if(!request.isString() || request.toString().isEmpty() ||
       request.toString().length()>128)return reject("INVALID_REQUEST_ID");
    // A true ChannelId processing M/ST edit is structural PCM, never an
    // M4 ordinal patch. Check both independent producer and public contracts
    // before passing device/graph/roster-fenced native identities.
    // GAIN is a REAL pre-insert PCM scalar; never alias SET_FADER, the ASIO
    // microphone preamp or an unadmitted browser-only `trim` variable.
    if(op=="SET_INPUT_POLARITY") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"SET_INPUT_POLARITY")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),"NATIVE_SET_INPUT_POLARITY"))
            return reject("NATIVE_INPUT_POLARITY_NOT_ADMITTED");
        juce::var owner,producer;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id",{})==ids)owner=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id",{})==ids)producer=row;
        const auto prior=owner.getProperty("controls",{}).getProperty("polarityInverted",{});
        const auto value=publicIntent.getProperty("payload",{}).getProperty("value",{});
        if(owner.getProperty("role",{})!=juce::var("INPUT")||
           producer.getProperty("role",{})!=juce::var("INPUT")||!prior.isBool()||
           prior!=producer.getProperty("polarityInverted",{})||!value.isBool())
            return reject("INVALID_INPUT_POLARITY_OR_READBACK");
        auto translated=std::make_unique<juce::DynamicObject>();
        translated->setProperty("requestId",request);
        translated->setProperty("deviceEpoch",epoch);
        translated->setProperty("baseGraphRevision",revision);
        translated->setProperty("baseRosterRevision",roster);
        translated->setProperty("targetChannelId",ids);
        translated->setProperty("operation","NATIVE_SET_INPUT_POLARITY");
        translated->setProperty("payload",publicIntent.getProperty("payload",{}));
        return {juce::var(translated.release()),{}};
    }
    if(op=="SET_INPUT_GAIN") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"SET_INPUT_GAIN")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_SET_INPUT_GAIN"))
            return reject("NATIVE_INPUT_GAIN_NOT_ADMITTED");
        juce::var owner,producer;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())owner=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())producer=row;
        if(!owner.isObject()||!producer.isObject()||
           owner.getProperty("role","").toString()!="INPUT" ||
           producer.getProperty("role","").toString()!="INPUT")
            return reject("INPUT_GAIN_SOURCE_NOT_ADMITTED");
        double acceptedDb=0.,nativeGain=0.,requestedDb=0.;
        const auto ownerControls=owner.getProperty("controls",{});
        if(!ownerControls.isObject()||
           !nativeV8Number(ownerControls.getProperty("inputGainDb",{}),acceptedDb)||
           !nativeV8Number(producer.getProperty("inputGain",{}),nativeGain)||
           nativeGain<0.||nativeGain>16.)
            return reject("INPUT_GAIN_READBACK_UNAVAILABLE");
        const double nativeDb=nativeGain>0.?20.*std::log10(nativeGain):-144.;
        if(std::abs(nativeDb-acceptedDb)>0.12)
            return reject("STALE_INPUT_GAIN_READBACK");
        const auto payload=publicIntent.getProperty("payload",{});
        if(!payload.isObject()||
           !nativeV8Number(payload.getProperty("valueDb",{}),requestedDb)||
           requestedDb< -24.||requestedDb>24.)
            return reject("INVALID_INPUT_GAIN_VALUE");
        const double linear=std::pow(10.,requestedDb/20.);
        if(!std::isfinite(linear)||linear>16.)return reject("INPUT_GAIN_UNREPRESENTABLE");
        auto args=std::make_unique<juce::DynamicObject>();
        args->setProperty("gain",linear);
        auto translated=std::make_unique<juce::DynamicObject>();
        translated->setProperty("requestId",request);
        translated->setProperty("deviceEpoch",epoch);
        translated->setProperty("baseGraphRevision",revision);
        translated->setProperty("baseRosterRevision",roster);
        translated->setProperty("targetChannelId",ids);
        translated->setProperty("operation","NATIVE_SET_INPUT_GAIN");
        translated->setProperty("payload",juce::var(args.release()));
        return {juce::var(translated.release()),{}};
    }
    if(op=="SET_WIRE_SUM_GAIN") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"SET_WIRE_SUM_GAIN")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_SET_WIRE_SUM_GAIN"))
            return reject("NATIVE_WIRE_SUM_GAIN_NOT_ADMITTED");
        juce::var owner,producer;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())owner=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())producer=row;
        if(!owner.isObject()||!producer.isObject()||
           !([](const juce::String& r){return r=="INPUT"||r=="GROUP"||r=="FX_RETURN";})(owner.getProperty("role","").toString()) ||
           producer.getProperty("role","").toString()!=owner.getProperty("role","").toString())
            return reject("WIRE_SUM_GAIN_SOURCE_NOT_ADMITTED");
        double acceptedDb=0.,nativeGain=0.,requestedDb=0.;
        const auto ownerControls=owner.getProperty("controls",{});
        if(!ownerControls.isObject()||
           !nativeV8Number(ownerControls.getProperty("wireSumGainDb",{}),acceptedDb)||
           !nativeV8Number(producer.getProperty("wireSumGain",{}),nativeGain)||
           nativeGain<0.||nativeGain>2.)
            return reject("WIRE_SUM_GAIN_READBACK_UNAVAILABLE");
        const double nativeDb=nativeGain>0.?std::max(-60.,20.*std::log10(nativeGain)):-60.;
        if(std::abs(nativeDb-acceptedDb)>0.12)
            return reject("STALE_WIRE_SUM_GAIN_READBACK");
        const auto payload=publicIntent.getProperty("payload",{});
        if(!payload.isObject()||
           !nativeV8Number(payload.getProperty("valueDb",{}),requestedDb)||
           requestedDb< -60.||requestedDb>6.)
            return reject("INVALID_WIRE_SUM_GAIN_VALUE");
        const double linear=requestedDb<=-60.?0.:std::pow(10.,requestedDb/20.);
        if(!std::isfinite(linear)||linear>2.)return reject("WIRE_SUM_GAIN_UNREPRESENTABLE");
        auto args=std::make_unique<juce::DynamicObject>();
        args->setProperty("gain",linear);
        auto translated=std::make_unique<juce::DynamicObject>();
        translated->setProperty("requestId",request);
        translated->setProperty("deviceEpoch",epoch);
        translated->setProperty("baseGraphRevision",revision);
        translated->setProperty("baseRosterRevision",roster);
        translated->setProperty("targetChannelId",ids);
        translated->setProperty("operation","NATIVE_SET_WIRE_SUM_GAIN");
        translated->setProperty("payload",juce::var(args.release()));
        return {juce::var(translated.release()),{}};
    }
    if(op=="SET_PROCESSING_FORMAT") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),
                                 "SET_PROCESSING_FORMAT") ||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_SET_PROCESSING_FORMAT"))
            return reject("NATIVE_PROCESSING_FORMAT_NOT_ADMITTED");
        juce::var owner,producer;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())owner=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())producer=row;
        if(!owner.isObject()||!producer.isObject()||
           owner.getProperty("role","").toString()!="INPUT" ||
           producer.getProperty("role","").toString()!="INPUT" ||
           owner.getProperty("processingFormat","").toString()!=
               producer.getProperty("format","").toString())
            return reject("PROCESSING_FORMAT_SOURCE_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto fmt=payload.getProperty("format",{});
        if(!payload.isObject()||!fmt.isString()||
           (fmt.toString()!="MONO"&&fmt.toString()!="STEREO")||
           fmt.toString()==producer.getProperty("format","").toString())
            return reject("INVALID_NATIVE_PROCESSING_FORMAT");
        auto checked=std::make_unique<juce::DynamicObject>();
        checked->setProperty("format",fmt);
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);
        converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);
        converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);
        converted->setProperty("operation","NATIVE_SET_PROCESSING_FORMAT");
        converted->setProperty("payload",juce::var(checked.release()));
        return {juce::var(converted.release()),{}};
    }
    if(op=="SET_SEND_ENABLED") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"SET_SEND_ENABLED")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_SET_SEND_ENABLED"))
            return reject("NATIVE_SEND_ENABLE_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto edgeId=payload.getProperty("edgeId",{});
        const auto enabled=payload.getProperty("enabled",{});
        if(!nativeV8Decimal(edgeId)||!enabled.isBool())
            return reject("INVALID_SEND_ENABLE_PAYLOAD");
        juce::var pub,native;
        const auto p=graph.getProperty("edges",{}),n=installedBus.getProperty("edges",{});
        if(!p.isArray()||!n.isArray())return reject("WIRE_EDGE_INVENTORY_UNAVAILABLE");
        for(const auto& e:*p.getArray())
            if(e.getProperty("edgeId",{})==edgeId&&e.getProperty("from",{})==ids)pub=e;
        for(const auto& e:*n.getArray())
            if(e.getProperty("edgeId",{})==edgeId&&e.getProperty("from",{})==ids)native=e;
        if(!pub.isObject()||!native.isObject()||
           pub.getProperty("primaryOutput",{})!=juce::var(false)||
           native.getProperty("primaryOutput",{})!=juce::var(false)||
           pub.getProperty("to",{})!=native.getProperty("to",{})||
           pub.getProperty("tap",{})!=native.getProperty("tap",{})||
           !pub.getProperty("sendEnabled",{}).isBool()||
           !native.getProperty("enabled",{}).isBool()||
           pub.getProperty("sendEnabled",{})!=native.getProperty("enabled",{})||
           pub.getProperty("sendEnabled",{})==enabled)
            return reject("SEND_ENABLE_STALE_OR_UNCHANGED");
        auto args=std::make_unique<juce::DynamicObject>();
        args->setProperty("edgeId",edgeId);args->setProperty("enabled",enabled);
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);
        converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);
        converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);
        converted->setProperty("operation","NATIVE_SET_SEND_ENABLED");
        converted->setProperty("payload",juce::var(args.release()));
        return {juce::var(converted.release()),{}};
    }
    if(op=="SET_WIRE_GAIN") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"SET_WIRE_GAIN")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),"NATIVE_SET_WIRE_GAIN"))
            return reject("NATIVE_WIRE_GAIN_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto edgeId=payload.getProperty("edgeId",{});
        double gain=0.;
        if(!nativeV8Decimal(edgeId)||!nativeV8Number(payload.getProperty("gainLinear",{}),gain)||
           gain<0.||gain>4.)return reject("INVALID_NATIVE_WIRE_GAIN");
        juce::var publicEdge,nativeEdge;
        const auto pub=graph.getProperty("edges",{}),native=installedBus.getProperty("edges",{});
        if(!pub.isArray()||!native.isArray())return reject("WIRE_EDGE_INVENTORY_UNAVAILABLE");
        for(const auto& e:*pub.getArray())
            if(e.getProperty("edgeId",{})==edgeId&&e.getProperty("from",{})==ids)publicEdge=e;
        for(const auto& e:*native.getArray())
            if(e.getProperty("edgeId",{})==edgeId&&e.getProperty("from",{})==ids)nativeEdge=e;
        if(!publicEdge.isObject()||!nativeEdge.isObject())return reject("WIRE_STALE_EDGE");
        const auto primary=publicEdge.getProperty("primaryOutput",{});
        const auto nativePrimary=nativeEdge.getProperty("primaryOutput",{});
        if(!primary.isBool()||!nativePrimary.isBool()||static_cast<bool>(primary)||
           static_cast<bool>(nativePrimary))return reject("WIRE_PRIMARY_GAIN_FIXED");
        if(publicEdge.getProperty("enabled",{})!=juce::var(true)||
           publicEdge.getProperty("to",{})!=nativeEdge.getProperty("to",{})||
           publicEdge.getProperty("tap",{})!=nativeEdge.getProperty("tap",{}))
            return reject("WIRE_EDGE_IDENTITY_MISMATCH");
        auto checked=std::make_unique<juce::DynamicObject>();
        checked->setProperty("edgeId",edgeId);checked->setProperty("gainLinear",gain);
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);
        converted->setProperty("baseRosterRevision",roster);converted->setProperty("targetChannelId",ids);
        converted->setProperty("operation","NATIVE_SET_WIRE_GAIN");
        converted->setProperty("payload",juce::var(checked.release()));
        return {juce::var(converted.release()),{}};
    }
    // P1 WIRE: the previous GUI emitted APPLY_WIRE_TRANSACTION, but this
    // translator accepted only fader/pan/mute/solo and silently left native
    // BUS routing unavailable. Validate the exact accepted ChannelId/EdgeId
    // inventory and public+native capabilities BEFORE compiling any changes.
    if(op=="APPLY_WIRE_TRANSACTION") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),
                                 "APPLY_WIRE_TRANSACTION") ||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_APPLY_WIRE_TRANSACTION"))
            return reject("NATIVE_WIRE_NOT_ADMITTED");
        juce::var owner,producer;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())owner=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())producer=row;
        if(!owner.isObject()||!producer.isObject()||
           owner.getProperty("role","").toString()!=
           producer.getProperty("role","").toString())
            return reject("WIRE_SOURCE_NOT_ADMITTED");
        const auto sourceRole=owner.getProperty("role","").toString();
        if(sourceRole!="INPUT"&&sourceRole!="GROUP"&&sourceRole!="FX_RETURN")
            return reject("WIRE_INVALID_SOURCE_ROLE");
        const auto sourcePayload=publicIntent.getProperty("payload",{});
        const auto rawChanges=sourcePayload.getProperty("changes",{});
        const auto* changes=rawChanges.getArray();
        if(!changes||changes->isEmpty()||changes->size()>64)
            return reject("WIRE_INVALID_BATCH");
        const auto pubEdges=graph.getProperty("edges",{});
        const auto nativeEdges=installedBus.getProperty("edges",{});
        if(!pubEdges.isArray()||!nativeEdges.isArray())
            return reject("WIRE_EDGE_INVENTORY_UNAVAILABLE");
        juce::Array<juce::var> verified;
        for(const auto& edit:*changes) {
            if(!edit.isObject())return reject("WIRE_INVALID_EDIT");
            const auto kind=edit.getProperty("op","").toString();
            const auto from=edit.getProperty("from",{});
            if(from.toString()!=ids.toString()||
               (kind!="CONNECT" && kind!="REMOVE" &&
                kind!="RETARGET" && kind!="ROUTE_ONLY" && kind!="SET_TAP"))
                return reject("WIRE_SOURCE_OR_OPERATION_INVALID");
            auto item=std::make_unique<juce::DynamicObject>();
            item->setProperty("op",kind);
            item->setProperty("from",ids);
            if(kind=="REMOVE" || kind=="RETARGET" || kind=="SET_TAP") {
                const auto edgeId=edit.getProperty("edgeId",{});
                if(!nativeV8Decimal(edgeId))return reject("WIRE_EDGE_ID_INVALID");
                bool pubFound=false,nativeFound=false;
                for(const auto& e:*pubEdges.getArray())
                    if(e.getProperty("edgeId","").toString()==edgeId.toString() &&
                       e.getProperty("from","").toString()==ids.toString())
                        pubFound=true;
                for(const auto& e:*nativeEdges.getArray())
                    if(e.getProperty("edgeId","").toString()==edgeId.toString() &&
                       e.getProperty("from","").toString()==ids.toString())
                        nativeFound=true;
                if(!pubFound||!nativeFound)return reject("WIRE_STALE_EDGE");
                if(kind=="SET_TAP") {
                    juce::var pub,native;
                    for(const auto& e:*pubEdges.getArray())
                        if(e.getProperty("edgeId",{})==edgeId &&
                           e.getProperty("from",{})==ids)pub=e;
                    for(const auto& e:*nativeEdges.getArray())
                        if(e.getProperty("edgeId",{})==edgeId &&
                           e.getProperty("from",{})==ids)native=e;
                    const auto expectedTap=edit.getProperty("tap","").toString();
                    const auto currentTap=pub.getProperty("tap","").toString();
                    const auto nativeTap=native.getProperty("tap","").toString();
                    if(!pub.isObject()||!native.isObject()||
                       pub.getProperty("primaryOutput",{})!=juce::var(false)||
                       native.getProperty("primaryOutput",{})!=juce::var(false)||
                       pub.getProperty("to",{})!=native.getProperty("to",{})||
                       currentTap!=nativeTap ||
                       (expectedTap!="PRE_FADER"&&expectedTap!="POST_FADER")||
                       currentTap==expectedTap)
                        return reject("WIRE_TAP_NOT_ADMITTED");
                    item->setProperty("tap",expectedTap);
                }
                item->setProperty("edgeId",edgeId);
            }
            if(kind=="CONNECT" || kind=="RETARGET" || kind=="ROUTE_ONLY") {
                const auto to=edit.getProperty("to",{});
                if(!nativeV8Decimal(to) || to.toString()==ids.toString())
                    return reject("WIRE_INVALID_DESTINATION");
                juce::String role;
                juce::String nativeRole;
                for(const auto& row:*rows.getArray())
                    if(row.getProperty("id","").toString()==to.toString())
                        role=row.getProperty("role","").toString();
                for(const auto& row:*nativeRows.getArray())
                    if(row.getProperty("id","").toString()==to.toString())
                        nativeRole=row.getProperty("role","").toString();
                // INPUT describes a channel's hardware-source capability,
                // not an exclusive source selector. The same channel also
                // receives internal PCM, summed before its inserts/fader.
                // Require matching native roles, not a GUI-only destination.
                if(nativeRole!=role ||
                   (role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"&&role!="MAIN"))
                    return reject("WIRE_UNSUPPORTED_DESTINATION");
                // MAIN is a supported ROUTE_ONLY target: the roster makes
                // exactly one serial unity-gain primary edge, no double dry.

                item->setProperty("to",to);
            }
            if(kind=="CONNECT" || kind=="ROUTE_ONLY") {
                double gain=0.;
                if(edit.getProperty("tap","").toString()!="POST_FADER" ||
                   !nativeV8Number(edit.getProperty("gainLinear",{}),gain) ||
                   gain<0.||gain>4.||
                   (kind=="ROUTE_ONLY"&&gain!=1.))
                    return reject("WIRE_UNSUPPORTED_TAP_OR_GAIN");
                item->setProperty("gainLinear",gain);
            }
            verified.add(juce::var(item.release()));
        }
        auto payload=std::make_unique<juce::DynamicObject>();
        payload->setProperty("changes",juce::var(verified));
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);
        converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);
        converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);
        converted->setProperty("operation","NATIVE_APPLY_WIRE_TRANSACTION");
        converted->setProperty("payload",juce::var(payload.release()));
        return {juce::var(converted.release()),{}};
    }
    if(op=="CONVERT_REVERB_RETURN") {
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"CONVERT_REVERB_RETURN")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),"NATIVE_CONVERT_REVERB_RETURN"))
            return reject("DMX_CONVERSION_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto slot=payload.getProperty("slot",{}),token=payload.getProperty("instanceId",{});
        if(!slot.isInt()||static_cast<int>(slot)<0||static_cast<int>(slot)>=8||!token.isString()||token.toString().isEmpty())
            return reject("INVALID_FX_INSTANCE");
        juce::var from,nativeFrom;
        for(const auto& row:*rows.getArray())if(row.getProperty("id",{})==ids)from=row;
        for(const auto& row:*nativeRows.getArray())if(row.getProperty("id",{})==ids)nativeFrom=row;
        const auto pub=from.getProperty("inserts",{}),actual=nativeFrom.getProperty("inserts",{});
        const int index=static_cast<int>(slot);
        if(from.getProperty("role",{}).toString()!="INPUT"||nativeFrom.getProperty("role",{}).toString()!="INPUT"||
           !pub.isArray()||!actual.isArray()||pub.size()!=actual.size()||index+1!=pub.size()||
           pub[index].getProperty("id",{})!=token||actual[index].getProperty("instanceId",{})!=token||
           pub[index].getProperty("catalogId",{}).toString()!="armix.builtin.vocal-reverb.v1")
            return reject("DMX_CONVERSION_REQUIRES_LAST_REVERB_DIRECT_MAIN_INPUT");
        auto args=std::make_unique<juce::DynamicObject>();args->setProperty("slot",slot);args->setProperty("instanceId",token);
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);converted->setProperty("operation","NATIVE_CONVERT_REVERB_RETURN");
        converted->setProperty("payload",juce::var(args.release()));return {juce::var(converted.release()),{}};
    }
    if(op=="REMOVE_INSERT"||op=="MOVE_INSERT") {
        const bool moving=op=="MOVE_INSERT";
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),moving?"MOVE_INSERT":"REMOVE_INSERT")||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),moving?"NATIVE_MOVE_INSERT":"NATIVE_REMOVE_INSERT"))
            return reject("NATIVE_FX_RACK_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto slot=payload.getProperty("slot",{}),token=payload.getProperty("instanceId",{});
        if(!slot.isInt()||static_cast<int>(slot)<0||static_cast<int>(slot)>=8||
           !token.isString()||token.toString().isEmpty())return reject("INVALID_FX_INSTANCE");
        const int index=static_cast<int>(slot);juce::var from,nativeFrom;
        for(const auto& row:*rows.getArray())if(row.getProperty("id",{})==ids)from=row;
        for(const auto& row:*nativeRows.getArray())if(row.getProperty("id",{})==ids)nativeFrom=row;
        const auto pub=from.getProperty("inserts",{}),actual=nativeFrom.getProperty("inserts",{});
        if(!pub.isArray()||!actual.isArray()||pub.size()!=actual.size()||index>=pub.size()||
           pub[index].getProperty("id",{})!=token||actual[index].getProperty("instanceId",{})!=token)
            return reject("STALE_FX_INSTANCE");
        auto args=std::make_unique<juce::DynamicObject>();args->setProperty("slot",slot);
        args->setProperty("instanceId",token);
        if(moving) {
            const auto target=payload.getProperty("toChannelId",{}),position=payload.getProperty("toSlot",{});
            if(!nativeV8Decimal(target)||!position.isInt()||static_cast<int>(position)<0)
                return reject("INVALID_FX_DESTINATION");
            juce::var to,nativeTo;
            for(const auto& row:*rows.getArray())if(row.getProperty("id",{})==target)to=row;
            for(const auto& row:*nativeRows.getArray())if(row.getProperty("id",{})==target)nativeTo=row;
            const auto fx=to.getProperty("inserts",{}),nfx=nativeTo.getProperty("inserts",{});
            const auto role=to.getProperty("role",{}).toString();
            const int count=fx.isArray()?fx.size():-1;
            if(!to.isObject()||!nativeTo.isObject()||role!=nativeTo.getProperty("role",{}).toString()||
               (role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"&&role!="MAIN")||
               !fx.isArray()||!nfx.isArray()||fx.size()!=nfx.size()||
               count-(target==ids?1:0)>=8||static_cast<int>(position)>count-(target==ids?1:0))
                return reject("INVALID_FX_DESTINATION");
            args->setProperty("toChannelId",target);args->setProperty("toSlot",position);
        }
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);converted->setProperty("operation",moving?"NATIVE_MOVE_INSERT":"NATIVE_REMOVE_INSERT");
        converted->setProperty("payload",juce::var(args.release()));return {juce::var(converted.release()),{}};
    }
    if(op=="LOAD_INSERT") {
        // Native-accepted ChannelId + catalog identity + exact next slot.
        // Device/graph/roster were already independently compared above.
        if(!approvedHasOperation(caps.getProperty("supportedOps",{}),"LOAD_INSERT") ||
           !approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                                 "NATIVE_LOAD_INSERT"))
            return reject("NATIVE_VST3_NOT_ADMITTED");
        juce::var ch,nativeCh;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())ch=row;
        for(const auto& row:*nativeRows.getArray())
            if(row.getProperty("id","").toString()==ids.toString())nativeCh=row;
        const auto role=ch.getProperty("role","").toString();
        if(!ch.isObject()||!nativeCh.isObject()||
           role!=nativeCh.getProperty("role","").toString()||
           (role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"&&role!="MAIN"))
            return reject("NATIVE_VST3_TARGET_NOT_ADMITTED");
        const auto payload=publicIntent.getProperty("payload",{});
        const auto catalog=payload.getProperty("catalogId",{});
        const auto slot=payload.getProperty("slot",{});
        const auto publicFx=ch.getProperty("inserts",{});
        const auto nativeFx=nativeCh.getProperty("inserts",{});
        if(!payload.isObject()||!catalog.isString()||
           catalog.toString().isEmpty()||
           catalog.toString().getNumBytesAsUTF8()>256||
           !slot.isInt()||static_cast<int>(slot)<0||
           static_cast<int>(slot)>=8||
           !publicFx.isArray()||!nativeFx.isArray()||
           publicFx.getArray()->size()!=static_cast<int>(slot)||
           nativeFx.getArray()->size()!=static_cast<int>(slot))
            return reject("NATIVE_VST3_SLOT_OR_CATALOG_INVALID");
        auto args=std::make_unique<juce::DynamicObject>();
        args->setProperty("catalogId",catalog);
        args->setProperty("slot",slot);
        auto converted=std::make_unique<juce::DynamicObject>();
        converted->setProperty("requestId",request);
        converted->setProperty("deviceEpoch",epoch);
        converted->setProperty("baseGraphRevision",revision);
        converted->setProperty("baseRosterRevision",roster);
        converted->setProperty("targetChannelId",ids);
        converted->setProperty("operation","NATIVE_LOAD_INSERT");
        converted->setProperty("payload",juce::var(args.release()));
        return {juce::var(converted.release()),{}};
    }
    if(op!="SET_FADER" && op!="SET_PAN" && op!="SET_MUTE" &&
       op!="SET_SOLO")return reject("UNSUPPORTED_APPROVED_CONTROL");
    // Both native *and* GUI-side capabilities must be explicitly advertised
    // from real installed PCM. Native ops alone do not prove that legacy M4
    // ChannelIds (especially original CH1-10) support these controls.
    if(!approvedHasOperation(caps.getProperty("supportedOps",{}),
                             op.toRawUTF8()))
        return reject("PUBLIC_CONTROL_NOT_ADMITTED");
    juce::var channel,producer;
    for(const auto& item:*rows.getArray())
        if(item.getProperty("id","").toString()==ids.toString()) {
            if(channel.isObject())return reject("DUPLICATE_APPROVED_CHANNEL");
            channel=item;
        }
    for(const auto& item:*nativeRows.getArray())
        if(item.getProperty("id","").toString()==ids.toString()) {
            if(producer.isObject())return reject("DUPLICATE_NATIVE_CHANNEL");
            producer=item;
        }
    if(!channel.isObject() || !producer.isObject())
        return reject("UNKNOWN_OR_STALE_CHANNELID");
    const auto role=channel.getProperty("role","").toString();
    if(role!=producer.getProperty("role","").toString())
        return reject("NATIVE_ROLE_MISMATCH");
    const bool input=role=="INPUT";
    const bool bus=role=="GROUP" || role=="FX_RETURN";
    if(!input && !bus)return reject("CHANNEL_ROLE_NOT_MUTABLE");
    // A native GROUP has exactly the same ChannelId mute/solo atomics as
    // an INPUT. Keep the legacy AUX distinction in the engine role gate.
    const auto controls=channel.getProperty("controls",{});
    if(!controls.isObject())return reject("INVALID_NATIVE_CONTROLS");
    const auto fader=controls.getProperty("faderDb",{});
    const auto pan=controls.getProperty("pan",{});
    const auto mute=controls.getProperty("mute",{});
    const auto solo=controls.getProperty("solo",{});
    double acceptedDb=0.,acceptedPan=0.,nativeGain=0.,nativePan=0.;
    if(!nativeV8Number(fader,acceptedDb) ||
       !nativeV8Number(pan,acceptedPan) ||
       !nativeV8Number(producer.getProperty("fader",{}),nativeGain) ||
       !nativeV8Number(producer.getProperty("pan",{}),nativePan) ||
       !mute.isBool() || !solo.isBool() ||
       !producer.getProperty("mute",{}).isBool() ||
       !producer.getProperty("solo",{}).isBool() ||
       nativeGain<0. || nativeGain>4. ||
       std::abs(nativePan-acceptedPan)>0.015 ||
       static_cast<bool>(mute)!=static_cast<bool>(
           producer.getProperty("mute",{})) ||
       static_cast<bool>(solo)!=static_cast<bool>(
           producer.getProperty("solo",{})))
        return reject("NATIVE_CONTROL_READBACK_MISMATCH");
    const double nativeDb=nativeGain>0.?20.*std::log10(nativeGain):-60.;
    if(std::abs(nativeDb-acceptedDb)>0.11)
        return reject("STALE_NATIVE_CONTROL_READBACK");
    const auto payload=publicIntent.getProperty("payload",{});
    if(!payload.isObject())return reject("INVALID_CONTROL_PAYLOAD");
    const auto value=payload.getProperty(
        op=="SET_FADER"?"valueDb":"value",{});
    const char* nativeOperation=nullptr;
    auto translatedPayload=std::make_unique<juce::DynamicObject>();
    if(op=="SET_FADER" || op=="SET_PAN") {
        if(op=="SET_FADER") {
            double requested=0.;
            if(!nativeV8Number(value,requested) ||
               requested< -60. || requested>(bus?12.:10.))
                return reject("INVALID_FADER_VALUE");
            acceptedDb=requested;
        } else {
            double requested=0.;
            if(!nativeV8Number(value,requested) ||
               requested< -1. || requested>1.)
                return reject("INVALID_PAN_VALUE");
            acceptedPan=requested;
        }
        // PAN must not round-trip the companion fader through a clipped dB
        // projection: an accepted -60 dB can represent 0.001 linear, not
        // silence, and an upper-clamped +12 dB can represent gain 4.0.
        // Keep the verified native linear gain byte-for-byte on PAN edits.
        // Only an explicit SET_FADER request converts dB into new gain.
        const double gain=op=="SET_PAN"?nativeGain:
            (acceptedDb<= -60.?0.:std::pow(10.,acceptedDb/20.));
        if(!std::isfinite(gain) || gain>4.)
            return reject("UNREPRESENTABLE_GAIN");
        nativeOperation=bus?"NATIVE_SET_BUS_MIX":"NATIVE_SET_CHANNEL_MIX";
        translatedPayload->setProperty("gain",gain);
        translatedPayload->setProperty("pan",acceptedPan);
    } else {
        if(!value.isBool())return reject("INVALID_MUTE_SOLO_VALUE");
        nativeOperation=bus?"NATIVE_SET_BUS_MUTE_SOLO":
                            "NATIVE_SET_CHANNEL_MUTE_SOLO";
        translatedPayload->setProperty("mute",op=="SET_MUTE"?value:mute);
        translatedPayload->setProperty("solo",op=="SET_SOLO"?value:solo);
    }
    if(!approvedHasOperation(installedBus.getProperty("supportedOps",{}),
                             nativeOperation))
        return reject("NATIVE_PCM_OPERATION_NOT_ADMITTED");
    auto converted=std::make_unique<juce::DynamicObject>();
    converted->setProperty("requestId",request);
    converted->setProperty("deviceEpoch",epoch);
    converted->setProperty("baseGraphRevision",revision);
    converted->setProperty("baseRosterRevision",roster);
    converted->setProperty("targetChannelId",ids);
    converted->setProperty("operation",nativeOperation);
    converted->setProperty("payload",juce::var(translatedPayload.release()));
    return {juce::var(converted.release()),{}};
}

inline bool approvedNativeId(const juce::var& value,std::uint64_t& result) {
    if(!value.isString()||!nativeV8Decimal(value))return false;
    const auto bytes=value.toString().toStdString();
    std::uint64_t decoded=0;
    const auto parsed=std::from_chars(bytes.data(),bytes.data()+bytes.size(),decoded);
    if(parsed.ec!=std::errc{} ||
       parsed.ptr!=bytes.data()+bytes.size() || decoded==0)
        return false;
    result=decoded;
    return true;
}

// The only PCM mutation route for the approved Pages WebView controller.
// This does NOT own a callback, plugin instance, graph or UI state.
// The installed ENGINE source must accept the exact epoch/revision/ChannelId.
// No fallback to ordinal-only M4 or synthetic JS/DSP is permitted.
template<class Engine>
inline bool executeApprovedNativeControl(Engine& engine,
                                         const juce::var& translated,
                                         juce::String* nativeError=nullptr,
                                         armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous,
                                         const std::function<bool()>& wirePublicationGate={}) {
    if(!translated.isObject())return false;
    std::uint64_t epoch=0,revision=0,roster=0,id=0;
    if(!approvedNativeId(translated.getProperty("deviceEpoch",{}),epoch) ||
       !approvedNativeId(translated.getProperty("baseGraphRevision",{}),revision) ||
       !approvedNativeId(translated.getProperty("baseRosterRevision",{}),roster) ||
       !approvedNativeId(translated.getProperty("targetChannelId",{}),id))
        return false;
    const auto payload=translated.getProperty("payload",{});
    if(!payload.isObject())return false;
    const auto operation=translated.getProperty("operation","").toString();
    const auto channel=armix::mixer::ChannelId{id};
    if(operation=="NATIVE_SET_PROCESSING_FORMAT") {
        const auto format=payload.getProperty("format",{});
        if(!format.isString()||
           (format.toString()!="MONO"&&format.toString()!="STEREO"))
            return false;
        const auto mode=format.toString()=="MONO"?
            armix::mixer::ProcessingFormat::mono:
            armix::mixer::ProcessingFormat::stereo;
        if constexpr(requires(Engine& e,armix::mixer::ProcessingFormat width) {
            e.editNativeProcessingFormat(epoch,revision,roster,channel,width);
        }) {
            const auto changed=engine.editNativeProcessingFormat(
                epoch,revision,roster,channel,mode);
            return changed.accepted && changed.error!=nullptr &&
                   changed.error[0]==0;
        } else return false;
    }
    if(operation=="NATIVE_MOVE_INSERT"||operation=="NATIVE_REMOVE_INSERT") {
        const auto slot=payload.getProperty("slot",{}),token=payload.getProperty("instanceId",{});
        if(!slot.isInt()||static_cast<int>(slot)<0||static_cast<int>(slot)>=8||!token.isString())return false;
        std::uint64_t target=0;int position=0;
        if(operation=="NATIVE_MOVE_INSERT") {
            const auto pos=payload.getProperty("toSlot",{});
            if(!approvedNativeId(payload.getProperty("toChannelId",{}),target)||!pos.isInt())return false;
            position=static_cast<int>(pos);if(position<0||position>=8)return false;
        }
        if constexpr(requires(Engine& e){e.editNativeFxRack(epoch,revision,roster,channel,
                      std::size_t{},juce::String{},armix::mixer::ChannelId{},std::size_t{});}) {
            const auto result=engine.editNativeFxRack(epoch,revision,roster,channel,
                static_cast<std::size_t>(static_cast<int>(slot)),token.toString(),
                armix::mixer::ChannelId{target},static_cast<std::size_t>(position));
            if(nativeError&&!result.accepted)*nativeError=result.error;
            return result.accepted&&result.error&&result.error[0]==0;
        }else return false;
    }
    if(operation=="NATIVE_SET_INPUT_POLARITY") {
        const auto inverted=payload.getProperty("value",{});
        if(!inverted.isBool())return false;
        if constexpr(requires(Engine& e){e.setNativeInputPolarity(epoch,revision,channel,true);})
            return engine.setNativeInputPolarity(epoch,revision,channel,static_cast<bool>(inverted));
        return false;
    }
    if(operation=="NATIVE_SET_INPUT_GAIN") {
        double gain=0.;
        if(!nativeV8Number(payload.getProperty("gain",{}),gain)||
           gain<0.f||gain>16.f)return false;
        if constexpr(requires(Engine& e){e.setNativeInputGain(epoch,revision,channel,0.f);})
            return engine.setNativeInputGain(epoch,revision,channel,static_cast<float>(gain));
        return false;
    }
    if(operation=="NATIVE_SET_WIRE_SUM_GAIN") {
        double gain=0.;
        if(!nativeV8Number(payload.getProperty("gain",{}),gain)||
           gain<0.f||gain>2.f)return false;
        if constexpr(requires(Engine& e){e.setNativeWireSumGain(epoch,revision,channel,0.f);})
            return engine.setNativeWireSumGain(epoch,revision,channel,static_cast<float>(gain));
        return false;
    }
    if(operation=="NATIVE_SET_SEND_ENABLED") {
        std::uint64_t edge=0;
        const auto enabled=payload.getProperty("enabled",{});
        if(!approvedNativeId(payload.getProperty("edgeId",{}),edge)||
           !enabled.isBool())return false;
        if constexpr(requires(Engine& e){e.setNativeWireEnabled(epoch,revision,roster,channel,edge,true);})
            return engine.setNativeWireEnabled(epoch,revision,roster,channel,edge,
                                               static_cast<bool>(enabled));
        return false;
    }
    if(operation=="NATIVE_SET_WIRE_GAIN") {
        std::uint64_t edge=0;double gain=0.;
        if(!approvedNativeId(payload.getProperty("edgeId",{}),edge)||
           !nativeV8Number(payload.getProperty("gainLinear",{}),gain)||gain<0.||gain>4.)return false;
        if constexpr(requires(Engine& e){e.setNativeWireGain(epoch,revision,roster,channel,edge,0.f);})
            return engine.setNativeWireGain(epoch,revision,roster,channel,edge,static_cast<float>(gain));
        return false;
    }
    if(operation=="NATIVE_APPLY_WIRE_TRANSACTION") {
        const auto raw=payload.getProperty("changes",{});
        const auto* edits=raw.getArray();
        if(!edits||edits->isEmpty()||edits->size()>64)return false;
        std::vector<armix::mixer::WireChange> changes;
        changes.reserve(static_cast<std::size_t>(edits->size()));
        for(const auto& edit:*edits) {
            if(!edit.isObject())return false;
            const auto op=edit.getProperty("op","").toString();
            std::uint64_t from=0,to=0,edgeId=0;
            if(!approvedNativeId(edit.getProperty("from",{}),from) || from!=id)
                return false;
            armix::mixer::WireChange change;
            change.from=armix::mixer::ChannelId{from};
            if(op=="CONNECT")change.kind=armix::mixer::WireChange::Kind::connect;
            else if(op=="REMOVE")change.kind=armix::mixer::WireChange::Kind::remove;
            else if(op=="RETARGET")change.kind=armix::mixer::WireChange::Kind::retarget;
            else if(op=="ROUTE_ONLY")change.kind=armix::mixer::WireChange::Kind::routeOnly;
            else if(op=="SET_TAP")change.kind=armix::mixer::WireChange::Kind::setTap;
            else return false;
            if(op=="CONNECT"||op=="RETARGET"||op=="ROUTE_ONLY") {
                if(!approvedNativeId(edit.getProperty("to",{}),to)||to==from)
                    return false;
                change.to=armix::mixer::ChannelId{to};
            }
            if(op=="REMOVE"||op=="RETARGET"||op=="SET_TAP") {
                if(!approvedNativeId(edit.getProperty("edgeId",{}),edgeId))
                    return false;
                change.edgeId=edgeId;
                if(op=="SET_TAP") {
                    const auto tap=edit.getProperty("tap","").toString();
                    if(tap!="PRE_FADER"&&tap!="POST_FADER")return false;
                    change.preFader=tap=="PRE_FADER";
                }
            }
            if(op=="CONNECT"||op=="ROUTE_ONLY") {
                double gain=0.;
                if(!nativeV8Number(edit.getProperty("gainLinear",{}),gain) ||
                   gain<0.||gain>4.||
                   (op=="ROUTE_ONLY"&&gain!=1.))
                    return false;
                change.gain=static_cast<float>(gain);
            }
            changes.push_back(change);
        }
        // CONTROL may select the verified short publication transition
        // after a declined live proof. Never fabricate JS graph or bypass hardware identity.
        if constexpr(requires(Engine& e, std::span<const armix::mixer::WireChange> values) {
            e.applyNativeWireTransaction(epoch,revision,roster,values);
        }) {
            const auto applied=[&]{
                const auto values=std::span<const armix::mixer::WireChange>(changes);
                if constexpr(requires{engine.applyNativeWireTransaction(epoch,revision,roster,values,retirementMode,wirePublicationGate);})
                    return engine.applyNativeWireTransaction(epoch,revision,roster,values,retirementMode,wirePublicationGate);
                else if constexpr(requires{engine.applyNativeWireTransaction(epoch,revision,roster,values,retirementMode);})
                    return engine.applyNativeWireTransaction(epoch,revision,roster,values,retirementMode);
                else return engine.applyNativeWireTransaction(epoch,revision,roster,values);
            }();
            if(!applied.accepted && nativeError && applied.error)
                *nativeError=applied.error;
            // NativeBusResult.error is const char*, not juce::String.
            // The compiler and regression probe must share the exact native
            // error ABI. Never claim ACK for a contradictory accepted/error pair.
            return applied.accepted && applied.error != nullptr &&
                   applied.error[0] == '\0';
        } else return false;
    }
    if(operation=="NATIVE_SET_CHANNEL_MIX" ||
       operation=="NATIVE_SET_BUS_MIX") {
        const auto rawGain=payload.getProperty("gain",{});
        const auto rawPan=payload.getProperty("pan",{});
        double gain=0.,pan=0.;
        if(!nativeV8Number(rawGain,gain) ||
           !nativeV8Number(rawPan,pan) ||
           gain<0. || gain>4. || pan< -1. || pan>1.)
            return false;
        if(operation=="NATIVE_SET_CHANNEL_MIX")
            return engine.setNativeInputMix(epoch,revision,channel,
                    static_cast<float>(gain),static_cast<float>(pan));
        return engine.setNativeBusMix(epoch,revision,channel,
                    static_cast<float>(gain),static_cast<float>(pan));
    }
    if(operation=="NATIVE_SET_CHANNEL_MUTE_SOLO" ||
       operation=="NATIVE_SET_BUS_MUTE_SOLO") {
        const auto mute=payload.getProperty("mute",{});
        const auto solo=payload.getProperty("solo",{});
        if(!mute.isBool()||!solo.isBool())return false;
        if(operation=="NATIVE_SET_CHANNEL_MUTE_SOLO")
            return engine.setNativeInputMuteSolo(epoch,revision,channel,
                                                static_cast<bool>(mute),
                                                static_cast<bool>(solo));
        if constexpr(requires(Engine& e){
           e.setNativeBusMuteSolo(epoch,revision,channel,true,false);
        })
            return engine.setNativeBusMuteSolo(epoch,revision,channel,
                                              static_cast<bool>(mute),
                                              static_cast<bool>(solo));
        return false;
    }
    return false;
}

// One selected-strip gesture, one control-owner turn. Translate every child
// against the same admitted graph and capture exact previous native scalars.
// The ordinary scalar setters retain their existing lock-free ramps; the
// callback never visits this transaction or its control-only allocations.
template<class Engine> bool executeApprovedLinkedScalar(Engine& engine,const juce::var& request,
    const juce::var& before,const juce::var& bus,juce::String& error){
    const auto packed=request.getProperty("changes",{});
    const auto* rows=packed.getArray();
    const auto nativeRows=bus.getProperty("channels",{}),nativeEdges=bus.getProperty("edges",{});
    const auto requestId=request.getProperty("requestId",{});
    if(!requestId.isString()||requestId.toString().isEmpty()||requestId.toString().length()>128||
       !rows||rows->isEmpty()||rows->size()>1024||!nativeRows.isArray()||!nativeEdges.isArray()||
       request.getProperty("workspaceGeneration",{})!=before.getProperty("workspaceGeneration",{})||
       request.getProperty("targetChannelId",{})!=(*rows)[0].getProperty("targetChannelId",{})){
        error="INVALID_LINKED_SCALAR";return false;
    }
    const auto op=(*rows)[0].getProperty("operation",{}).toString();
    if(op!="SET_FADER"&&op!="SET_PAN"&&op!="SET_INPUT_GAIN"&&op!="SET_WIRE_GAIN"&&
       op!="SET_MUTE"&&op!="SET_SOLO"&&op!="SET_INPUT_POLARITY"){
        error="INVALID_LINKED_SCALAR_OPERATION";return false;
    }
    std::set<juce::String> ids;
    juce::String sendDestination;
    std::vector<juce::var> forward,backward;
    forward.reserve(static_cast<std::size_t>(rows->size()));backward.reserve(forward.capacity());
    for(const auto& child:*rows){
        const auto id=child.getProperty("targetChannelId",{}).toString();
        if(child.getProperty("operation",{}).toString()!=op||!ids.insert(id).second||
           child.getProperty("deviceEpoch",{})!=request.getProperty("deviceEpoch",{})||
           child.getProperty("baseGraphRevision",{})!=request.getProperty("baseGraphRevision",{})||
           child.getProperty("baseRosterRevision",{})!=request.getProperty("baseRosterRevision",{})){
            error="LINKED_SCALAR_CONTEXT_CHANGED";return false;
        }
        juce::var producer;
        for(const auto& row:*nativeRows.getArray())if(row.getProperty("id",{}).toString()==id)producer=row;
        const auto role=producer.getProperty("role",{}).toString();
        if(role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"){
            error="LINKED_SCALAR_ROLE_NOT_MUTABLE";return false;
        }
        const auto intent=translateApprovedNativeControl(child,before,bus);
        if(!intent.ok()){error=intent.error;return false;}
        auto inverse=intent.translated.clone();
        auto mutablePayload=inverse.getProperty("payload",{});
        auto* payload=mutablePayload.getDynamicObject();
        if(!payload){error="INVALID_LINKED_SCALAR_INVERSE";return false;}
        if(op=="SET_FADER"||op=="SET_PAN"){
            double gain=0.,pan=0.;
            if(!nativeV8Number(producer.getProperty("fader",{}),gain)||
               !nativeV8Number(producer.getProperty("pan",{}),pan)){
                error="LINKED_SCALAR_READBACK_UNAVAILABLE";return false;
            }
            payload->setProperty("gain",gain);payload->setProperty("pan",pan);
        }else if(op=="SET_INPUT_GAIN"){
            double gain=0.;
            if(!nativeV8Number(producer.getProperty("inputGain",{}),gain)){
                error="LINKED_SCALAR_READBACK_UNAVAILABLE";return false;
            }
            payload->setProperty("gain",gain);
        }else if(op=="SET_WIRE_GAIN"){
            juce::var existing;
            for(const auto& e:*nativeEdges.getArray())
                if(e.getProperty("from",{}).toString()==id&&
                   e.getProperty("edgeId",{})==payload->getProperty("edgeId"))existing=e;
            const auto destination=existing.getProperty("to",{}).toString();
            double gain=0.;
            if(destination.isEmpty()||(!sendDestination.isEmpty()&&destination!=sendDestination)||
               !nativeV8Number(existing.getProperty("gainLinear",{}),gain)){
                error="LINKED_SEND_CONTEXT_CHANGED";return false;
            }
            sendDestination=destination;payload->setProperty("gainLinear",gain);
        }else if(op=="SET_INPUT_POLARITY")
            payload->setProperty("value",producer.getProperty("polarityInverted",{}));
        else{
            payload->setProperty("mute",producer.getProperty("mute",{}));
            payload->setProperty("solo",producer.getProperty("solo",{}));
        }
        forward.push_back(intent.translated);backward.push_back(std::move(inverse));
    }
    bool rollbackOk=false;
    const bool success=armix::native_mixer::executeLinkedScalarTransaction(forward.size(),
        [&](std::size_t i){return executeApprovedNativeControl(engine,forward[i],&error);},
        [&](std::size_t i){return executeApprovedNativeControl(engine,backward[i]);},rollbackOk);
    if(!success)error=rollbackOk?"LINKED_SCALAR_REJECTED_RESTORED":"LINKED_SCALAR_AUTHORITY_CHANGED";
    return success;
}
} // namespace armix::console
