// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include "../../engine/midi/MidiMappingTransaction.h"
#include <map>
#include <set>
#include <charconv>
namespace armix::midi {
struct DeviceIdentity {
    juce::String name,identifier;
    // Only a Windows device interface path can authorize automatic reopen.
    // Fallback human-readable names require explicit Enable, never guessing.
    bool stable()const noexcept{return identifier.startsWith("winmm-interface:");}
};
inline bool sameDevice(const DeviceIdentity& a,const DeviceIdentity& b){
    return a.identifier==b.identifier&&a.name==b.name;
}
inline juce::String token(uint64_t n){return juce::String(std::to_string(n));}
inline std::optional<uint64_t> parseToken(const juce::var& v){
    if(!v.isString())return {};
    const auto s=v.toString().toStdString();
    if(s.empty()||s.size()>20||(s.size()>1&&s[0]=='0'))return {};
    uint64_t n=0;auto p=std::from_chars(s.data(),s.data()+s.size(),n);
    if(p.ec!=std::errc{}||p.ptr!=s.data()+s.size())return {};
    return n;
}
inline juce::var object(){return juce::var(new juce::DynamicObject());}
inline void put(juce::var& o,const char* k,const juce::var& v){o.getDynamicObject()->setProperty(k,v);}
inline uint64_t deviceBinding(const DeviceIdentity& d){
    // Persist exact identifier AND name in addition to this compact key.
    // Hash is an index, never evidence of identity or permission to reconnect.
    uint64_t h=14695981039346656037ULL;
    for(const auto& s:{d.identifier,d.name}){
        for(unsigned char c:s.toStdString()){h^=c;h*=1099511628211ULL;}
        h^=0xff;h*=1099511628211ULL;
    }
    return h;
}
inline bool validDevice(const DeviceIdentity& d){
    return d.identifier.isNotEmpty()&&d.name.isNotEmpty()&&d.identifier.length()<=2048&&d.name.length()<=512;
}
using Identities=std::map<uint64_t,DeviceIdentity>;
inline bool sessionUuid(const juce::String& s){
    const auto x=s.toStdString();if(x.size()!=36)return false;
    for(size_t i=0;i<x.size();++i){
        const char c=x[i];
        if(i==8||i==13||i==18||i==23){if(c!='-')return false;}
        else if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return false;
    }return true;
}
// Single strict codec shared by local mappings, portable .smix and profiles.
inline std::optional<Response> readResponse(const juce::var& row,Response defaults={}){
    const auto lo=row.getProperty("low",{}),hi=row.getProperty("high",{}),inv=row.getProperty("inverted",{});
    if((!lo.isVoid()&&!lo.isInt())||(!hi.isVoid()&&!hi.isInt())||(!inv.isVoid()&&!inv.isBool()))return {};
    Response r{lo.isVoid()?defaults.low:int(lo),hi.isVoid()?defaults.high:int(hi),inv.isVoid()?defaults.inverted:bool(inv)};
    return valid(r)?std::optional<Response>{r}:std::nullopt;
}
inline void putResponse(juce::var& row,Response r){
    if(r!=Response{}){put(row,"low",r.low);put(row,"high",r.high);put(row,"inverted",r.inverted);}
}
struct StoreJob {
    juce::File home;juce::String uuid;uint64_t session=0;
    std::optional<MappingTicket> ticket;Registry rows;Identities identities;juce::var seed{};
};
struct StoreReply {
    juce::String uuid;uint64_t session=0,revision=0;
    std::optional<MappingTicket> ticket;Registry rows;Identities identities;bool ok=false,autoReconnect=true;
};
struct MappingStore {
    static constexpr int64_t maxBytes=2*1024*1024;
    StoreReply failed(const StoreJob& j){StoreReply r;r.uuid=j.uuid;r.session=j.session;r.ticket=j.ticket;return r;}
    static juce::var encode(const StoreJob& j,uint64_t revision,bool autoReconnect=true){
        auto out=object();put(out,"schema","arsonmix.midi-local-session.v1");put(out,"session",j.uuid);put(out,"revision",token(revision));
        if(!autoReconnect)put(out,"autoReconnect",false);
        juce::Array<juce::var> rows;
        for(const auto& m:j.rows.entries()){
            const auto d=j.identities.find(m.source.binding);if(d==j.identities.end()||!validDevice(d->second)||deviceBinding(d->second)!=m.source.binding)return {};
            auto r=object();put(r,"id",token(m.id));put(r,"channel",token(m.target.channel));put(r,"parameter",int(m.target.param));if(m.target.insert)put(r,"insert",token(m.target.insert));if(m.target.banked)put(r,"banked",true);if(m.target.selected)put(r,"selectedScope",true);if(m.target.focused)put(r,"focusedScope",true);if(m.target.edge){put(r,"edge",token(m.target.edge));put(r,"destination",token(m.target.destination));}
            put(r,"binding",token(m.source.binding));put(r,"port",d->second.identifier);put(r,"name",d->second.name);
            if(m.mode!=Mode::pickup)put(r,"mode",int(m.mode));
            putResponse(r,m.response);if(m.target.actionId)put(r,"actionId",token(m.target.actionId));if(m.target.param==Param::showRecall)put(r,"showId",juce::String(m.target.show.data()));
            if(fxParameter(m.target.param)){put(r,"paramId",juce::String(m.target.fx.parameter.data()));put(r,"catalogId",juce::String(m.target.fx.catalog.data()));}
            put(r,"family",int(m.source.family));put(r,"midiChannel",int(m.source.channel));put(r,"number",int(m.source.number));rows.add(r);
        }put(out,"rows",juce::var(rows));return out;
    }
    static bool decode(const juce::var& doc,const StoreJob& j,StoreReply& r){
        if(doc.getProperty("schema",{}).toString()!="arsonmix.midi-local-session.v1"||doc.getProperty("session",{}).toString()!=j.uuid)return false;
        const auto autoOpen=doc.getProperty("autoReconnect",{});
        if(!autoOpen.isVoid()&&!autoOpen.isBool())return false;
        r.autoReconnect=autoOpen.isVoid()||bool(autoOpen);
        const auto rev=parseToken(doc.getProperty("revision",{}));
        const auto raw=doc.getProperty("rows",{});const auto* rows=raw.getArray();
        if(!rev||!rows||rows->size()>2048)return false;
        Registry next;Identities identities;std::set<uint64_t> ids;
        for(const auto& row:*rows){
            const auto id=parseToken(row.getProperty("id",{})),ch=parseToken(row.getProperty("channel",{})),b=parseToken(row.getProperty("binding",{}));
            const auto param=row.getProperty("parameter",{}),family=row.getProperty("family",{}),mc=row.getProperty("midiChannel",{}),number=row.getProperty("number",{});
            if(!id||!ch||!b||!*id||!*ch||!*b||!ids.insert(*id).second||!param.isInt()||!family.isInt()||!mc.isInt()||!number.isInt())return false;
            const int p=int(param),f=int(family),c=int(mc),n=int(number);
            if(p<0||p>int(Param::showRecall)||f<0||f>int(Family::pitchBend)||c<0||c>15||n<0||n>127)return false;
            if(!row.getProperty("name",{}).isString()||!row.getProperty("port",{}).isString())return false;
            DeviceIdentity d{row.getProperty("name",{}).toString(),row.getProperty("port",{}).toString()};
            if(!validDevice(d)||deviceBinding(d)!=*b)return false;
            const auto [it,added]=identities.emplace(*b,d);if(!added&&!sameDevice(it->second,d))return false;
            const auto rawInsert=row.getProperty("insert",{});const auto insert=rawInsert.isVoid()?std::optional<uint64_t>{0}:parseToken(rawInsert);
            if(!insert)return false;
            const auto banked=row.getProperty("banked",{}),selected=row.getProperty("selectedScope",{}),focused=row.getProperty("focusedScope",{});if((!banked.isVoid()&&!banked.isBool())||(!selected.isVoid()&&!selected.isBool())||(!focused.isVoid()&&!focused.isBool()))return false;
            const auto rawMode=row.getProperty("mode",{});
            if(!rawMode.isVoid()&&(!rawMode.isInt()||int(rawMode)<0||int(rawMode)>int(Mode::cc14)))return false;
            const auto mode=rawMode.isVoid()?Mode::pickup:static_cast<Mode>(int(rawMode));
            const auto readOptional=[&](const char* key){const auto v=row.getProperty(key,{});return v.isVoid()?std::optional<uint64_t>{0}:parseToken(v);};
            const auto edge=readOptional("edge"),dest=readOptional("destination"),action=readOptional("actionId");if(!action)return false;const auto response=readResponse(row);if(!edge||!dest||!response)return false;
            FxIdentity fx;const auto parameterId=row.getProperty("paramId",{}),catalogId=row.getProperty("catalogId",{});
            if(fxParameter(static_cast<Param>(p))){
                if(!parameterId.isString()||!catalogId.isString()||!FxIdentity::assign(fx.parameter,parameterId.toString().toStdString())||!FxIdentity::assign(fx.catalog,catalogId.toString().toStdString()))return false;
            }else if(!parameterId.isVoid()||!catalogId.isVoid())return false;
            ShowIdentity show{};const auto showId=row.getProperty("showId",{});
            if(static_cast<Param>(p)==Param::showRecall){
                if(!showId.isString()||!FxIdentity::assign(show,showId.toString().toStdString())||!validShowIdentity(show))return false;
            }else if(!showId.isVoid())return false;
            if(next.upsert({*id,{*b,static_cast<uint8_t>(c),static_cast<uint8_t>(n),static_cast<Family>(f)},
                             {j.session,*ch,static_cast<Param>(p),*insert,!banked.isVoid()&&bool(banked),*edge,*dest,fx,*action,show,!selected.isVoid()&&bool(selected),!focused.isVoid()&&bool(focused)},mode,*response})!=Edit::ok)return false;
        }
        r.rows=std::move(next);r.identities=std::move(identities);r.revision=*rev;return true;
    }
    static bool validatePortable(const juce::var& data,const juce::String& uuid){
        if(!sessionUuid(uuid)||!data.isObject()||juce::JSON::toString(data,false).getNumBytesAsUTF8()>maxBytes)return false;
        StoreReply r;return decode(data,StoreJob{{},uuid,1,{},Registry{},Identities{}},r);
    }
    static bool writeVerified(const juce::File& file,const juce::var& out){
        if(!out.isObject())return false;
        const auto content=juce::JSON::toString(out,false);
        if(content.getNumBytesAsUTF8()>maxBytes||file.getParentDirectory().createDirectory().failed())return false;
        juce::TemporaryFile tmp(file);
        return tmp.getFile().replaceWithText(content)&&tmp.getFile().loadFileAsString()==content&&
            tmp.overwriteTargetFileWithTemporary();
    }
    // Worker-only export of last durable local mapping, never pending Learn.
    static bool portableSnapshot(const juce::File& home,const juce::String& uuid,juce::var& out){
        if(!sessionUuid(uuid))return false;
        const auto file=home.getChildFile("midi-local-sessions").getChildFile(uuid+".json");
        if(!file.exists())return true; // retain already validated embedded data
        StoreReply r;StoreJob j{home,uuid,1,{},Registry{},Identities{}};
        if(!file.existsAsFile()||file.getSize()<1||file.getSize()>maxBytes||
            !decode(juce::JSON::parse(file.loadFileAsString()),j,r))return false;
        j.rows=std::move(r.rows);j.identities=std::move(r.identities);
        out=encode(j,r.revision,false);return out.isObject();
    }
    StoreReply execute(const StoreJob& j){
        auto r=failed(j);if(!j.session||!sessionUuid(j.uuid))return r;
        const auto file=j.home.getChildFile("midi-local-sessions").getChildFile(j.uuid+".json");
        if(file.exists()){
            if(!file.existsAsFile()||file.getSize()<1||file.getSize()>maxBytes||!decode(juce::JSON::parse(file.loadFileAsString()),j,r))return r;
        }
        else if(j.seed.isObject()&&!j.ticket){
            // Explicitly opened portable data seeds only a missing local
            // store. Never overwrite local mappings or authorize driver open.
            if(!decode(j.seed,j,r))return r;
            StoreJob seeded{j.home,j.uuid,j.session,{},r.rows,r.identities};
            r.autoReconnect=false;
            if(!writeVerified(file,encode(seeded,r.revision,false)))return r;
        }
        if(!j.ticket){r.ok=true;return r;}
        if(j.ticket->session!=j.session||j.ticket->baseRevision!=r.revision||r.revision==UINT64_MAX)return r;
        if(!writeVerified(file,encode(j,r.revision+1,r.autoReconnect)))return r;
        r.ok=true;r.revision++;return r;
    }
};
} // namespace armix::midi
