// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteDetailContract.h"
#include "NativeRemotePluginCatalog.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include <functional>
#include <optional>
#include <vector>
#include <span>

namespace armix::remote {
// CONTROL-only, reuses the actual native MixerIntentGate builder, ACK and
// readback logic. One structural owner transaction; the scalar path and local
// mixer remain independently responsive. No generic/native action accepted
// from a helper and no filesystem or processor pointer in the wire format.
class NativeRemoteEditGateway final {
    using Projection=armix::native_mixer::MixerProjection;
    using Gate=armix::native_mixer::MixerIntentGate;
public:
    using Scope=std::function<bool(ChannelId)>;
    using LocalOwns=std::function<bool(std::uint64_t)>;
    using Catalog=std::function<juce::var()>;
    using ParamAvailable=std::function<bool(std::uint64_t,const juce::String&,const juce::String&)>;
    ParamAvailable paramAvailable;
    enum class Result {unknown,pending,accepted,rejected,outcomeUnknown};
    struct Started {juce::var request;Result result=Result::rejected;};
    explicit NativeRemoteEditGateway(Catalog catalog={},LocalOwns owns={}):catalog_(std::move(catalog)),localOwns_(std::move(owns)){}
    void reset(){gate_.invalidate();sequence_=channel_=generation_=0;signature_.clear();result_=Result::unknown;began_=0;}
    bool busy()const noexcept{return result_==Result::pending;}
    Result result(std::uint64_t sequence)const noexcept{return sequence&&sequence==sequence_?result_:Result::unknown;}
    void localChanged(std::uint64_t id){
        if(id==channel_){signature_.clear();if(generation_!=UINT64_MAX)++generation_;}
    }
    bool acceptAck(const juce::var& receipt){
        if(!busy()||!gate_.acceptAck(receipt))return false;
        if(!gate_.pending)result_=Result::rejected;
        return true;
    }
    void service(const std::optional<Projection>& p,double now){
        if(!busy())return;
        if(p)gate_.observe(*p,now);
        if(!gate_.pending){
            result_=gate_.status=="Accepted"?Result::accepted:Result::outcomeUnknown;
        }else if(now-began_>16000.){
            gate_.invalidate();result_=Result::outcomeUnknown;
        }
    }
    static std::string_view name(Result r)noexcept{
        switch(r){case Result::pending:return "PENDING";case Result::accepted:return "ACCEPTED";
        case Result::rejected:return "REJECTED";case Result::outcomeUnknown:return "OUTCOME_UNKNOWN";
        default:return "UNKNOWN";}
    }
    std::optional<juce::var> state(const Projection& p,std::uint64_t channel,std::uint64_t page,const Scope& scope){
        const auto* c=p.find(channel);
        if(!admitted(p,c,scope)||page>32)return {};
        const auto fence=observeFence(p,*c);
        if(!fence)return {};
        const auto inventory=NativeRemotePluginCatalog::read(catalog_?catalog_():juce::var{});
        const auto catalog=readCatalog(inventory);
        juce::var packet(new juce::DynamicObject());auto& d=*packet.getDynamicObject();
        d.setProperty("schema","arsonlink.detail.v1");d.setProperty("channel",id(channel));
        d.setProperty("page",id(page));d.setProperty("name",label(c->name,48));d.setProperty("role",c->role);
        d.setProperty("workspace",id(p.workspace));d.setProperty("device",id(p.epoch));
        d.setProperty("graph",id(p.revision));d.setProperty("roster",id(p.roster));d.setProperty("fence",id(fence));
        d.setProperty("live",true);
        const bool local=owned(channel),rack=p.allows(*c,"FX_RACK_POWER")&&!local;
        const bool route=p.allows(*c,"APPLY_WIRE_TRANSACTION")&&!local;
        if(c->rackBypassed)d.setProperty("rackBypassed",*c->rackBypassed);
        d.setProperty("canRackPower",rack);
        d.setProperty("canAddFx",p.allows(*c,"LOAD_INSERT")&&!local&&c->effects.size()<8&&!catalog.empty());
        d.setProperty("canRoutePrimary",route&&c->role!="MAIN");
        d.setProperty("canAddSend",route&&c->role!="MAIN");
        juce::Array<juce::var> fx,edges,targets,choices;
        if(!page){
            for(std::size_t i=0;i<c->effects.size();++i){
                const auto& f=c->effects[i];DetailToken<128> token;const bool valid=token.assign(f.instance.toStdString())&&!token.view().empty();
                juce::var row(new juce::DynamicObject());auto& x=*row.getDynamicObject();
                x.setProperty("slot",int(i));x.setProperty("instance",valid?f.instance:juce::String{});
                const auto wireCatalog=NativeRemotePluginCatalog::wireId(f.catalog);
                x.setProperty("name",NativeRemotePluginCatalog::label(f.name,"FX",48));
                x.setProperty("catalog",wireCatalog);
                // External inserts can be loaded/reordered/bypassed/removed,
                // but only an actual admitted native parameter adapter may
                // advertise their editor. Never pass an opaque ID as a path.
                x.setProperty("canParams",valid&&!wireCatalog.startsWith("host-vst3:")&&paramAvailable&&paramAvailable(channel,f.instance,f.catalog));
                if(f.bypassed)x.setProperty("bypassed",*f.bypassed);
                x.setProperty("canPower",valid&&f.bypassed.has_value()&&p.allows(*c,"FX_SLOT_POWER")&&!local);
                x.setProperty("canRemove",valid&&p.allows(*c,"REMOVE_INSERT")&&!local);
                x.setProperty("canMove",valid&&p.allows(*c,"MOVE_INSERT")&&!local&&c->effects.size()>1);
                fx.add(row);
            }
            for(const auto& e:p.edges)if(e.from==channel&&e.enabled&&scope(ChannelId{e.to})){
                if(edges.size()>=64)return {}; // bounded actual accepted per-channel send inventory
                juce::var row(new juce::DynamicObject());auto& x=*row.getDynamicObject();
                const auto* target=p.find(e.to);if(!target)continue;
                x.setProperty("id",id(e.id));x.setProperty("to",id(e.to));x.setProperty("target",label(target->name,48));
                x.setProperty("tap",e.tap);x.setProperty("gainDb",e.gain>0?std::clamp(20.*std::log10(e.gain),-60.,12.):-60.);
                x.setProperty("primary",e.primary);x.setProperty("enabled",e.primary||e.sendEnabled);
                x.setProperty("canRemove",!e.primary&&route);x.setProperty("canTap",!e.primary&&route);
                x.setProperty("canGain",!e.primary&&p.allows(*c,"SET_WIRE_GAIN")&&!local);
                x.setProperty("canEnable",!e.primary&&p.allows(*c,"SET_SEND_ENABLED")&&!local);
                edges.add(row);
            }
        }
        std::size_t targetCount=0;
        for(const auto& target:p.channels){
            if(target.id==channel||target.role=="MONITOR"||!scope(ChannelId{target.id}))continue;
            const bool primary=route&&target.id!=c->out;
            const bool send=route&&(target.role=="GROUP"||target.role=="FX_RETURN")&&
                std::none_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.from==channel&&e.to==target.id;});
            if(!primary&&!send)continue;
            const auto index=targetCount++;
            if(!page||index/32!=page-1)continue;
            juce::var row(new juce::DynamicObject());auto& x=*row.getDynamicObject();
            x.setProperty("id",id(target.id));x.setProperty("name",label(target.name,48));x.setProperty("role",target.role);
            x.setProperty("canPrimary",primary);x.setProperty("canSend",send);targets.add(row);
        }
        if(page)for(std::size_t i=0;i<catalog.size();++i)if(i/16==page-1){
            juce::var row(new juce::DynamicObject());auto& x=*row.getDynamicObject();
            x.setProperty("id",catalog[i].first);x.setProperty("name",catalog[i].second);choices.add(row);
        }
        d.setProperty("fx",juce::var(fx));d.setProperty("edges",juce::var(edges));
        d.setProperty("targets",juce::var(targets));d.setProperty("catalog",juce::var(choices));
        d.setProperty("more",targetCount>page*32||catalog.size()>page*16);
        return packet;
    }
    Started begin(const Projection& p,const DetailIntent& q,const Scope& scope,double now){
        if(!validDetail(q)||busy())return {};
        const auto* c=p.find(q.channel);
        if(!admitted(p,c,scope)||q.observed!=Revision{p.workspace,p.epoch,p.revision,p.roster}||
           q.fence!=observeFence(p,*c)||owned(q.channel))return {};
        juce::String op;juce::var value;std::uint64_t target=q.edge;
        const auto token=juce::String::fromUTF8(q.instance.data.data(),q.instance.size);
        const auto catalogId=juce::String::fromUTF8(q.catalog.data.data(),q.catalog.size);
        const auto validSlot=[&]{return q.slot<c->effects.size()&&c->effects[q.slot].instance==token;};
        switch(q.kind){
            case DetailKind::rackPower:op="FX_RACK_POWER";value=juce::var(!q.enabled);break;
            case DetailKind::slotPower:
                if(!validSlot())return {};
                op="FX_SLOT_POWER";target=q.slot;value=juce::var(!q.enabled);break;
            case DetailKind::addFx:{
                const auto hostId=NativeRemotePluginCatalog::resolve(NativeRemotePluginCatalog::read(catalog_?catalog_():juce::var{}),catalogId);
                if(q.slot!=c->effects.size()||hostId.isEmpty())return {};
                // This request remains CONTROL-local. The actual mixer gate
                // sees the canonical host key and settles on host readback.
                op="LOAD_INSERT";target=q.slot;value=juce::var(hostId);break;
            }
            case DetailKind::removeFx:
                if(!validSlot())return {};
                op="REMOVE_INSERT";target=q.slot;value=juce::var(token);break;
            case DetailKind::moveFx:{
                if(!validSlot()||q.toSlot>=c->effects.size())return {};
                op="MOVE_INSERT";target=q.slot;value=juce::var(new juce::DynamicObject());
                auto& v=*value.getDynamicObject();v.setProperty("instanceId",token);
                v.setProperty("toChannelId",id(q.channel));v.setProperty("toSlot",int(q.toSlot));break;
            }
            case DetailKind::routePrimary:case DetailKind::addSend:
                if(!scope(ChannelId{q.destination})||owned(q.destination))return {};
                op=q.kind==DetailKind::routePrimary?"WIRE_ROUTE_ONLY":"WIRE_CONNECT_SILENT";value=juce::var(id(q.destination));break;
            case DetailKind::removeSend:case DetailKind::sendTap:case DetailKind::sendGain:case DetailKind::sendEnabled:{
                const auto* edge=Gate::findSend(p,q.channel,q.edge);
                if(!edge||!scope(ChannelId{edge->to})||owned(edge->to))return {};
                if(q.kind==DetailKind::removeSend)op="WIRE_REMOVE";
                else if(q.kind==DetailKind::sendTap){op="WIRE_TAP";value=juce::var(q.pre?"PRE_FADER":"POST_FADER");}
                else if(q.kind==DetailKind::sendGain){op="SET_WIRE_GAIN";value=juce::var(q.gainDb);}
                else{op="SET_SEND_ENABLED";value=juce::var(q.enabled);}
                break;
            }
        }
        auto request=gate_.begin(p,q.channel,op,value,now,target,false);
        if(!request.isObject())return {};
        sequence_=q.sequence;began_=now;result_=Result::pending;
        return {request,Result::pending};
    }
