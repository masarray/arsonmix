// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <vector>

namespace armix::native_mixer {
enum class LinkedScalarOp { fader,pan,inputGain,sendGain,mute,solo,polarity };
struct LinkedScalarMember {std::uint64_t channel=0,edge=0;double value=0;};
struct LinkedScalarChange {std::uint64_t channel=0,edge=0;double previous=0,next=0;};
inline constexpr bool linkedBinary(LinkedScalarOp op) noexcept {
    return op==LinkedScalarOp::mute||op==LinkedScalarOp::solo||op==LinkedScalarOp::polarity;
}
inline std::optional<std::vector<LinkedScalarChange>> planLinkedScalar(
    LinkedScalarOp op,const std::vector<LinkedScalarMember>& members,
    std::uint64_t anchor,double requested) {
    if(!anchor||members.size()<2||members.size()>1024||!std::isfinite(requested))return {};
    double lo=-60.,hi=10.;
    if(op==LinkedScalarOp::pan){lo=-1.;hi=1.;}
    else if(op==LinkedScalarOp::inputGain){lo=-24.;hi=24.;}
    else if(op==LinkedScalarOp::sendGain)hi=6.;
    else if(linkedBinary(op)){lo=0.;hi=1.;if(requested!=0.&&requested!=1.)return {};}
    if(requested<lo||requested>hi)return {};
    const auto& first=members.front();
    if(first.channel!=anchor)return {};
    if(!std::isfinite(first.value))return {};
    std::vector<std::uint64_t> seen;seen.reserve(members.size());
    std::vector<LinkedScalarChange> changes;changes.reserve(members.size());
    const double delta=requested-first.value;
    for(const auto& m:members) {
        if(!m.channel||(op==LinkedScalarOp::sendGain)!=(m.edge!=0)||!std::isfinite(m.value)||
           (linkedBinary(op)&&m.value!=0.&&m.value!=1.))return {};
        seen.push_back(m.channel);
        const double next=linkedBinary(op)?requested:std::clamp(m.value+delta,lo,hi);
        if(std::abs(next-m.value)>1.e-7)changes.push_back({m.channel,m.edge,m.value,next});
    }
    std::sort(seen.begin(),seen.end());
    if(std::adjacent_find(seen.begin(),seen.end())!=seen.end())return {};
    return changes;
}
// CONTROL only. Preflight all commands before calling this; a failed
// setter compensates only the accepted prefix, in reverse order.
template<class Apply,class Restore> bool executeLinkedScalarTransaction(std::size_t count,Apply apply,Restore restore,bool& rollbackOk){
    rollbackOk=true;
    std::size_t i=0;
    for(;i<count;++i)if(!apply(i))break;
    if(i==count)return true;
    while(i>0){--i;const bool ok=restore(i);rollbackOk=rollbackOk&&ok;}
    return false;
}
} // namespace armix::native_mixer
