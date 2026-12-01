// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PlatformMidiInputEndpoint.h"
#include <condition_variable>
#include <mutex>
#include <thread>
#include <map>
#include <set>
#include <charconv>
namespace armix::midi {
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
// Separate bounded serialized lanes for driver I/O and disk I/O. CONTROL
// only try-locks; no callbacks capture ConsoleWindow or audio engine.
// Worker-local state (including MIDI handles) dies on its own thread.
template<class State,class Job,class Reply> class Lane {
    std::mutex m_;std::condition_variable cv_;std::optional<Job> job_;
    std::optional<Reply> result_;std::thread thread_;bool stopping_=false,busy_=false;
public:
    ~Lane(){shutdown();}
    bool submit(Job job){
        std::unique_lock<std::mutex> l(m_,std::try_to_lock);
        if(!l||stopping_||busy_||result_)return false;
        if(!thread_.joinable()){
            try{thread_=std::thread([this]{run();});}catch(...){return false;}
        }
        job_=std::move(job);busy_=true;cv_.notify_one();return true;
    }
    std::optional<Reply> take(){
        std::unique_lock<std::mutex> l(m_,std::try_to_lock);
        if(!l||!result_)return {};
        auto r=std::move(result_);result_.reset();return r;
    }
    // Only called on application shutdown, never during live operation.
    // OS driver hard-hang containment is not guaranteed in-process.
    void shutdown(){
        {std::lock_guard<std::mutex> l(m_);stopping_=true;cv_.notify_one();}
        if(thread_.joinable())thread_.join();
    }
private:
    void run(){
        State state;
        for(;;){
            std::optional<Job> next;
            {std::unique_lock<std::mutex> l(m_);cv_.wait(l,[&]{return stopping_||job_.has_value();});
             if(stopping_&&!job_)break;
             next=std::move(job_);job_.reset();}
            Reply reply;
            try{reply=state.execute(*next);}catch(...){reply=state.failed(*next);}
            {std::lock_guard<std::mutex> l(m_);result_=std::move(reply);busy_=false;}
        }
    }
};
struct DeviceRow {uint64_t id=0;DeviceIdentity info;std::shared_ptr<EndpointInbox> inbox;};
struct DeviceJob {uint64_t enable=0,generation=0;DeviceIdentity expected;};
struct DeviceReply {std::vector<DeviceRow> rows;uint64_t enable=0;bool ok=false,scanValid=true;};
struct DeviceIo {
    struct Open {DeviceIdentity info;std::shared_ptr<EndpointInbox> inbox;std::unique_ptr<PlatformMidiInputEndpoint> port;};
    std::map<uint64_t,Open> opened;
    Identities authorized;
    std::set<uint64_t> reconnect,blocked;
    uint64_t generation=0;
    DeviceReply failed(const DeviceJob& j){return {{},j.enable,false,false};}
    DeviceReply execute(const DeviceJob& j){
        Identities found;std::set<uint64_t> ambiguous;
        for(const auto& info:PlatformMidiInputEndpoint::enumerate())if(validDevice(info)){
            auto id=deviceBinding(info);if(!id)continue;
            if(!found.emplace(id,info).second)ambiguous.insert(id);
        }
        for(auto id:ambiguous)found.erase(id);
        for(auto it=opened.begin();it!=opened.end();){
            const auto match=found.find(it->first);
            if(match==found.end()||!sameDevice(match->second,it->second.info)||!it->second.inbox->ready()){
                const auto id=it->first;
                const bool vanished=match==found.end()&&it->second.info.stable()&&!it->second.inbox->poisoned();
                it->second.inbox->closeAdmission();
                if(!it->second.port->close()){blocked.insert(id);reconnect.erase(id);}
                else if(vanished&&authorized.count(id))reconnect.insert(id);
                else reconnect.erase(id);
                it=opened.erase(it);
            }else ++it;
        }
        generation=std::max(generation,j.generation);
        const auto open=[&](uint64_t id,const DeviceIdentity& expected){
            const auto it=found.find(id);
            if(it==found.end()||!sameDevice(it->second,expected)||blocked.count(id)||blocked.size()>=16||opened.size()>=16)return false;
            if(opened.count(id))return true;
            if(generation==UINT64_MAX)return false;
            auto inbox=std::make_shared<EndpointInbox>(id,++generation);
            bool quarantined=false;
            auto port=PlatformMidiInputEndpoint::openExplicit(it->second,inbox,quarantined);
            if(quarantined)blocked.insert(id);
            if(!port)return false;
            opened.emplace(id,Open{it->second,inbox,std::move(port)});
            if(it->second.stable())authorized.insert_or_assign(id,it->second);
            return true;
        };
        const bool ok=!j.enable||open(j.enable,j.expected);
        if(j.enable)reconnect.erase(j.enable);
        // At most one automatic reopen attempt per verified disappearance.
        // Never reopen an overloaded/poisoned endpoint or a name-only device.
        for(auto it=reconnect.begin();it!=reconnect.end();){
            const auto id=*it;
            if(!found.count(id)){++it;continue;}
            const auto saved=authorized.find(id);
            if(saved!=authorized.end())(void)open(id,saved->second);
            it=reconnect.erase(it);
        }
        DeviceReply result;result.enable=j.enable;result.ok=ok;
        // Expose already-open devices first; hard cap is reflected in native UI.
        for(const auto& [id,open]:opened)result.rows.push_back({id,open.info,open.inbox});
        for(const auto& [id,info]:found)if(!opened.count(id)&&result.rows.size()<16)
            result.rows.push_back({id,info,{}});
        return result;
    }
};
inline bool sessionUuid(const juce::String& s){
    const auto x=s.toStdString();if(x.size()!=36)return false;
    for(size_t i=0;i<x.size();++i){
        const char c=x[i];
        if(i==8||i==13||i==18||i==23){if(c!='-')return false;}
        else if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return false;
    }return true;
}
struct StoreJob {
    juce::File home;juce::String uuid;uint64_t session=0;
    std::optional<MappingTicket> ticket;Registry rows;Identities identities;
};
struct StoreReply {
    juce::String uuid;uint64_t session=0,revision=0;
    std::optional<MappingTicket> ticket;Registry rows;Identities identities;bool ok=false;
};
struct MappingStore {
    static constexpr int64_t maxBytes=2*1024*1024;
    StoreReply failed(const StoreJob& j){StoreReply r;r.uuid=j.uuid;r.session=j.session;r.ticket=j.ticket;return r;}
    static juce::var encode(const StoreJob& j,uint64_t revision){
        auto out=object();put(out,"schema","arsonmix.midi-local-session.v1");put(out,"session",j.uuid);put(out,"revision",token(revision));
        juce::Array<juce::var> rows;
        for(const auto& m:j.rows.entries()){
            const auto d=j.identities.find(m.source.binding);if(d==j.identities.end()||!validDevice(d->second)||deviceBinding(d->second)!=m.source.binding)return {};
            auto r=object();put(r,"id",token(m.id));put(r,"channel",token(m.target.channel));put(r,"parameter",int(m.target.param));if(m.target.insert)put(r,"insert",token(m.target.insert));
            put(r,"binding",token(m.source.binding));put(r,"port",d->second.identifier);put(r,"name",d->second.name);
            put(r,"family",int(m.source.family));put(r,"midiChannel",int(m.source.channel));put(r,"number",int(m.source.number));rows.add(r);
        }put(out,"rows",juce::var(rows));return out;
    }
    static bool decode(const juce::var& doc,const StoreJob& j,StoreReply& r){
        if(doc.getProperty("schema",{}).toString()!="arsonmix.midi-local-session.v1"||doc.getProperty("session",{}).toString()!=j.uuid)return false;
        const auto rev=parseToken(doc.getProperty("revision",{}));
        const auto raw=doc.getProperty("rows",{});const auto* rows=raw.getArray();
        if(!rev||!rows||rows->size()>2048)return false;
        Registry next;Identities identities;std::set<uint64_t> ids;
        for(const auto& row:*rows){
            const auto id=parseToken(row.getProperty("id",{})),ch=parseToken(row.getProperty("channel",{})),b=parseToken(row.getProperty("binding",{}));
            const auto param=row.getProperty("parameter",{}),family=row.getProperty("family",{}),mc=row.getProperty("midiChannel",{}),number=row.getProperty("number",{});
            if(!id||!ch||!b||!*id||!*ch||!*b||!ids.insert(*id).second||!param.isInt()||!family.isInt()||!mc.isInt()||!number.isInt())return false;
            const int p=int(param),f=int(family),c=int(mc),n=int(number);
            if(p<0||p>int(Param::globalFxBypass)||f<0||f>1||c<0||c>15||n<0||n>127)return false;
            DeviceIdentity d{row.getProperty("name",{}).toString(),row.getProperty("port",{}).toString()};
            if(!validDevice(d)||deviceBinding(d)!=*b)return false;
            const auto [it,added]=identities.emplace(*b,d);if(!added&&!sameDevice(it->second,d))return false;
            const auto rawInsert=row.getProperty("insert",{});const auto insert=rawInsert.isVoid()?std::optional<uint64_t>{0}:parseToken(rawInsert);
            if(!insert)return false;
            if(next.upsert({*id,{*b,static_cast<uint8_t>(c),static_cast<uint8_t>(n),static_cast<Family>(f)},
                             {j.session,*ch,static_cast<Param>(p),*insert}})!=Edit::ok)return false;
        }
        r.rows=std::move(next);r.identities=std::move(identities);r.revision=*rev;return true;
    }
    StoreReply execute(const StoreJob& j){
        auto r=failed(j);if(!j.session||!sessionUuid(j.uuid))return r;
        const auto file=j.home.getChildFile("midi-local-sessions").getChildFile(j.uuid+".json");
        if(file.exists()){
            if(!file.existsAsFile()||file.getSize()<1||file.getSize()>maxBytes||!decode(juce::JSON::parse(file.loadFileAsString()),j,r))return r;
        }
        if(!j.ticket){r.ok=true;return r;}
        if(j.ticket->session!=j.session||j.ticket->baseRevision!=r.revision||r.revision==UINT64_MAX)return r;
        const auto out=encode(j,r.revision+1);if(!out.isObject())return r;
        const auto content=juce::JSON::toString(out,false);
        if(content.getNumBytesAsUTF8()>maxBytes||file.getParentDirectory().createDirectory().failed())return r;
        juce::TemporaryFile tmp(file);
        if(!tmp.getFile().replaceWithText(content)||tmp.getFile().loadFileAsString()!=content||
           !tmp.overwriteTargetFileWithTemporary())return r;
        r.ok=true;r.revision++;return r;
    }
};
} // namespace armix::midi
