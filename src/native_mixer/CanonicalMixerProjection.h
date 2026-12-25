// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../NativeChannelAppearanceStore.h"
#include "../../engine/core/LinkedScalarPlan.h"
#include "../../engine/browser/BrowserSourceIdentity.h"
#include "../../engine/core/NativePcmSourceIdentity.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_set>
#include <unordered_map>
#include <vector>

namespace armix::native_mixer {
// A bounded presentation projection, not a session or a second graph.
inline std::optional<std::uint64_t> decimalId(const juce::var& v,bool zero=false) {
    if(!v.isString())return {};
    const auto s=v.toString().toStdString();
    if(s.empty()||(s.size()>1&&s.front()=='0'))return {};
    std::uint64_t n=0;
    auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||(!zero&&!n))return {};
    return n;
}
inline juce::String decimalText(std::uint64_t v){return juce::String(std::to_string(v));}
// One readback for the strip, accessibility text and routing matrices.
inline juce::String acceptedInputSourceLabel(const juce::var& source, const juce::var& applicationLabel = {}) {
    if(!source.isObject())return "None";
    if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP"))return "Needs remap";
    const auto format=source.getProperty("sourceFormat",{}).toString();
    const auto label=source.getProperty("label",{}).toString();
    if(format=="BROWSER")
        return decimalId(source.getProperty("sourceId",{}))==armix::browser::sourceId?
            juce::String("Browser"):juce::String("Unknown source");
    if(format=="APPLICATION"){
        if(decimalId(source.getProperty("sourceId",{}))!=armix::mixer::applicationPcmSourceId)
            return "Unknown source";
        return applicationLabel.isString()&&applicationLabel.toString().isNotEmpty()?
            applicationLabel.toString():juce::String("Application Audio");
    }
    if(format=="PLAYER"){
        const auto deck=decimalId(source.getProperty("playerDeckId",{}));
        return deck==1?juce::String("Music Player"):deck==2?juce::String("SoundPad"):juce::String("Unknown source");
    }
    if(format=="NONE")return "None";
    if(format=="MONO"||format=="STEREO"){
        const auto pin=[&](const char* key)->std::optional<std::uint64_t>{
            const auto field=source.getProperty(key,{});
            if(!field.isString())return {};
            const auto id=field.toString();
            if(!id.startsWith("in:"))return {};
            const auto n=decimalId(juce::var(id.substring(3)),true);
            return n&&*n<64?n:std::nullopt;
        };
        const auto left=pin("portId"),right=pin("portIdRight");
        if(!left||(format=="STEREO"&&(!right||left==right)))return "Needs remap";
        if(label.isNotEmpty())return label;
        const auto prefix="IN "+decimalText(*left+1);
        return format=="STEREO"?prefix+"/"+decimalText(*right+1):prefix;
    }
    // Older fixture/legacy snapshots may carry only a label or kind.
    if(label.isNotEmpty())return label;
    const auto kind=source.getProperty("kind",{}).toString();
    return kind.isNotEmpty()?kind:juce::String("None");
}
inline std::optional<double> finiteNumber(const juce::var& v){
    if(!v.isInt()&&!v.isInt64()&&!v.isDouble())return {};
    const auto d=double(v);return std::isfinite(d)?std::optional<double>(d):std::nullopt;
}
inline float amplitudeDb(const juce::var& v){
    auto n=finiteNumber(v);
    return n&&*n>0?float(std::clamp(20*std::log10(*n),-60.,0.)):-60.f;
}
// Separate saved local bypass from the effective global/rack power gate.
enum class FxPowerFace { unknown,on,off,rackOff };
inline FxPowerFace fxPowerFace(std::optional<bool> global,std::optional<bool> rack,std::optional<bool> local){
    if(!global||!rack||!local)return FxPowerFace::unknown;
    if(*local)return FxPowerFace::off;
    if(*global||*rack)return FxPowerFace::rackOff;
    return FxPowerFace::on;
}
struct InsertView {
    juce::String name, instance;
    std::optional<bool> bypassed;
    juce::String catalog;
    bool operator==(const InsertView&) const = default;
};
struct ChannelView {
    std::uint64_t id=0,out=0;
    unsigned displayOrdinal=0;
    juce::String name,role,source,color,icon;
    bool stereo=false,mute=false,solo=false,known=false,clip=false;
    float db=-60,pan=0,peakL=-60,peakR=-60;
    std::optional<double> inputGain,wireGain;
    std::optional<bool> rackBypassed,polarityInverted;
    std::vector<InsertView> effects;
};
struct EdgeView {std::uint64_t id=0,from=0,to=0;double gain=0;bool primary=false,enabled=false,sendEnabled=true;juce::String tap;bool operator==(const EdgeView&)const=default;};
// The cable painter uses endpoint, identity and visibility, not send level or tap.
inline bool sameWireAppearance(const std::vector<EdgeView>& a,const std::vector<EdgeView>& b) noexcept {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const auto& x,const auto& y){
        return x.id==y.id&&x.from==y.from&&x.to==y.to&&x.enabled==y.enabled&&x.sendEnabled==y.sendEnabled;
    });
}
// Map UI action names to the same durable, device-independent operations
// that the approved WebView submits. Never route these through live PCM.
inline juce::String logicalRackOperation(const juce::String& op){
    if(op=="LOAD_INSERT")return "ADD_FX_REFERENCE";
    if(op=="REMOVE_INSERT")return "REMOVE_FX_REFERENCE";
    if(op=="MOVE_INSERT")return "MOVE_FX_REFERENCE";
    if(op=="FX_SLOT_POWER")return "SET_FX_SLOT_BYPASS";
    if(op=="FX_RACK_POWER")return "SET_FX_RACK_BYPASS";
    return {};
}

// The assembled WebView strip order uses this exact fallback sequence.
// Only presentation uses this; an explicitly saved color always wins below.
inline constexpr std::array<const char*,10> approvedStripColours{
    "#1699cd","#b92e41","#cf6b1e","#b28c27","#34a544","#168762",
    "#0e95c9","#066fa9","#7140b5","#b52893"};

