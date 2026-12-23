// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteIntentPolicy.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace armix::native_mixer::remote_deck {
using armix::remote::Operation;
enum class Readback : std::uint8_t { ignored, advanced, newSession, settled, disconnected };
enum class Receipt : std::uint8_t { ignored, waitingForReadback, rejected };
struct Pending final {
    std::uint64_t channel=0,ticket=0,issuedRevision=0,ackRevision=0;
    Operation operation{};
    bool acknowledged=false;
};
constexpr bool implemented(Operation op) noexcept {
    return op==Operation::faderDb||op==Operation::pan||op==Operation::mute||op==Operation::solo;
}
// Presentation gate only. The client controller guarantees authenticated,
// complete snapshots and maps UI ticket to host sequence/fence. These
// revisions are monotonic *receipt* revisions, not native graph revisions.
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
        refreshRequired_=false;
        if(pending_.ticket&&pending_.acknowledged&&revision_>pending_.ackRevision){
            pending_={};return Readback::settled; // display actual new row, even if another local edit superseded it
        }
        return newer?Readback::newSession:Readback::advanced;
    }
    constexpr bool canWrite()const noexcept{return live_&&!retired_&&!refreshRequired_&&!pending_.ticket;}
    constexpr bool begin(std::uint64_t ticket,std::uint64_t channel,Operation op)noexcept{
        if(!canWrite()||!ticket||ticket<=lastTicket_||!channel||!implemented(op))return false;
        lastTicket_=ticket;pending_={channel,ticket,revision_,0,op,false};return true;
    }
    constexpr Receipt ack(std::uint64_t ticket,bool accepted)noexcept{
        if(!live_||!ticket||pending_.ticket!=ticket||pending_.acknowledged)return Receipt::ignored;
        if(!accepted){pending_={};refreshRequired_=true;return Receipt::rejected;}
        pending_.acknowledged=true;pending_.ackRevision=revision_;
        return Receipt::waitingForReadback;
    }
    constexpr bool timeout(std::uint64_t ticket)noexcept{
        if(!ticket||pending_.ticket!=ticket)return false;
        pending_={};refreshRequired_=true;return true;
    }
    constexpr bool forgetMissingTarget()noexcept{
        if(!pending_.ticket)return false;
        pending_={};refreshRequired_=true;return true;
    }
    constexpr void invalidate()noexcept{pending_={};refreshRequired_=true;}
    constexpr void retire()noexcept{pending_={};live_=false;retired_=true;refreshRequired_=true;}
    constexpr bool live()const noexcept{return live_&&!retired_;}
    constexpr std::uint64_t session()const noexcept{return session_;}
    constexpr std::uint64_t revision()const noexcept{return revision_;}
    constexpr const Pending& pending()const noexcept{return pending_;}
    constexpr bool waitingForReadback()const noexcept{return refreshRequired_||pending_.acknowledged;}
    constexpr bool pendingFor(std::uint64_t id,Operation op)const noexcept{
        return pending_.ticket&&pending_.channel==id&&pending_.operation==op;
    }
    constexpr std::uint64_t lastTicket()const noexcept{return lastTicket_;}
private:
    Pending pending_{};
    std::uint64_t session_=0,revision_=0,lastTicket_=0;
    bool live_=false,retired_=false,refreshRequired_=false;
};
// Geometry is bounded to visible strips; a large remote roster cannot
// allocate one image cache per track or force a tiny desktop-scaled deck.
constexpr std::size_t channelsPerBank(int width)noexcept{
    return static_cast<std::size_t>(std::clamp(width/148,1,8));
}
constexpr std::size_t bankStart(std::size_t index,std::size_t count,std::size_t capacity) noexcept {
    if(!count||!capacity)return 0;
    return std::min(index,count-1)/capacity*capacity;
}
} // namespace armix::native_mixer::remote_deck
