// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarGearCatalog.h"

namespace armix::guitarfx {
// Serial, pre-amplifier pedalboard. Amp/Cab remain an adjacent anchored
// pair, including when bypassed: the entire rig keeps the existing PDC.
// No delay/reverb/chorus is admitted until its bounded state is implemented.
constexpr bool pedalModule(Module m) noexcept {
    return m==Module::gate||m==Module::overdrive||m==Module::compressor||m==Module::tremolo;
}
constexpr bool supportsPedalTopology(const Program& p) noexcept {
    if(validate(p)!=ProgramError::none||!validGear(p))return false;
    if(p.blocks[p.count-2].module!=Module::amplifier||p.blocks[p.count-1].module!=Module::cabinet)return false;
    for(std::size_t i=0;i<p.count;++i){
        const auto& b=p.blocks[i];if(b.id>0x7fffffffu)return false;
        if(b.id<=4){constexpr Module roles[]={Module::gate,Module::overdrive,Module::amplifier,Module::cabinet};if(b.module!=roles[b.id-1])return false;}
        if((b.module==Module::amplifier&&b.id!=3)||(b.module==Module::cabinet&&b.id!=4))return false;
    }
    for(std::size_t i=0;i+2<p.count;++i)if(!pedalModule(p.blocks[i].module))return false;
    return true;
}
constexpr bool legacyRigLayout(const Program& p) noexcept {
    return p.count==4&&p.blocks[0].module==Module::gate&&p.blocks[1].module==Module::overdrive&&
        p.blocks[2].module==Module::amplifier&&p.blocks[3].module==Module::cabinet;
}
constexpr unsigned pedalControlCount(Module m) noexcept {
    return m==Module::gate||m==Module::compressor?3u:m==Module::tremolo?2u:m==Module::overdrive?1u:0u;
}
constexpr const char* pedalControlName(Module m,unsigned p) noexcept {
    if(p>=pedalControlCount(m))return "";
    switch(m){
        case Module::gate:return p==0?"Threshold":p==1?"Hold":"Release";
        case Module::compressor:return p==0?"Threshold":p==1?"Ratio":"Makeup";
        case Module::tremolo:return p==0?"Rate":"Depth";
        case Module::overdrive:return "Drive";
        default:return "";
    }
}
constexpr const char* blockName(const Block& b) noexcept {
    switch(b.module){
        case Module::gate:return "Silent Gate";
        case Module::overdrive:return blockGearId(b)<gearModels?gearNames[0][blockGearId(b)]:"Drive";
        case Module::compressor:return "Compressor";
        case Module::tremolo:return "Tremolo";
        case Module::amplifier:return blockGearId(b)<gearModels?gearNames[1][blockGearId(b)]:"Amplifier";
        case Module::cabinet:return blockGearId(b)<gearModels?gearNames[2][blockGearId(b)]:"Cabinet";
        default:return "Unsupported";
    }
}
constexpr Block pedalDefaults(Module m,std::uint32_t id) noexcept {
    Block b{id,m,true,{}};
    switch(m){
        case Module::gate:b.values[0]=.22f;b.values[1]=.2f;b.values[2]=.25f;break;
        case Module::overdrive:b.values[0]=.45f;break;
        case Module::compressor:b.values[0]=.5f;b.values[1]=.4f;b.values[2]=.25f;break;
        case Module::tremolo:b.values[0]=.4f;b.values[1]=.5f;break;
        default:break;
    }
    return b;
}
// The caller owns monotonic identity allocation. IDs 1..4 belong to
// historical MIDI bindings; newly inserted pedals never reuse those IDs.
constexpr bool insertPedal(const Program& p,Module m,std::uint32_t id,
                           std::uint32_t beforeId,Program& out) noexcept {
    if(!supportsPedalTopology(p)||!pedalModule(m)||id<=4||id>0x7fffffffu||
       blockIndex(p,id)!=maxBlocks||p.count>=maxBlocks)return false;
    const auto before=blockIndex(p,beforeId);
    if(before==maxBlocks||before>std::size_t(p.count-2))return false;
    Program next=p;
    for(std::size_t i=p.count;i>before;--i)next.blocks[i]=next.blocks[i-1];
    next.blocks[before]=pedalDefaults(m,id);++next.count;
    if(!supportsPedalTopology(next))return false;
    out=next;return true;
}
constexpr bool removePedal(const Program& p,std::uint32_t id,Program& out) noexcept {
    if(!supportsPedalTopology(p))return false;
    const auto i=blockIndex(p,id);
    if(i==maxBlocks||!pedalModule(p.blocks[i].module))return false;
    Program next=p;
    for(std::size_t j=i+1;j<p.count;++j)next.blocks[j-1]=next.blocks[j];
    next.blocks[--next.count]={};
    if(!supportsPedalTopology(next))return false;
    out=next;return true;
}
constexpr bool movePedalBefore(const Program& p,std::uint32_t id,std::uint32_t beforeId,Program& out) noexcept {
    if(!supportsPedalTopology(p))return false;
    Program next;
    if(!moveBefore(p,id,beforeId,next)||!supportsPedalTopology(next))return false;
    out=next;return true;
}
} // namespace armix::guitarfx
