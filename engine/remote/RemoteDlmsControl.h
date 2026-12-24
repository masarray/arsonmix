// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace armix::remote {
// A bounded projection of *accepted speaker design settings*, not physical
// port state, PCM output state, a second LMS graph, or a device rearm command.
// Opaque ordinal row token is valid only with the exact workspace/epoch/revision.
enum class DlmsField : std::uint8_t { gain, delay, ceiling, prepare };
struct DlmsOutputRow {
    std::uint64_t token=0;
    int section=0,side=0;
    double gainDb=0.,delayMs=0.,ceilingDbfs=0.;
    bool limiterEnabled=false;
    bool operator==(const DlmsOutputRow&)const=default;
};
struct DlmsView {
    std::uint64_t workspace=0,epoch=0,revision=0;
    bool editable=false;
    std::vector<DlmsOutputRow> rows;
    bool preparable=false;
    bool operator==(const DlmsView&)const=default;
};
struct DlmsRequest {
    std::uint64_t ticket=0,workspace=0,epoch=0,revision=0,token=0;
    DlmsField field=DlmsField::gain;
    double value=0.;
};
struct DlmsAck {std::uint64_t ticket=0;bool accepted=false;std::uint64_t revision=0;};
inline constexpr std::size_t dlmsMaxRows=64;
inline bool dlmsValueAllowed(DlmsField field,double value)noexcept{
    if(!std::isfinite(value))return false;
    switch(field){
        case DlmsField::gain:return value>=-60.&&value<=6.;
        case DlmsField::delay:return value>=0.&&value<=500.;
        case DlmsField::ceiling:return value>=-60.&&value<=0.;
        case DlmsField::prepare:return value==0.;
    }
    return false;
}
inline bool validDlmsView(const DlmsView& v){
    if(v.rows.empty())return v.preparable&&!v.editable;
    if(v.preparable||v.rows.size()>dlmsMaxRows)return false;
    for(std::size_t i=0;i<v.rows.size();++i){
        const auto& r=v.rows[i];
        if(r.token!=i+1||r.section<0||r.section>=16||r.side<0||r.side>1||
           !dlmsValueAllowed(DlmsField::gain,r.gainDb)||!dlmsValueAllowed(DlmsField::delay,r.delayMs)||
           !dlmsValueAllowed(DlmsField::ceiling,r.ceilingDbfs))return false;
    }
    return true;
}
inline bool dlmsUInt(std::string_view s,std::uint64_t& n)noexcept{
    if(s.empty()||s.size()>20||(s.size()>1&&s.front()=='0'))return false;
    const auto result=std::from_chars(s.data(),s.data()+s.size(),n);
    return result.ec==std::errc{}&&result.ptr==s.data()+s.size();
}
inline bool dlmsNumber(std::string_view s,double& n)noexcept{
    if(s.empty()||s.size()>32)return false;
    const auto result=std::from_chars(s.data(),s.data()+s.size(),n,std::chars_format::general);
    return result.ec==std::errc{}&&result.ptr==s.data()+s.size()&&std::isfinite(n);
}
inline std::string dlmsDecimal(double n){
    std::array<char,40> buf{};
    const auto result=std::to_chars(buf.data(),buf.data()+buf.size(),n,std::chars_format::general,17);
    return result.ec==std::errc{}?std::string(buf.data(),result.ptr):std::string{};
}
inline std::string_view dlmsTake(std::string_view& s){
    const auto split=s.find('\t');const auto next=s.substr(0,split);
    if(split==std::string_view::npos)s={};else s.remove_prefix(split+1);
    return next;
}
inline bool dlmsHasExactFields(std::string_view s,std::size_t fields)noexcept{
    if(s.empty()||s.back()=='\t')return false;
    std::size_t count=1;for(char c:s)if(c=='\t')++count;
    return count==fields;
}
inline std::string encodeDlmsView(const DlmsView& v){
    if(!validDlmsView(v))return {};
    if(v.preparable)return "DLMS_PREPARE_STATE\t"+std::to_string(v.workspace)+"\t"+std::to_string(v.epoch)+"\t"+std::to_string(v.revision);
    std::string s="DLMS_STATE\t"+std::to_string(v.workspace)+"\t"+std::to_string(v.epoch)+"\t"+
        std::to_string(v.revision)+"\t"+(v.editable?"1":"0")+"\t"+std::to_string(v.rows.size());
    for(const auto& r:v.rows)s+="\t"+std::to_string(r.token)+"\t"+std::to_string(r.section)+"\t"+
        std::to_string(r.side)+"\t"+dlmsDecimal(r.gainDb)+"\t"+dlmsDecimal(r.delayMs)+"\t"+
        dlmsDecimal(r.ceilingDbfs)+"\t"+(r.limiterEnabled?"1":"0");
    return s;
}
inline std::optional<DlmsView> decodeDlmsView(std::string_view wire){
    if(wire.size()>12*1024)return {};
    DlmsView v;std::uint64_t editable=0,count=0;
    if(wire.starts_with("DLMS_PREPARE_STATE\t")){
        if(!dlmsHasExactFields(wire,4))return {};
        (void)dlmsTake(wire);v.preparable=true;
        if(!dlmsUInt(dlmsTake(wire),v.workspace)||!dlmsUInt(dlmsTake(wire),v.epoch)||!dlmsUInt(dlmsTake(wire),v.revision))return {};
        return v;
    }
    if(dlmsTake(wire)!="DLMS_STATE"||!dlmsUInt(dlmsTake(wire),v.workspace)||!dlmsUInt(dlmsTake(wire),v.epoch)||
       !dlmsUInt(dlmsTake(wire),v.revision)||!dlmsUInt(dlmsTake(wire),editable)||editable>1||
       !dlmsUInt(dlmsTake(wire),count)||!count||count>dlmsMaxRows||
       !dlmsHasExactFields(wire,static_cast<std::size_t>(count)*7))return {};
    v.editable=editable!=0;v.rows.reserve(static_cast<std::size_t>(count));
    for(std::uint64_t i=0;i<count;++i){
        DlmsOutputRow row;std::uint64_t section=0,side=0,enabled=0;
        if(!dlmsUInt(dlmsTake(wire),row.token)||!dlmsUInt(dlmsTake(wire),section)||section>=16||
           !dlmsUInt(dlmsTake(wire),side)||side>1||!dlmsNumber(dlmsTake(wire),row.gainDb)||
           !dlmsNumber(dlmsTake(wire),row.delayMs)||!dlmsNumber(dlmsTake(wire),row.ceilingDbfs)||
           !dlmsUInt(dlmsTake(wire),enabled)||enabled>1)return {};
        row.section=static_cast<int>(section);row.side=static_cast<int>(side);row.limiterEnabled=enabled!=0;
        v.rows.push_back(row);
    }
    return wire.empty()&&validDlmsView(v)?std::optional<DlmsView>(std::move(v)):std::nullopt;
}
inline std::string encodeDlmsRequest(const DlmsRequest& q){
    if(!q.ticket||(q.field==DlmsField::prepare?q.token!=0:(!q.token||q.token>dlmsMaxRows))||!dlmsValueAllowed(q.field,q.value))return {};
    return "DLMS_SET\t"+std::to_string(q.ticket)+"\t"+std::to_string(q.workspace)+"\t"+
        std::to_string(q.epoch)+"\t"+std::to_string(q.revision)+"\t"+std::to_string(q.token)+"\t"+
        std::to_string(static_cast<unsigned>(q.field))+"\t"+dlmsDecimal(q.value);
}
inline std::optional<DlmsRequest> decodeDlmsRequest(std::string_view s){
    if(s.size()>256||!dlmsHasExactFields(s,8)||dlmsTake(s)!="DLMS_SET")return {};
    DlmsRequest q;std::uint64_t field=0;
    if(!dlmsUInt(dlmsTake(s),q.ticket)||!q.ticket||!dlmsUInt(dlmsTake(s),q.workspace)||
       !dlmsUInt(dlmsTake(s),q.epoch)||!dlmsUInt(dlmsTake(s),q.revision)||!dlmsUInt(dlmsTake(s),q.token)||
       q.token>dlmsMaxRows||!dlmsUInt(dlmsTake(s),field)||field>3||!dlmsNumber(dlmsTake(s),q.value))return {};
    q.field=static_cast<DlmsField>(field);return (q.field==DlmsField::prepare?q.token==0:q.token!=0)&&dlmsValueAllowed(q.field,q.value)?std::optional<DlmsRequest>(q):std::nullopt;
}
inline std::string encodeDlmsAck(const DlmsAck& a){
    return "DLMS_ACK\t"+std::to_string(a.ticket)+"\t"+(a.accepted?"1":"0")+"\t"+std::to_string(a.revision);
}
inline std::optional<DlmsAck> decodeDlmsAck(std::string_view s){
    if(s.size()>96||!dlmsHasExactFields(s,4)||dlmsTake(s)!="DLMS_ACK")return {};
    DlmsAck a;std::uint64_t accepted=0;
    if(!dlmsUInt(dlmsTake(s),a.ticket)||!a.ticket||!dlmsUInt(dlmsTake(s),accepted)||accepted>1||
       !dlmsUInt(dlmsTake(s),a.revision))return {};
    a.accepted=accepted!=0;return a;
}
class DlmsGateway final{
public:
    using Read=std::function<std::optional<DlmsView>()>;
    using Write=std::function<bool(const DlmsRequest&)>;
    void bind(Read read,Write write){read_=std::move(read);write_=std::move(write);}
    std::optional<DlmsView> state(std::uint64_t workspace)const{
        if(!read_)return {};
        auto v=read_();
        if(!v||v->workspace!=workspace||!validDlmsView(*v))return {};
        v->editable=v->editable&&bool(write_)&&v->revision!=UINT64_MAX;
        v->preparable=v->preparable&&bool(write_)&&v->revision!=UINT64_MAX;
        return validDlmsView(*v)?v:std::nullopt;
    }
    DlmsAck apply(const DlmsRequest& q,std::uint64_t workspace)const{
        DlmsAck a{q.ticket,false,0};const auto before=state(workspace);
        if(!q.ticket||!before||q.workspace!=workspace||q.epoch!=before->epoch||q.revision!=before->revision||!dlmsValueAllowed(q.field,q.value))return a;
        if(q.field==DlmsField::prepare){
            if(!before->preparable||q.token!=0||!write_(q))return a;
            const auto after=state(workspace);
            if(!after||after->epoch!=q.epoch||after->revision!=q.revision+1||after->preparable||after->rows.size()!=8)return a;
            for(std::size_t i=0;i<8;++i)if(after->rows[i].section!=static_cast<int>(i/2)||after->rows[i].side!=static_cast<int>(i%2))return a;
            a.revision=after->revision;a.accepted=true;return a;
        }
        if(!before->editable||!q.token||q.token>before->rows.size())return a;
        a.revision=before->revision;
        if(!write_(q))return a;
        const auto after=state(workspace);
        if(!after||after->epoch!=q.epoch||after->revision!=q.revision+1||after->rows.size()!=before->rows.size())return a;
        // Existing owner is synchronous; ACK only after exact accepted field
        // readback and invariant untouched rows, not dispatch/attempt alone.
        auto expected=*before;auto& row=expected.rows[static_cast<std::size_t>(q.token-1)];
        switch(q.field){
            case DlmsField::gain:row.gainDb=q.value;break;
            case DlmsField::delay:row.delayMs=q.value;break;
            case DlmsField::ceiling:row.ceilingDbfs=q.value;break;
            case DlmsField::prepare:return a;
        }
        a.revision=after->revision;a.accepted=after->rows==expected.rows;return a;
    }
private:
    Read read_;Write write_;
};
} // namespace armix::remote
