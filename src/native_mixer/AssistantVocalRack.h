// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePhysicalPatch.h"
#include "AssistantVocalGuide.h"
#include "../../engine/device/NamedDevicePins.h"

namespace armix::native_mixer {
// Shared strip admission. Source ownership is checked separately for an
// already routed mic and for a clean, initially unpatched CH 01.
inline const ChannelView* assistantVocalStrip(const MixerProjection& p,const juce::var& snapshot,bool allowExistingFx){
    if(!p.main||!p.liveRosterVerified||!physicalPatchAdmitted(p,snapshot)||
       !p.globalFxBypassed.has_value()||*p.globalFxBypassed||
       snapshot.getProperty("driverReadbackStale",false)!=juce::var(false)||
       snapshot.getProperty("primaryCallbackStalled",false)!=juce::var(false))return nullptr;
    const auto first=std::find_if(p.channels.begin(),p.channels.end(),
        [](const auto& c){return c.displayOrdinal==1&&c.role=="INPUT";});
    if(first==p.channels.end()||!first->known||first->mute||first->out!=p.main||
       first->rackBypassed.value_or(true)||(!allowExistingFx&&!first->effects.empty()))return nullptr;
    if(first->name!="CH 1"&&first->name!="CH 01"&&first->name!="MIC")return nullptr;
    for(const auto& c:p.channels)if(c.id!=first->id&&c.name.equalsIgnoreCase("MIC"))return nullptr;
    if(!std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
        return e.from==first->id&&e.to==p.main&&e.primary&&e.enabled&&e.gain>0.;
    }))return nullptr;
    return &*first;
}
inline const ChannelView* assistantUnpatchedVocalTarget(const MixerProjection& p,const juce::var& snapshot){
    const auto* strip=assistantVocalStrip(p,snapshot,true);
    if(!strip)return nullptr;
    const auto refs=snapshot.getProperty("logicalInputRegistry",{}).getProperty("references",{});
    if(!refs.isVoid()&&(!refs.isArray()||refs.size()!=0))return nullptr;
    const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
    if(const auto* channels=rows.getArray())for(const auto& row:*channels){
        if(decimalId(row.getProperty("id",{})).value_or(0)!=strip->id)continue;
        const auto source=row.getProperty("source",{});
        return (source.isVoid()||(source.isObject()&&
            source.getProperty("sourceFormat",{})==juce::var("NONE")&&
            source.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")&&
            source.getProperty("requestedSwitchTicket",{})==source.getProperty("appliedSwitchTicket",{})))
            ?strip:nullptr;
    }
    return nullptr;
}
// Karaoke/Radio is consent to route, but not to guess which source is
// a mic. Only patch an empty CH 01 to the verified ASIO Mic 1 jack. Do not
// borrow an assigned pin, replace a source or disturb Browser on CH 02.
inline std::optional<std::pair<int,juce::String>> assistantAutomaticVocalPin(
        const MixerProjection& p,const juce::var& snapshot) {
    const auto* strip=assistantUnpatchedVocalTarget(p,snapshot);
    if(!strip||assistantInputSuggestion(p,snapshot)!=strip->id||
       std::any_of(p.edges.begin(),p.edges.end(),[strip](const auto& e){
           return e.to==strip->id&&e.enabled&&e.gain>0.;
       }))return {};
    const auto device=snapshot.getProperty("device",{});
    const auto name=device.getProperty("captureDevice",{}).toString();
    const auto backend=device.getProperty("backend",{}).toString();
    if(name.isEmpty()||backend.isEmpty())return {};
    const auto pins=verifiedPhysicalPins(snapshot,false);
    const auto excluded=[](const juce::String& text){
        return text.containsIgnoreCase("loopback")||text.containsIgnoreCase("virtual")||
               text.containsIgnoreCase("cable")||text.containsIgnoreCase("monitor")||
               text.containsIgnoreCase("stream");
    };
    if(excluded(name)||name.startsWithIgnoreCase("ASIO4ALL"))return {};
    if(backend=="ASIO"&&name!=device.getProperty("playbackDevice",{}).toString())return {};
    // A single enabled pin on an explicitly named microphone capture
    // endpoint (e.g. WASAPI or CoreAudio) is a real context-aware mic.
    if(backend!="ASIO"&&pins.size()==1&&!excluded(pins.begin()->second)&&
       (name.containsIgnoreCase("microphone")||name.startsWithIgnoreCase("mic ")))
        return std::pair{pins.begin()->first,pins.begin()->second};

    std::optional<std::pair<int,juce::String>> mic;
    for(const auto& [pin,label]:pins){
        if(!armix::device::isPhysicalAsioMicOne(label))continue;
        if(mic)return {}; // ambiguous labels, no automatic change
        mic.emplace(pin,label);
    }
    return mic;
}
// Read the accepted physical source, not the strip meter or a guessed device label.
inline std::optional<std::pair<int,int>> assistantRoutedVocalPins(const juce::var& snapshot,std::uint64_t id){
    const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
    if(!id||!rows.isArray())return {};
    const auto pins=verifiedPhysicalPins(snapshot,false);
    const auto pin=[&](const juce::var& raw)->int{
        const auto port=raw.toString();
        if(!port.startsWith("in:"))return -1;
        const auto digits=port.substring(3);
        if(digits.isEmpty()||digits.length()>2||!digits.containsOnly("0123456789"))return -1;
        const auto index=digits.getIntValue();
        return pins.count(index)!=0&&port=="in:"+juce::String(index)?index:-1;
    };
    for(const auto& row:*rows.getArray()){
        if(decimalId(row.getProperty("id",{})).value_or(0)!=id)continue;
        const auto source=row.getProperty("source",{});
        if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
           source.getProperty("requestedSwitchTicket",{})!=source.getProperty("appliedSwitchTicket",{}))return {};
        const int left=pin(source.getProperty("portId",{}));
        if(left<0)return {};
        const auto format=source.getProperty("sourceFormat",{});
        if(format==juce::var("MONO"))return std::pair{left,-1};
        const int right=pin(source.getProperty("portIdRight",{}));
        if(format==juce::var("STEREO")&&right>=0&&right!=left)return std::pair{left,right};
        return {};
    }
    return {};
}
inline const ChannelView* assistantVocalTarget(const MixerProjection& p,const juce::var& snapshot,bool allowExistingFx=false){
    const auto* first=assistantVocalStrip(p,snapshot,allowExistingFx);
    return first&&assistantRoutedVocalPins(snapshot,first->id)?first:nullptr;
}
// The greenfield flow may continue without a second click only after
// readback proves the exact mono route the Assistant itself submitted.
inline bool assistantMicRouteMatches(const juce::var& snapshot,std::uint64_t id,int pin){
    if(!id||pin<0||pin>=64)return false;
    const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
    const auto* channels=rows.getArray();
    if(!channels)return false;
    const auto port=juce::var("in:"+juce::String(pin));
    for(const auto& row:*channels){
        if(decimalId(row.getProperty("id",{})).value_or(0)!=id)continue;
        const auto source=row.getProperty("source",{});
        return source.getProperty("sourceFormat",{})==juce::var("MONO")&&
            source.getProperty("portId",{})==port&&
            source.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")&&
            source.getProperty("requestedSwitchTicket",{})==source.getProperty("appliedSwitchTicket",{});
    }
    return false;
}
// Portable subset of the reference Show: local device, file paths,
// hotkeys, and existing assignments are not part of a Karaoke starter.
inline const ChannelView* assistantKaraokeStrip(const MixerProjection& p,unsigned ordinal){
    for(const auto& row:p.channels)if(row.role=="INPUT"&&row.displayOrdinal==ordinal){
        if(!row.known||row.mute||row.solo||row.out!=p.main||!p.main||
           !std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& edge){
               return edge.from==row.id&&edge.to==p.main&&edge.primary&&edge.enabled&&edge.gain>0.;
           }))return nullptr;
        return &row;
    }
    return nullptr;
}
inline const ChannelView* assistantKaraokeMediaTarget(const MixerProjection& p,const juce::var& snapshot,
        unsigned ordinal,const PhysicalChoice& choice) {
    const auto* row=assistantKaraokeStrip(p,ordinal);
    if(!row||!row->stereo||!physicalPatchAdmitted(p,snapshot)||
       snapshot.getProperty("driverReadbackStale",false)!=juce::var(false)||
       snapshot.getProperty("primaryCallbackStalled",false)!=juce::var(false)||
       std::abs(row->db+12.0412f)>.06f||std::abs(row->pan)>.01f||
       !row->inputGain||std::abs(*row->inputGain)>.01||!row->effects.empty()||
       row->name!="CH "+juce::String(ordinal))return nullptr;
    const auto refs=snapshot.getProperty("logicalInputRegistry",{}).getProperty("references",{});
    if(!refs.isVoid()&&(!refs.isArray()||refs.size()!=0))return nullptr;
    const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
    const auto* channels=rows.getArray();
    if(!channels)return nullptr;
    const auto current=physicalRow(rows,row->id,"id");
    if(!current.isObject())return nullptr;
    const auto source=current.getProperty("source",{});
    if(!source.isVoid()&&(!source.isObject()||source.getProperty("sourceFormat",{})!=juce::var("NONE")||
        source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
        source.getProperty("requestedSwitchTicket",{})!=source.getProperty("appliedSwitchTicket",{})))return nullptr;
    // Don't move an existing source, even with an in-flight switch ticket.
    for(const auto& entry:*channels){
        const auto other=entry.getProperty("source",{});
        if(other.getProperty("sourceFormat",{})==juce::var(choice.mode)&&
           (choice.mode=="BROWSER"||other.getProperty("playerDeckId",{})==juce::var(choice.deckId)))
            return nullptr;
    }
    if(std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& edge){
        return (edge.to==row->id&&edge.enabled&&edge.gain>0.)||
               (edge.from==row->id&&!edge.primary);
    }))return nullptr;
    return row;
}
// The reference uses logical roles, not fixed track numbers or machine IDs.
// An accepted Browser route may be on any input; ambiguity never guesses a key.
inline const ChannelView* assistantRecipeMusicTarget(const MixerProjection& p,const juce::var& snapshot){
    const PhysicalChoice browser{"Browser Audio","BROWSER",-1,-1};
    const PhysicalChoice player{"Music Player","PLAYER",-1,-1,"1"};
    const ChannelView* found=nullptr;const ChannelView* intended=nullptr;unsigned matches=0;
    for(const auto& c:p.channels){
        if(c.role!="INPUT"||!c.known||
           (!physicalChoiceMatches(snapshot,c.id,false,browser)&&
            !physicalChoiceMatches(snapshot,c.id,false,player)))continue;
        ++matches;found=&c;
        if(c.displayOrdinal==2)intended=&c;
    }
    // Use the existing CH 02 music role when both sources already exist;
    // otherwise exactly one accepted music source. SoundPad deck 2 is not music.
    return intended?intended:matches==1?found:nullptr;
}
inline const ChannelView* assistantRecipeTarget(const MixerProjection& p,const juce::var& snapshot,
        const ChannelView& mic,GuidedVocalFx step){
    if(guidedFxTarget(step)==GuidedFxTarget::mic)return &mic;
    const auto* row=guidedFxTarget(step)==GuidedFxTarget::main?p.find(p.main):assistantRecipeMusicTarget(p,snapshot);
    if(!row||!row->known||row->mute||row->rackBypassed.value_or(true)||
       (guidedFxTarget(step)==GuidedFxTarget::browser&&
        (row->id==mic.id||row->out!=p.main||!std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){
            return e.from==row->id&&e.to==p.main&&e.primary&&e.enabled&&e.gain>0.;
        }))))return nullptr;
    return row;
}
} // namespace armix::native_mixer
