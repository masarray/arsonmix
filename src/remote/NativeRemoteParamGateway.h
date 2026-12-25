// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteDetailContract.h"
#include "NativeRemotePluginCatalog.h"
#include "../../engine/builtin_fx/NativeMidiScalarOwner.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include <atomic>
#include <memory>
#include <functional>
#include <vector>
#include <span>

namespace armix::remote {
// CONTROL-only adapter to the built-in processors' existing MIDI scalar
// ownership/mailbox. The shared fence lifetime is retained by the processor,
// and cancellation is a generation change; AUDIO only reads its existing
// atomic fence. No RT mutation, generic action, or private plugin path.
struct ParamSelection final {
    std::uint64_t channel=0;
    DetailToken<128> instance,catalog;
    bool valid()const noexcept{return channel&&!instance.view().empty()&&!catalog.view().empty();}
};
struct ParamIntent final {
    ParamSelection selection;
    Revision observed{};
    std::uint64_t sequence=0,fence=0;
    DetailToken<128> parameter;
    double normalized=0.;
    bool valid()const noexcept{return selection.valid()&&observed.valid()&&sequence&&fence&&
        !parameter.view().empty()&&std::isfinite(normalized)&&normalized>=0&&normalized<=1;}
};
inline bool paramFields(std::string_view s,std::span<std::string_view> f)noexcept{
    for(std::size_t i=0;i<f.size();++i){
        const auto tab=s.find('\t');f[i]=s.substr(0,tab);
        if(i+1==f.size())return tab==s.npos;
        if(tab==s.npos)return false;
        s.remove_prefix(tab+1);
    }return false;
}
inline bool decodeParamState(std::string_view s,ParamSelection& q)noexcept{
    std::array<std::string_view,4> f{};
    return paramFields(s,f)&&f[0]=="PSTATE"&&decimal(f[1],q.channel)&&q.instance.assign(f[2])&&q.catalog.assign(f[3])&&q.valid();
}
inline std::string encodeParamState(const ParamSelection& q){
    if(!q.valid())return {};
    return "PSTATE\t"+std::to_string(q.channel)+"\t"+std::string(q.instance.view())+"\t"+std::string(q.catalog.view());
}
inline std::optional<ParamIntent> decodeParam(std::string_view s)noexcept{
    std::array<std::string_view,12> f{};ParamIntent q;
    if(!paramFields(s,f)||f[0]!="PSET"||!decimal(f[1],q.sequence)||!decimal(f[2],q.selection.channel)||
       !q.selection.instance.assign(f[3])||!q.selection.catalog.assign(f[4])||!q.parameter.assign(f[5])||
       !decimal(f[6],q.observed.workspace)||!decimal(f[7],q.observed.device)||!decimal(f[8],q.observed.graph)||
       !decimal(f[9],q.observed.roster)||!decimal(f[10],q.fence)||f[11].empty()||f[11].size()>32)return {};
    const auto n=std::from_chars(f[11].data(),f[11].data()+f[11].size(),q.normalized);
    if(n.ec!=std::errc{}||n.ptr!=f[11].data()+f[11].size()||!q.valid())return {};
    return q;
}
inline std::string encodeParam(const ParamIntent& q){
    if(!q.valid())return {};
    std::array<char,48> n{};const auto r=std::to_chars(n.data(),n.data()+n.size(),q.normalized,std::chars_format::general,12);
    if(r.ec!=std::errc{})return {};
    return "PSET\t"+std::to_string(q.sequence)+"\t"+std::to_string(q.selection.channel)+"\t"+std::string(q.selection.instance.view())+
        "\t"+std::string(q.selection.catalog.view())+"\t"+std::string(q.parameter.view())+"\t"+std::to_string(q.observed.workspace)+
        "\t"+std::to_string(q.observed.device)+"\t"+std::to_string(q.observed.graph)+"\t"+std::to_string(q.observed.roster)+
        "\t"+std::to_string(q.fence)+"\t"+std::string(n.data(),r.ptr);
}
inline bool decodeParamResult(std::string_view s,std::uint64_t& sequence)noexcept{
    return s.starts_with("PRESULT\t")&&decimal(s.substr(8),sequence)&&sequence;
}
class NativeRemoteParamGateway final {
    using Projection=armix::native_mixer::MixerProjection;
public:
    struct Row {juce::String id,name;armix::midi::Accepted value;bool canWrite=false;};
    using Rows=std::vector<Row>;
    struct Start {bool admitted=false;std::uint64_t ticket=0;};
    using Read=std::function<Rows(const ParamSelection&)>;
    using Write=std::function<Start(const ParamSelection&,const juce::String&,double,
                    const std::shared_ptr<std::atomic<std::uint64_t>>&,std::uint64_t)>;
    using Scope=std::function<bool(ChannelId)>;
    enum class Result{unknown,pending,accepted,rejected,outcomeUnknown};
    NativeRemoteParamGateway(Read read={},Write write={}):read_(std::move(read)),write_(std::move(write)){}
    ~NativeRemoteParamGateway(){reset();}
    bool busy()const noexcept{return result_==Result::pending;}
    void reset(){
        generation_->fetch_add(1,std::memory_order_release);
        current_={};signature_.clear();pending_={};ticket_=sequence_=0;
        result_=Result::unknown;began_=0;
    }
    void localChanged(std::uint64_t ch){
        if((current_.channel&&current_.channel==ch)||(pending_.selection.channel&&pending_.selection.channel==ch)){
            generation_->fetch_add(1,std::memory_order_release);signature_.clear();
        }
    }
    Result result(std::uint64_t sequence)const noexcept{return sequence&&sequence==sequence_?result_:Result::unknown;}
    static std::string_view name(Result r)noexcept{
        switch(r){case Result::pending:return "PENDING";case Result::accepted:return "ACCEPTED";
        case Result::rejected:return "REJECTED";case Result::outcomeUnknown:return "OUTCOME_UNKNOWN";default:return "UNKNOWN";}
    }
    bool available(const ParamSelection& s)const{
        return s.valid()&&read_&&!read_(s).empty();
    }
    std::optional<juce::var> state(const Projection& p,const ParamSelection& s,const Scope& scope){
        if(!admitted(p,s,scope)||!read_)return {};
        auto rows=read_(s);
        if(rows.empty()||rows.size()>128)return {};
        const auto f=observe(p,s,rows);
        juce::var packet(new juce::DynamicObject());auto& d=*packet.getDynamicObject();
        d.setProperty("schema","arsonlink.params.v1");d.setProperty("channel",id(s.channel));
        d.setProperty("instance",jstr(s.instance));d.setProperty("catalog",jstr(s.catalog));
        d.setProperty("workspace",id(p.workspace));d.setProperty("device",id(p.epoch));
        d.setProperty("graph",id(p.revision));d.setProperty("roster",id(p.roster));d.setProperty("fence",id(f));
        d.setProperty("live",true);
        juce::Array<juce::var> params;std::size_t rowBytes=0;
        for(const auto& row:rows){
            juce::var v(new juce::DynamicObject());auto& o=*v.getDynamicObject();
            o.setProperty("id",row.id);o.setProperty("name",row.name.substring(0,48));
            o.setProperty("value",row.value.value);o.setProperty("steps",row.value.steps>=2&&row.value.steps<=1024?row.value.steps:0);
            o.setProperty("toggle",row.value.steps==2);
            o.setProperty("canWrite",row.canWrite&&!busy()&&!row.value.pendingTicket);
            const auto bytes=juce::JSON::toString(v,true).getNumBytesAsUTF8()+1;
            if(rowBytes+bytes>14000)break; // reserve frame metadata and delimiters
            rowBytes+=bytes;params.add(v);
        }
        if(params.isEmpty())return {};
        d.setProperty("rows",juce::var(params));return packet;
    }
    Result begin(const Projection& p,const ParamIntent& q,const Scope& scope,double now){
        if(!q.valid()||busy()||!read_||!write_||!admitted(p,q.selection,scope)||
           q.observed!=Revision{p.workspace,p.epoch,p.revision,p.roster})return Result::rejected;
        auto rows=read_(q.selection);
        if(rows.empty()||q.fence!=observe(p,q.selection,rows))return Result::rejected;
        const auto parameter=jstr(q.parameter);
        const auto found=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return r.id==parameter;});
        if(found==rows.end()||!found->canWrite||found->value.pendingTicket)return Result::rejected;
        // Snap to the exact canonical discrete positions, never invent a
        // different nominal range. The processor applies its own raw mapping.
        auto value=q.normalized;
        if(found->value.steps>=2&&found->value.steps<=1024)
            value=std::round(value*(found->value.steps-1))/(found->value.steps-1);
        if(std::abs(found->value.value-value)<1e-7){sequence_=q.sequence;return result_=Result::accepted;}
        const auto submitted=write_(q.selection,parameter,value,generation_,generation_->load(std::memory_order_acquire));
        if(!submitted.admitted||!submitted.ticket)return Result::rejected;
        pending_=q;ticket_=submitted.ticket;sequence_=q.sequence;began_=now;
        writeFence_=generation_->load(std::memory_order_acquire);result_=Result::pending;
        return result_;
    }
    void service(const std::optional<Projection>& p,const Scope& scope,double now){
        if(!busy())return;
        if(!p||!admitted(*p,pending_.selection,scope)||
           pending_.observed!=Revision{p->workspace,p->epoch,p->revision,p->roster}){
            generation_->fetch_add(1,std::memory_order_release);result_=Result::outcomeUnknown;return;
        }
        auto rows=read_(pending_.selection);
        const auto id=jstr(pending_.parameter);
        for(const auto& r:rows)if(r.id==id&&r.value.settledTicket==ticket_&&!r.value.pendingTicket){
            result_=r.value.settledOk&&writeFence_==generation_->load(std::memory_order_acquire)?
                Result::accepted:Result::rejected;return;
        }
        if(now-began_>3000.){
            generation_->fetch_add(1,std::memory_order_release);result_=Result::outcomeUnknown;
        }
    }
    static juce::String jstr(const DetailToken<128>& x){return juce::String::fromUTF8(x.data.data(),x.size);}
