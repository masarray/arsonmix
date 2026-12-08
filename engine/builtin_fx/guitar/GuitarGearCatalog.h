// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarFactoryTones.h"

// Original algorithmic profiles. Stable normalized quarter-step IDs in the
// existing fixed-size program, interpreted only by GRX1 storage v3+.
// No third-party amp captures, IRs, microphone recordings or brand emulations.
namespace armix::guitarfx {
enum class GearCategory : unsigned {drive,amplifier,cabinet,speaker,microphone};
inline constexpr unsigned gearCategories=5,gearModels=4;
inline constexpr std::array<const char*,gearCategories> gearCategoryNames{
    "PEDAL DRIVE","AMPLIFIER","CABINET","SPEAKER","MICROPHONE"};
inline constexpr std::array<std::array<const char*,gearModels>,gearCategories> gearNames{{
    {"Copper Drive","Velvet Boost","Hard Edge","Asymmetric Fuzz"},
    {"Forge Boutique","Clean Headroom","British Crunch","Modern High Gain"},
    {"Forge Dual","Open Back","Closed 4x12","Compact 1x10"},
    {"Original Speaker","Warm Cone","Bright Cone","Dark Cone"},
    {"Original Voicing","Dynamic On Axis","Ribbon Dark","Off Axis"}
}};
inline constexpr std::array<std::array<const char*,gearModels>,gearCategories> gearDescriptions{{
    {"Original smooth clip","Low gain soft knee","Tight symmetric drive","Asymmetric saturation"},
    {"Original boutique","High headroom soft knee","Mid-forward saturation","Tight multi-stage saturation"},
    {"Original FIR","Open-back contour","Closed-box contour","Compact body contour"},
    {"Original filter","Rounded upper mids","Extended presence","Reduced upper band"},
    {"No extra contour","Presence contour","Soft upper spectrum","Reduced treble"}
}};
constexpr unsigned gearBlock(GearCategory c) noexcept {
    return c==GearCategory::drive?1:c==GearCategory::amplifier?2:3;
}
constexpr unsigned gearSlot(GearCategory c) noexcept {
    return c==GearCategory::microphone?5:c==GearCategory::speaker?6:7;
}
constexpr std::size_t gearBlock(const Program& p,GearCategory c) noexcept {
    return firstModuleIndex(p,c==GearCategory::drive?Module::overdrive:
        c==GearCategory::amplifier?Module::amplifier:Module::cabinet);
}
constexpr unsigned blockGearId(const Block& b,unsigned slot=7) noexcept {
    const float v=b.values[slot];
    for(unsigned i=0;i<gearModels;++i)if(v==float(i)*.25f)return i;
    return gearModels;
}
constexpr unsigned gearId(const Program& p,GearCategory c) noexcept {
    const auto i=gearBlock(p,c);
    return i==maxBlocks?gearModels:blockGearId(p.blocks[i],gearSlot(c));
}
constexpr bool validGear(const Program& p) noexcept {
    if(p.count>maxBlocks)return false;
    for(std::size_t i=0;i<p.count;++i){
        const auto& b=p.blocks[i];
        if((b.module==Module::overdrive||b.module==Module::amplifier||b.module==Module::cabinet)&&blockGearId(b)>=gearModels)return false;
        if(b.module==Module::cabinet&&(blockGearId(b,5)>=gearModels||blockGearId(b,6)>=gearModels))return false;
    }
    return true;
}
constexpr bool selectGear(const Program& p,GearCategory c,unsigned id,Program& out) noexcept {
    if(static_cast<unsigned>(c)>=gearCategories||id>=gearModels||validate(p)!=ProgramError::none||!validGear(p))return false;
    const auto i=gearBlock(p,c);if(i==maxBlocks)return false;
    out=p;out.blocks[i].values[gearSlot(c)]=float(id)*.25f;return true;
}
constexpr void migrateLegacyGear(Program& p) noexcept {
    for(std::size_t i=0;i<p.count&&i<maxBlocks;++i){
        auto& b=p.blocks[i];
        if(b.module==Module::overdrive||b.module==Module::amplifier||b.module==Module::cabinet)b.values[7]=0.f;
        if(b.module==Module::cabinet)b.values[5]=b.values[6]=0.f;
    }
}
constexpr const char* gearName(const Program& p,GearCategory c) noexcept {
    const auto i=gearId(p,c);return i<gearModels?gearNames[static_cast<unsigned>(c)][i]:"Unsupported model";
}
} // namespace armix::guitarfx
