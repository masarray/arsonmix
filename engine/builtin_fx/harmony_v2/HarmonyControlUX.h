// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyV2Parameters.h"
#include <charconv>
#include <string_view>
#include <optional>
#include <algorithm>
namespace arsonmix::harmony_v2 {
// UI policy only. Canonical ranges and normalized host automation are unchanged.
constexpr bool editableParameter(std::size_t index, Mode mode) noexcept {
    return index<parameterSpecs.size() &&
        (mode!=Mode::shift || (index!=0&&index!=1&&index!=2&&index!=6));
}
inline std::string_view trimControlText(std::string_view s) noexcept {
    while(!s.empty()&&(s.front()==' '||s.front()=='\t'))s.remove_prefix(1);
    while(!s.empty()&&(s.back()==' '||s.back()=='\t'))s.remove_suffix(1);
    return s;
}
inline std::optional<float> parseControlValue(std::size_t index,std::string_view input) noexcept {
    if(index<3||index>10)return {};
    auto s=trimControlText(input);
    if(index==7&&(s=="off"||s=="Off"||s=="OFF"))return 0.f;
    float factor=(index==4||index==5||index==6||index==9)?.01f:1.f;
    const auto strip=[&](std::string_view suffix){
        if(s.size()<suffix.size()||s.substr(s.size()-suffix.size())!=suffix)return false;
        s=trimControlText(s.substr(0,s.size()-suffix.size()));return true;
    };
    if(index==7||index==8){if(strip("kHz")||strip("khz"))factor=1000.f;else (void)(strip("Hz")||strip("hz"));}
    else if(index==3)(void)strip("st");
    else if(index==10)(void)(strip("dB")||strip("db"));
    else (void)strip("%");
    if(!s.empty()&&s.front()=='+')s.remove_prefix(1);
    if(s.empty())return {};
    float v=0.f;const auto result=std::from_chars(s.data(),s.data()+s.size(),v,std::chars_format::general);
    if(result.ec!=std::errc{}||result.ptr!=s.data()+s.size()||!std::isfinite(v))return {};
    v*=factor;const auto& spec=parameterSpecs[index];
    if(!std::isfinite(v)||v<spec.low-.000001f||v>spec.high+.000001f)return {};
    v=std::clamp(v,spec.low,spec.high);
    if(spec.step>0.f)v=std::clamp(spec.low+std::round((v-spec.low)/spec.step)*spec.step,spec.low,spec.high);
    return v;
}
}
