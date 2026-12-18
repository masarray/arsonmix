// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePhysicalPatch.h"
namespace armix::native_mixer {
inline juce::var logicalRegistry(const juce::var& s,bool output){
    return s.getProperty(output?"logicalOutputRegistry":"logicalInputRegistry",{});
}
inline bool logicalReady(const MixerProjection& p,const juce::var& s,bool output){
    const auto d=logicalRegistry(s,output);
    return physicalPatchAdmitted(p,s)&&(!output||s.getProperty("device",{}).getProperty("backend",{})==juce::var("ASIO"))&&
        decimalId(d.getProperty("revision",{}),true).has_value()&&d.getProperty("ports",{}).isArray()&&d.getProperty("references",{}).isArray();
}
inline bool logicalMuted(const juce::var& s){
    return s.getProperty("operatorOutputMuted",{})==juce::var(true)&&
        s.getProperty("device",{}).getProperty("outputArmed",{})==juce::var(false)&&
        s.getProperty("physicalBusSecondaryArmed",{})==juce::var(false);
}
struct LogicalIoDraft {
    bool output=false,confirmed=false;
    juce::String operation,name,format,port,channel;
    int left=-1,right=-1;
    juce::String leftName,rightName;
};
inline juce::var logicalPort(const juce::var& registry,const juce::String& id){
    for(const auto& p:*registry.getProperty("ports",{}).getArray())if(p.getProperty("id",{})==id)return p;
    return {};
}
inline bool logicalEditAllowed(const MixerProjection& p,const juce::var& s,const LogicalIoDraft& q){
    if(!logicalReady(p,s,q.output))return false;
    const auto data=logicalRegistry(s,q.output);
    const auto port=logicalPort(data,q.port);
    const auto refs=data.getProperty("references",{});
    bool used=false,busUsed=false,assigned=false,external=false;
    for(const auto& x:*refs.getArray()){
        if(x.getProperty("portId",{})==q.port){used=true;busUsed|=x.getProperty("role",{})!=juce::var("EXTERNAL");}
        if(x.getProperty("channelId",{})==q.channel){assigned=true;external|=x.getProperty("role",{})==juce::var("EXTERNAL");}
    }
    const auto op=q.operation;
    if(q.output&&!logicalMuted(s)&&!(op=="CLEAR"&&external))return false;
    if(q.output&&(op=="BIND"||op=="UNBIND"||op=="ASSIGN"||op=="CLEAR")&&!q.confirmed)return false;
    if(!q.output&&(op=="BIND"||op=="UNBIND")&&used&&!q.confirmed)return false;
    if(op=="ADD"||op=="RENAME"){
        if(q.name.trim()!=q.name||q.name.isEmpty()||q.name.length()>48)return false;
        if(op=="ADD")return !port.isObject()&&(q.output?q.format=="STEREO":q.format=="MONO"||q.format=="STEREO");
        return port.isObject()&&port.getProperty("name",{})!=q.name;
    }
    if(op=="REMOVE")return port.isObject()&&!used;
    if(op=="UNBIND")return port.isObject()&&port.getProperty("bound",{})==juce::var(true)&&(!q.output||!busUsed);
    if(op=="ASSIGN"||op=="CLEAR"){
        const auto id=decimalId(juce::var(q.channel));const auto* c=id?p.find(*id):nullptr;
        if(!c||!c->known||(!q.output&&c->role!="INPUT"))return false;
        return op=="CLEAR"?assigned:port.isObject();
    }
    if(op!="BIND"||!port.isObject())return false;
    const auto d=s.getProperty("device",{}),pins=d.getProperty(q.output?"outputEndpoints":"inputEndpoints",{}),enabled=d.getProperty(q.output?"enabledOutputs":"enabledInputs",{});
    if(!pins.isArray()||!enabled.isArray())return false;
    const auto verified=[&](int n,const juce::String& label){
        if(n<0||n>=64||label.isEmpty()||!enabled.getArray()->contains(juce::var(n)))return false;
        for(const auto& x:*pins.getArray())if(x.getProperty("port",{})==juce::var(n)&&x.getProperty("active",{})==juce::var(true)&&x.getProperty("label",{})==label)return true;
        return false;
    };
    if(!verified(q.left,q.leftName))return false;
    if(!q.output&&port.getProperty("format",{})==juce::var("MONO"))return q.right==-1&&q.rightName.isEmpty();
    return (q.output?q.left%2==0&&q.right==q.left+1:q.left!=q.right)&&verified(q.right,q.rightName);
}
class LogicalIoIntent {
public:
    struct Pending{LogicalIoDraft draft;juce::String request;std::uint64_t epoch,workspace,revision,graph=0;std::unordered_set<std::uint64_t> before;double started;bool ack=false;};
    std::optional<Pending> pending;
    juce::String status;
    juce::var begin(const MixerProjection& p,const juce::var& s,const LogicalIoDraft& q,double now){
        if(pending||!logicalEditAllowed(p,s,q))return {};
        const auto registry=logicalRegistry(s,q.output);
        auto rev=decimalId(registry.getProperty("revision",{}),true);
        if(!rev||*rev==UINT64_MAX)return {};
        auto id="logical-io-"+juce::Uuid().toDashedString();
        Pending next{q,id,p.epoch,p.workspace,*rev,0,{},now,false};
        for(const auto& x:*registry.getProperty("ports",{}).getArray())if(auto n=decimalId(x.getProperty("id",{})))next.before.insert(*n);
        auto req=std::make_unique<juce::DynamicObject>();
        req->setProperty("action",q.output?"routingLogicalOutputEdit":"routingLogicalInputEdit");
        req->setProperty("requestId",id);req->setProperty("operation",q.operation);
        req->setProperty("deviceEpoch",decimalText(p.epoch));req->setProperty("graphRevision",decimalText(p.revision));
        req->setProperty("rosterRevision",decimalText(p.roster));req->setProperty("logicalRevision",decimalText(*rev));
        req->setProperty("portId",q.port);req->setProperty("channelId",q.channel);req->setProperty("name",q.name);
        req->setProperty("format",q.format);req->setProperty("left",q.left);req->setProperty("right",q.right);
        req->setProperty("leftName",q.leftName);req->setProperty("rightName",q.rightName);req->setProperty("confirmed",q.confirmed);
        pending=std::move(next);status="Logical I/O pending";return juce::var(req.release());
    }
    bool acceptAck(const juce::var& a){
        if(!pending||a.getProperty("requestId",{})!=pending->request)return false;
        if(pending->ack)return true;
        auto rev=decimalId(a.getProperty("logicalRevision",{}),true),graph=decimalId(a.getProperty("graphRevision",{}),true);
        if(a.getProperty("ok",{})!=juce::var(true)||!rev||*rev!=pending->revision+1||!graph){
            status="Logical I/O rejected: "+a.getProperty("error",{}).toString();pending.reset();return true;
        }
        pending->graph=*graph;pending->ack=true;status="Awaiting logical readback";return true;
    }
    void observe(const MixerProjection& p,const juce::var& s,double now){
        if(!pending)return;
        const auto& q=pending->draft;
        if(p.epoch!=pending->epoch||p.workspace!=pending->workspace||!logicalReady(p,s,q.output)){
            pending.reset();status="Logical I/O context changed";return;
        }
        if(now-pending->started>8000){pending.reset();status="Logical I/O timed out; verify routing";return;}
        if(!pending->ack)return;
        auto data=logicalRegistry(s,q.output);
        if(data.getProperty("revision",{})!=decimalText(pending->revision+1)||p.revision!=pending->graph)return;
        auto port=logicalPort(data,q.port);const auto op=q.operation;
        bool proved=false;
        if(op=="ADD"){
            int count=0;for(const auto& x:*data.getProperty("ports",{}).getArray()){
                const auto id=decimalId(x.getProperty("id",{}));
                if(id&&!pending->before.count(*id)&&x.getProperty("name",{})==q.name&&x.getProperty("format",{})==q.format)++count;
            }proved=count==1;
        }else if(op=="RENAME")proved=port.isObject()&&port.getProperty("name",{})==q.name;
        else if(op=="REMOVE")proved=!port.isObject();
        else if(op=="UNBIND")proved=port.isObject()&&port.getProperty("bound",{})==juce::var(false);
        else if(op=="BIND")proved=port.getProperty("bound",{})==juce::var(true)&&port.getProperty("left",{})==juce::var(q.left)&&port.getProperty("right",{})==juce::var(q.right)&&port.getProperty("leftName",{})==q.leftName&&port.getProperty("rightName",{})==q.rightName;
        else if(op=="ASSIGN"||op=="CLEAR"){
            bool found=false,match=false;for(const auto& x:*data.getProperty("references",{}).getArray())if(x.getProperty("channelId",{})==q.channel){found=true;match|=x.getProperty("portId",{})==q.port;}
            proved=op=="ASSIGN"?match:!found;
        }
        if(proved){pending.reset();status="Logical I/O verified";}
    }
    void invalidate(){pending.reset();status.clear();}
};
}
