// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/browser/BrowserMediaTransport.h"
#include <array>
#include <charconv>
#include <functional>
#include <string>
#include <string_view>

namespace armix::remote {
using BrowserTransportResult=armix::browser::MediaTransportResult;
using BrowserMediaObservation=armix::browser::MediaTransportObservation;
struct BrowserTransportView final {
    std::uint64_t workspace=0,context=0,revision=0;
    bool ready=false,busy=false;
    BrowserTransportResult result=BrowserTransportResult::idle;
    bool operator==(const BrowserTransportView&)const=default;
};
struct BrowserTransportAck final {
    std::uint64_t ticket=0;
    BrowserTransportResult result=BrowserTransportResult::outcomeUnknown;
};
struct BrowserTransportIntent final {
    std::uint64_t sequence=0,workspace=0,context=0,revision=0;
};
constexpr std::string_view browserTransportName(BrowserTransportResult r)noexcept{
    switch(r){
        case BrowserTransportResult::idle:return "IDLE";
        case BrowserTransportResult::pending:return "PENDING";
        case BrowserTransportResult::playing:return "PLAYING";
        case BrowserTransportResult::paused:return "PAUSED";
        case BrowserTransportResult::rejected:return "REJECTED";
        case BrowserTransportResult::unavailable:return "UNAVAILABLE";
        case BrowserTransportResult::blocked:return "BLOCKED";
        case BrowserTransportResult::outcomeUnknown:return "OUTCOME_UNKNOWN";
    }
    return "OUTCOME_UNKNOWN";
}
inline std::optional<BrowserTransportResult> browserTransportResult(std::string_view s)noexcept{
    for(auto r:{BrowserTransportResult::idle,BrowserTransportResult::pending,BrowserTransportResult::playing,
                BrowserTransportResult::paused,BrowserTransportResult::rejected,BrowserTransportResult::unavailable,
                BrowserTransportResult::blocked,BrowserTransportResult::outcomeUnknown})
        if(s==browserTransportName(r))return r;
    return {};
}
template<std::size_t N>
bool browserTransportFields(std::string_view s,std::array<std::string_view,N>& out)noexcept{
    if(s.empty()||s.size()>192)return false;
    for(std::size_t i=0;i<N;++i){
        const auto split=s.find('\t');
        if((i+1==N)!=(split==std::string_view::npos))return false;
        out[i]=s.substr(0,split);
        if(out[i].empty())return false;
        if(split!=std::string_view::npos)s.remove_prefix(split+1);
    }
    return true;
}
inline bool browserTransportNumber(std::string_view s,std::uint64_t& value)noexcept{
    if(s.empty()||s.size()>20)return false;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),value);
    return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
