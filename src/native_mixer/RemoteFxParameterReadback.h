// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
namespace armix::native_mixer::remote_parameter {
struct Target {
    std::uint64_t channel=0;
    std::string instance,param;
    friend constexpr bool operator==(const Target&,const Target&)=default;
};
struct Pending {Target target;std::uint64_t ticket=0,minimum=0;bool acknowledged=false;};
class Readback final {
public:
    constexpr void select(std::uint64_t session){
        if(session>session_){session_=session;revision_=0;lastTicket_=0;live_=false;entries_={};}
    }
    constexpr bool observe(std::uint64_t session,std::uint64_t revision,bool live){
        if(!session||session!=session_||!revision||revision<=revision_)return false;
        revision_=revision;live_=live;
        if(!live){entries_={};return true;}
        for(auto& p:entries_)if(p.ticket&&p.acknowledged&&p.minimum<=revision_)p={};
        return true;
    }
    constexpr bool canWrite(const Target& t)const{
        return live_&&t.channel&&!t.instance.empty()&&!t.param.empty()&&!pending(t)&&
            std::any_of(entries_.begin(),entries_.end(),[](auto& p){return !p.ticket;});
    }
    constexpr bool pending(const Target& t)const{
        return std::any_of(entries_.begin(),entries_.end(),[&](auto& p){return p.ticket&&p.target==t;});
    }
    constexpr bool begin(Target target,std::uint64_t ticket){
        if(!canWrite(target)||!ticket||ticket<=lastTicket_)return false;
        for(auto& p:entries_)if(!p.ticket){p={std::move(target),ticket,0,false};lastTicket_=ticket;return true;}
        return false;
    }
    constexpr bool ack(std::uint64_t ticket,std::uint64_t minimum){
        if(!ticket)return false;
        for(auto& p:entries_)if(p.ticket==ticket&&!p.acknowledged){
            p.acknowledged=true;p.minimum=minimum?minimum:revision_+1;
            if(p.minimum<=revision_)p={};
            return true;
        }
        return false;
    }
    // No GUI timeout/replay. Only worker ACK + exact minimum subsequent
    // snapshot or a terminal session can retire a submitted pending target.
    constexpr std::size_t count()const{
        return std::size_t(std::count_if(entries_.begin(),entries_.end(),[](auto& p){return p.ticket!=0;}));
    }
    constexpr std::uint64_t session()const{return session_;}
private:
    std::array<Pending,16> entries_{};
    std::uint64_t session_=0,revision_=0,lastTicket_=0;
    bool live_=false;
};
} // namespace armix::native_mixer::remote_parameter
