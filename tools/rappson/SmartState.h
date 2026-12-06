// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PresetState.h"
namespace rappson {
constexpr bool smartParameter(Param p)noexcept{
    return index(p)<=index(Param::bypass)||(index(p)>=index(Param::note0)&&index(p)<=index(Param::note11));
}
inline Snapshot smartDefaults(){
    auto s=cleanStartSnapshot();s[index(Param::humanize)]=70.f;s[index(Param::retune)]=3.f;return s;
}
inline bool validSmartSnapshot(const Snapshot& s)noexcept{
    if(!validSnapshot(s))return false;
    const auto defaults=smartDefaults();
    for(unsigned i=0;i<s.size();++i)if(!smartParameter(static_cast<Param>(i))&&s[i]!=defaults[i])return false;
    return true;
}
inline constexpr std::array<std::string_view,5> smartFactoryNames{"Freestyle","Hard Lock","Natural","Tight Lead","Expressive"};
inline Snapshot smartFactoryPreset(unsigned i){
    constexpr float retune[]{3,0,18,1,9},humanize[]{70,0,85,35,100};
    auto s=smartDefaults();i=i<5?i:0;s[index(Param::retune)]=retune[i];s[index(Param::humanize)]=humanize[i];return s;
}
inline bool validSmartProfile(unsigned id)noexcept{return id<8&&(id&1u)!=0;}
}