struct MixerProjection {
    std::uint64_t epoch=0,revision=0,roster=0,workspace=0,main=0;
    bool admitted=false,logicalOnly=false,liveRosterVerified=false,mainAvailable=false,pflAvailable=false,pflSelectable=false,pflSettled=false;
    juce::String logicalToken;
    std::optional<bool> globalFxBypassed;
    std::optional<double> mainIntegratedLufs,mainTruePeakDbtp;
    std::uint64_t legacyRevision=0,pflRequested=0,pflApplied=0;
    std::unordered_set<std::uint64_t> pflEligible;
    juce::StringArray ops;
    // Only a sanitized, authenticated remote presentation supplies this map.
    // Missing scope never inherits global/local control capability.
    bool remoteView=false;
    std::unordered_map<std::uint64_t,juce::StringArray> remoteOps;
    std::vector<ChannelView> channels;
    std::vector<EdgeView> edges;
    const ChannelView* find(std::uint64_t id)const {
        auto it=std::find_if(channels.begin(),channels.end(),[id](const auto& c){return c.id==id;});
        return it==channels.end()?nullptr:&*it;
    }
    const EdgeView* sendToMix(std::uint64_t source,std::uint64_t destination) const noexcept {
        if(!source||!destination||source==destination||destination==main)return nullptr;
        const EdgeView* found=nullptr;
        for(const auto& edge:edges)if(edge.from==source&&edge.to==destination&&edge.enabled&&!edge.primary){
            if(found)return nullptr; // ambiguous input never edits either send
            found=&edge; // Send OFF still owns its gain; editing does not turn it on.
        }
        return found;
    }
    bool allows(const ChannelView& c,const juce::String& op)const {
        if(!c.known)return false;
        if(remoteView){auto found=remoteOps.find(c.id);if(found==remoteOps.end()||!found->second.contains(op))return false;}
        if(op=="DELETE_CHANNEL"||op=="REMOVE_BUS")
            return (op=="DELETE_CHANNEL"?c.role=="INPUT":(c.role=="GROUP"||c.role=="FX_RETURN"))&&
                ops.contains(op)&&(logicalOnly?logicalToken.isNotEmpty():liveRosterVerified);
        if(op=="SET_INPUT_POLARITY")
            return c.role=="INPUT"&&c.polarityInverted.has_value()&&ops.contains(op)&&
                (logicalOnly?logicalToken.isNotEmpty():admitted);
        if(op=="SET_PROCESSING_FORMAT")
            return c.role=="INPUT"&&ops.contains(op)&&
                (logicalOnly?logicalToken.isNotEmpty():liveRosterVerified);
        if(logicalOnly){
            if(logicalToken.isEmpty())return false;
            if(op=="SET_INTERNAL_SOURCE")return c.role=="INPUT"&&ops.contains(op);
            const auto rackOp=logicalRackOperation(op);
            if(rackOp.isNotEmpty())
                return ops.contains(rackOp)&&(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN"||c.role=="MAIN");
            if(op=="APPLY_WIRE_TRANSACTION"||op=="WIRE_TRANSACTION"||op=="SET_SEND_TAP"||
               op=="SET_SEND_ENABLED"||op=="SET_WIRE_GAIN"){
                const auto tag=op=="APPLY_WIRE_TRANSACTION"?juce::String("WIRE_TRANSACTION"):op;
                return c.id!=main&&(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN")&&ops.contains(tag);
            }
            if(!ops.contains(op))return false;
            if(c.role=="MAIN")return op=="SET_FADER"||op=="SET_MUTE";
            return (c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN")&&
                (op=="SET_FADER"||op=="SET_PAN"||op=="SET_MUTE"||op=="SET_SOLO"||op=="SET_INPUT_GAIN"||op=="SET_WIRE_SUM_GAIN");
        }
        if(!admitted)return false;
        if(op=="LOAD_INSERT"||op=="MOVE_INSERT"||op=="REMOVE_INSERT")
            return (c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN"||c.role=="MAIN")&&ops.contains(op);
        if (op == "FX_RACK_POWER" || op == "FX_SLOT_POWER")
            return c.rackBypassed.has_value() && (c.role == "INPUT" || c.role == "GROUP" || c.role == "FX_RETURN" || c.role=="MAIN");
        if(c.id==main)return mainAvailable&&(op=="SET_FADER"||op=="SET_MUTE");
        if(op=="SET_PFL")return pflSelectable&&pflEligible.count(c.id)!=0;
        return (c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN")&&ops.contains(op);
    }
    static std::optional<MixerProjection> read(const juce::var& s){
        if(!s.getProperty("schemaVersion",{}).isInt()||s.getProperty("schemaVersion",{})!=juce::var(6))return {};
        auto g=s.getProperty("graph",{}),d=s.getProperty("device",{}),caps=g.getProperty("capabilities",{});
        // Display the actual saved/empty logical document while physical
        // callback ownership is absent. It must NEVER grant live control.
        const auto logical=s.getProperty("logicalMixer",{});
        const bool remoteReadOnly=s.getProperty("remoteView",false)==juce::var(true)&&
            logical.getProperty("readOnly",{})==juce::var(true);
        const bool offline=caps.getProperty("callbackOwnsChannelIds",{})!=juce::var(true)&&
            logical.getProperty("schema",{})==juce::var("arsonmix.native.logical-mixer.v1")&&
            logical.getProperty("authority",{})==juce::var("LOGICAL_ONLY")&&
            logical.getProperty("physicalOutputAdmitted",{})==juce::var(false)&&
            logical.getProperty("outputArmed",{})==juce::var(false)&&
            (logical.getProperty("readOnly",{})==juce::var(false)||remoteReadOnly);
        // Pending physical rebind fences PCM, not the committed detached
        // document. Grant its control token only for the exact parent epoch
        // and revision; uncommitted or stale retained snapshots stay locked.
        const bool retainedOfflineCommitted=offline&&
            logical.getProperty("retainedOffline",{})==juce::var(true)&&
            g.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")&&
            decimalId(d.getProperty("epoch",{})).has_value()&&
            decimalId(g.getProperty("revision",{})).has_value()&&
            logical.getProperty("retainedDeviceEpoch",{})==d.getProperty("epoch",{})&&
            logical.getProperty("retainedGraphRevision",{})==g.getProperty("revision",{});
        if(offline){g=logical.getProperty("graph",{});caps=g.getProperty("capabilities",{});}
        auto e=offline?std::optional<std::uint64_t>(0):decimalId(d.getProperty("epoch",{})),r=decimalId(g.getProperty("revision",{}),true),
             rr=decimalId(g.getProperty("rosterRevision",{}),true),w=decimalId(s.getProperty("workspaceGeneration",{}),true),
             mainId=decimalId(g.getProperty("mainChannelId",{}));
        const auto rows=g.getProperty("channels",{}),edges=g.getProperty("edges",{}),operations=caps.getProperty("supportedOps",{});
        if(!e||!r||!rr||!w||!mainId||!rows.isArray()||!edges.isArray()||!operations.isArray()||
           rows.getArray()->size()>1024||edges.getArray()->size()>16384)return {};
        MixerProjection p;p.epoch=*e;p.revision=*r;p.roster=*rr;p.workspace=*w;p.main=*mainId;
        p.logicalOnly=offline;
        const auto token=logical.getProperty("workspaceToken",{}).toString();
        if(offline&&!remoteReadOnly&&token.length()==36&&juce::Uuid(token).toDashedString().toLowerCase()==token&&
           *r>0&&logical.getProperty("revision",{}).toString()==decimalText(*r)&&
           caps.getProperty("callbackOwnsChannelIds",{})==juce::var(false)&&
           (s.getProperty("retainedOfflineFxPending",false)!=juce::var(true)||retainedOfflineCommitted)&&
           s.getProperty("nativeShowBusy",false)!=juce::var(true))p.logicalToken=token;
        p.admitted=!offline&&caps.getProperty("callbackOwnsChannelIds",{})==juce::var(true)&&
            s.getProperty("retainedOfflineFxPending",false)!=juce::var(true)&&
            s.getProperty("nativeShowBusy",false)!=juce::var(true);
        const auto global=s.getProperty("globalFxBypassed",{});
        if(global.isBool())p.globalFxBypassed=bool(global);
        for(const auto& op:*operations.getArray())if(op.isString())p.ops.addIfNotAlreadyThere(op.toString());
        const auto telemetry=s.getProperty("telemetry",{});
        const auto liveMeterRevision=g.getProperty("revision",{});
        const auto standbyMeterRevision=telemetry.getProperty("standbyChannelMeterGraphRevision",{});
        const bool matchingStandby=standbyMeterRevision.isString()&&
            (offline?retainedOfflineCommitted&&
                logical.getProperty("standbyMeterMatches",{})==juce::var(true)&&
                standbyMeterRevision==logical.getProperty("retainedGraphRevision",{}):
                g.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")&&
                standbyMeterRevision==liveMeterRevision);
        const auto meters=!offline&&telemetry.getProperty("channelMeterGraphRevision",{})==liveMeterRevision?
            telemetry.getProperty("channelMeterRmsPeak",{}):!p.admitted&&matchingStandby?
            telemetry.getProperty("standbyChannelMeterPeak",{}):juce::var{};
        // One temporary index for this immutable readback; do not scan the
        // entire roster for each style, route or PFL entry. No stale cache.
        std::unordered_map<std::uint64_t,std::size_t> ids;
        std::unordered_set<std::uint64_t> edgeIds;
        const auto rowCount=static_cast<std::size_t>(rows.size());
        const auto edgeCount=static_cast<std::size_t>(edges.size());
        ids.reserve(rowCount);edgeIds.reserve(edgeCount);
        p.channels.reserve(rowCount);p.edges.reserve(edgeCount);
        unsigned ordinal=0;
        for(const auto& row:*rows.getArray()){
            auto id=decimalId(row.getProperty("id",{}));if(!id||!ids.emplace(*id,p.channels.size()).second)return {};
            ChannelView c;c.id=*id;c.name=row.getProperty("name","").toString();c.role=row.getProperty("role","").toString();
            if(c.name.isEmpty()||(c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN"&&c.role!="MAIN"&&c.role!="MONITOR"))return {};
            // Presentation only: never convert this ordinal into a ChannelId.
            if(c.role!="MAIN")c.displayOrdinal=++ordinal;
            auto fmt=row.getProperty("processingFormat","").toString();if(fmt!="MONO"&&fmt!="STEREO")return {};
            c.stereo=fmt=="STEREO";
            auto out=row.getProperty("primaryOutId",{});if(!out.isVoid()){auto n=decimalId(out);if(!n)return {};c.out=*n;}
            auto ctl=row.getProperty("controls",{});auto db=finiteNumber(ctl.getProperty("faderDb",{})),pan=finiteNumber(ctl.getProperty("pan",{}));
            const auto polarity=ctl.getProperty("polarityInverted",{});
            if(c.role=="INPUT"&&polarity.isBool())c.polarityInverted=bool(polarity);
            auto mute=ctl.getProperty("mute",{}),solo=ctl.getProperty("solo",{});
            c.known=db&&pan&&*db>=-60&&*db<=12&&std::abs(*pan)<=1&&mute.isBool()&&solo.isBool();
            if(c.known){c.db=float(*db);c.pan=float(*pan);c.mute=bool(mute);c.solo=bool(solo);}
            c.inputGain=finiteNumber(ctl.getProperty("inputGainDb",{}));c.wireGain=finiteNumber(ctl.getProperty("wireSumGainDb",{}));
            if(c.role=="INPUT")
                c.source=acceptedInputSourceLabel(row.getProperty("source",{}),
                                                  s.getProperty("applicationInputLabel",{}));
            const auto inserts=row.getProperty("inserts",{});if(!inserts.isArray()||inserts.getArray()->size()>8)return {};
            c.effects.reserve(static_cast<std::size_t>(inserts.size()));
            const auto rack = row.getProperty("fxRackBypassed", {});
            if (rack.isBool()) c.rackBypassed = bool(rack);
            for (const auto& fx : *inserts.getArray()) {
                const auto state = fx.getProperty("bypassed", {});
                const auto instance = fx.getProperty("id", {}); // Published ChannelId instance token.
                c.effects.push_back({fx.getProperty("name", "").toString(),
                                     instance.isString() ? instance.toString() : juce::String{},
                                     state.isBool() ? std::optional<bool>(bool(state)) : std::nullopt,
                                     fx.getProperty("catalogId", "").toString()});
            }
            const auto meter=meters.getProperty(juce::Identifier(decimalText(c.id)),{});
            const auto left=meter.getProperty("peakL",{}),right=meter.getProperty("peakR",{});
            c.peakL=amplitudeDb(left);c.peakR=amplitudeDb(right);
            // Use the same full-scale threshold as the accepted native
            // SoundPad. The meter object is already revision-validated.
            c.clip=finiteNumber(left).value_or(0.)>=1.||
                   (c.stereo&&finiteNumber(right).value_or(0.)>=1.);
            if(c.role!="MAIN"&&c.role!="MONITOR")
                c.color=approvedStripColours[p.channels.size()%approvedStripColours.size()];
            p.channels.push_back(std::move(c));
        }
        const auto appearance=s.getProperty("channelAppearance",{}).getProperty("entries",{});
        if(const auto* styles=appearance.getArray())for(const auto& a:*styles){
            auto id=decimalId(a.getProperty("id",{}));if(!id)continue;
            auto color=a.getProperty("color","").toString();
            if(color.length()!=7||color[0]!='#'||!color.substring(1).containsOnly("0123456789abcdefABCDEF"))continue;
            if(const auto it=ids.find(*id);it!=ids.end()){
                auto& c=p.channels[it->second];
                c.color=color;c.icon=appearance::Store::resolvedIcon(a);
                auto name=a.getProperty("name","").toString();if(name.isNotEmpty())c.name=name;
            }
        }
        const auto findReadback=[&](std::uint64_t id)->const ChannelView*{
            const auto it=ids.find(id);
            return it==ids.end()?nullptr:&p.channels[it->second];
        };
        const auto* mainRow=findReadback(p.main);if(!mainRow||mainRow->role!="MAIN")return {};
        p.remoteView=s.getProperty("remoteView",false)==juce::var(true);
        if(p.remoteView){
            const auto scope=s.getProperty("remoteViewScope",{});if(!scope.isObject())return {};
            for(const auto& row:p.channels){const auto list=scope.getProperty(juce::Identifier(decimalText(row.id)),{});
                if(list.isVoid())continue;if(!list.isArray()||list.size()>32)return {};
                juce::StringArray allowed;for(const auto& v:*list.getArray()){if(!v.isString()||v.toString().length()>48)return {};allowed.addIfNotAlreadyThere(v.toString());}
                p.remoteOps.emplace(row.id,std::move(allowed));
            }
        }
        for(const auto& c:p.channels)if((c.role=="MAIN"&&c.id!=p.main)||(c.out&&!ids.count(c.out)))return {};
        for(const auto& x:*edges.getArray()){
            auto id=decimalId(x.getProperty("edgeId",{})),a=decimalId(x.getProperty("from",{})),b=decimalId(x.getProperty("to",{}));
            auto gain=finiteNumber(x.getProperty("gainLinear",{}));
            if(!id||!a||!b||!gain||*gain<0||*gain>4||*a==*b||!ids.count(*a)||!ids.count(*b)||!edgeIds.insert(*id).second)return {};
            if(!x.getProperty("primaryOutput",{}).isBool()||!x.getProperty("enabled",{}).isBool())return {};
            const auto tap=x.getProperty(offline?"tapStage":"tap","").toString();
            const auto send=x.getProperty("sendEnabled",{});
            if((tap!="PRE_FADER"&&tap!="POST_FADER")||!send.isBool())return {};
            p.edges.push_back({*id,*a,*b,*gain,bool(x.getProperty("primaryOutput",{})),bool(x.getProperty("enabled",{})),bool(send),tap});
        }
        // MAIN is the physical post-mixer host scalar, NOT a generic
        // ChannelId setter. Preserve the same admitted legacy route tokens.
        const auto session=s.getProperty("mixerSession",{}),legacy=s.getProperty("legacyM4",{});
        p.liveRosterVerified=p.admitted&&
            session.getProperty("authority",{})==juce::var("CHANNEL_ID")&&
            session.getProperty("deviceEpoch",{})==decimalText(p.epoch)&&
            session.getProperty("routeRevision",{})==decimalText(p.revision)&&
            session.getProperty("rosterRevision",{})==decimalText(p.roster);
        const auto lr=decimalId(legacy.getProperty("routingRevision",{}));
        const auto sm=session.getProperty("main",{});
        const auto mainDb=finiteNumber(sm.getProperty("db",{}));
        p.mainAvailable=p.admitted&&lr&&*lr<=9007199254740991ULL&&p.epoch<=9007199254740991ULL&&
            session.getProperty("authority",{})==juce::var("CHANNEL_ID")&&
            session.getProperty("deviceEpoch",{})==decimalText(p.epoch)&&
            g.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")&&
            mainDb&&*mainDb>=-60.01&&*mainDb<=10.01&&sm.getProperty("mute",{}).isBool();
        if(p.mainAvailable)p.legacyRevision=*lr;
        if(p.liveRosterVerified && g.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")){
            const auto lufs=finiteNumber(s.getProperty("nativeMainIntegratedLufs",{}));
            if(lufs&&*lufs>=-70.0&&*lufs<=20.0)p.mainIntegratedLufs=lufs;
            const auto peak=finiteNumber(s.getProperty("nativeMainTruePeakDbtp",{}));
            if(peak&&*peak>=-160.0&&*peak<=40.0)p.mainTruePeakDbtp=peak;
        }
        // PFL mirrors the verified independent MONITOR contract. The
        // callback receipt remains the only authority for the blue key.
        const auto cue=s.getProperty("nativePfl",{}),enabled=d.getProperty("enabledOutputs",{});
        const auto physicalMain=s.getProperty("physicalMainOutputs",{}),monitor=s.getProperty("physicalMonitorOutputs",{});
        const bool split=s.getProperty("secondaryMainOnly",false)==juce::var(true);
        std::unordered_set<int> used;
        const auto verifiedPins=[&](const juce::var& pins,int count){
            if(!pins.isArray()||pins.size()!=count||!enabled.isArray())return false;
            for(const auto& pin:*pins.getArray()){
                if(!pin.isInt()||!enabled.getArray()->contains(pin)||!used.insert(int(pin)).second)return false;
            }
            return true;
        };
        const bool monitorObserved=cue.getProperty("available",{})==juce::var(true)&&
            s.getProperty("physicalBusOutputObserved",{})==juce::var(true)&&d.getProperty("outputArmed",{})==juce::var(true)&&
            verifiedPins(physicalMain,split?0:2)&&verifiedPins(monitor,2);
        if(p.admitted&&(cue.getProperty("selectable",{})==juce::var(true)||monitorObserved)&&
           cue.getProperty("deviceEpoch",{})==decimalText(p.epoch)&&cue.getProperty("graphRevision",{})==decimalText(p.revision)&&
           cue.getProperty("settled",{}).isBool()){
            const auto eligible=cue.getProperty("eligible",{});
            bool valid=eligible.isArray();
            if(valid)for(const auto& v:*eligible.getArray()){
                const auto id=decimalId(v);const auto* row=id?findReadback(*id):nullptr;
                if(!row||(row->role!="INPUT"&&row->role!="GROUP"&&row->role!="FX_RETURN")||!p.pflEligible.insert(*id).second){valid=false;break;}
            }
            const auto cueId=[&](const juce::var& v)->std::optional<std::uint64_t>{
                if(v.isString()&&v.toString().isEmpty())return 0;
                const auto id=decimalId(v);return id&&p.pflEligible.count(*id)?id:std::nullopt;
            };
            const auto requested=cueId(cue.getProperty("requested",{})),applied=cueId(cue.getProperty("applied",{}));
            p.pflSettled=bool(cue.getProperty("settled",{}));
            p.pflSelectable=valid&&requested&&applied&&(!*applied||*applied==*requested)&&(p.pflSettled||!*applied);
            p.pflAvailable=p.pflSelectable&&monitorObserved;
            if(p.pflSelectable){p.pflRequested=*requested;p.pflApplied=p.pflAvailable?*applied:0;}
            else p.pflEligible.clear();
        }
        return p;
    }
};
// Keep the working bank after a strip disappears. The replacement is the
// first surviving visible strip at the removed position, or the previous one
// when the surviving bank ends. This never changes the audio graph.
template<class Included>
std::uint64_t channelAfterRemoval(const MixerProjection& before,const MixerProjection& after,
        std::uint64_t removed,std::size_t page,std::size_t capacity,Included included){
    if(!removed||!capacity||!before.find(removed)||after.find(removed))return 0;
    std::unordered_set<std::uint64_t> earlier;
    for(const auto& row:before.channels){
        if(row.id==removed)break;
        earlier.insert(row.id);
    }
    std::size_t preceding=0;
    std::vector<std::uint64_t> visible;
    visible.reserve(after.channels.size());
    for(const auto& row:after.channels)if(included(row)){
        visible.push_back(row.id);
        if(earlier.count(row.id))++preceding;
    }
    if(visible.empty())return 0;
    const auto start=std::min(page,(visible.size()-1)/capacity)*capacity;
    const auto end=start+std::min(capacity,visible.size()-start)-1;
    return visible[std::clamp(preceding,start,end)];
}
// Single terminal command and one later producer readback. No fake ACK,
// retries, session mutation, or stale context replay. Message-thread only.
enum class MixerStripKind { audio,aux,fxReturn,group };
inline std::optional<LinkedScalarOp> linkedScalarOp(const juce::String& op){
    if(op=="SET_FADER")return LinkedScalarOp::fader;
    if(op=="SET_PAN")return LinkedScalarOp::pan;
    if(op=="SET_INPUT_GAIN")return LinkedScalarOp::inputGain;
    if(op=="SET_WIRE_GAIN")return LinkedScalarOp::sendGain;
    if(op=="SET_MUTE")return LinkedScalarOp::mute;
    if(op=="SET_SOLO")return LinkedScalarOp::solo;
    if(op=="SET_INPUT_POLARITY")return LinkedScalarOp::polarity;
    return {};
}
inline std::optional<double> linkedScalarValue(const MixerProjection& p,const ChannelView& c,
    LinkedScalarOp op,std::uint64_t edge=0){
    switch(op){
        case LinkedScalarOp::fader:return c.db;
        case LinkedScalarOp::pan:return c.pan;
        case LinkedScalarOp::inputGain:return c.inputGain;
        case LinkedScalarOp::mute:return c.mute?1.:0.;
        case LinkedScalarOp::solo:return c.solo?1.:0.;
        case LinkedScalarOp::polarity:return c.polarityInverted?
            std::optional<double>(*c.polarityInverted?1.:0.):std::nullopt;
        case LinkedScalarOp::sendGain:
            for(const auto& e:p.edges)if(e.id==edge&&e.from==c.id&&e.enabled&&!e.primary)
                return e.gain>0?20.*std::log10(e.gain):-60.;
            return {};
    }
    return {};
}

class MixerIntentGate {
public:
    struct Pending {std::uint64_t epoch,workspace,roster,channel,edge,revision;juce::String id,op;juce::var value;bool ack=false;double started=0;std::uint64_t legacyRevision=0;juce::String fxInstance;std::vector<juce::String> expectedRack;std::uint64_t destination=0;std::vector<juce::String> expectedDestination;juce::String catalog;juce::String logicalToken;std::vector<std::uint64_t> previousIds,groupMembers;bool openEditorAfterInsert=false;};
    struct FxPickerEditorTarget {std::uint64_t channel;std::size_t slot;juce::String instance;};
    std::optional<Pending> pending;
    static bool fxPower(const juce::String& op) {
        return op == "FX_RACK_POWER" || op == "FX_SLOT_POWER";
    }
    static bool rackEdit(const juce::String& op){return op=="MOVE_INSERT"||op=="REMOVE_INSERT"||op=="LOAD_INSERT";}
    // ON and PRE/POST edit an existing EdgeId, not the roster or strip geometry.
    // WIRE_TAP remains a serialized topology transaction for PCM/ACK purposes.
    static bool sendFaceEdit(const juce::String& op){return op=="SET_SEND_ENABLED"||op=="WIRE_TAP";}
    static bool structural(const juce::String& op){return topology(op)||rackEdit(op)||op=="SET_PROCESSING_FORMAT"||op=="DELETE_CHANNEL"||op=="REMOVE_BUS";}
    static constexpr double monitorStartGain=0.12589254117941673; // -18 dB
    static bool topology(const juce::String& op){return op=="WIRE_CONNECT"||op=="WIRE_CONNECT_PRE"||op=="WIRE_CONNECT_SILENT"||op=="WIRE_REMOVE"||op=="WIRE_TAP"||op=="WIRE_ROUTE_ONLY"||op=="WIRE_CLEAR_PRIMARY";}
    static juce::String canonicalOp(const juce::String& op){return topology(op)?"APPLY_WIRE_TRANSACTION":op;}
    static juce::String projectedOp(const MixerProjection& p,const juce::String& op){
        if(!p.logicalOnly)return canonicalOp(op);
        if(op=="WIRE_TAP")return "SET_SEND_TAP";
        return topology(op)?"WIRE_TRANSACTION":op;
    }
    static const EdgeView* findSend(const MixerProjection& p,std::uint64_t channel,std::uint64_t edge){
        for(const auto& e:p.edges)if(e.id==edge&&e.from==channel&&e.enabled&&!e.primary)return &e;
        return nullptr;
    }
    juce::String status;
    juce::var begin(const MixerProjection& p,std::uint64_t channel,const juce::String& op,juce::var value,double now,std::uint64_t edge=0,
                    bool openEditorAfterInsert=false){
        if(pending)return {};
        auto* c=p.find(channel);if(!c||!p.allows(*c,projectedOp(p,op)))return {};
        if(p.logicalOnly&&logicalRackOperation(op).isNotEmpty()){
            auto payload=std::make_unique<juce::DynamicObject>();
            auto request=std::make_unique<juce::DynamicObject>();
            const auto id="logical-"+juce::Uuid().toDashedString();
            Pending edit{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now};
            edit.logicalToken=p.logicalToken;
            if(op=="LOAD_INSERT"||op=="REMOVE_INSERT"){
                for(const auto& item:c->effects){
                    if(item.catalog.isEmpty())return {};
                    edit.expectedRack.push_back(item.catalog);
                }
                if(op=="LOAD_INSERT"){
                    const auto catalog=value.isString()?value.toString():juce::String{};
                    if(catalog.isEmpty()||catalog.getNumBytesAsUTF8()>256||
                       catalog.containsChar('\n')||catalog.containsChar('\r')||
                       edge!=c->effects.size()||edge>=8)return {};
                    edit.expectedRack.push_back(catalog);
                    edit.openEditorAfterInsert=openEditorAfterInsert;
                    payload->setProperty("catalogId",catalog);
                }else{
                    if(edge>=c->effects.size()||!value.isString()||c->effects[edge].instance.isEmpty()||
                       c->effects[edge].instance!=value.toString())return {};
                    edit.expectedRack.erase(edit.expectedRack.begin()+std::ptrdiff_t(edge));
                    payload->setProperty("slot",int(edge));
                }
            }else if(op=="MOVE_INSERT"){
                const auto dest=decimalId(value.getProperty("toChannelId",{}));
                const auto pos=value.getProperty("toSlot",{}),instance=value.getProperty("instanceId",{});
                if(!dest||!pos.isInt()||int(pos)<0||!instance.isString()||edge>=c->effects.size()||
                   instance.toString().isEmpty()||c->effects[edge].instance!=instance.toString())return {};
                const auto* target=p.find(*dest);
                if(!target||!p.allows(*target,op))return {};
                const auto slot=std::size_t(int(pos));
                if((*dest==channel&&slot==edge)||slot>target->effects.size()-(*dest==channel?1u:0u)||
                   (*dest!=channel&&target->effects.size()>=8))return {};
                const auto catalogOrder=[](const ChannelView& row,std::vector<juce::String>& order){
                    for(const auto& item:row.effects){
                        if(item.catalog.isEmpty())return false;
                        order.push_back(item.catalog);
                    }
                    return true;
                };
                if(!catalogOrder(*c,edit.expectedRack))return {};
                const auto catalog=edit.expectedRack[edge];
                edit.expectedRack.erase(edit.expectedRack.begin()+std::ptrdiff_t(edge));
                auto* expected=&edit.expectedRack;
                if(*dest!=channel){
                    if(!catalogOrder(*target,edit.expectedDestination))return {};
                    expected=&edit.expectedDestination;
                }
                expected->insert(expected->begin()+std::ptrdiff_t(slot),catalog);
                edit.destination=*dest;
                edit.fxInstance=instance.toString();
                payload->setProperty("slot",int(edge));
                payload->setProperty("instanceId",instance);
                payload->setProperty("toChannelId",decimalText(*dest));
                payload->setProperty("toSlot",pos);
            }else if(op=="FX_SLOT_POWER"){
                if(!value.isBool()||edge>=c->effects.size())return {};
                const auto& slot=c->effects[edge];
                if(!slot.bypassed||*slot.bypassed==bool(value)||slot.instance.isEmpty())return {};
                edit.fxInstance=slot.instance;
                payload->setProperty("slot",int(edge));
                payload->setProperty("enabled",value);
            }else{
                if(!value.isBool()||!c->rackBypassed||*c->rackBypassed==bool(value))return {};
                request->setProperty("value",value);
            }
            request->setProperty("requestId",id);
            request->setProperty("workspaceToken",p.logicalToken);
            request->setProperty("baseRevision",decimalText(p.revision));
            request->setProperty("channelId",decimalText(channel));
            request->setProperty("operation",logicalRackOperation(op));
            request->setProperty("payload",juce::var(payload.release()));
            pending=std::move(edit);status="Pending";return juce::var(request.release());
        }
        if (fxPower(op)) {
            if (!value.isBool()) return {};
            const bool rack = op == "FX_RACK_POWER";
            const auto* insert = !rack && edge < c->effects.size() ? &c->effects[std::size_t(edge)] : nullptr;
            if (rack ? !c->rackBypassed || *c->rackBypassed == bool(value)
                     : !insert || !insert->bypassed || *insert->bypassed == bool(value) || insert->instance.isEmpty()) return {};
            auto request = std::make_unique<juce::DynamicObject>();
            auto id = "native-mixer-fx-" + juce::Uuid().toDashedString();
            request->setProperty("requestId", id);
            request->setProperty("action", rack ? "routingNativeFxRackBypass" : "routingNativeFxInsertBypass");
            request->setProperty("channelId", decimalText(channel));
            request->setProperty("deviceEpoch", decimalText(p.epoch));
            request->setProperty("revision", decimalText(p.revision));
            request->setProperty("value", value);
            if (insert) {
                request->setProperty("slot", int(edge));
                request->setProperty("insertId", insert->instance);
            }
            pending = Pending{p.epoch, p.workspace, p.roster, channel, edge, p.revision, id, op,
                              value, false, now, 0, insert ? insert->instance : juce::String{}};
            status = "Pending";
            return juce::var(request.release());
        }
        if(rackEdit(op)){
            const auto ids=[](const ChannelView& row)->std::optional<std::vector<juce::String>>{
                std::vector<juce::String> result;
                for(const auto& item:row.effects){
                    if(item.instance.isEmpty()||std::find(result.begin(),result.end(),item.instance)!=result.end())return {};
                    result.push_back(item.instance);
                }
                return result;
            };
            auto source=ids(*c);if(!source)return {};
            const bool loading=op=="LOAD_INSERT",moving=op=="MOVE_INSERT";
            juce::String token,catalog;
            std::uint64_t destination=0;
            std::vector<juce::String> expectedDestination;
            int position=-1;
            auto payload=std::make_unique<juce::DynamicObject>();
            if(loading){
                catalog=value.isString()?value.toString():juce::String{};
                if(catalog.isEmpty()||catalog.getNumBytesAsUTF8()>256||edge!=source->size()||edge>=8)return {};
                payload->setProperty("catalogId",catalog);
            }else{
                if(edge>=source->size())return {};
                token=(*source)[std::size_t(edge)];
                // Always carry the captured instance token through the menu,
                // including same-rack moves. Never trust just a slot ordinal.
                if(moving){
                    if(!value.isObject()||value.getProperty("instanceId",{}).toString()!=token)return {};
                    const auto to=decimalId(value.getProperty("toChannelId",{}));
                    const auto pos=value.getProperty("toSlot",{});
                    if(!to||!pos.isInt())return {};
                    position=int(pos);
                    const auto* target=p.find(*to);
                    if(!target||!p.allows(*target,"MOVE_INSERT"))return {};
                    auto dest=ids(*target);if(!dest)return {};
                    const auto count=dest->size()-(*to==channel?1u:0u);
                    if(position<0||std::size_t(position)>count||count>=8||
                       (*to==channel&&std::size_t(position)==edge))return {};
                    destination=*to;
                    if(destination!=channel){
                        if(std::find(dest->begin(),dest->end(),token)!=dest->end())return {};
                        expectedDestination=std::move(*dest);
                        expectedDestination.insert(expectedDestination.begin()+position,token);
                    }
                    payload->setProperty("toChannelId",decimalText(destination));
                    payload->setProperty("toSlot",position);
                }else if(!value.isString()||value.toString()!=token)return {};
                source->erase(source->begin()+std::ptrdiff_t(edge));
                if(moving&&destination==channel)source->insert(source->begin()+position,token);
                payload->setProperty("instanceId",token);
            }
            payload->setProperty("slot",int(edge));
            auto request=std::make_unique<juce::DynamicObject>();
            const juce::String id="native-mixer-"+juce::Uuid().toDashedString();
            request->setProperty("requestId",id);
            request->setProperty("deviceEpoch",decimalText(p.epoch));
            request->setProperty("baseGraphRevision",decimalText(p.revision));
            request->setProperty("baseRosterRevision",decimalText(p.roster));
            request->setProperty("targetChannelId",decimalText(channel));
            request->setProperty("operation",op);
            request->setProperty("payload",juce::var(payload.release()));
            pending=Pending{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now,0,token,std::move(*source),destination,std::move(expectedDestination),catalog};
            pending->openEditorAfterInsert=loading&&openEditorAfterInsert;
            status="Pending";return juce::var(request.release());
        }
        auto n=finiteNumber(value);
        auto dest=decimalId(value);const auto* send=findSend(p,channel,edge);
        const auto* target=dest?p.find(*dest):nullptr;
        const bool preConnect=op=="WIRE_CONNECT_PRE";
        const bool silentConnect=op=="WIRE_CONNECT_SILENT";
        const double connectGain=silentConnect?0.:(preConnect?monitorStartGain:1.);
        const bool connect=(op=="WIRE_CONNECT"||preConnect||silentConnect)&&target&&target->id!=channel&&
            (!silentConnect||target->role=="GROUP"||target->role=="FX_RETURN")&&
            (!preConnect||target->role=="GROUP")&&
            (target->role=="INPUT"||target->role=="GROUP"||target->role=="FX_RETURN")&&
            std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.from==channel&&e.to==target->id;});
        const bool routeOnly=op=="WIRE_ROUTE_ONLY"&&target&&target->id!=channel&&target->id!=c->out&&
            (target->role=="MAIN"||target->role=="INPUT"||target->role=="GROUP"||target->role=="FX_RETURN");
        const bool clearPrimary=op=="WIRE_CLEAR_PRIMARY"&&c->out&&
            std::count_if(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==edge&&e.from==channel&&e.to==c->out&&e.enabled&&e.primary;})==1;
        const bool formatEdit=op=="SET_PROCESSING_FORMAT"&&value.isString()&&
            value.toString()==(c->stereo?"MONO":"STEREO");
        const bool internalSource=p.logicalOnly&&op=="SET_INTERNAL_SOURCE"&&value.isString()&&
            (value==juce::var("0")||value==juce::var("1")||value==juce::var("2"));
        const auto* deleteIds=value.getArray();
        const bool logicalDelete=p.logicalOnly&&(op=="DELETE_CHANNEL"||op=="REMOVE_BUS")&&edge==0&&
            (value.isVoid()||(op=="DELETE_CHANNEL"&&deleteIds&&deleteIds->size()>1&&
             std::size_t(deleteIds->size())<=p.channels.size()&&(*deleteIds)[0]==juce::var(decimalText(channel))&&
             std::all_of(deleteIds->begin(),deleteIds->end(),[&](const auto& raw){
                 const auto id=decimalId(raw);const auto* row=id?p.find(*id):nullptr;
                 return row&&p.allows(*row,"DELETE_CHANNEL");
             })));
        const bool valid=logicalDelete||internalSource||formatEdit||routeOnly||clearPrimary||(op=="SET_PFL"&&value.isBool())||connect||(op=="WIRE_REMOVE"&&send)||
            (op=="WIRE_TAP"&&send&&(value.toString()=="PRE_FADER"||value.toString()=="POST_FADER")&&send->tap!=value.toString())||
            (op=="SET_SEND_ENABLED"&&send&&value.isBool()&&send->sendEnabled!=bool(value))||
            (op=="SET_FADER"&&n&&*n>=-60&&*n<=10)||
            (op=="SET_PAN"&&n&&std::abs(*n)<=1)||
            ((op=="SET_MUTE"||op=="SET_SOLO")&&value.isBool())||
            (op=="SET_INPUT_POLARITY"&&c->polarityInverted&&value.isBool()&&
                *c->polarityInverted!=bool(value))||
            (op=="SET_INPUT_GAIN"&&c->role=="INPUT"&&c->inputGain&&n&&*n>=-24&&*n<=24)||
            (op=="SET_WIRE_SUM_GAIN"&&c->wireGain&&n&&*n>=-60&&*n<=6)||
            (op=="SET_WIRE_GAIN"&&n&&*n>=-60&&*n<=6&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==edge&&e.from==channel&&e.enabled&&!e.primary;}));
        if(!valid)return {};
        if(p.logicalOnly){
            auto request=std::make_unique<juce::DynamicObject>();
            auto id="logical-"+juce::Uuid().toDashedString();
            request->setProperty("requestId",id);request->setProperty("workspaceToken",p.logicalToken);
            request->setProperty("baseRevision",decimalText(p.revision));
            request->setProperty("channelId",decimalText(channel));
            request->setProperty("operation",projectedOp(p,op));
            if(logicalDelete){
                juce::var payload(new juce::DynamicObject());
                if(deleteIds)payload.getDynamicObject()->setProperty("channelIds",value);
                request->setProperty("payload",payload);
            }else if(internalSource){
                juce::var payload(new juce::DynamicObject());
                payload.getDynamicObject()->setProperty("mode",value==juce::var("0")?"NONE":"PLAYER");
                if(value!=juce::var("0"))payload.getDynamicObject()->setProperty("deckId",value);
                request->setProperty("payload",payload);
            }else if(topology(op)||op=="SET_SEND_ENABLED"||op=="SET_WIRE_GAIN"||formatEdit){
                juce::var payload(new juce::DynamicObject());
                auto& out=*payload.getDynamicObject();
                if(op=="WIRE_TAP"||op=="SET_SEND_ENABLED"||op=="SET_WIRE_GAIN"){
                    out.setProperty("edgeId",decimalText(edge));
                    if(op=="WIRE_TAP")out.setProperty("tap",value);
                    else if(op=="SET_SEND_ENABLED")out.setProperty("enabled",value);
                    else out.setProperty("gainLinear",*n<=-60?0.:std::pow(10.,*n/20.));
                }else if(topology(op)){
                    juce::var change(new juce::DynamicObject());
                    auto& step=*change.getDynamicObject();
                    step.setProperty("from",decimalText(channel));
                    if(connect||routeOnly){
                        step.setProperty("op",routeOnly?"ROUTE_ONLY":"CONNECT");
                        step.setProperty("to",value);
                        step.setProperty("gainLinear",connectGain);
                        if(connect)step.setProperty("tap",preConnect?"PRE_FADER":"POST_FADER");
                    }else if(clearPrimary)step.setProperty("op","DISCONNECT");
                    else{step.setProperty("op","REMOVE");step.setProperty("edgeId",decimalText(edge));}
                    out.setProperty("changes",juce::var(juce::Array<juce::var>{change}));
                }else out.setProperty("format",value);
                request->setProperty("payload",payload);
            }else request->setProperty("value",value);
            pending=Pending{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now};
            if(formatEdit)pending->destination=c->out;
            pending->logicalToken=p.logicalToken;status="Pending";return juce::var(request.release());
        }
        auto request=std::make_unique<juce::DynamicObject>();auto payload=std::make_unique<juce::DynamicObject>();
        const bool master=channel==p.main;
        const bool pfl=op=="SET_PFL";
        auto id=juce::String(master?"m4-native-":pfl?"native-mixer-pfl-":"native-mixer-")+juce::Uuid().toDashedString();
        if(master||pfl){
            request->setProperty("requestId",id);
            request->setProperty("deviceEpoch",decimalText(p.epoch));
            if(master){
                request->setProperty("action","routingM4Control");request->setProperty("channel",-1);
                request->setProperty("parameter",op=="SET_FADER"?"masterGain":"masterMute");
                request->setProperty("controlValue",value);request->setProperty("revision",decimalText(p.legacyRevision));
            }else{
                request->setProperty("action","routingNativePfl");request->setProperty("channelId",decimalText(channel));
                request->setProperty("enabled",value);request->setProperty("graphRevision",decimalText(p.revision));
                request->setProperty("workspaceGeneration",decimalText(p.workspace));
            }
            pending=Pending{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now,master?p.legacyRevision:0};
            status="Pending";return juce::var(request.release());
        }
        request->setProperty("requestId",id);request->setProperty("deviceEpoch",decimalText(p.epoch));
        request->setProperty("baseGraphRevision",decimalText(p.revision));request->setProperty("baseRosterRevision",decimalText(p.roster));
        request->setProperty("targetChannelId",decimalText(channel));request->setProperty("operation",canonicalOp(op));
        if(topology(op)){
            auto change=std::make_unique<juce::DynamicObject>();change->setProperty("from",decimalText(channel));
            if(connect||routeOnly){change->setProperty("op",routeOnly?"ROUTE_ONLY":"CONNECT");change->setProperty("to",value);change->setProperty("tap",preConnect?"PRE_FADER":"POST_FADER");change->setProperty("gainLinear",connectGain);}
            else{change->setProperty("op",op=="WIRE_REMOVE"||clearPrimary?"REMOVE":"SET_TAP");change->setProperty("edgeId",decimalText(edge));if(op=="WIRE_TAP")change->setProperty("tap",value);}
            juce::Array<juce::var> changes;changes.add(juce::var(change.release()));payload->setProperty("changes",juce::var(changes));
        }else if(op=="SET_SEND_ENABLED"){payload->setProperty("edgeId",decimalText(edge));payload->setProperty("enabled",value);}
        else if(op=="SET_WIRE_GAIN"){payload->setProperty("edgeId",decimalText(edge));payload->setProperty("gainLinear",*n<=-60?0.:std::pow(10.,*n/20.));}
        else if(formatEdit)payload->setProperty("format",value);
        else payload->setProperty(op=="SET_FADER"||op=="SET_INPUT_GAIN"||op=="SET_WIRE_SUM_GAIN"?"valueDb":"value",value);
        request->setProperty("payload",juce::var(payload.release()));
        pending=Pending{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now};
        if(formatEdit)pending->destination=c->out;
        status="Pending";return juce::var(request.release());
    }
    juce::var beginLinked(const MixerProjection& p,const juce::String& op,
        const std::vector<LinkedScalarChange>& changes,double now){
        const auto kind=linkedScalarOp(op);
        if(pending||!kind||changes.empty())return {};
        juce::Array<juce::var> requests,expected;
        for(const auto& change:changes){
            auto* row=p.find(change.channel);
            if(!row||!canGroupMember(p,change.channel)||!p.allows(*row,op))return {};
            const auto previous=linkedScalarValue(p,*row,*kind,change.edge);
            if(!previous||std::abs(*previous-change.previous)>.00001)return {};
            const auto v=linkedBinary(*kind)?juce::var(change.next!=0.):juce::var(change.next);
            MixerIntentGate target;
            auto command=target.begin(p,change.channel,op,v,now,change.edge);
            if(!command.isObject())return {};
            requests.add(command);
            auto e=std::make_unique<juce::DynamicObject>();
            e->setProperty("channel",decimalText(change.channel));
            e->setProperty("edge",decimalText(change.edge));
            e->setProperty("op",op);e->setProperty("value",v);
            expected.add(juce::var(e.release()));
        }
        auto out=std::make_unique<juce::DynamicObject>();
        const auto requestId=juce::String(p.logicalOnly?"logical-":"native-mixer-")+juce::Uuid().toDashedString();
        out->setProperty("requestId",requestId);out->setProperty("operation","LINKED_SCALAR");
        if(p.logicalOnly){
            out->setProperty("workspaceToken",p.logicalToken);
            out->setProperty("baseRevision",decimalText(p.revision));
            out->setProperty("channelId",decimalText(changes.front().channel));
        }else{
            out->setProperty("deviceEpoch",decimalText(p.epoch));
            out->setProperty("workspaceGeneration",decimalText(p.workspace));
            out->setProperty("baseGraphRevision",decimalText(p.revision));
            out->setProperty("baseRosterRevision",decimalText(p.roster));
            out->setProperty("targetChannelId",decimalText(changes.front().channel));
        }
        out->setProperty("changes",juce::var(requests));
        pending=Pending{p.epoch,p.workspace,p.roster,changes.front().channel,0,p.revision,
            requestId,"LINKED_SCALAR",juce::var(expected),false,now};
        pending->logicalToken=p.logicalOnly?p.logicalToken:juce::String{};
        status="Updating selected channels";return juce::var(out.release());
    }
    static bool isStripCreation(const juce::String& op){return op=="CREATE_CHANNEL"||op=="CREATE_GROUP";}
    static bool canCreateStrip(const MixerProjection& p,MixerStripKind kind){
        return p.find(p.main)&&p.ops.contains(kind==MixerStripKind::audio?"CREATE_CHANNEL":"CREATE_GROUP")&&
            (p.logicalOnly?p.logicalToken.isNotEmpty():p.liveRosterVerified);
    }
    static bool canCreateTrack(const MixerProjection& p){return canCreateStrip(p,MixerStripKind::audio);}
    juce::var beginTrack(const MixerProjection& p,double now){return beginCreateStrip(p,MixerStripKind::audio,now);}
    juce::var beginLogicalTrack(const MixerProjection& p,double now){
        return p.logicalOnly?beginTrack(p,now):juce::var{};
    }
    static bool canGroupMember(const MixerProjection& p,std::uint64_t id){
        const auto* row=p.find(id);
        return row&&row->known&&(row->role=="INPUT"||row->role=="GROUP"||row->role=="FX_RETURN");
    }
    juce::var beginCreateStrip(const MixerProjection& p,MixerStripKind kind,double now,
                               const std::vector<std::uint64_t>& groupMembers={}){
        if(pending||!canCreateStrip(p,kind))return {};
        auto unique=groupMembers;std::sort(unique.begin(),unique.end());
        if(!unique.empty()&&(kind!=MixerStripKind::group||unique.size()<2||unique.size()>p.channels.size()||
           std::adjacent_find(unique.begin(),unique.end())!=unique.end()||
           std::any_of(unique.begin(),unique.end(),[&](auto id){return !canGroupMember(p,id); })))return {};
        juce::Array<juce::var> members;
        for(const auto id:groupMembers)members.add(decimalText(id));
        const bool track=kind==MixerStripKind::audio;
        const char* purpose=kind==MixerStripKind::aux?"AUX":kind==MixerStripKind::fxReturn?"FX":"GROUP";
        const auto op=juce::String(track?"CREATE_CHANNEL":"CREATE_GROUP");
        auto request=std::make_unique<juce::DynamicObject>();
        const auto id=juce::String(p.logicalOnly?"logical-":track?"track-":"bus-")+juce::Uuid().toDashedString();
        request->setProperty("requestId",id);
        if(p.logicalOnly){
            request->setProperty("workspaceToken",p.logicalToken);
            request->setProperty("baseRevision",decimalText(p.revision));
            request->setProperty("operation",op);
            auto payload=std::make_unique<juce::DynamicObject>();
            if(!track){
                const juce::String prefix=kind==MixerStripKind::aux?"Aux Bus ":kind==MixerStripKind::fxReturn?"FX Return ":"Group Bus ";
                int ordinal=int(p.channels.size());
                juce::String name;
                do{name=prefix+juce::String(++ordinal);}while(std::any_of(p.channels.begin(),p.channels.end(),
                    [&](const auto& row){return row.name.equalsIgnoreCase(name);}));
                payload->setProperty("name",name);
                payload->setProperty("purpose",purpose);
                payload->setProperty("connectMain",kind!=MixerStripKind::aux);
                if(!members.isEmpty())payload->setProperty("selection",juce::var(members));
            }
            request->setProperty("payload",juce::var(payload.release()));
        }else{
            request->setProperty("action",track?"routingNativeTrackCreate":"routingNativeBusCreate");
            request->setProperty("deviceEpoch",decimalText(p.epoch));
            request->setProperty("graphRevision",decimalText(p.revision));
            request->setProperty("rosterRevision",decimalText(p.roster));
            if(!track)request->setProperty("purpose",purpose);
            if(!members.isEmpty())request->setProperty("selection",juce::var(members));
        }
        pending=Pending{p.epoch,p.workspace,p.roster,p.main,0,p.revision,id,op,track?juce::var{}:juce::var(purpose),false,now};
        pending->logicalToken=p.logicalToken;
        pending->groupMembers=groupMembers;
        pending->previousIds.reserve(p.channels.size());
        for(const auto& row:p.channels)pending->previousIds.push_back(row.id);
        status=track?"Adding Audio Track":"Adding "+juce::String(purpose);
        return juce::var(request.release());
    }
    bool acceptAck(const juce::var& a){
        if(!pending||a.getProperty("requestId",{}).toString()!=pending->id)return false;
        if(pending->logicalToken.isNotEmpty()){
            auto r=decimalId(a.getProperty("revision",{}),true);
            if(a.getProperty("status",{}).toString()!="ACCEPTED"||!r||*r<=pending->revision||
               a.getProperty("physicalOutputAdmitted",{})!=juce::var(false)){
                status="Rejected logical edit";pending.reset();return true;
            }
            if(isStripCreation(pending->op)){
                const auto created=decimalId(a.getProperty("createdId",{}));
                if(!created||std::find(pending->previousIds.begin(),pending->previousIds.end(),*created)!=pending->previousIds.end()){
                    status="Invalid created channel";pending.reset();return true;
                }
                pending->destination=*created;
            }
            pending->revision=*r;pending->ack=true;status="Awaiting readback";return true;
        }
        if(isStripCreation(pending->op)){
            if(pending->ack)return true;
            const auto rev=decimalId(a.getProperty("graphRevision",{}));
            const auto id=decimalId(a.getProperty("createdId",{}));
            if(a.getProperty("ok",{})!=juce::var(true)||!rev||*rev<=pending->revision||!id||
               std::find(pending->previousIds.begin(),pending->previousIds.end(),*id)!=pending->previousIds.end()){
                status="Strip not created";pending.reset();return true;
            }
            pending->revision=*rev;pending->destination=*id;pending->ack=true;
            status="Awaiting strip readback";return true;
        }
        if(pending->legacyRevision||pending->op=="SET_PFL"||fxPower(pending->op)){
            bool accepted=a.getProperty("ok",{})==juce::var(true);
            if(pending->legacyRevision)accepted=accepted&&a.getProperty("channel",{})==juce::var(-1)&&
                a.getProperty("deviceEpoch",{}).toString()==decimalText(pending->epoch)&&
                a.getProperty("routingRevision",{}).toString()==decimalText(pending->legacyRevision)&&
                a.getProperty("parameter",{})==juce::var(pending->op=="SET_FADER"?"masterGain":"masterMute");
            if (fxPower(pending->op))
                accepted = accepted && a.getProperty("channelId", {}) == juce::var(decimalText(pending->channel))
                    && a.getProperty("bypassed", {}) == pending->value;
            if(!accepted){status="Rejected";pending.reset();return true;}
            pending->ack=true;status="Awaiting readback";return true;
        }
        const auto e=decimalId(a.getProperty("deviceEpoch",{})),r=decimalId(a.getProperty("graphRevision",{}),true),rr=decimalId(a.getProperty("rosterRevision",{}),true);
        if(a.getProperty("status","").toString()!="ACCEPTED"||!e||!r||!rr||*e!=pending->epoch||(structural(pending->op)?*rr<pending->roster:*rr!=pending->roster)||*r<pending->revision||
           (pending->op=="SET_PROCESSING_FORMAT"&&*r==pending->revision)){
            status=a.getProperty("errorCode","Rejected").toString();pending.reset();return true;
        }
        pending->revision=*r;pending->roster=*rr;pending->ack=true;status="Awaiting readback";return true;
    }
    void observe(const MixerProjection& p,double now,std::optional<FxPickerEditorTarget>* fxEditor=nullptr){
        if(!pending)return;
        auto& q=*pending;
        if(q.logicalToken.isNotEmpty()){
            const auto sameWorkspace=p.logicalOnly&&p.logicalToken==q.logicalToken&&p.workspace==q.workspace;
            if(q.op=="DELETE_CHANNEL"||q.op=="REMOVE_BUS"){
                if(!sameWorkspace||now-q.started>15000){
                    pending.reset();status="Delete track context changed or timed out";
                }else if(q.ack&&p.revision>=q.revision&&!p.find(q.channel)&&
                    (!q.value.isArray()||std::none_of(q.value.getArray()->begin(),q.value.getArray()->end(),
                        [&](const auto& raw){const auto id=decimalId(raw);return id&&p.find(*id);}))){
                    pending.reset();status="Accepted";
                }
                return;
            }
            if(!sameWorkspace||
               !p.find(q.channel)||now-q.started>15000||(q.ack&&p.revision>q.revision)){
                pending.reset();status="Logical authority changed or timed out";return;
            }
        }else if(isStripCreation(q.op)){
            if(!p.liveRosterVerified||p.epoch!=q.epoch||p.workspace!=q.workspace||
               p.main!=q.channel||p.roster<q.roster||now-q.started>8000){
                pending.reset();status="Strip creation context changed or timed out";return;
            }
            if(p.roster==q.roster)return;
        }else{
            if(!p.admitted||p.epoch!=q.epoch||p.workspace!=q.workspace||(p.roster!=q.roster&&(!structural(q.op)||q.ack))||!p.find(q.channel)||now-q.started>(q.op=="LOAD_INSERT"?15000:q.op=="SET_PROCESSING_FORMAT"?8000:2500)){
                pending.reset();status="Control changed or timed out";return;
            }
            if((q.legacyRevision&&(!p.mainAvailable||q.legacyRevision!=p.legacyRevision))||
               (q.op=="SET_PFL"&&(!p.pflSelectable||!p.pflEligible.count(q.channel)||q.revision!=p.revision))){
                pending.reset();status="Control authority changed";return;
            }
        }
        if(!q.ack||p.revision<q.revision||!p.find(q.channel)->known)return;
        const auto& c=*p.find(q.channel);bool ok=false;
        const auto matchesValue=[&](double v){auto n=finiteNumber(q.value);return n&&std::abs(v-*n)<=.12;};
        if (q.op == "FX_RACK_POWER") ok = c.rackBypassed && *c.rackBypassed == bool(q.value);
        else if (q.op == "FX_SLOT_POWER") {
            if (q.edge >= c.effects.size() || c.effects[std::size_t(q.edge)].instance != q.fxInstance) {
                pending.reset();status="FX insert changed";return;
            }
            const auto state = c.effects[std::size_t(q.edge)].bypassed;
            ok = state && *state == bool(q.value);
        }
        else if(rackEdit(q.op)&&q.logicalToken.isNotEmpty()){
            // Offline slot IDs are derived from position and rekey after a
            // removal; verify the full ordered catalog against committed readback.
            const auto matches=[](const ChannelView& row,const std::vector<juce::String>& order){
                return row.effects.size()==order.size()&&
                    std::equal(row.effects.begin(),row.effects.end(),order.begin(),
                               [](const auto& entry,const auto& expected){return entry.catalog==expected;});
            };
            ok=matches(c,q.expectedRack);
            if(ok&&q.destination&&q.destination!=q.channel){
                const auto* target=p.find(q.destination);
                ok=target&&matches(*target,q.expectedDestination);
            }
        }
        else if(rackEdit(q.op)){
            const auto matchesRack=[](const ChannelView& row,const std::vector<juce::String>& expected,bool appended=false){
                if(row.effects.size()!=expected.size()+(appended?1u:0u))return false;
                for(std::size_t i=0;i<expected.size();++i)if(row.effects[i].instance!=expected[i])return false;
                return true;
            };
            const bool loading=q.op=="LOAD_INSERT";
            ok=matchesRack(c,q.expectedRack,loading);
            if(ok&&loading){
                const auto& added=c.effects.back();
                ok=added.catalog==q.catalog&&added.instance.isNotEmpty()&&
                    std::find(q.expectedRack.begin(),q.expectedRack.end(),added.instance)==q.expectedRack.end();
            }
            if(ok&&q.destination&&q.destination!=q.channel){
                const auto* target=p.find(q.destination);
                ok=target&&matchesRack(*target,q.expectedDestination);
            }
        }
        else if(isStripCreation(q.op)){
            const auto* added=p.find(q.destination);
            const bool track=q.op=="CREATE_CHANNEL",aux=q.value==juce::var("AUX");
            const char* role=track?"INPUT":q.value==juce::var("FX")?"FX_RETURN":"GROUP";
            ok=added&&added->known&&added->role==role&&(!track||added->stereo)&&added->out==(aux?0:p.main);
            if(ok)for(const auto id:q.groupMembers){
                const auto* member=p.find(id);
                if(!member||!member->known||member->out!=q.destination){ok=false;break;}
            }
        }
        else if(q.op=="SET_PROCESSING_FORMAT")
            ok=c.role=="INPUT"&&c.out==q.destination&&c.stereo==(q.value==juce::var("STEREO"));
        else if(q.op=="SET_INTERNAL_SOURCE")
            ok=c.source==(q.value==juce::var("1")?"Music Player":q.value==juce::var("2")?"SoundPad":"None");
        else if(q.op=="LINKED_SCALAR"){
            const auto* changes=q.value.getArray();
            ok=changes&&std::all_of(changes->begin(),changes->end(),[&](const auto& edit){
                const auto id=decimalId(edit.getProperty("channel",{})),edge=decimalId(edit.getProperty("edge",{}),true);
                const auto op=linkedScalarOp(edit.getProperty("op",{}).toString());
                const auto* row=id?p.find(*id):nullptr;
                if(!row||!edge||!op)return false;
                const auto actual=linkedScalarValue(p,*row,*op,*edge);
                const auto value=edit.getProperty("value",{});
                const auto expected=value.isBool()?std::optional<double>(bool(value)?1.:0.):finiteNumber(value);
                return actual&&expected&&std::abs(*actual-*expected)<=(*op==LinkedScalarOp::pan?.002:linkedBinary(*op)?0.:.12);
            });
        }
        else if(q.op=="SET_FADER")ok=matchesValue(c.db);
        else if(q.op=="SET_PAN"){auto n=finiteNumber(q.value);ok=n&&std::abs(c.pan-*n)<=.002;}
        else if(q.op=="SET_INPUT_POLARITY")ok=c.polarityInverted&&*c.polarityInverted==bool(q.value);
        else if(q.op=="SET_MUTE")ok=c.mute==bool(q.value);
        else if(q.op=="SET_SOLO")ok=c.solo==bool(q.value);
        else if(q.op=="SET_INPUT_GAIN")ok=c.inputGain&&matchesValue(*c.inputGain);
        else if(q.op=="SET_WIRE_SUM_GAIN")ok=c.wireGain&&matchesValue(*c.wireGain);
        else if(q.op=="SET_WIRE_GAIN"){const auto* send=findSend(p,q.channel,q.edge);ok=send&&matchesValue(send->gain>0?20*std::log10(send->gain):-60.);}
        else if(q.op=="WIRE_CONNECT"||q.op=="WIRE_CONNECT_PRE"||q.op=="WIRE_CONNECT_SILENT"){
            const auto to=decimalId(q.value);const bool pre=q.op=="WIRE_CONNECT_PRE";
            if(const auto* e=to?p.sendToMix(q.channel,*to):nullptr)
                ok=e->tap==(pre?"PRE_FADER":"POST_FADER")&&
                    std::abs(e->gain-(q.op=="WIRE_CONNECT_SILENT"?0.:(pre?monitorStartGain:1.)))<.001;
        }
        else if(q.op=="WIRE_ROUTE_ONLY"){auto to=decimalId(q.value);ok=to&&c.out==*to&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.from==q.channel&&e.to==*to&&e.enabled&&e.primary;});}
        else if(q.op=="WIRE_CLEAR_PRIMARY")ok=c.out==0&&std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==q.edge;});
        else if(q.op=="WIRE_REMOVE")ok=std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==q.edge;});
        else if(q.op=="WIRE_TAP"){auto* e=findSend(p,q.channel,q.edge);ok=e&&e->tap==q.value.toString();}
        else if(q.op=="SET_SEND_ENABLED"){auto* e=findSend(p,q.channel,q.edge);ok=e&&e->sendEnabled==bool(q.value);}
        else if(q.op=="SET_PFL"){
            const auto expected=bool(q.value)?q.channel:0;
            ok=p.pflRequested==expected;
        }
        if(ok){
            // Picker presentation is tied to this particular acknowledged append,
            // never an existing slot or a later same-catalog replacement.
            if(fxEditor&&q.openEditorAfterInsert&&p.revision==q.revision&&q.edge<c.effects.size()){
                const auto& inserted=c.effects[std::size_t(q.edge)];
                if(inserted.instance.isNotEmpty())*fxEditor=FxPickerEditorTarget{q.channel,std::size_t(q.edge),inserted.instance};
            }
            status="Accepted";pending.reset();
        }
    }
    void invalidate(){pending.reset();status="Unavailable";}
};

