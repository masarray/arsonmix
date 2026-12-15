// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePhysicalPatch.h"

namespace armix::native_mixer {
// Explicit preset on an existing, verified mic input. A physical pin alone
// does not establish that it carries a mic; the user confirms via the action.
inline const ChannelView* assistantVocalTarget(const MixerProjection& p,const juce::var& snapshot){
    if(!p.main||!p.liveRosterVerified||!physicalPatchAdmitted(p,snapshot)||
       !p.globalFxBypassed.has_value()||*p.globalFxBypassed||
       snapshot.getProperty("driverReadbackStale",false)!=juce::var(false)||
       snapshot.getProperty("primaryCallbackStalled",false)!=juce::var(false))return nullptr;
    const auto first=std::find_if(p.channels.begin(),p.channels.end(),
        [](const auto& c){return c.displayOrdinal==1&&c.role=="INPUT";});
    if(first==p.channels.end()||!first->known||first->mute||first->out!=p.main||
       first->rackBypassed.value_or(true)||!first->effects.empty())return nullptr;
    if(first->name!="CH 1"&&first->name!="CH 01"&&first->name!="MIC")return nullptr;
    for(const auto& c:p.channels)if(c.id!=first->id&&c.name.equalsIgnoreCase("MIC"))return nullptr;
    if(!std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
        return e.from==first->id&&e.to==p.main&&e.primary&&e.enabled&&e.gain>0.;
    }))return nullptr;
    // Physical source readback is mandatory. Internal, stale and remapped
    // sources are not reinterpreted as the microphone by this preset.
    const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
    if(!rows.isArray())return nullptr;
    const auto pins=verifiedPhysicalPins(snapshot,false);
    const auto validPin=[&](const juce::var& raw){
        const auto id=raw.toString();
        if(!id.startsWith("in:"))return false;
        const auto digits=id.substring(3);
        return digits.isNotEmpty()&&digits.length()<=2&&digits.containsOnly("0123456789")&&
            pins.count(digits.getIntValue())!=0;
    };
    for(const auto& row:*rows.getArray()){
        if(decimalId(row.getProperty("id",{})).value_or(0)!=first->id)continue;
        const auto source=row.getProperty("source",{});
        const auto format=source.getProperty("sourceFormat",{});
        if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
           source.getProperty("requestedSwitchTicket",{})!=source.getProperty("appliedSwitchTicket",{})||
           !validPin(source.getProperty("portId",{})))return nullptr;
        if(format==juce::var("MONO")||(format==juce::var("STEREO")&&
                                      validPin(source.getProperty("portIdRight",{}))))return &*first;
    }
    return nullptr;
}
} // namespace armix::native_mixer
