// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "CanonicalMixerProjection.h"
#include <map>
namespace armix::native_mixer {
// Only the canonical snapshot determines installed physical endpoints.
// No device calls, no routing graph mutation and no optimistic UI state.
struct PhysicalChoice {
    juce::String label,mode;
    int left=-1,right=-1;
    juce::String deckId{};
    bool operator==(const PhysicalChoice&)const=default;
};
inline juce::var physicalRow(const juce::var& rows,std::uint64_t id,const char* key){
    if(auto* list=rows.getArray())for(const auto& row:*list)
        if(decimalId(row.getProperty(key,{}))==id)return row;
    return {};
}
inline bool physicalPatchAdmitted(const MixerProjection& p,const juce::var& s){
    const auto session=s.getProperty("mixerSession",{}),g=s.getProperty("graph",{}),d=s.getProperty("device",{});
    return p.admitted&&!p.logicalOnly&&p.epoch&&p.revision&&p.roster&&
        session.getProperty("authority",{})==juce::var("CHANNEL_ID")&&
        session.getProperty("deviceEpoch",{})==decimalText(p.epoch)&&
        g.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")&&
        d.getProperty("epoch",{})==decimalText(p.epoch)&&!p.remoteView;
}
// Remote input assignment is a separate scoped capability. General hardware
// admission remains local-only; remote output has its own bus-pair contract.
inline bool remoteInputPatchAdmitted(const MixerProjection& p,const juce::var& s,std::uint64_t id=0){
    if(!p.remoteView||!p.admitted||!p.liveRosterVerified||p.logicalOnly||
       s.getProperty("remoteInputPatch",{})!=juce::var(true))return false;
    const auto d=s.getProperty("device",{});
    if(!d.getProperty("inputEndpoints",{}).isArray()||!d.getProperty("enabledInputs",{}).isArray())return false;
    if(!id)return true;
    const auto* row=p.find(id);const auto it=p.remoteOps.find(id);
    return row&&row->role=="INPUT"&&row->known&&it!=p.remoteOps.end()&&it->second.contains("REMOTE_INPUT_PATCH");
}
inline bool remoteBusPatchAdmitted(const MixerProjection& p,const juce::var& s){
    if(!p.remoteView||!p.admitted||!p.liveRosterVerified||p.logicalOnly||
       s.getProperty("remoteBusPatch",{}).getProperty("admitted",{})!=juce::var(true))return false;
    const auto it=p.remoteOps.find(p.main);
    return it!=p.remoteOps.end()&&it->second.contains("REMOTE_BUS_PATCH");
}
inline bool busPatchAdmitted(const MixerProjection& p,const juce::var& s){
    return physicalPatchAdmitted(p,s)||remoteBusPatchAdmitted(p,s);
}
inline bool inputPatchAdmitted(const MixerProjection& p,const juce::var& s,std::uint64_t id=0){
    return physicalPatchAdmitted(p,s)||remoteInputPatchAdmitted(p,s,id);
}
inline bool hasLogicalOutputReference(const juce::var& s,std::uint64_t id){
    const auto refs=s.getProperty("logicalOutputRegistry",{}).getProperty("references",{});
    if(auto* rows=refs.getArray())for(const auto& x:*rows)if(x.getProperty("channelId",{})==decimalText(id))return true;
    return false;
}
// Expose only an unambiguous accepted EXTERNAL reference. A bus-owned
// reference can block direct assignment but must never appear as a clearable EXT.
inline juce::String logicalExternalPortId(const juce::var& s,std::uint64_t id){
    const auto registry=s.getProperty("logicalOutputRegistry",{});
    const auto refs=registry.getProperty("references",{});
    if(!decimalId(registry.getProperty("revision",{}),true)||
       !registry.getProperty("ports",{}).isArray()||!refs.isArray())return {};
    juce::String port;
    for(const auto& x:*refs.getArray())if(x.getProperty("channelId",{})==decimalText(id)){
        const auto key=x.getProperty("portId",{});
        if(port.isNotEmpty()||x.getProperty("role",{})!=juce::var("EXTERNAL")||!decimalId(key))return {};
        port=key.toString();
    }
    return port;
}
inline std::vector<PhysicalChoice> physicalChoices(const MixerProjection& p,const juce::var& s,
                                                    std::uint64_t id,bool ext){
    const auto* row=p.find(id);
    if(!row||!row->known||!(ext?physicalPatchAdmitted(p,s):inputPatchAdmitted(p,s,id))||
       (ext?(row->role!="INPUT"&&row->role!="GROUP"&&row->role!="FX_RETURN"):row->role!="INPUT"))return {};
    const auto d=s.getProperty("device",{});
    if(ext&&(d.getProperty("backend",{})!=juce::var("ASIO")||hasLogicalOutputReference(s,id)))return {};
    const auto endpoints=d.getProperty(ext?"outputEndpoints":"inputEndpoints",{});
    const auto enabled=d.getProperty(ext?"enabledOutputs":"enabledInputs",{});
    if(!endpoints.isArray()||!enabled.isArray())return {};
    std::map<int,juce::String> pins;
    for(const auto& x:*endpoints.getArray()){
        const auto n=x.getProperty("port",{}),label=x.getProperty("label",{});
        if(n.isInt()&&int(n)>=0&&int(n)<64&&x.getProperty("active",{})==juce::var(true)&&
           enabled.getArray()->contains(n)&&label.isString()&&label.toString().isNotEmpty())pins.emplace(int(n),label.toString());
    }
    std::vector<PhysicalChoice> choices{{"None","NONE",-1,-1}};
    if(ext){
        std::unordered_set<int> reserved;
        for(const auto* key:{"physicalMainOutputs","physicalMonitorOutputs"}){
            const auto values=s.getProperty(key,{});
            if(!values.isArray())return {};
            for(const auto& n:*values.getArray())if(n.isInt())reserved.insert(int(n));
        }
        const auto ports=s.getProperty("logicalOutputRegistry",{}).getProperty("ports",{});
        if(auto* list=ports.getArray())for(const auto& x:*list)
            if(x.getProperty("bound",{})==juce::var(true)&&x.getProperty("playback",{})==d.getProperty("playbackDevice",{})&&
               (x.getProperty("backend",{}).toString().isEmpty()||x.getProperty("backend",{})==d.getProperty("backend",{}))){
                for(const auto* key:{"left","right"})if(x.getProperty(key,{}).isInt())reserved.insert(int(x.getProperty(key,{})));
            }
        for(const auto& [n,label]:pins)if(n%2==0&&pins.count(n+1)&&!reserved.count(n)&&!reserved.count(n+1))
            choices.push_back({"OUT "+juce::String(n+1)+"/"+juce::String(n+2)+" - "+label+" / "+pins.at(n+1),"STEREO",n,n+1});
    }else{
        for(const auto& [n,label]:pins)choices.push_back({"Mono - IN "+juce::String(n+1)+" - "+label,"MONO",n,-1});
        for(const auto& [n,label]:pins)if(pins.count(n+1))
            choices.push_back({"Stereo - IN "+juce::String(n+1)+"/"+juce::String(n+2)+" - "+label+" / "+pins.at(n+1),"STEREO",n,n+1});
    }
    return choices;
}
// Strip IN shares the desktop source picker, not the physical pin matrix.
inline std::vector<PhysicalChoice> mixerInputChoices(const MixerProjection& p,const juce::var& s,std::uint64_t id){
    const auto* row=p.find(id);
    if(!row||!row->known||row->role!="INPUT"||!inputPatchAdmitted(p,s,id))return {};
    auto choices=physicalChoices(p,s,id,false);
    if(p.remoteView)return choices;
    if(choices.empty())choices.push_back({"None","NONE",-1,-1});
    choices.push_back({"Music Player","PLAYER",-1,-1,"1"});
    choices.push_back({"SoundPad","PLAYER",-1,-1,"2"});
    // Availability is a workspace capability, not the current Browser source
    // assignment, visibility, playback state or physical input inventory.
    if(s.getProperty("browserSourceSupported",{})==juce::var(true))
        choices.push_back({"Browser Audio","BROWSER",-1,-1});
    return choices;
}
inline juce::String mixerMainOutLabel(const MixerProjection& p,const juce::var& s){
    if(p.remoteView)return s.getProperty("remoteOutputLabels",{}).getProperty("main","Unavailable").toString();
    const auto name=s.getProperty("device",{}).getProperty("playbackDevice",{}).toString();
    return physicalPatchAdmitted(p,s)&&name.isNotEmpty()?name:juce::String::fromUTF8("Configure audio output\xE2\x80\xA6");
}
inline bool physicalChoiceMatches(const juce::var& s,std::uint64_t id,bool ext,const PhysicalChoice& c,
                                  const juce::String& ticket={}){
    if(ext){
        const auto rows=s.getProperty("externalOutputs",{});
        if(!rows.isArray())return false;
        const auto row=physicalRow(rows,id,"channelId");
        if(c.mode=="NONE")return !row.isObject();
        const auto state=row.getProperty("status",{}).toString();
        return row.getProperty("physicalLeft",{})==juce::var(c.left)&&row.getProperty("physicalRight",{})==juce::var(c.right)&&
            (state=="LIVE"||state=="ASSIGNED_SILENT");
    }
    const auto row=physicalRow(s.getProperty("graph",{}).getProperty("channels",{}),id,"id");
    if(!row.isObject())return false;
    const auto source=row.getProperty("source",{});
    if(!source.isObject())return c.mode=="NONE"&&ticket.isEmpty();
    if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
       source.getProperty("sourceFormat",{})!=c.mode)return false;
    if(c.mode=="PLAYER"){
        if((c.deckId!="1"&&c.deckId!="2")||source.getProperty("playerDeckId",{})!=juce::var(c.deckId))return false;
    }else if(c.mode=="BROWSER"){
        if(decimalId(source.getProperty("sourceId",{}))!=armix::browser::sourceId)return false;
    }else if(c.mode!="NONE"){
        if(source.getProperty("portId",{})!="in:"+juce::String(c.left))return false;
        if(c.mode=="STEREO"&&source.getProperty("portIdRight",{})!="in:"+juce::String(c.right))return false;
    }
    const auto requested=source.getProperty("requestedSwitchTicket",{}).toString();
    const auto applied=source.getProperty("appliedSwitchTicket",{}).toString();
    return (requested.isEmpty()||requested==applied)&&(ticket.isEmpty()||ticket==applied);
}
// Readback only, from the same owner as WebView's MAIN MON field.
inline juce::String mixerMainMonitorLabel(const MixerProjection& p,const juce::var& s){
    if(p.remoteView)return s.getProperty("remoteOutputLabels",{}).getProperty("monitor","Unavailable").toString();
    if(!p.admitted)return "None";
    if(s.getProperty("secondaryOutputRecovering",{})==juce::var(true)){
        const auto name=s.getProperty("secondaryOutputRecoveryName",{}).toString();
        return name.isEmpty()?juce::String("Reconnecting"):name+juce::String::fromUTF8(" · reconnecting");
    }
    if(s.getProperty("secondaryOutputFault",{})==juce::var(true))return "Needs attention";
    if(s.getProperty("secondaryMainReady",{})!=juce::var(true))return "None";
    const auto name=s.getProperty("secondaryMainEndpoint",{}).toString();
    if(name.isEmpty())return "None";
    return s.getProperty("physicalBusSecondaryArmed",{})==juce::var(true)?name:name+juce::String::fromUTF8(" · muted");
}
struct WasapiExtChoice {juce::String id,name;bool speaker=false;bool operator==(const WasapiExtChoice&)const=default;};
inline std::vector<WasapiExtChoice> wasapiExtChoices(const MixerProjection& p,const juce::var& s,std::uint64_t id){
    std::vector<WasapiExtChoice> choices;
    const auto* row=p.find(id);
    if(!row||!row->known||!physicalPatchAdmitted(p,s)||hasLogicalOutputReference(s,id)||
       (row->role!="INPUT"&&row->role!="GROUP"&&row->role!="FX_RETURN"))return choices;
    const auto devices=s.getProperty("extWasapiDevices",{});
    if(const auto* entries=devices.getArray())for(const auto& value:*entries){
        const auto endpoint=value.getProperty("endpointId",{}).toString();
        const auto name=value.getProperty("name",{}).toString();
        if(choices.size()>=128)break;
        if(endpoint.isEmpty()||endpoint.length()>2048||name.isEmpty())continue;
        if(std::none_of(choices.begin(),choices.end(),[&](const auto& x){return x.id==endpoint;}))
            choices.push_back({endpoint,name,value.getProperty("sharesDlms",{})==juce::var(true)});
    }
    return choices;
}
inline juce::var wasapiExtRoute(const juce::var& s,std::uint64_t id){
    return physicalRow(s.getProperty("extWasapiRoutes",{}),id,"channelId");
}
// Standby has a logical graph, not a verified source clock for physical sends.
inline bool extRequiresPlaybackSetup(const MixerProjection& p) noexcept {
    return p.logicalOnly&&!p.admitted;
}
inline juce::String physicalExtLabel(const juce::var& s,std::uint64_t id){
    const auto wasapi=wasapiExtRoute(s,id);
    const auto rows=s.getProperty("externalOutputs",{});
    const auto row=physicalRow(rows,id,"channelId");
    if(!row.isObject()&&logicalExternalPortId(s,id).isNotEmpty())return "Logical EXT";
    if(wasapi.isObject()&&!row.isObject()){
        const auto name=wasapi.getProperty("name",{}).toString();
        const auto state=wasapi.getProperty("state",{}).toString();
        if(state=="active")return name;
        if(state=="pending")return name+juce::String::fromUTF8(" · connecting");
        return name+juce::String::fromUTF8(" · reconnect");
    }
    if(!rows.isArray())return "Unavailable";
    if(!row.isObject())return "None";
    const auto l=row.getProperty("physicalLeft",{}),r=row.getProperty("physicalRight",{});
    if(!l.isInt()||!r.isInt())return "Needs remap";
    auto state=row.getProperty("status",{}).toString();
    if(state=="LIVE"&&s.getProperty("device",{}).getProperty("outputArmed",{})!=juce::var(true))state="MUTED";
    if(state=="ASSIGNED_SILENT")state="SILENT";
    if(state!="LIVE"&&state!="MUTED"&&state!="SILENT"&&state!="PENDING")state="REMAP";
    const bool dlms=row.getProperty("speakerProtected",{})==juce::var(true);
    const auto change=wasapi.getProperty("state",{}).toString();
    return juce::String(int(l)+1)+"/"+juce::String(int(r)+1)+(dlms?" DLMS ":" ")+state+
        (change=="pending"?" (switching)":change=="failed"?" (switch failed)":"");
}
inline juce::String stripExtLabel(const MixerProjection& p,const juce::var& s,std::uint64_t id){
    if(p.remoteView)return s.getProperty("remoteOutputLabels",{}).getProperty("external",{}).getProperty(juce::Identifier(decimalText(id)),"Unavailable").toString();
    if(extRequiresPlaybackSetup(p)){
        const auto retained=wasapiExtRoute(s,id).getProperty("name",{}).toString();
        return retained.isEmpty()?"Connect audio":retained+juce::String(" (waiting)");
    }
    return p.admitted?physicalExtLabel(s,id):juce::String("Unavailable");
}
// Matrix rows are a display projection of the same accepted snapshot, not
// a new routing authority. Physical labels never imply PCM is armed.
struct RoutingMatrixRow {
    std::uint64_t id=0;
    juce::String name,role,input,output,external;
    bool canInput=false,canOutput=false,canExternal=false;
    bool operator==(const RoutingMatrixRow&)const=default;
};
inline std::vector<RoutingMatrixRow> routingMatrixRows(const MixerProjection& p,const juce::var& s,bool ready){
    std::vector<RoutingMatrixRow> rows;
    rows.reserve(p.channels.size());
    const bool admitted=physicalPatchAdmitted(p,s);
    const auto device=s.getProperty("device",{});
    const auto wasapiDevices=s.getProperty("extWasapiDevices",{});
    const bool hasWasapi=wasapiDevices.isArray()&&wasapiDevices.size()>0;
    const auto pinText=[&](const char* key){
        const auto pins=s.getProperty(key,{});
        if(!admitted||!pins.isArray())return juce::String("Unavailable");
        juce::StringArray names;
        for(const auto& pin:*pins.getArray()){
            if(!pin.isInt()||int(pin)<0||int(pin)>=64)return juce::String("Unavailable");
            names.add(juce::String(int(pin)+1));
        }
        return names.isEmpty()?juce::String("None"):names.joinIntoString("/");
    };
    for(const auto& c:p.channels){
        const auto* out=p.find(c.out);
        const bool routed=c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN";
        RoutingMatrixRow row{c.id,c.name,c.role,
            c.role=="INPUT"?(p.logicalOnly?juce::String("Offline"):c.source.isEmpty()?juce::String("None"):c.source):juce::String::fromUTF8("—"),
            out?out->name: routed?juce::String("None"):juce::String::fromUTF8("—"),
            c.role=="MAIN"?pinText("physicalMainOutputs"):c.role=="MONITOR"?pinText("physicalMonitorOutputs"):
                admitted&&routed?physicalExtLabel(s,c.id):juce::String("Unavailable")};
        if(p.remoteView)row.external=c.role=="MAIN"?mixerMainOutLabel(p,s):
            c.role=="MONITOR"?mixerMainMonitorLabel(p,s):stripExtLabel(p,s,c.id);
        row.canInput=ready&&inputPatchAdmitted(p,s,c.id)&&c.known&&c.role=="INPUT"&&device.getProperty("inputEndpoints",{}).isArray()&&device.getProperty("enabledInputs",{}).isArray();
        row.canOutput=ready&&p.allows(c,"APPLY_WIRE_TRANSACTION");
        const bool asio=device.getProperty("backend",{})==juce::var("ASIO");
        const bool logical=hasLogicalOutputReference(s,c.id);
        row.canExternal=ready&&admitted&&c.known&&routed&&
            (logical?(asio&&logicalExternalPortId(s,c.id).isNotEmpty()):
                ((asio&&device.getProperty("outputEndpoints",{}).isArray()&&device.getProperty("enabledOutputs",{}).isArray()&&s.getProperty("physicalMainOutputs",{}).isArray()&&s.getProperty("physicalMonitorOutputs",{}).isArray())||
                 hasWasapi||wasapiExtRoute(s,c.id).isObject()));
        rows.push_back(std::move(row));
    }
    return rows;
}
// Physical bus remap is a distinct canonical fade/recovery transaction.
// Do not treat MAIN/MONITOR as ordinary external channel destinations.
struct BusPair {
    int left=-1,right=-1;
    juce::String leftName,rightName;
    bool operator==(const BusPair&)const=default;
    juce::String label()const{return juce::String(left+1)+"/"+juce::String(right+1)+juce::String::fromUTF8(" · ")+leftName+" + "+rightName;}
};
inline std::map<int,juce::String> verifiedPhysicalPins(const juce::var& s,bool output){
    std::map<int,juce::String> pins;
    const auto d=s.getProperty("device",{}),enabled=d.getProperty(output?"enabledOutputs":"enabledInputs",{}),endpoints=d.getProperty(output?"outputEndpoints":"inputEndpoints",{});
    if(enabled.isArray()&&endpoints.isArray())for(const auto& x:*endpoints.getArray()){
        const auto n=x.getProperty("port",{});const auto label=x.getProperty("label",{}).toString();
        if(n.isInt()&&int(n)>=0&&int(n)<64&&enabled.getArray()->contains(n)&&x.getProperty("active",{})==juce::var(true)&&label.isNotEmpty())pins.emplace(int(n),label);
    }
    return pins;
}
// A spare strip alone is not a setup need. Use committed source intent
// across the entire mixer, not just the visible bank or current signal.
inline std::uint64_t assistantInputSuggestion(const MixerProjection& p,const juce::var& s){
    if(!p.main||!p.liveRosterVerified||!physicalPatchAdmitted(p,s)||
       s.getProperty("driverReadbackStale",false)!=juce::var(false)||
       s.getProperty("primaryCallbackStalled",false)!=juce::var(false))return 0;
    const auto refs=s.getProperty("logicalInputRegistry",{}).getProperty("references",{});
    if(!refs.isVoid()&&(!refs.isArray()||refs.size()>0))return 0;
    const auto rows=s.getProperty("graph",{}).getProperty("channels",{});
    if(!rows.isArray())return 0;
    std::uint64_t candidate=0;
    for(const auto& row:*rows.getArray()){
        if(row.getProperty("role",{})!=juce::var("INPUT"))continue;
        const auto source=row.getProperty("source",{});
        const auto format=source.getProperty("sourceFormat",{}).toString();
        if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
           source.getProperty("requestedSwitchTicket",{})!=source.getProperty("appliedSwitchTicket",{}))
            return 0; // preserve intended or pending hardware assignments
        if(source.isObject()&&format!="NONE"){
            // MONO/STEREO might be an installed or unavailable hardware
            // source. Unfamiliar records likewise cannot prove absence.
            if(format!="BROWSER"&&format!="PLAYER"&&format!="APPLICATION")return 0;
            continue;
        }
        if(!source.isVoid()&&!source.isObject())return 0;
        if(candidate)continue;
        const auto id=decimalId(row.getProperty("id",{}));
        const auto* c=id?p.find(*id):nullptr;
        if(c&&c->known&&c->displayOrdinal==1&&c->out==p.main&&std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
           return e.enabled&&e.primary&&e.from==c->id&&e.to==p.main;
        }))candidate=c->id;
    }
    return candidate&&!verifiedPhysicalPins(s,false).empty()?candidate:0;
}
// Construct only the chosen L/R mapping; do not expand N*(N-1)
// combinations or reuse indices across an unverified device inventory.
inline std::optional<PhysicalChoice> customStereoInputChoice(const MixerProjection& p,const juce::var& s,
                                                            std::uint64_t id,int left,int right){
    const auto* c=p.find(id);
    if(!c||!c->known||c->role!="INPUT"||left==right||!inputPatchAdmitted(p,s,id)||
       s.getProperty("driverReadbackStale",false)!=juce::var(false))return {};
    const auto pins=verifiedPhysicalPins(s,false);
    const auto l=pins.find(left),r=pins.find(right);
    if(l==pins.end()||r==pins.end())return {};
    const auto label="Stereo - IN "+juce::String(left+1)+"/"+juce::String(right+1)+" - "+l->second+" / "+r->second;
    return PhysicalChoice{label,"STEREO",left,right};
}
// Build a read-only NamedPatchStore input from the already published physical
// endpoint projection. No device manager calls or extra snapshot polling.
inline juce::var namedRecallActive(const juce::var& s,bool authorized){
    const auto d=s.getProperty("device",{});
    if(!authorized||s.getProperty("driverReadbackStale",{})!=juce::var(false)||
       !d.isObject()||double(d.getProperty("sampleRate",0))<=0.0)return {};
    auto active=std::make_unique<juce::DynamicObject>();
    for(const auto* key:{"backend","captureDevice","playbackDevice"}){
        const auto v=d.getProperty(key,{});if(!v.isString())return {};active->setProperty(key,v);
    }
    active->setProperty("authorized",true);active->setProperty("open",true);
    for(bool output:{false,true}){
        const auto pins=verifiedPhysicalPins(s,output);
        juce::Array<juce::var> names,enabled;
        for(int i=0;i<64;++i){const auto it=pins.find(i);names.add(it==pins.end()?juce::var(juce::String{}):juce::var(it->second));if(it!=pins.end())enabled.add(i);}
        active->setProperty(output?"outputNames":"inputNames",juce::var(names));
        active->setProperty(output?"enabledOutputs":"enabledInputs",juce::var(enabled));
    }
    active->setProperty("mainOutputs",s.getProperty("physicalMainOutputs",{}));
    active->setProperty("monitorOutputs",s.getProperty("physicalMonitorOutputs",{}));
    return juce::var(active.release());
}
struct NamedRecallChoice {
    juce::String id,name;int revision=0;PhysicalChoice physical;
    bool operator==(const NamedRecallChoice&)const=default;
};
inline std::vector<NamedRecallChoice> namedRecallChoices(const MixerProjection& p,const juce::var& s,
    std::uint64_t channel,bool ext,const juce::var& library){
    std::vector<NamedRecallChoice> result;
    if(s.getProperty("driverReadbackStale",{})!=juce::var(false)||
       library.getProperty("readOnly",{})!=juce::var(false))return result;
    const auto revision=library.getProperty("revision",{}),entries=library.getProperty("entries",{});
    if(!revision.isInt()||int(revision)<0||!entries.isArray())return result;
    const auto device=s.getProperty("device",{});const auto pins=verifiedPhysicalPins(s,ext);
    const auto physical=physicalChoices(p,s,channel,ext);
    for(const auto& e:*entries.getArray()){
        if(e.getProperty("available",{})!=juce::var(true)||e.getProperty("side",{})!=juce::var(ext?"output":"input"))continue;
        bool same=true;for(const auto* k:{"backend","captureDevice","playbackDevice"}){
            const auto v=device.getProperty(k,{});if(!v.isString()||e.getProperty(k,{})!=v)same=false;
        }
        const auto id=e.getProperty("id",{}),name=e.getProperty("name",{}),l=e.getProperty("left",{}),r=e.getProperty("right",{});
        if(!same||!id.isString()||id.toString().isEmpty()||!name.isString()||name.toString().isEmpty()||!l.isInt()||!r.isInt())continue;
        auto matchesPin=[&](int n,const char* key){const auto i=pins.find(n);return i!=pins.end()&&e.getProperty(key,{})==juce::var(i->second);};
        if(!matchesPin(int(l),"leftName")||(int(r)!=-1&&!matchesPin(int(r),"rightName")))continue;
        const auto choice=std::find_if(physical.begin(),physical.end(),[&](const auto& c){return c.mode!="NONE"&&e.getProperty("mode",{})==juce::var(c.mode)&&c.left==int(l)&&c.right==int(r);});
        if(choice!=physical.end())result.push_back({id.toString(),name.toString(),int(revision),*choice});
    }
    return result;
}
inline juce::var busPairReadback(const juce::var& s,bool monitor){return s.getProperty(monitor?"physicalMonitorOutputs":"physicalMainOutputs",{});}
inline std::vector<BusPair> busPairs(const MixerProjection& p,const juce::var& s,bool monitor){
    if(p.remoteView){
        if(!remoteBusPatchAdmitted(p,s)||s.getProperty("physicalBusOutputObserved",{})!=juce::var(true))return {};
        const auto choices=s.getProperty("remoteBusPatch",{}).getProperty(monitor?"monitor":"main",{});
        const auto pins=verifiedPhysicalPins(s,true);
        std::vector<BusPair> result;
        if(choices.isArray())for(const auto& row:*choices.getArray()){
            const auto l=row.getProperty("left",{}),r=row.getProperty("right",{});
            if(l.isInt()&&r.isInt()&&int(l)%2==0&&int(r)==int(l)+1&&pins.count(int(l))&&pins.count(int(r)))
                result.push_back({int(l),int(r),pins.at(int(l)),pins.at(int(r))});
        }
        return result;
    }
    if(!physicalPatchAdmitted(p,s)||s.getProperty("device",{}).getProperty("backend",{})!=juce::var("ASIO")||
        s.getProperty("physicalBusPatchSupported",{})!=juce::var(true)||s.getProperty("physicalBusOutputObserved",{})!=juce::var(true))return {};
    const auto own=busPairReadback(s,monitor),other=busPairReadback(s,!monitor),external=s.getProperty("externalOutputs",{}),registry=s.getProperty("logicalOutputRegistry",{});
    if(!own.isArray()||own.size()!=2||!other.isArray()||!external.isArray()||!registry.getProperty("ports",{}).isArray()||!registry.getProperty("references",{}).isArray())return {};
    const auto pins=verifiedPhysicalPins(s,true);
    const auto l=own[0];const auto r=own[1];
    if(!l.isInt()||!r.isInt()||int(l)==int(r)||!pins.count(int(l))||!pins.count(int(r)))return {};
    for(const auto& ref:*registry.getProperty("references",{}).getArray())
        if(ref.getProperty("role",{})==juce::var(monitor?"MONITOR":"MAIN"))return {};
    std::unordered_set<int> reserved;
    for(const auto& x:*other.getArray())if(x.isInt())reserved.insert(int(x));
    for(const auto& x:*external.getArray())for(const auto* k:{"physicalLeft","physicalRight"})if(x.getProperty(k,{}).isInt())reserved.insert(int(x.getProperty(k,{})));
    const auto d=s.getProperty("device",{});
    for(const auto& x:*registry.getProperty("ports",{}).getArray())
        if(x.getProperty("bound",{})==juce::var(true)&&x.getProperty("playback",{})==d.getProperty("playbackDevice",{})&&
           (x.getProperty("backend",{}).toString().isEmpty()||x.getProperty("backend",{})==d.getProperty("backend",{})))
            for(const auto* k:{"left","right"})if(x.getProperty(k,{}).isInt())reserved.insert(int(x.getProperty(k,{})));
    std::vector<BusPair> choices;
    for(const auto& [n,label]:pins)if(n%2==0&&pins.count(n+1)&&!reserved.count(n)&&!reserved.count(n+1)&&!(n==int(l)&&n+1==int(r)))
        choices.push_back({n,n+1,label,pins.at(n+1)});
    return choices;
}
class PhysicalBusIntent {
public:
    struct Pending{bool monitor;BusPair pair;juce::String request;std::uint64_t epoch,workspace,revision;double started;bool ack=false;};
    std::optional<Pending> pending;juce::String status;
    juce::var begin(const MixerProjection& p,const juce::var& s,bool monitor,const BusPair& pair,const juce::var& previous,double now){
        const auto current=busPairReadback(s,monitor);
        if(pending||!previous.isArray()||previous.size()!=2||!current.isArray()||current.size()!=2||previous[0]!=current[0]||previous[1]!=current[1])return {};
        const auto choices=busPairs(p,s,monitor);
        if(std::find(choices.begin(),choices.end(),pair)==choices.end())return {};
        const auto id="bus-out-"+juce::Uuid().toDashedString();
        auto req=std::make_unique<juce::DynamicObject>();
        req->setProperty("action","routingPhysicalBusOutput");req->setProperty("requestId",id);
        req->setProperty("bus",monitor?"MONITOR":"MAIN");req->setProperty("deviceEpoch",decimalText(p.epoch));req->setProperty("revision",decimalText(p.revision));
        req->setProperty("left",pair.left);req->setProperty("right",pair.right);req->setProperty("leftName",pair.leftName);req->setProperty("rightName",pair.rightName);
        req->setProperty("previousLeft",previous[0]);req->setProperty("previousRight",previous[1]);req->setProperty("confirmed",true);
        pending=Pending{monitor,pair,id,p.epoch,p.workspace,p.revision,now,false};status="Bus remap pending";return juce::var(req.release());
    }
    bool acceptAck(const juce::var& a){
        if(!pending||a.getProperty("requestId",{})!=pending->request)return false;
        if(a.getProperty("ok",{})!=juce::var(true)){pending.reset();status="Bus remap rejected: "+a.getProperty("error",{}).toString();return true;}
        pending->ack=true;status="Bus remap awaiting callback";return true;
    }
    void observe(const MixerProjection& p,const juce::var& s,double now){
        if(!pending)return;
        if(p.epoch!=pending->epoch||p.workspace!=pending->workspace||p.revision!=pending->revision||!busPatchAdmitted(p,s)){
            pending.reset();status="Bus remap lease expired";return;
        }
        const auto pair=busPairReadback(s,pending->monitor);
        if(pending->ack&&s.getProperty("physicalBusOutputObserved",{})==juce::var(true)&&pair.isArray()&&pair.size()==2&&pair[0]==juce::var(pending->pair.left)&&pair[1]==juce::var(pending->pair.right)){
            pending.reset();status="Bus mapping verified";return;
        }
        if(now-pending->started>5000){pending.reset();status="Bus remap timed out; verify Audio I/O";}
    }
    void invalidate(){pending.reset();status.clear();}
};
class PhysicalPatchIntent {
public:
    struct Pending {std::uint64_t epoch,workspace,channel;bool ext;PhysicalChoice choice;juce::String request,ticket;double started;bool ack=false;};
    std::optional<Pending> pending;
    juce::String status;
    juce::var begin(const MixerProjection& p,const juce::var& s,std::uint64_t id,bool ext,
                    const PhysicalChoice& c,double now){
        if(pending)return {};
        const auto choices=ext?physicalChoices(p,s,id,true):mixerInputChoices(p,s,id);
        if(std::find(choices.begin(),choices.end(),c)==choices.end()){
            const auto custom=ext?std::optional<PhysicalChoice>{}:customStereoInputChoice(p,s,id,c.left,c.right);
            if(!custom||*custom!=c)return {};
        }
        const auto req=juce::String(ext?"out-o-":"source-native-")+juce::Uuid().toDashedString();
        auto obj=std::make_unique<juce::DynamicObject>();
        obj->setProperty("action",ext?"routingExternalOutput":"routingNativeSourcePatch");
        obj->setProperty("requestId",req);obj->setProperty("channelId",decimalText(id));
        obj->setProperty("deviceEpoch",decimalText(p.epoch));
        obj->setProperty(ext?"revision":"graphRevision",decimalText(p.revision));
        obj->setProperty("rosterRevision",decimalText(p.roster));
        obj->setProperty("left",c.left);obj->setProperty("right",c.right);
        if(ext)obj->setProperty("confirmed",true);
        else{
            obj->setProperty("mode",c.mode);
            if(c.mode=="PLAYER")obj->setProperty("deckId",c.deckId);
        }
        pending=Pending{p.epoch,p.workspace,id,ext,c,req,{},now,false};status="Physical patch pending";
        return juce::var(obj.release());
    }
    bool acceptAck(const juce::var& a){
        if(!pending||a.getProperty("requestId",{}).toString()!=pending->request)return false;
        if(pending->ack)return true;
        if(a.getProperty("channelId",{})!=decimalText(pending->channel)||a.getProperty("ok",{})!=juce::var(true)){
            status="Physical patch rejected: "+a.getProperty("error",{}).toString();pending.reset();return true;
        }
        pending->ticket=a.getProperty("sourceSwitchTicket",{}).toString();pending->ack=true;
        status="Physical patch awaiting readback";return true;
    }
    void observe(const MixerProjection& p,const juce::var& s,double now){
        if(!pending)return;
        if(!(pending->ext?physicalPatchAdmitted(p,s):inputPatchAdmitted(p,s,pending->channel))||p.epoch!=pending->epoch||p.workspace!=pending->workspace||!p.find(pending->channel)){
            status="Physical patch context changed";pending.reset();return;
        }
        if(pending->ack&&physicalChoiceMatches(s,pending->channel,pending->ext,pending->choice,pending->ticket)){
            status="Physical patch verified";pending.reset();return;
        }
        if(now-pending->started>10000){status="Physical patch readback timeout";pending.reset();}
    }
    void invalidate(){pending.reset();status.clear();}
};
}
