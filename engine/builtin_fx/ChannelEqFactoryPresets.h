// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ChannelEq.h"
#include <optional>
#include <string_view>

namespace armix::builtin_fx {
namespace peq_presets {
using Bank=std::array<Band,ChannelEq::bandCount>;
enum class Group { vocal, voice, music, utility };
struct Edit { std::size_t slot=0; float hz=0.f,gain=0.f,q=.70710678f; };
struct Preset { std::string_view id; const char* name; Group group; std::array<Edit,6> edits; };

// Slots: HPF, low shelf, 4 bells, high shelf, LPF. Keep gains broad and
// modest: these are starting points, not automatic noise or sibilance detection.
inline constexpr std::array<Preset,14> factory{{
    {"factory:vocal-detail","Vocal Detail",Group::vocal,{{{0,76},{2,260,-1.8f,1.1f},{3,690,-1.1f,1.25f},{4,2900,2.0f,.85f},{6,10500,1.1f}}}},
    {"factory:air-fresh","Air Fresh",Group::vocal,{{{0,82},{2,310,-1.6f,1.0f},{4,2400,1.2f,.9f},{6,11200,2.8f}}}},
    {"factory:singing-ready","Singing Ready",Group::vocal,{{{0,78},{2,285,-2.0f,1.05f},{3,780,-.8f,1.25f},{4,3250,1.7f,.85f},{6,10500,1.5f}}}},
    {"factory:warm-ballad","Warm Ballad",Group::vocal,{{{0,65},{2,155,1.1f,.8f},{3,390,-1.7f,1.1f},{4,2300,.7f,1.0f},{6,11500,1.0f}}}},
    {"factory:smooth-s","Smooth S",Group::vocal,{{{0,80},{2,290,-1.4f,1.f},{4,2750,.9f,1.f},{5,6600,-2.4f,2.1f},{6,12000,.9f}}}},
    {"factory:stage-mic","Stage Mic Cleanup",Group::vocal,{{{0,105},{2,245,-2.5f,1.15f},{3,720,-1.3f,1.4f},{4,2550,1.1f,1.f}}}},
    {"factory:podcast-ready","Podcast Ready",Group::voice,{{{0,85},{2,180,.9f,.8f},{3,365,-2.3f,1.2f},{4,3200,1.8f,.9f},{5,6800,-.9f,1.65f}}}},
    {"factory:radio-host","Radio Host",Group::voice,{{{0,90},{2,170,1.4f,.85f},{3,450,-2.1f,1.1f},{4,2900,2.1f,.85f},{5,6200,-1.2f,1.7f}}}},
    {"factory:speech-clarity","Speech Clarity",Group::voice,{{{0,105},{2,240,-2.0f,1.f},{3,700,-1.0f,1.15f},{4,2650,2.4f,.85f}}}},
    {"factory:music-ready","Music Ready",Group::music,{{{1,98,1.2f},{2,290,-.9f,1.f},{4,3000,.6f,.9f},{6,10300,1.25f}}}},
    {"factory:soft-listening","Soft Listening",Group::music,{{{1,110,.8f},{4,3400,-1.8f,.9f},{6,10000,-.8f}}}},
    {"factory:karaoke-backing","Karaoke Backing",Group::music,{{{1,92,.9f},{2,330,-.6f,1.f},{4,2300,-1.8f,.8f},{6,12500,.9f}}}},
    {"factory:rumble-cut","Rumble Cut",Group::utility,{{{0,80}}}},
    {"factory:flat","Flat / Reset EQ",Group::utility,{}}
}};

inline std::optional<Bank> resolve(std::string_view id,double rate) noexcept {
    if(!std::isfinite(rate)||rate<8000.||rate>384000.)return {};
    const auto it=std::find_if(factory.begin(),factory.end(),[&](const auto& p){return p.id==id;});
    if(it==factory.end())return {};
    const float top=static_cast<float>(std::min(20000.,rate*.45));
    Bank bank{};
    for(std::size_t i=0;i<bank.size();++i){
        const auto& slot=channelEqSlots[i];
        bank[i].frequencyHz=std::min(slot.defaultHz,top);
        bank[i].q=slot.kind==FilterKind::bell?1.f:.70710678f;
    }
    for(const auto& e:it->edits)
        if(e.hz>0.f&&e.hz<=top)bank[e.slot]={true,e.hz,e.gain,e.q,Slope::db12};
    return bank;
}
} // namespace peq_presets
} // namespace armix::builtin_fx
