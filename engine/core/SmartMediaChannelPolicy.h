// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicPreparedMixerBlock.h"
#include <string_view>
namespace armix::mixer {
// Transient CONTROL publication outcomes are retried by the source owner,
// not by an audio callback or an unconditional driver restart.
inline bool smartMediaRouteRetryable(std::string_view error) noexcept {
    return error=="MEDIA_ROUTE_NOT_READY"||
        error=="NATIVE_GRAPH_NOT_READY"||
        error=="NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE"||
        error=="NATIVE_INPUT_PCM_COMMIT_REJECTED"||
        error=="NATIVE_FX_LEASE_REJECTED"||
        error=="CHANNEL_PCM_COMMIT_REJECTED"||
        error=="SILENT_TRACK_CONTINUITY_NOT_VERIFIED";
}
// Pure CONTROL decision. No meter inference, no hardware selection, no
// optimistic channel reservation. Caller commits against the same revision.
struct SmartMediaChannelPlan {
    enum class Action { existing, reuse, create, unavailable };
    Action action=Action::unavailable;
    ChannelId channel{};
};
template<class Reserved>
SmartMediaChannelPlan planSmartMediaChannel(const DynamicChannelRoster& roster,
    std::span<const DynamicSourcePatch> sources,std::uint64_t deck,
    Reserved reserved){
    using A=SmartMediaChannelPlan::Action;
    if(deck<1||deck>3)return {};
    const auto& rows=roster.channels();
    const auto main=std::find_if(rows.begin(),rows.end(),[](const auto& r){return r.role==ChannelRole::main;});
    if(main==rows.end())return {};
    for(const auto& s:sources)if(s.kind==DynamicSourceKind::playerDeck&&s.deckId==deck){
        const auto* row=roster.find(s.id);
        return row&&row->role==ChannelRole::input?SmartMediaChannelPlan{A::existing,s.id}:SmartMediaChannelPlan{};
    }
    ChannelId first{},next{};
    unsigned ordinal=0;
    for(const auto& row:rows){
        if(row.role!=ChannelRole::input)continue;
        ++ordinal;
        if(row.format!=ProcessingFormat::stereo||row.mute||row.solo||row.faderLinear<=0.f||
           !row.insertCatalogIds.empty()||row.sends.size()!=1||reserved(row.id))continue;
        const auto& edge=row.sends.front();
        if(!edge.primaryOutput||!edge.enabled||edge.preFader||edge.gain<=0.f||edge.destination!=main->id)continue;
        if(std::any_of(sources.begin(),sources.end(),[&](const auto& s){return s.id==row.id;}))continue;
        if(std::any_of(rows.begin(),rows.end(),[&](const auto& sender){
            return std::any_of(sender.sends.begin(),sender.sends.end(),[&](const auto& send){return send.destination==row.id;});
        }))continue;
        if(ordinal==1)first=row.id;
        else if(!next.value)next=row.id;
    }
    if(next.value)return {A::reuse,next};
    if(first.value)return {A::reuse,first};
    return {A::create,{}};
}
}
