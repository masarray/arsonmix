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
constexpr unsigned gearId(const Program& p,GearCategory c) noexcept {
    const float v=p.blocks[gearBlock(c)].values[gearSlot(c)];
    for(unsigned i=0;i<gearModels;++i)if(v==float(i)*.25f)return i;
    return gearModels;
}
constexpr bool validGear(const Program& p) noexcept {
    for(unsigned c=0;c<gearCategories;++c)if(gearId(p,static_cast<GearCategory>(c))>=gearModels)return false;
    return true;
}
constexpr bool selectGear(const Program& p,GearCategory c,unsigned id,Program& out) noexcept {
    if(static_cast<unsigned>(c)>=gearCategories||id>=gearModels||validate(p)!=ProgramError::none||p.count!=4||
        p.blocks[1].module!=Module::overdrive||p.blocks[2].module!=Module::amplifier||p.blocks[3].module!=Module::cabinet||!validGear(p))return false;
    out=p;out.blocks[gearBlock(c)].values[gearSlot(c)]=float(id)*.25f;return true;
}
constexpr void migrateLegacyGear(Program& p) noexcept {
    for(unsigned c=0;c<gearCategories;++c){const auto cat=static_cast<GearCategory>(c);p.blocks[gearBlock(cat)].values[gearSlot(cat)]=0.f;}
}
constexpr const char* gearName(const Program& p,GearCategory c) noexcept {
    const auto i=gearId(p,c);return i<gearModels?gearNames[static_cast<unsigned>(c)][i]:"Unsupported model";
}
} // namespace armix::guitarfx