inline std::optional<BrowserTransportIntent> decodeBrowserToggle(std::string_view text)noexcept{
    std::array<std::string_view,5> f{};BrowserTransportIntent q;
    if(!browserTransportFields(text,f)||f[0]!="BSET"||
       !browserTransportNumber(f[1],q.sequence)||!q.sequence||
       !browserTransportNumber(f[2],q.workspace)||
       !browserTransportNumber(f[3],q.context)||!q.context||
       !browserTransportNumber(f[4],q.revision)||!q.revision)return {};
    return q;
}
inline std::string encodeBrowserToggle(const BrowserTransportIntent& q){
    return "BSET\t"+std::to_string(q.sequence)+"\t"+std::to_string(q.workspace)+"\t"+
           std::to_string(q.context)+"\t"+std::to_string(q.revision);
}
inline std::optional<BrowserTransportView> decodeBrowserTransportView(std::string_view text)noexcept{
    std::array<std::string_view,7> f{};BrowserTransportView v;
    if(!browserTransportFields(text,f)||f[0]!="BSTATE"||
        !browserTransportNumber(f[1],v.workspace)||!browserTransportNumber(f[2],v.context)||!v.context||
        !browserTransportNumber(f[3],v.revision)||!v.revision||
        (f[4]!="0"&&f[4]!="1")||(f[5]!="0"&&f[5]!="1"))return {};
    const auto result=browserTransportResult(f[6]);if(!result)return {};
    v.ready=f[4]=="1";v.busy=f[5]=="1";v.result=*result;return v;
}
inline std::string encodeBrowserTransportView(const BrowserTransportView& v){
    return "BSTATE\t"+std::to_string(v.workspace)+"\t"+std::to_string(v.context)+"\t"+
        std::to_string(v.revision)+"\t"+(v.ready?"1":"0")+"\t"+(v.busy?"1":"0")+
        "\t"+std::string(browserTransportName(v.result));
}
inline std::optional<BrowserTransportAck> decodeBrowserTransportAck(std::string_view s,std::string_view prefix)noexcept{
    std::array<std::string_view,3> f{};BrowserTransportAck ack;
    if(!browserTransportFields(s,f)||f[0]!=prefix||
       !browserTransportNumber(f[1],ack.ticket)||!ack.ticket)return {};
    auto r=browserTransportResult(f[2]);if(!r||*r==BrowserTransportResult::idle)return {};
    ack.result=*r;return ack;
}
inline std::string encodeBrowserTransportAck(std::string_view prefix,std::uint64_t ticket,BrowserTransportResult result){
    return std::string(prefix)+"\t"+std::to_string(ticket)+"\t"+std::string(browserTransportName(result));
}
// CONTROL-only gateway. A command must match the read revision/context, and
// settle using the exact newly-issued broker command serial, not UI text or
// another local toggle. No generic browser action, no PCM, no blocking.
class NativeRemoteBrowserTransport final {
public:
    using Read=std::function<BrowserMediaObservation()>;
    using Start=std::function<std::optional<BrowserMediaObservation>(std::uint64_t,std::uint64_t)>;
    void configure(Read read,Start start){reset();read_=std::move(read);start_=std::move(start);}
    void reset()noexcept{receipt_={};context_=command_=workspace_=0;}
    bool configured()const noexcept{return bool(read_)&&bool(start_);}
    bool busy()const noexcept{return receipt_.result==BrowserTransportResult::pending;}
    std::optional<BrowserTransportView> state(std::uint64_t workspace)const{
        if(!configured())return {};
        const auto v=read_();if(!v.context||!v.revision)return {};
        return BrowserTransportView{workspace,v.context,v.revision,v.ready,v.busy,v.result};
    }
    BrowserTransportResult begin(const BrowserTransportIntent& q,std::uint64_t workspace){
        if(!configured()||!q.sequence||q.sequence<=receipt_.ticket||q.workspace!=workspace||receipt_.result==BrowserTransportResult::pending)return BrowserTransportResult::rejected;
        const auto v=read_();
        if(!v.ready||v.busy||v.context!=q.context||v.revision!=q.revision)return BrowserTransportResult::rejected;
        const auto started=start_(q.context,q.revision);
        if(!started||started->context!=v.context||started->command<=v.command||
            started->result!=BrowserTransportResult::pending||!started->busy)return BrowserTransportResult::rejected;
        receipt_={q.sequence,BrowserTransportResult::pending};
        workspace_=workspace;context_=started->context;command_=started->command;return receipt_.result;
    }
    void service(std::uint64_t workspace){
        if(receipt_.result!=BrowserTransportResult::pending)return;
        if(!configured()||workspace!=workspace_){receipt_.result=BrowserTransportResult::outcomeUnknown;return;}
        const auto v=read_();
        if(v.context!=context_||v.command!=command_){receipt_.result=BrowserTransportResult::outcomeUnknown;return;}
        if(v.busy||v.result==BrowserTransportResult::pending)return;
        receipt_.result=v.result==BrowserTransportResult::idle?BrowserTransportResult::outcomeUnknown:v.result;
    }
    BrowserTransportResult result(std::uint64_t sequence)const noexcept{
        return receipt_.ticket&&receipt_.ticket==sequence?receipt_.result:BrowserTransportResult::outcomeUnknown;
    }
private:
    Read read_;Start start_;
    BrowserTransportAck receipt_{};
    std::uint64_t context_=0,command_=0,workspace_=0;
};
} // namespace armix::remote
