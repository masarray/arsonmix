// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RemoteIntentPolicy.h"
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

namespace armix::remote {
// Narrow LAN v1 text codec; no arbitrary host actions, file/PATH/OS fields,
// floating-point NaN or implicit JSON coercion. Parsed intent remains subject
// to the exact local authorization policy and canonical native translator.
// Revisions/ChannelId/EdgeId stay decimal uint64 strings end-to-end.
enum class WireKind : std::uint8_t { invalid, state, scalar };
struct WireCommand final { WireKind kind=WireKind::invalid;Intent intent{};std::uint64_t page=0; };
constexpr bool decimal(std::string_view s,std::uint64_t& n)noexcept{
    if(s.empty()||s.size()>20||(s.size()>1&&s.front()=='0'))return false;
    n=0;
    for(char c:s){
        if(c<'0'||c>'9'||n>(std::numeric_limits<std::uint64_t>::max()-static_cast<unsigned>(c-'0'))/10)
            return false;
        n=n*10+static_cast<unsigned>(c-'0');
    }
    return true;
}
inline std::string_view wireOperation(Operation op)noexcept{
    switch(op){
        case Operation::faderDb:return "SET_FADER";
        case Operation::pan:return "SET_PAN";
        case Operation::mute:return "SET_MUTE";
        case Operation::solo:return "SET_SOLO";
        case Operation::sendGain:return "SET_WIRE_GAIN";
        case Operation::sendEnabled:return "SET_SEND_ENABLED";
        default:return {};
    }
}
inline WireCommand decodeWire(std::string_view text,std::uint64_t hostLease)noexcept{
    // Exact fields; no path, nested objects, extra tabs, or generic dispatch.
    std::array<std::string_view,11> parts{};std::size_t count=0;
    while(true){
        if(count==parts.size())return {};
        const auto tab=text.find('\t');parts[count++]=text.substr(0,tab);
        if(tab==text.npos)break;
        text.remove_prefix(tab+1);
    }
    WireCommand result;
    if(count==2&&parts[0]=="STATE"&&decimal(parts[1],result.page)&&result.page<=65535){
        result.kind=WireKind::state;return result;
    }
    if(count!=11||parts[0]!="SET"||!hostLease)return {};
    auto& q=result.intent;q.lease=hostLease;
    if(!decimal(parts[1],q.sequence)||!q.sequence||
       !decimal(parts[2],q.observed.workspace)||!decimal(parts[3],q.observed.device)||
       !decimal(parts[4],q.observed.graph)||!decimal(parts[5],q.observed.roster)||
       !decimal(parts[6],q.observedControlGeneration)||!q.observed.valid()||
       !q.observedControlGeneration||!decimal(parts[8],q.channel.value)||!q.channel.value||
       !decimal(parts[9],q.edge))return {};
    bool matched=false;
    for(const auto op:{Operation::faderDb,Operation::pan,Operation::mute,Operation::solo,
            Operation::sendGain,Operation::sendEnabled}){
        if(parts[7]==wireOperation(op)){q.operation=op;matched=true;break;}
    }
    if(!matched)return {};
    const auto value=parts[10];
    if(q.operation==Operation::mute||q.operation==Operation::solo||q.operation==Operation::sendEnabled){
        if(value=="true")q.value=true;
        else if(value=="false")q.value=false;
        else return {};
    }else{
        double scalar=0.;
        const auto p=std::from_chars(value.data(),value.data()+value.size(),scalar);
        if(value.empty()||value.size()>32||p.ec!=std::errc{}||p.ptr!=value.data()+value.size()||
           !std::isfinite(scalar))return {};
        q.value=scalar;
    }
    result.kind=WireKind::scalar;return result;
}
} // namespace armix::remote
