// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_set>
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
inline std::optional<double> finiteNumber(const juce::var& v){
    if(!v.isInt()&&!v.isInt64()&&!v.isDouble())return {};
    const auto d=double(v);return std::isfinite(d)?std::optional<double>(d):std::nullopt;
}
inline float amplitudeDb(const juce::var& v){
    auto n=finiteNumber(v);
    return n&&*n>0?float(std::clamp(20*std::log10(*n),-60.,0.)):-60.f;
}
struct ChannelView {
    std::uint64_t id=0,out=0;
    juce::String name,role,source,color;
    bool stereo=false,mute=false,solo=false,known=false;
    float db=-60,pan=0,peakL=-60,peakR=-60;
    std::optional<double> inputGain,wireGain;
    juce::StringArray effects;
};
struct EdgeView {std::uint64_t id=0,from=0,to=0;double gain=0;bool primary=false,enabled=false,sendEnabled=true;juce::String tap;};
struct MixerProjection {
    std::uint64_t epoch=0,revision=0,roster=0,workspace=0,main=0;
    bool admitted=false;
    juce::StringArray ops;
    std::vector<ChannelView> channels;
    std::vector<EdgeView> edges;
    const ChannelView* find(std::uint64_t id)const {
        auto it=std::find_if(channels.begin(),channels.end(),[id](const auto& c){return c.id==id;});
        return it==channels.end()?nullptr:&*it;
    }
    bool allows(const ChannelView& c,const juce::String& op)const {
        return admitted&&c.known&&(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN")&&ops.contains(op);
    }
    static std::optional<MixerProjection> read(const juce::var& s){
        if(!s.getProperty("schemaVersion",{}).isInt()||s.getProperty("schemaVersion",{})!=juce::var(6))return {};
        auto g=s.getProperty("graph",{}),d=s.getProperty("device",{}),caps=g.getProperty("capabilities",{});
        auto e=decimalId(d.getProperty("epoch",{})),r=decimalId(g.getProperty("revision",{}),true),
             rr=decimalId(g.getProperty("rosterRevision",{}),true),w=decimalId(s.getProperty("workspaceGeneration",{}),true),
             mainId=decimalId(g.getProperty("mainChannelId",{}));
        const auto rows=g.getProperty("channels",{}),edges=g.getProperty("edges",{}),operations=caps.getProperty("supportedOps",{});
        if(!e||!r||!rr||!w||!mainId||!rows.isArray()||!edges.isArray()||!operations.isArray()||
           rows.getArray()->size()>1024||edges.getArray()->size()>16384)return {};
        MixerProjection p;p.epoch=*e;p.revision=*r;p.roster=*rr;p.workspace=*w;p.main=*mainId;
        p.admitted=caps.getProperty("callbackOwnsChannelIds",{})==juce::var(true)&&
            s.getProperty("retainedOfflineFxPending",false)!=juce::var(true)&&
            s.getProperty("nativeShowBusy",false)!=juce::var(true);
        for(const auto& op:*operations.getArray())if(op.isString())p.ops.addIfNotAlreadyThere(op.toString());
        auto telemetry=s.getProperty("telemetry",{});
        // Only matching graph-revision meters are meaningful.
        const auto meters=telemetry.getProperty("channelMeterGraphRevision",{})==g.getProperty("revision",{})?
            telemetry.getProperty("channelMeterRmsPeak",{}):juce::var{};
        std::unordered_set<std::uint64_t> ids,edgeIds;
        for(const auto& row:*rows.getArray()){
            auto id=decimalId(row.getProperty("id",{}));if(!id||!ids.insert(*id).second)return {};
            ChannelView c;c.id=*id;c.name=row.getProperty("name","").toString();c.role=row.getProperty("role","").toString();
            if(c.name.isEmpty()||(c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN"&&c.role!="MAIN"&&c.role!="MONITOR"))return {};
            auto fmt=row.getProperty("processingFormat","").toString();if(fmt!="MONO"&&fmt!="STEREO")return {};
            c.stereo=fmt=="STEREO";
            auto out=row.getProperty("primaryOutId",{});if(!out.isVoid()){auto n=decimalId(out);if(!n)return {};c.out=*n;}
            auto ctl=row.getProperty("controls",{});auto db=finiteNumber(ctl.getProperty("faderDb",{})),pan=finiteNumber(ctl.getProperty("pan",{}));
            auto mute=ctl.getProperty("mute",{}),solo=ctl.getProperty("solo",{});
            c.known=db&&pan&&*db>=-60&&*db<=12&&std::abs(*pan)<=1&&mute.isBool()&&solo.isBool();
            if(c.known){c.db=float(*db);c.pan=float(*pan);c.mute=bool(mute);c.solo=bool(solo);}
            c.inputGain=finiteNumber(ctl.getProperty("inputGainDb",{}));c.wireGain=finiteNumber(ctl.getProperty("wireSumGainDb",{}));
            const auto source=row.getProperty("source",{});
            c.source=source.isObject()?source.getProperty("label",source.getProperty("kind","")).toString():juce::String{};
            const auto inserts=row.getProperty("inserts",{});if(!inserts.isArray()||inserts.getArray()->size()>8)return {};
            for(const auto& fx:*inserts.getArray())c.effects.add(fx.getProperty("name","").toString());
            const auto meter=meters.getProperty(juce::Identifier(decimalText(c.id)),{});
            c.peakL=amplitudeDb(meter.getProperty("peakL",{}));c.peakR=amplitudeDb(meter.getProperty("peakR",{}));
            p.channels.push_back(std::move(c));
        }
        const auto appearance=s.getProperty("channelAppearance",{}).getProperty("entries",{});
        if(const auto* styles=appearance.getArray())for(const auto& a:*styles){
            auto id=decimalId(a.getProperty("id",{}));if(!id)continue;
            auto color=a.getProperty("color","").toString();
            if(color.length()!=7||color[0]!='#'||!color.substring(1).containsOnly("0123456789abcdefABCDEF"))continue;
            for(auto& c:p.channels)if(c.id==*id){c.color=color;auto name=a.getProperty("name","").toString();if(name.isNotEmpty())c.name=name;break;}
        }
        const auto* mainRow=p.find(p.main);if(!mainRow||mainRow->role!="MAIN")return {};
        for(const auto& c:p.channels)if((c.role=="MAIN"&&c.id!=p.main)||(c.out&&!p.find(c.out)))return {};
        for(const auto& x:*edges.getArray()){
            auto id=decimalId(x.getProperty("edgeId",{})),a=decimalId(x.getProperty("from",{})),b=decimalId(x.getProperty("to",{}));
            auto gain=finiteNumber(x.getProperty("gainLinear",{}));
            if(!id||!a||!b||!gain||*gain<0||*gain>4||*a==*b||!ids.count(*a)||!ids.count(*b)||!edgeIds.insert(*id).second)return {};
            if(!x.getProperty("primaryOutput",{}).isBool()||!x.getProperty("enabled",{}).isBool())return {};
            const auto tap=x.getProperty("tap","").toString();
            const auto send=x.getProperty("sendEnabled",{});
            if((tap!="PRE_FADER"&&tap!="POST_FADER")||!send.isBool())return {};
            p.edges.push_back({*id,*a,*b,*gain,bool(x.getProperty("primaryOutput",{})),bool(x.getProperty("enabled",{})),bool(send),tap});
        }
        return p;
    }
};
// Single terminal command and one later producer readback. No fake ACK,
// retries, session mutation, or stale context replay. Message-thread only.
class MixerIntentGate {
public:
    struct Pending {std::uint64_t epoch,workspace,roster,channel,edge,revision;juce::String id,op;juce::var value;bool ack=false;double started=0;};
    std::optional<Pending> pending;
    static bool topology(const juce::String& op){return op=="WIRE_CONNECT"||op=="WIRE_REMOVE"||op=="WIRE_TAP";}
    static juce::String canonicalOp(const juce::String& op){return topology(op)?"APPLY_WIRE_TRANSACTION":op;}
    static const EdgeView* findSend(const MixerProjection& p,std::uint64_t channel,std::uint64_t edge){
        for(const auto& e:p.edges)if(e.id==edge&&e.from==channel&&e.enabled&&!e.primary)return &e;
        return nullptr;
    }
    juce::String status;
    juce::var begin(const MixerProjection& p,std::uint64_t channel,const juce::String& op,juce::var value,double now,std::uint64_t edge=0){
        if(pending)return {};
        auto* c=p.find(channel);if(!c||!p.allows(*c,canonicalOp(op)))return {};
        auto n=finiteNumber(value);
        auto dest=decimalId(value);const auto* send=findSend(p,channel,edge);
        const auto* target=dest?p.find(*dest):nullptr;
        const bool connect=op=="WIRE_CONNECT"&&target&&target->id!=channel&&
            (target->role=="INPUT"||target->role=="GROUP"||target->role=="FX_RETURN")&&
            std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.from==channel&&e.to==target->id;});
        const bool valid=connect||(op=="WIRE_REMOVE"&&send)||
            (op=="WIRE_TAP"&&send&&(value.toString()=="PRE_FADER"||value.toString()=="POST_FADER")&&send->tap!=value.toString())||
            (op=="SET_SEND_ENABLED"&&send&&value.isBool()&&send->sendEnabled!=bool(value))||
            (op=="SET_FADER"&&n&&*n>=-60&&*n<=10)||
            (op=="SET_PAN"&&n&&std::abs(*n)<=1)||
            ((op=="SET_MUTE"||op=="SET_SOLO")&&value.isBool())||
            (op=="SET_INPUT_GAIN"&&c->role=="INPUT"&&c->inputGain&&n&&*n>=-24&&*n<=24)||
            (op=="SET_WIRE_SUM_GAIN"&&c->wireGain&&n&&*n>=-60&&*n<=6)||
            (op=="SET_WIRE_GAIN"&&n&&*n>=-60&&*n<=6&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==edge&&e.from==channel&&e.enabled&&!e.primary;}));
        if(!valid)return {};
        auto request=std::make_unique<juce::DynamicObject>();auto payload=std::make_unique<juce::DynamicObject>();
        auto id="native-mixer-"+juce::Uuid().toDashedString();
        request->setProperty("requestId",id);request->setProperty("deviceEpoch",decimalText(p.epoch));
        request->setProperty("baseGraphRevision",decimalText(p.revision));request->setProperty("baseRosterRevision",decimalText(p.roster));
        request->setProperty("targetChannelId",decimalText(channel));request->setProperty("operation",canonicalOp(op));
        if(topology(op)){
            auto change=std::make_unique<juce::DynamicObject>();change->setProperty("from",decimalText(channel));
            if(connect){change->setProperty("op","CONNECT");change->setProperty("to",value);change->setProperty("tap","POST_FADER");change->setProperty("gainLinear",1.);}
            else{change->setProperty("op",op=="WIRE_REMOVE"?"REMOVE":"SET_TAP");change->setProperty("edgeId",decimalText(edge));if(op=="WIRE_TAP")change->setProperty("tap",value);}
            juce::Array<juce::var> changes;changes.add(juce::var(change.release()));payload->setProperty("changes",juce::var(changes));
        }else if(op=="SET_SEND_ENABLED"){payload->setProperty("edgeId",decimalText(edge));payload->setProperty("enabled",value);}
        else if(op=="SET_WIRE_GAIN"){payload->setProperty("edgeId",decimalText(edge));payload->setProperty("gainLinear",*n<=-60?0.:std::pow(10.,*n/20.));}
        else payload->setProperty(op=="SET_FADER"||op=="SET_INPUT_GAIN"||op=="SET_WIRE_SUM_GAIN"?"valueDb":"value",value);
        request->setProperty("payload",juce::var(payload.release()));
        pending=Pending{p.epoch,p.workspace,p.roster,channel,edge,p.revision,id,op,value,false,now};status="Pending";
        return juce::var(request.release());
    }
    bool acceptAck(const juce::var& a){
        if(!pending||a.getProperty("requestId",{}).toString()!=pending->id)return false;
        const auto e=decimalId(a.getProperty("deviceEpoch",{})),r=decimalId(a.getProperty("graphRevision",{}),true),rr=decimalId(a.getProperty("rosterRevision",{}),true);
        if(a.getProperty("status","").toString()!="ACCEPTED"||!e||!r||!rr||*e!=pending->epoch||(topology(pending->op)?*rr<pending->roster:*rr!=pending->roster)||*r<pending->revision){
            status=a.getProperty("errorCode","Rejected").toString();pending.reset();return true;
        }
        pending->revision=*r;pending->roster=*rr;pending->ack=true;status="Awaiting readback";return true;
    }
    void observe(const MixerProjection& p,double now){
        if(!pending)return;
        auto& q=*pending;
        if(!p.admitted||p.epoch!=q.epoch||p.workspace!=q.workspace||(p.roster!=q.roster&&(!topology(q.op)||q.ack))||!p.find(q.channel)||now-q.started>2500){
            pending.reset();status="Control changed or timed out";return;
        }
        if(!q.ack||p.revision<q.revision||!p.find(q.channel)->known)return;
        const auto& c=*p.find(q.channel);bool ok=false;
        const auto near=[&](double v){auto n=finiteNumber(q.value);return n&&std::abs(v-*n)<=.12;};
        if(q.op=="SET_FADER")ok=near(c.db);
        else if(q.op=="SET_PAN"){auto n=finiteNumber(q.value);ok=n&&std::abs(c.pan-*n)<=.002;}
        else if(q.op=="SET_MUTE")ok=c.mute==bool(q.value);
        else if(q.op=="SET_SOLO")ok=c.solo==bool(q.value);
        else if(q.op=="SET_INPUT_GAIN")ok=c.inputGain&&near(*c.inputGain);
        else if(q.op=="SET_WIRE_SUM_GAIN")ok=c.wireGain&&near(*c.wireGain);
        else if(q.op=="SET_WIRE_GAIN")for(const auto& e:p.edges)if(e.id==q.edge&&e.from==q.channel&&e.enabled&&!e.primary)ok=near(e.gain>0?20*std::log10(e.gain):-60.);
        else if(q.op=="WIRE_CONNECT"){auto to=decimalId(q.value);if(to)for(const auto& e:p.edges)if(e.from==q.channel&&e.to==*to&&e.enabled&&!e.primary&&e.tap=="POST_FADER"&&std::abs(e.gain-1.)<.001)ok=true;}
        else if(q.op=="WIRE_REMOVE")ok=std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==q.edge;});
        else if(q.op=="WIRE_TAP"){auto* e=findSend(p,q.channel,q.edge);ok=e&&e->tap==q.value.toString();}
        else if(q.op=="SET_SEND_ENABLED"){auto* e=findSend(p,q.channel,q.edge);ok=e&&e->sendEnabled==bool(q.value);}
        if(ok){status="Accepted";pending.reset();}
    }
    void invalidate(){pending.reset();status="Unavailable";}
};
}