inline juce::var fxMoveValue(const juce::String& instance,std::uint64_t destination,int slot){
    auto value=std::make_unique<juce::DynamicObject>();
    value->setProperty("instanceId",instance);
    value->setProperty("toChannelId",decimalText(destination));
    value->setProperty("toSlot",slot);
    return juce::var(value.release());
}

// Editor navigation is not a PCM mutation. The canonical presentation
// receipt is sufficient; never occupy the scalar/graph gate.
// Rack archive operations use the existing host file chooser and terminal
// receipt, not a second serialization service. A chooser is NOT completion.
class FxRackFileIntent {
public:
    struct Pending {std::uint64_t epoch,workspace,channel;juce::String request,op;};
    std::optional<Pending> pending;
    juce::String status;
    static bool allows(const MixerProjection& p,const ChannelView& c,const juce::String& op){
        if(!p.admitted||!c.known||c.role=="MONITOR")return false;
        if(op=="SAVE_TRACK"||op=="OPEN_TRACK"){
            const bool eligible=c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN";
            return eligible&&(op=="SAVE_TRACK"||p.allows(c,"LOAD_INSERT"));
        }
        if(op=="SAVE"||op=="SAVE_SINGLE"||op=="COPY_SINGLE")return !c.effects.empty();
        if(op=="DEACTIVATE")return !c.effects.empty()&&p.allows(c,"REMOVE_INSERT");
        if(op=="OPEN")return p.allows(c,"LOAD_INSERT");
        if(op=="INSERT"||op=="PASTE_SINGLE")return p.allows(c,"LOAD_INSERT")&&c.effects.size()<8;
        return false;
    }
    juce::var begin(const MixerProjection& p,std::uint64_t id,const juce::String& op,
                    std::size_t slot=0,const juce::String& instance={}){
        const auto* c=p.find(id);
        if(pending||!c||!allows(p,*c,op))return {};
        const bool single=op=="SAVE_SINGLE"||op=="DEACTIVATE"||op=="COPY_SINGLE";
        if(single&&(slot>=c->effects.size()||instance.isEmpty()||c->effects[slot].instance!=instance))return {};
        auto r=std::make_unique<juce::DynamicObject>();
        auto request="fx-rack-file-"+juce::Uuid().toDashedString();
        r->setProperty("action","fxRackFile");r->setProperty("requestId",request);
        r->setProperty("operation",op);r->setProperty("channelId",decimalText(id));
        r->setProperty("deviceEpoch",decimalText(p.epoch));r->setProperty("graphRevision",decimalText(p.revision));
        r->setProperty("rosterRevision",decimalText(p.roster));
        if(op=="SAVE_TRACK"||op=="OPEN_TRACK"||op=="COPY_SINGLE"||op=="PASTE_SINGLE")r->setProperty("workspaceGeneration",decimalText(p.workspace));
        if(single){r->setProperty("slot",int(slot));r->setProperty("instanceId",instance);}
        pending=Pending{p.epoch,p.workspace,id,request,op};
        status=op=="COPY_SINGLE"?"Copying FX settings":op=="PASTE_SINGLE"?"Pasting FX settings":"FX rack file: opening chooser";
        return juce::var(r.release());
    }
    void observe(const MixerProjection& p){
        if(pending&&(p.epoch!=pending->epoch||p.workspace!=pending->workspace)){
            pending.reset();status="FX rack file context changed; verify result before retrying";
        }
    }
    bool acceptAck(const juce::var& receipt){
        if(!pending||receipt.getProperty("requestId",{}).toString()!=pending->request||
           receipt.getProperty("operation",{}).toString()!=pending->op||
           receipt.getProperty("channelId",{}).toString()!=decimalText(pending->channel))return false;
        const auto phase=receipt.getProperty("phase",{}).toString();
        status=receipt.getProperty("message","FX rack file: result unavailable").toString();
        if(phase!="CHOOSER"){
            if(phase!="COMPLETED"&&phase!="FAILED"&&phase!="CANCELLED"&&phase!="UNKNOWN")
                status="FX rack file: unrecognized result; verify before retrying";
            pending.reset();
        }
        return true;
    }
    void invalidate(){pending.reset();status.clear();}
};
// A/B is one additive hardware gate; no per-insert write or synthetic PCM.
// A modeless catalogue may remain open while selection or topology changes.
// Pin a ChannelId and the displayed append slot, never a bank index.
struct FxManagerTarget {
    std::uint64_t epoch{},workspace{},channel{};
    std::size_t slot{};
    juce::String logicalToken;
    static std::optional<FxManagerTarget> pin(const MixerProjection& p,std::uint64_t selected){
        if(!selected){
            for(const auto& c:p.channels)if(c.id!=p.main&&p.allows(c,"LOAD_INSERT")){selected=c.id;break;}
        }
        const auto* row=p.find(selected);
        if(!row||(!p.liveRosterVerified&&(!p.logicalOnly||p.logicalToken.isEmpty()))||
           !p.allows(*row,"LOAD_INSERT")||row->effects.size()>=8)return {};
        return FxManagerTarget{p.epoch,p.workspace,selected,row->effects.size(),p.logicalToken};
    }
    const ChannelView* find(const MixerProjection& p)const{
        if(p.epoch!=epoch||p.workspace!=workspace||p.logicalToken!=logicalToken||
           (!p.liveRosterVerified&&(!p.logicalOnly||logicalToken.isEmpty())))return nullptr;
        return p.find(channel);
    }
    bool canAppend(const MixerProjection& p)const{
        const auto* row=find(p);
        return row&&row->effects.size()==slot&&slot<8&&p.allows(*row,"LOAD_INSERT");
    }
};