private:
    using CatalogRows=std::vector<std::pair<juce::String,juce::String>>;
    static juce::String id(std::uint64_t x){return armix::native_mixer::decimalText(x);}
    static juce::String label(juce::String x,int n){return x.replaceCharacters("\r\n\t","   ").substring(0,n);}
    bool owned(std::uint64_t id)const{return localOwns_&&localOwns_(id);}
    static bool admitted(const Projection& p,const armix::native_mixer::ChannelView* c,const Scope& scope){
        return p.admitted&&p.liveRosterVerified&&!p.logicalOnly&&c&&c->known&&scope&&scope(ChannelId{c->id});
    }
    static CatalogRows readCatalog(const NativeRemotePluginCatalog::Inventory& inventory){
        CatalogRows rows;
        for(const auto& row:inventory.rows)if(row.builtin||!inventory.scanning)
            rows.emplace_back(row.wire,row.name.substring(0,48));
        return rows;
    }
    std::uint64_t observeFence(const Projection& p,const armix::native_mixer::ChannelView& c){
        juce::Array<juce::var> values{juce::var(id(c.id)),juce::var(id(p.workspace)),juce::var(id(p.epoch)),
            juce::var(id(p.revision)),juce::var(id(p.roster)),juce::var(id(c.out)),juce::var(owned(c.id))};
        values.add(c.rackBypassed?juce::var(*c.rackBypassed):juce::var{});
        for(const auto& f:c.effects){
            values.add(juce::var(f.instance));values.add(juce::var(f.catalog));values.add(f.bypassed?juce::var(*f.bypassed):juce::var{});
        }
        for(const auto& e:p.edges)if(e.from==c.id&&e.enabled){
            values.add(juce::var(id(e.id)));values.add(juce::var(id(e.to)));values.add(juce::var(e.primary));
            values.add(juce::var(e.tap));values.add(juce::var(e.gain));values.add(juce::var(e.sendEnabled));
        }
        const auto signature=juce::JSON::toString(juce::var(values),true);
        if(channel_!=c.id||signature_!=signature){
            if(generation_==UINT64_MAX)return 0;
            ++generation_;channel_=c.id;signature_=signature;
        }
        return generation_;
    }
    Catalog catalog_;LocalOwns localOwns_;Gate gate_;
    std::uint64_t sequence_=0,channel_=0,generation_=0;juce::String signature_;
    double began_=0.;Result result_=Result::unknown;
};
} // namespace armix::remote
