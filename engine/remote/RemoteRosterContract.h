// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RemoteWireCodec.h"
#include <array>
#include <string>
#include <string_view>
#include <charconv>
#include <optional>
#include <algorithm>
namespace armix::remote {
enum class RosterKind : std::uint8_t {createInput,createAux,createFx,createGroup,deleteStrip,renameStrip,setStereo,setInputGain,setPolarity};
constexpr std::array<RosterKind,9> rosterKinds{RosterKind::createInput,RosterKind::createAux,RosterKind::createFx,RosterKind::createGroup,RosterKind::deleteStrip,RosterKind::renameStrip,RosterKind::setStereo,RosterKind::setInputGain,RosterKind::setPolarity};
constexpr std::string_view rosterKindName(RosterKind k) noexcept {
    switch(k){
        case RosterKind::createInput:return "CREATE_INPUT";
        case RosterKind::createAux:return "CREATE_AUX";
        case RosterKind::createFx:return "CREATE_FX";
        case RosterKind::createGroup:return "CREATE_GROUP";
        case RosterKind::deleteStrip:return "DELETE_STRIP";
        case RosterKind::renameStrip:return "RENAME_STRIP";
        case RosterKind::setStereo:return "SET_STEREO";
        case RosterKind::setInputGain:return "SET_INPUT_GAIN";
        case RosterKind::setPolarity:return "SET_POLARITY";
    }return {};
}
constexpr bool rosterCreation(RosterKind k)noexcept{return k==RosterKind::createInput||k==RosterKind::createAux||k==RosterKind::createFx||k==RosterKind::createGroup;}
inline bool validRosterUtf8(std::string_view s) noexcept {
    std::size_t i=0;
    while(i<s.size()){
        const auto a=static_cast<unsigned char>(s[i++]);
        if(a<0x80){if(a<32||a==127)return false;continue;}
        unsigned more=0;std::uint32_t cp=0,min=0;
        if(a>=0xc2&&a<=0xdf){more=1;cp=a&31;min=0x80;}
        else if(a>=0xe0&&a<=0xef){more=2;cp=a&15;min=0x800;}
        else if(a>=0xf0&&a<=0xf4){more=3;cp=a&7;min=0x10000;}
        else return false;
        if(i+more>s.size())return false;
        while(more--){const auto b=static_cast<unsigned char>(s[i++]);if((b&0xc0)!=0x80)return false;cp=(cp<<6)|(b&63);}
        if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return false;
    }return true;
}
struct RosterName {
    std::array<char,96> bytes{};
    std::uint8_t count=0;
    bool assign(std::string_view input)noexcept{
        if(input.size()>bytes.size()||!validRosterUtf8(input))return false;
        count=static_cast<std::uint8_t>(input.size());
        std::copy(input.begin(),input.end(),bytes.begin());return true;
    }
    std::string_view view()const noexcept{return count<=bytes.size()?std::string_view(bytes.data(),count):std::string_view{};}
};
struct RosterIntent {
    Revision observed{};
    std::uint64_t sequence=0,fence=0,channel=0;
    RosterKind kind{};
    bool enabled=false;
    double value=0.;
    RosterName name;
};
inline bool validRosterIntent(const RosterIntent& q)noexcept{
    if(!q.sequence||!q.observed.valid()||!q.fence||rosterKindName(q.kind).empty()||q.name.count>q.name.bytes.size()||!(q.value>=-24.&&q.value<=24.))return false;
    RosterName checked;
    if(!checked.assign(q.name.view()))return false;
    if(rosterCreation(q.kind))return !q.channel&&!q.enabled&&q.value==0.&&q.name.view().empty();
    if(!q.channel)return false;
    switch(q.kind){
        case RosterKind::deleteStrip:return !q.enabled&&q.value==0.&&q.name.view().empty();
        case RosterKind::renameStrip:return !q.enabled&&q.value==0.&&!q.name.view().empty();
        case RosterKind::setStereo:case RosterKind::setPolarity:return q.value==0.&&q.name.view().empty();
        case RosterKind::setInputGain:return !q.enabled&&q.name.view().empty();
        default:return false;
    }
}
inline std::optional<RosterIntent> decodeRosterEdit(std::string_view text)noexcept{
    std::array<std::string_view,12> f{};std::size_t count=0;
    while(true){if(count==f.size())return {};auto tab=text.find('\t');f[count++]=text.substr(0,tab);if(tab==text.npos)break;text.remove_prefix(tab+1);}
    if(count!=f.size()||f[0]!="ROSTER_EDIT")return {};
    RosterIntent q;
    if(!decimal(f[1],q.sequence)||!decimal(f[2],q.observed.workspace)||!decimal(f[3],q.observed.device)||
       !decimal(f[4],q.observed.graph)||!decimal(f[5],q.observed.roster)||!decimal(f[6],q.fence)||
       !decimal(f[8],q.channel)||(f[9]!="0"&&f[9]!="1")||!q.name.assign(f[11])||f[10].empty()||f[10].size()>32)return {};
    const auto kind=std::find_if(rosterKinds.begin(),rosterKinds.end(),[&](auto k){return rosterKindName(k)==f[7];});
    if(kind==rosterKinds.end())return {};
    q.kind=*kind;q.enabled=f[9]=="1";
    const auto n=std::from_chars(f[10].data(),f[10].data()+f[10].size(),q.value);
    if(n.ec!=std::errc{}||n.ptr!=f[10].data()+f[10].size()||!validRosterIntent(q))return {};
    return q;
}
inline std::string encodeRosterEdit(const RosterIntent& q){
    if(!validRosterIntent(q))return {};
    std::array<char,48> value{};const auto n=std::to_chars(value.data(),value.data()+value.size(),q.value,std::chars_format::general,12);
    if(n.ec!=std::errc{})return {};
    const auto& r=q.observed;
    return "ROSTER_EDIT\t"+std::to_string(q.sequence)+"\t"+std::to_string(r.workspace)+"\t"+std::to_string(r.device)+"\t"+
        std::to_string(r.graph)+"\t"+std::to_string(r.roster)+"\t"+std::to_string(q.fence)+"\t"+std::string(rosterKindName(q.kind))+
        "\t"+std::to_string(q.channel)+"\t"+(q.enabled?"1":"0")+"\t"+std::string(value.data(),n.ptr)+"\t"+std::string(q.name.view());
}
inline bool decodeRosterPage(std::string_view s,std::uint64_t& page)noexcept{
    return s.starts_with("ROSTER\t")&&decimal(s.substr(7),page)&&page<32;
}
inline bool decodeRosterResult(std::string_view s,std::uint64_t& seq)noexcept{
    return s.starts_with("ROSTER_RESULT\t")&&decimal(s.substr(14),seq)&&seq;
}
} // namespace armix::remote
