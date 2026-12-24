// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RemoteWireCodec.h"
#include <array>
#include <optional>
namespace armix::remote {
struct PhysicalInputIntent {
    Revision observed{};
    std::uint64_t sequence=0,channel=0;
    // Encode absent pin as 0, actual physical ordinal + 1 in [1,64].
    std::uint64_t left=0,right=0;
    constexpr bool valid()const noexcept{
        return sequence&&channel&&observed.valid()&&left<=64&&right<=64&&
            (!right||(left&&left!=right));
    }
};
inline std::optional<PhysicalInputIntent> decodePhysicalInput(std::string_view s){
    std::array<std::string_view,9> f{};std::size_t count=0;
    while(true){if(count==f.size())return {};auto t=s.find('\t');f[count++]=s.substr(0,t);if(t==s.npos)break;s.remove_prefix(t+1);}
    PhysicalInputIntent q;
    if(count!=f.size()||f[0]!="PINPUT"||!decimal(f[1],q.sequence)||!decimal(f[2],q.observed.workspace)||
        !decimal(f[3],q.observed.device)||!decimal(f[4],q.observed.graph)||!decimal(f[5],q.observed.roster)||
        !decimal(f[6],q.channel)||!decimal(f[7],q.left)||!decimal(f[8],q.right)||!q.valid())return {};
    return q;
}
inline std::string encodePhysicalInput(const PhysicalInputIntent& q){
    if(!q.valid())return {};
    const auto& r=q.observed;
    return "PINPUT\t"+std::to_string(q.sequence)+"\t"+std::to_string(r.workspace)+"\t"+std::to_string(r.device)+"\t"+
        std::to_string(r.graph)+"\t"+std::to_string(r.roster)+"\t"+std::to_string(q.channel)+"\t"+std::to_string(q.left)+"\t"+std::to_string(q.right);
}
}
