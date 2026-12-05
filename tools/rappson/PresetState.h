// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ParameterIds.h"
#include <charconv>
#include <limits>
#include <string>

namespace rappson {
// Strict, locale-independent, versioned state. No partial restore on parse error.
inline std::string encodeSnapshot(const Snapshot& s){
    if(!validSnapshot(s))return {};
    std::string out="RAPPSON_STATE_1\n";
    char buf[64];
    for(std::size_t i=0;i<s.size();++i){
        out+=parameterIds[i];out+='=';
        auto result=std::to_chars(buf,buf+sizeof(buf),s[i],std::chars_format::general,std::numeric_limits<float>::max_digits10);
        if(result.ec!=std::errc{})return {};
        out.append(buf,result.ptr);out+='\n';
    }
    return out;
}
inline bool decodeSnapshot(std::string_view text,Snapshot& destination){
    constexpr std::string_view header="RAPPSON_STATE_1\n";
    if(text.size()>16384||!text.starts_with(header))return false;
    text.remove_prefix(header.size());
    Snapshot candidate{};std::array<bool,index(Param::count)> seen{};
    while(!text.empty()){
        const auto end=text.find('\n');if(end==std::string_view::npos)return false;
        auto line=text.substr(0,end);text.remove_prefix(end+1);
        const auto split=line.find('=');if(split==std::string_view::npos)return false;
        const auto id=line.substr(0,split),number=line.substr(split+1);
        auto it=std::find(parameterIds.begin(),parameterIds.end(),id);
        if(it==parameterIds.end()||number.empty())return false;
        const auto i=static_cast<std::size_t>(it-parameterIds.begin());if(seen[i])return false;
        const auto result=std::from_chars(number.data(),number.data()+number.size(),candidate[i],std::chars_format::general);
        if(result.ec!=std::errc{}||result.ptr!=number.data()+number.size())return false;
        seen[i]=true;
    }
    if(std::find(seen.begin(),seen.end(),false)!=seen.end()||!validSnapshot(candidate))return false;
    destination=candidate;return true;
}
// Audition/transport and editor focus do not define a sound preset.
inline Snapshot soundSnapshot(Snapshot s) noexcept {
    for(auto p:{Param::fxSelected,Param::learn,Param::play,Param::solo})s[index(p)]=range(p).initial;
    return s;
}
inline constexpr std::array<std::string_view,5> motionPatternNames{"Trap Octave","Minor Bounce","Double Pulse","Rising Flow","Octave Drop"};
inline constexpr std::array<std::array<int,8>,5> motionPatterns{{
    {{0,0,3,7,0,3,10,7}},{{0,3,0,7,0,3,0,10}},{{0,0,12,12,0,0,-12,-12}},
    {{0,2,4,5,7,9,11,12}},{{12,7,3,0,0,-5,-7,-12}}
}};
inline int motionPatternIndex(const Snapshot& s) noexcept {
    for(unsigned n=0;n<motionPatterns.size();++n){
        bool equal=true;for(unsigned i=0;i<8;++i)equal=equal&&s[index(offset(Param::step0,i))]==static_cast<float>(motionPatterns[n][i]);
        if(equal)return static_cast<int>(n);
    }
    return -1;
}
inline constexpr std::array<std::string_view,5> factoryNames{"Trap Lead","Drill Dark","Cloud Rap","Robotic Flow","Double Stack"};
// New host/preview sessions start with tuning only. Existing serialized states
// and named creative presets retain their original explicit FX settings.
inline Snapshot cleanStartSnapshot(){
    PreviewPort p;
    p.write(Param::fxOn,0);
    for(unsigned i=1;i<7;++i)p.write(offset(Param::fx0,i),0);
    return p.capture();
}
inline Snapshot factoryPreset(unsigned i){
    PreviewPort p;
    constexpr float retune[]{3,0,12,0,25},humanize[]{24,0,50,0,75};
    i=i<factoryNames.size()?i:0;
    p.write(Param::retune,retune[i]);p.write(Param::humanize,humanize[i]);
    if(i==1)p.write(Param::fxX0,-5);
    if(i==2)p.write(Param::mix2,45);
    if(i==3)p.write(Param::fxX0,12);
    if(i==4)p.write(Param::fxX2,20);
    return p.capture();
}
}