class GlobalFxIntent {
public:
    struct Pending {std::uint64_t epoch,workspace,revision;juce::String id;bool bypassed,acked;double started;};
    std::optional<Pending> pending;
    static bool supports(const MixerProjection& p){return p.liveRosterVerified&&p.globalFxBypassed.has_value();}
    juce::var begin(const MixerProjection& p,double now){
        if(pending||!supports(p))return {};
        const auto id="global-fx-"+juce::Uuid().toDashedString();
        const bool bypassed=!*p.globalFxBypassed;
        juce::var request(new juce::DynamicObject());
        auto* obj=request.getDynamicObject();
        obj->setProperty("action","routingGlobalFxBypass");obj->setProperty("requestId",id);
        obj->setProperty("deviceEpoch",decimalText(p.epoch));obj->setProperty("revision",decimalText(p.revision));
        obj->setProperty("value",bypassed);
        pending=Pending{p.epoch,p.workspace,p.revision,id,bypassed,false,now};return request;
    }
    bool acceptAck(const juce::var& result){
        if(!pending||result.getProperty("requestId",{})!=juce::var(pending->id))return false;
        if(pending->acked)return true;
        if(result.getProperty("ok",{})!=juce::var(true)||result.getProperty("bypassed",{})!=juce::var(pending->bypassed))
            pending.reset();
        else pending->acked=true;
        return true;
    }
    void observe(const MixerProjection& p,double now){
        if(!pending)return;
        if(!supports(p)||p.epoch!=pending->epoch||p.workspace!=pending->workspace||
           p.revision!=pending->revision||now-pending->started>8000||
           (pending->acked&&p.globalFxBypassed==pending->bypassed))pending.reset();
    }
    void invalidate(){pending.reset();}
};
class FxEditorIntent {
public:
    struct Pending {std::uint64_t epoch,workspace,channel;std::size_t slot;juce::String request,instance,logicalToken,catalog;double started;};
    juce::String status;
    static bool hasAuthority(const MixerProjection& p){
        return p.logicalOnly?p.logicalToken.isNotEmpty():p.admitted;
    }
    bool hasPending()const noexcept{return !requests.empty();}
    bool pendingFor(std::uint64_t channel,std::size_t slot)const noexcept{
        return std::any_of(requests.begin(),requests.end(),[&](const auto& r){
            return r.channel==channel&&r.slot==slot;
        });
    }
    juce::var begin(const MixerProjection& p,std::uint64_t id,std::size_t slot,const juce::String& instance,double now){
        const auto* c=p.find(id);
        if(pendingFor(id,slot)||!hasAuthority(p)||!c||!c->known||c->role=="MONITOR"||slot>=c->effects.size()||
           instance.isEmpty()||c->effects[slot].instance!=instance)return {};
        auto r=std::make_unique<juce::DynamicObject>();
        auto request="native-mixer-editor-"+juce::Uuid().toDashedString();
        r->setProperty("action",p.logicalOnly?"logicalVendorFxEditor":"routingFxEditor");
        r->setProperty("requestId",request);
        r->setProperty("channelId",decimalText(id));r->setProperty("slot",int(slot));
        r->setProperty("deviceEpoch",decimalText(p.epoch));
        r->setProperty(p.logicalOnly?"graphRevision":"revision",decimalText(p.revision));
        if(p.logicalOnly)r->setProperty("workspaceToken",p.logicalToken);
        r->setProperty("instanceId",instance);
        requests.push_back(Pending{p.epoch,p.workspace,id,slot,request,instance,p.logicalToken,c->effects[slot].catalog,now});
        status="Opening FX editor";
        return juce::var(r.release());
    }
    void observe(const MixerProjection& p,double now){
        const auto removed=std::erase_if(requests,[&](const Pending& pending){
            const auto* c=p.find(pending.channel);
            const bool logical=pending.logicalToken.isNotEmpty();
            return !hasAuthority(p)||p.logicalOnly!=logical||p.epoch!=pending.epoch||p.workspace!=pending.workspace||
                (logical&&p.logicalToken!=pending.logicalToken)||!c||
                pending.slot>=c->effects.size()||
                (logical?c->effects[pending.slot].catalog!=pending.catalog:
                         c->effects[pending.slot].instance!=pending.instance)||
                now-pending.started>15000;
        });
        if(removed)status=hasPending()?"Opening FX editor":"FX editor target changed or timed out";
    }
    bool acceptAck(const juce::var& a){
        const auto request=a.getProperty("requestId",{}).toString();
        const auto it=std::find_if(requests.begin(),requests.end(),[&](const auto& pending){return pending.request==request;});
        if(it==requests.end())return false;
        const bool opened=a.getProperty("ok",{})==juce::var(true)&&
            a.getProperty("instanceId",{})==juce::var(it->instance);
        requests.erase(it);
        status=hasPending()?"Opening FX editor":opened?"FX editor opened":"FX editor unavailable";
        return true;
    }
    void invalidate(){requests.clear();status.clear();}
private:
    // One correlation per currently installed slot; no global editor lock.
    // The message-thread accepted projection retires stale targets individually.
    std::vector<Pending> requests;
};
}