private:
    static juce::String id(std::uint64_t n){return armix::native_mixer::decimalText(n);}
    static bool admitted(const Projection& p,const ParamSelection& s,const Scope& scope){
        const auto* c=p.find(s.channel);if(!s.valid()||!p.admitted||!p.liveRosterVerified||p.logicalOnly||
            !c||!c->known||!scope||!scope(ChannelId{s.channel}))return false;
        return std::any_of(c->effects.begin(),c->effects.end(),[&](const auto& f){
            return f.instance==jstr(s.instance)&&NativeRemotePluginCatalog::wireId(f.catalog)==jstr(s.catalog);
        });
    }
    std::uint64_t observe(const Projection& p,const ParamSelection& s,const Rows& rows){
        juce::Array<juce::var> values{juce::var(id(s.channel)),juce::var(jstr(s.instance)),juce::var(jstr(s.catalog)),
            juce::var(id(p.workspace)),juce::var(id(p.epoch)),juce::var(id(p.revision)),juce::var(id(p.roster))};
        for(const auto& r:rows){values.add(r.id);values.add(r.value.value);values.add(id(r.value.pendingTicket));values.add(r.canWrite);}
        const auto signature=juce::JSON::toString(juce::var(values),true);
        if(signature_!=signature){
            // A readback while our own packet is in flight must not revoke
            // that packet. The same processor's actual local owner controls
            // quiescence and the pending/settled ticket.
            if(!busy())generation_->fetch_add(1,std::memory_order_release);
            current_=s;signature_=signature;
        }
        return generation_->load(std::memory_order_acquire);
    }
    Read read_;Write write_;
    std::shared_ptr<std::atomic<std::uint64_t>> generation_=std::make_shared<std::atomic<std::uint64_t>>(1);
    ParamSelection current_{};ParamIntent pending_{};juce::String signature_;
    std::uint64_t ticket_=0,sequence_=0,writeFence_=0;Result result_=Result::unknown;double began_=0.;
};
} // namespace armix::remote
