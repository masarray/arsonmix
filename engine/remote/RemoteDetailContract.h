// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "RemoteWireCodec.h"
#include <array>
#include <string>
#include <string_view>
#include <charconv>
#include <cmath>
#include <optional>
#include <algorithm>

namespace armix::remote {
// Separate explicit edit vocabulary; not a string-to-native-action tunnel.
enum class DetailKind : std::uint8_t {rackPower,slotPower,addFx,removeFx,moveFx,
    routePrimary,addSend,removeSend,sendTap,sendGain,sendEnabled};
constexpr std::array<DetailKind,11> detailKinds{DetailKind::rackPower,DetailKind::slotPower,DetailKind::addFx,
    DetailKind::removeFx,DetailKind::moveFx,DetailKind::routePrimary,DetailKind::addSend,DetailKind::removeSend,
    DetailKind::sendTap,DetailKind::sendGain,DetailKind::sendEnabled};
constexpr std::string_view detailName(DetailKind k)noexcept{
    switch(k){
        case DetailKind::rackPower:return "RACK_POWER";
        case DetailKind::slotPower:return "SLOT_POWER";
        case DetailKind::addFx:return "ADD_FX";
        case DetailKind::removeFx:return "REMOVE_FX";
        case DetailKind::moveFx:return "MOVE_FX";
        case DetailKind::routePrimary:return "ROUTE_PRIMARY";
        case DetailKind::addSend:return "ADD_SEND";
        case DetailKind::removeSend:return "REMOVE_SEND";
        case DetailKind::sendTap:return "SEND_TAP";
        case DetailKind::sendGain:return "SEND_GAIN";
        case DetailKind::sendEnabled:return "SEND_ENABLED";
    }
    return {};
}
template<std::size_t N> struct DetailToken final {
    std::array<char,N> data{};std::uint16_t size=0;
    constexpr bool assign(std::string_view s)noexcept{
        if(s.size()>N)return false;
        for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c==':'))return false;
        size=std::uint16_t(s.size());
        for(std::size_t i=0;i<s.size();++i)data[i]=s[i];
        return true;
    }
    constexpr std::string_view view()const noexcept{return size<=N?std::string_view(data.data(),size):std::string_view{};}
};
struct DetailIntent final {
    Revision observed{};
    std::uint64_t sequence=0,channel=0,edge=0,destination=0,fence=0;
    std::uint32_t slot=0,toSlot=0;
    DetailKind kind{};
    bool enabled=false,pre=false;
    double gainDb=0.;
    DetailToken<128> instance,catalog;
};
constexpr bool validDetail(const DetailIntent& q)noexcept{
    if(!q.sequence||!q.observed.valid()||!q.channel||!q.fence||detailName(q.kind).empty()||
       !(q.gainDb>=-60.&&q.gainDb<=6.))return false;
    const bool noEdge=q.edge==0,noDest=q.destination==0,noInstance=q.instance.view().empty(),noCatalog=q.catalog.view().empty();
    const bool noSlots=q.slot==0&&q.toSlot==0;
    switch(q.kind){
        case DetailKind::rackPower:return noEdge&&noDest&&noInstance&&noCatalog&&noSlots&&!q.pre&&q.gainDb==0.;
        case DetailKind::slotPower:return noEdge&&noDest&&!noInstance&&noCatalog&&q.slot<8&&!q.toSlot&&!q.pre&&q.gainDb==0.;
        case DetailKind::addFx:return noEdge&&noDest&&noInstance&&!noCatalog&&q.slot<8&&!q.toSlot&&!q.enabled&&!q.pre&&q.gainDb==0.;
        case DetailKind::removeFx:return noEdge&&noDest&&!noInstance&&noCatalog&&q.slot<8&&!q.toSlot&&!q.enabled&&!q.pre&&q.gainDb==0.;
        case DetailKind::moveFx:return noEdge&&noDest&&!noInstance&&noCatalog&&q.slot<8&&q.toSlot<8&&q.slot!=q.toSlot&&!q.enabled&&!q.pre&&q.gainDb==0.;
        case DetailKind::routePrimary:case DetailKind::addSend:
            return noEdge&&!noDest&&q.destination!=q.channel&&noInstance&&noCatalog&&noSlots&&!q.enabled&&!q.pre&&q.gainDb==0.;
        case DetailKind::removeSend:
            return !noEdge&&noDest&&noInstance&&noCatalog&&noSlots&&!q.enabled&&!q.pre&&q.gainDb==0.;
        case DetailKind::sendTap:
            return !noEdge&&noDest&&noInstance&&noCatalog&&noSlots&&!q.enabled&&q.gainDb==0.;
        case DetailKind::sendGain:
            return !noEdge&&noDest&&noInstance&&noCatalog&&noSlots&&!q.enabled&&!q.pre;
        case DetailKind::sendEnabled:
            return !noEdge&&noDest&&noInstance&&noCatalog&&noSlots&&!q.pre&&q.gainDb==0.;
    }
    return false;
}
inline std::optional<DetailIntent> decodeDetailEdit(std::string_view text)noexcept{
    std::array<std::string_view,18> f{};std::size_t count=0;
    while(true){
        if(count==f.size())return {};
        auto tab=text.find('\t');f[count++]=text.substr(0,tab);
        if(tab==text.npos)break;
        text.remove_prefix(tab+1);
    }
    if(count!=f.size()||f[0]!="EDIT")return {};
    DetailIntent q;std::uint64_t slot=0,toSlot=0;
    if(!decimal(f[1],q.sequence)||!decimal(f[2],q.observed.workspace)||!decimal(f[3],q.observed.device)||
       !decimal(f[4],q.observed.graph)||!decimal(f[5],q.observed.roster)||!decimal(f[6],q.fence)||
       !decimal(f[8],q.channel)||!decimal(f[9],q.edge)||!decimal(f[10],q.destination)||
       !decimal(f[11],slot)||slot>UINT32_MAX||!decimal(f[12],toSlot)||toSlot>UINT32_MAX||
       (f[13]!="0"&&f[13]!="1")||(f[14]!="0"&&f[14]!="1")||
       !q.instance.assign(f[16])||!q.catalog.assign(f[17]))return {};
    q.slot=std::uint32_t(slot);q.toSlot=std::uint32_t(toSlot);q.enabled=f[13]=="1";q.pre=f[14]=="1";
    const auto kind=std::find_if(detailKinds.begin(),detailKinds.end(),[&](auto k){return detailName(k)==f[7];});
    if(kind==detailKinds.end()||f[15].empty()||f[15].size()>32)return {};
    q.kind=*kind;const auto number=std::from_chars(f[15].data(),f[15].data()+f[15].size(),q.gainDb);
    if(number.ec!=std::errc{}||number.ptr!=f[15].data()+f[15].size()||!validDetail(q))return {};
    return q;
}
inline std::string encodeDetailEdit(const DetailIntent& q){
    if(!validDetail(q))return {};
    std::array<char,48> db{};const auto n=std::to_chars(db.data(),db.data()+db.size(),q.gainDb,std::chars_format::general,12);
    if(n.ec!=std::errc{})return {};
    const auto& r=q.observed;
    return "EDIT\t"+std::to_string(q.sequence)+"\t"+std::to_string(r.workspace)+"\t"+std::to_string(r.device)+"\t"+
      std::to_string(r.graph)+"\t"+std::to_string(r.roster)+"\t"+std::to_string(q.fence)+"\t"+
      std::string(detailName(q.kind))+"\t"+std::to_string(q.channel)+"\t"+std::to_string(q.edge)+"\t"+
      std::to_string(q.destination)+"\t"+std::to_string(q.slot)+"\t"+std::to_string(q.toSlot)+"\t"+
      (q.enabled?"1":"0")+"\t"+(q.pre?"1":"0")+"\t"+std::string(db.data(),n.ptr)+"\t"+
      std::string(q.instance.view())+"\t"+std::string(q.catalog.view());
}
inline bool decodeDetailPage(std::string_view s,std::uint64_t& channel,std::uint64_t& page)noexcept{
    if(!s.starts_with("DETAIL\t"))return false;
    s.remove_prefix(7);
    const auto tab=s.find('\t');return tab!=s.npos&&decimal(s.substr(0,tab),channel)&&channel&&decimal(s.substr(tab+1),page)&&page<=32;
}
inline bool decodeDetailResult(std::string_view s,std::uint64_t& sequence)noexcept{
    return s.starts_with("RESULT\t")&&decimal(s.substr(7),sequence)&&sequence;
}
} // namespace armix::remote
