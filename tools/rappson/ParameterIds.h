// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ParameterPort.h"
#include <string_view>
namespace rappson {
// Stable persisted/automation IDs; never derive these from enum ordinals.
inline constexpr auto parameterIds=std::to_array<std::string_view>({
    "tune.retune", "tune.humanize", "global.output", "global.mix", "tune.input", "tune.key", "tune.scale",
    "tune.enabled", "tune.formant", "global.bypass", "tune.learn", "motion.trigger", "fx.enabled", "fx.solo",
    "fx.pitch_throat.enabled", "fx.breath.enabled", "fx.duet.enabled", "fx.slot1.enabled", "fx.slot2.enabled", "fx.slot3.enabled", "fx.slot4.enabled",
    "fx.slot1.mix", "fx.slot2.mix", "fx.slot3.mix", "fx.slot4.mix", "motion.rate", "motion.gate", "motion.mix", "motion.sync", "motion.play", "motion.scale_lock",
    "motion.step1", "motion.step2", "motion.step3", "motion.step4", "motion.step5", "motion.step6", "motion.step7", "motion.step8",
    "scale.c", "scale.cs", "scale.d", "scale.ds", "scale.e", "scale.f", "scale.fs", "scale.g", "scale.gs", "scale.a", "scale.as", "scale.b",
    "fx.order", "fx.selected",
    "fx.pitch_throat.x", "fx.breath.x", "fx.duet.x", "fx.slot1.x", "fx.slot2.x", "fx.slot3.x", "fx.slot4.x",
    "fx.pitch_throat.y", "fx.breath.y", "fx.duet.y", "fx.slot1.y", "fx.slot2.y", "fx.slot3.y", "fx.slot4.y", "motion.loop"
});
static_assert(parameterIds.size()==index(Param::count));
constexpr bool uniqueParameterIds(){
    for(std::size_t i=0;i<parameterIds.size();++i){
        if(parameterIds[i].empty())return false;
        for(std::size_t j=0;j<i;++j)if(parameterIds[i]==parameterIds[j])return false;
    }
    return true;
}
static_assert(uniqueParameterIds());
constexpr std::string_view parameterId(Param p){return parameterIds[index(p)];}
}
