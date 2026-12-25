// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../native_mixer/CanonicalMixerProjection.h"
#include <algorithm>
#include <span>
namespace armix::remote {
// Read-only CONTROL arbitration for exact local selected-channel targets.
// No locking, state duplication or ownership is introduced into PCM.
inline bool linkedExpectedOwns(const juce::var& targets,std::uint64_t channel,const juce::String& op,std::uint64_t edge){
    using armix::native_mixer::decimalId;
    if(!targets.isArray()||targets.size()>1024)return false;
    for(const auto& row:*targets.getArray()){
        const auto c=decimalId(row.getProperty("channel",{})),e=decimalId(row.getProperty("edge",{}),true);
        if(c&&e&&*c==channel&&*e==edge&&row.getProperty("op",{})==juce::var(op))return true;
    }
    return false;
}
template<typename ResolveEdge>
bool linkedSelectionOwns(std::span<const std::uint64_t> members,std::uint64_t channel,std::uint64_t edge,ResolveEdge resolve){
    if(!channel||std::find(members.begin(),members.end(),channel)==members.end())return false;
    const auto actual=resolve(channel);return actual&&*actual==edge;
}
template<typename Visible,typename ChannelOf,typename ResolveEdge,typename Owns>
bool linkedGestureOwns(std::span<const std::uint64_t> members,std::uint64_t channel,std::uint64_t edge,
                       const Visible& visible,ChannelOf channelOf,ResolveEdge resolve,Owns owns){
    if(!linkedSelectionOwns(members,channel,edge,resolve))return false;
    // Only actual visible pointer surfaces can own an active gesture. Never
    // scan/resolve every selected strip in a thousand-channel workspace.
    for(const auto& strip:visible){
        const auto member=channelOf(strip);
        if(std::find(members.begin(),members.end(),member)==members.end())continue;
        if(auto actual=resolve(member);actual&&owns(strip,member,*actual))return true;
    }
    return false;
}
} // namespace armix::remote
