// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Parameters.h"
#include <array>
#include <string_view>
namespace armix::builtin_fx::enhancer {
struct Preset {std::string_view id,name; Parameters params;};
inline constexpr std::array<Preset,7> presets{{
 {"neutral","Neutral",Parameters::neutral()},
 {"signature","Signature Finish",Parameters{}},
 {"warm","Warm & Full",{.72f,.66f,.82f,.37f,.20f,0,true}},
 {"open","Open & Airy",{.72f,.39f,.40f,.87f,.55f,0,true}},
 {"punch","Punch & Definition",{.78f,.84f,.49f,.62f,.25f,0,true}},
 {"vocal","Vocal Focus",{.70f,.32f,.85f,.68f,.15f,0,true}},
 {"mixbus","Mix Bus",{.42f,.48f,.50f,.49f,.23f,0,true}}
}};
// V2 has an independent musical catalog. Neutral remains a DSP/test
// identity and a V1 compatibility preset, never a V2 factory choice.
enum class PresetGroup { signature, genre, mastering, creative };
struct MusicalPreset {PresetGroup group; std::string_view id,name; Parameters params;};
inline constexpr std::array<MusicalPreset,24> v2Presets{{
 {PresetGroup::signature,"signature","Signature Finish",Parameters{}},
 {PresetGroup::signature,"warm","Warm & Full",{.72f,.66f,.82f,.37f,.20f,-.4f,true}},
 {PresetGroup::signature,"open","Open & Airy",{.72f,.39f,.40f,.87f,.55f,-.4f,true}},
 {PresetGroup::signature,"punch","Punch & Definition",{.78f,.84f,.49f,.62f,.25f,-.7f,true}},
 {PresetGroup::genre,"pop","Modern Pop",{.68f,.68f,.52f,.72f,.48f,-.5f,true}},
 {PresetGroup::genre,"rock","Rock / Alternative",{.65f,.65f,.65f,.51f,.35f,-.5f,true}},
 {PresetGroup::genre,"hiphop","Hip-Hop / R&B",{.78f,.87f,.65f,.53f,.32f,-.8f,true}},
 {PresetGroup::genre,"edm","EDM / Dance",{.79f,.86f,.42f,.77f,.64f,-.9f,true}},
 {PresetGroup::genre,"jazz","Jazz / Soul",{.49f,.45f,.71f,.46f,.32f,-.2f,true}},
 {PresetGroup::genre,"acoustic","Acoustic / Folk",{.48f,.37f,.55f,.63f,.35f,-.2f,true}},
 {PresetGroup::genre,"ballad","Ballad / Karaoke",{.63f,.57f,.73f,.61f,.46f,-.4f,true}},
 {PresetGroup::genre,"dangdut","Dangdut / Koplo",{.76f,.85f,.61f,.64f,.37f,-.8f,true}},
 {PresetGroup::genre,"reggae","Reggae / Dub",{.71f,.89f,.70f,.37f,.44f,-.8f,true}},
 {PresetGroup::genre,"classical","Classical / Orchestral",{.40f,.35f,.48f,.58f,.33f,-.2f,true}},
 {PresetGroup::mastering,"master-clean","Clean Master",{.32f,.28f,.31f,.39f,.25f,-.2f,true}},
 {PresetGroup::mastering,"master-warm","Warm Analog Master",{.47f,.46f,.68f,.36f,.22f,-.4f,true}},
 {PresetGroup::mastering,"master-air","Silky Air Master",{.48f,.30f,.36f,.72f,.41f,-.4f,true}},
 {PresetGroup::mastering,"master-wide","Wide Stereo Master",{.51f,.44f,.43f,.55f,.64f,-.5f,true}},
 {PresetGroup::mastering,"vocal","Vocal Focus",{.70f,.32f,.85f,.68f,.15f,-.5f,true}},
 {PresetGroup::mastering,"mixbus","Mix Bus Glue",{.42f,.48f,.50f,.49f,.23f,-.3f,true}},
 {PresetGroup::creative,"horeg","Sound Horeg",{.94f,1.f,.82f,.66f,.49f,-2.2f,true}},
 {PresetGroup::creative,"horeg-deep","Sound Horeg Deep",{.91f,.98f,.94f,.37f,.29f,-2.4f,true}},
 {PresetGroup::creative,"cinema","Cinematic Wide",{.76f,.73f,.65f,.68f,.87f,-1.2f,true}},
 {PresetGroup::creative,"club","Club Bass Impact",{.87f,.94f,.53f,.74f,.55f,-1.5f,true}}
}};
constexpr bool validV2Catalog() {
    for(std::size_t i=0;i<v2Presets.size();++i){
        const auto& p=v2Presets[i];
        if(p.params.amount<=0.f||p.params.bass<=0.f||p.params.body<=0.f||p.params.detail<=0.f||p.params.width<=0.f||p.id.empty()||p.name.empty())return false;
        for(std::size_t j=0;j<i;++j)if(p.id==v2Presets[j].id||p.name==v2Presets[j].name)return false;
    }
    return true;
}
static_assert(validV2Catalog());
}
