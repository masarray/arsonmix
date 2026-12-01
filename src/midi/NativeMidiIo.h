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
} // namespace armix::midi
