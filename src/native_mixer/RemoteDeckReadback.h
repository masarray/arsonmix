// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteIntentPolicy.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
namespace armix::native_mixer::remote_deck {
using armix::remote::Operation;
enum class Readback : std::uint8_t { ignored, advanced, newSession, settled, disconnected };
enum class Receipt : std::uint8_t { ignored, waitingForReadback, rejected };
struct Pending final {
    std::uint64_t channel=0,ticket=0,issuedRevision=0,minReadbackRevision=0,startedMs=0;
    Operation operation{};
    bool acknowledged=false,rejected=false,timedOut=false;
};
constexpr bool implemented(Operation op) noexcept {
    return op==Operation::faderDb||op==Operation::pan||op==Operation::mute||op==Operation::solo;
}
class ReadbackGate final {
public:
    constexpr Readback observe(std::uint64_t session,std::uint64_t revision,bool live)noexcept{
        if(!session||!revision||session<session_||(session==session_&&revision<=revision_))return Readback::ignored;
        if(retired_&&session==session_)return Readback::ignored;
        const bool newer=session!=session_;
        if(newer){session_=session;pending_={};retired_=false;refreshRequired_=false;}
        const bool lost=live_&&!live;
        revision_=revision;live_=live;
        if(!live){pending_={};refreshRequired_=true;return lost?Readback::disconnected:newer?Readback::newSession:Readback::advanced;}
        refreshRequired_=false;bool settled=false;
        for(auto& p:pending_)if(p.ticket&&p.acknowledged&&revision_>=p.minReadbackRevision){p={};settled=true;}
        return settled?Readback::settled:newer?Readback::newSession:Readback::advanced;
    }
    constexpr bool canWrite()const noexcept{return live_&&!retired_&&!refreshRequired_&&pendingCount()<pending_.size();}
    constexpr bool canWriteFor(std::uint64_t channel,Operation op)const noexcept{
        return canWrite()&&channel&&implemented(op)&&!pendingFor(channel,op);
    }
    constexpr bool begin(std::uint64_t ticket,std::uint64_t channel,Operation op,std::uint64_t now=0)noexcept{
        if(!canWriteFor(channel,op)||!ticket||ticket<=lastTicket_)return false;
        for(auto& p:pending_)if(!p.ticket){lastTicket_=ticket;p={channel,ticket,revision_,0,now,op,false,false,false};return true;}
        return false;
    }
    constexpr Receipt ack(std::uint64_t ticket,bool accepted,std::uint64_t minimum=0)noexcept{
        if(!live_||!ticket)return Receipt::ignored;
        for(auto& p:pending_)if(p.ticket==ticket&&!p.acknowledged){
            p.acknowledged=true;p.rejected=!accepted;
            p.minReadbackRevision=minimum?minimum:revision_+1;
            if(revision_>=p.minReadbackRevision)p={};
            return accepted?Receipt::waitingForReadback:Receipt::rejected;
        }
        return Receipt::ignored;
    }
    constexpr bool timeout(std::uint64_t ticket)noexcept{
        for(auto& p:pending_)if(p.ticket==ticket&&!p.acknowledged&&!p.timedOut){
            p.timedOut=true; // only actual transport ACK/terminal can retire this target
            return true;
        }
        return false;
    }
    constexpr bool forgetMissingTarget(std::uint64_t id)noexcept{
        bool removed=false;for(auto& p:pending_)if(p.ticket&&p.channel==id){p={};removed=true;}return removed;
    }
    constexpr void invalidate()noexcept{pending_={};refreshRequired_=true;}
    constexpr void retire()noexcept{pending_={};live_=false;retired_=true;refreshRequired_=true;}
    constexpr bool live()const noexcept{return live_&&!retired_;}
    constexpr std::uint64_t session()const noexcept{return session_;}
    constexpr std::uint64_t revision()const noexcept{return revision_;}
    constexpr const auto& entries()const noexcept{return pending_;}
    constexpr std::size_t pendingCount()const noexcept{
        std::size_t n=0;for(const auto& p:pending_)if(p.ticket)++n;return n;
    }
    constexpr bool waitingForReadback()const noexcept{
        if(refreshRequired_)return true;
        for(const auto& p:pending_)if(p.ticket&&p.acknowledged)return true;
        return false;
    }
    constexpr bool pendingFor(std::uint64_t id,Operation op)const noexcept{
        for(const auto& p:pending_)if(p.ticket&&p.channel==id&&p.operation==op)return true;
        return false;
    }
    constexpr bool pendingForChannel(std::uint64_t id)const noexcept{
        for(const auto& p:pending_)if(p.ticket&&p.channel==id)return true;
        return false;
    }
    constexpr std::uint64_t lastTicket()const noexcept{return lastTicket_;}
private:
    std::array<Pending,16> pending_{};
    std::uint64_t session_=0,revision_=0,lastTicket_=0;
    bool live_=false,retired_=false,refreshRequired_=false;
};
constexpr std::size_t channelsPerBank(int width)noexcept{
    return static_cast<std::size_t>(std::clamp(width/148,1,8));
}
constexpr std::size_t bankStart(std::size_t index,std::size_t count,std::size_t capacity) noexcept {
    if(!count||!capacity)return 0;
    return std::min(index,count-1)/capacity*capacity;
}
} // namespace armix::native_mixer::remote_deck
