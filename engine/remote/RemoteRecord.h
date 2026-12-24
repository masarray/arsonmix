// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace armix::remote {
// Finite record control. No PCM, names, filesystem paths or
// generic actions leave the existing editor owner.
enum class RecordOperation : std::uint8_t {start,stop};
enum class RecordState : std::uint8_t {unavailable,ready,starting,recording,paused,stopping,error};
enum class RecordResult : std::uint8_t {idle,pending,accepted,rejected,unavailable,outcomeUnknown,superseded};
inline constexpr std::uint8_t recordBit(RecordOperation op)noexcept{
    const auto n=static_cast<unsigned>(op);return n<2?std::uint8_t(1u<<n):0;
}
struct RecordView final {
    std::uint64_t workspace=0,context=0,revision=0;
    RecordState state=RecordState::unavailable;
    std::uint64_t seconds=0;
    std::uint8_t capabilities=0;
    bool busy=false;
    RecordResult result=RecordResult::idle;
    bool allows(RecordOperation op)const noexcept{return context&&!busy&&(capabilities&recordBit(op))!=0;}
};
struct RecordAck final {std::uint64_t ticket=0;RecordResult result=RecordResult::unavailable;};
struct RecordRequest final {std::uint64_t ticket=0,workspace=0,context=0;RecordOperation op=RecordOperation::start;};

inline constexpr std::array<std::string_view,7> recordStateNames{"UNAVAILABLE","READY","STARTING","RECORDING","PAUSED","STOPPING","ERROR"};
inline constexpr std::array<std::string_view,7> recordResultNames{"IDLE","PENDING","ACCEPTED","REJECTED","UNAVAILABLE","OUTCOME_UNKNOWN","SUPERSEDED"};
inline constexpr std::array<std::string_view,2> recordOpNames{"START","STOP"};
template<class E,std::size_t N> inline std::optional<E> recordToken(const std::array<std::string_view,N>& names,std::string_view token){
    for(std::size_t i=0;i<N;++i)if(names[i]==token)return static_cast<E>(i);
    return {};
}
template<class E,std::size_t N> inline std::string_view recordName(const std::array<std::string_view,N>& names,E value){
    const auto i=static_cast<std::size_t>(value);return i<N?names[i]:std::string_view{};
}
inline bool recordDecimal(std::string_view s,std::uint64_t& out)noexcept{
    if(s.empty()||s.size()>20||(s.size()>1&&s.front()=='0'))return false;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),out);return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
template<std::size_t N> inline bool recordFields(std::string_view wire,std::array<std::string_view,N>& fields)noexcept{
    if(wire.size()>256)return false;
    for(std::size_t i=0;i<N;++i){
        const auto pos=wire.find('\t');
        if(i+1==N){if(pos!=std::string_view::npos||wire.empty())return false;fields[i]=wire;return true;}
        if(pos==std::string_view::npos||!pos)return false;
        fields[i]=wire.substr(0,pos);wire.remove_prefix(pos+1);
    }
    return false;
}
inline std::string encodeRecordRequest(const RecordRequest& r){
    const auto op=recordName(recordOpNames,r.op);if(!r.ticket||!r.context||op.empty())return {};
    return "RECSET\t"+std::to_string(r.ticket)+"\t"+std::to_string(r.workspace)+"\t"+std::to_string(r.context)+"\t"+std::string(op);
}
inline std::optional<RecordRequest> decodeRecordRequest(std::string_view wire){
    std::array<std::string_view,5> f{};RecordRequest q;
    if(!recordFields(wire,f)||f[0]!="RECSET"||!recordDecimal(f[1],q.ticket)||!q.ticket||
       !recordDecimal(f[2],q.workspace)||!recordDecimal(f[3],q.context)||!q.context)return {};
    const auto op=recordToken<RecordOperation>(recordOpNames,f[4]);if(!op)return {};q.op=*op;return q;
}
inline std::string encodeRecordView(const RecordView& v){
    return "REC_STATE\t"+std::to_string(v.workspace)+"\t"+std::to_string(v.context)+"\t"+std::to_string(v.revision)+"\t"+
        std::string(recordName(recordStateNames,v.state))+"\t"+std::to_string(v.capabilities)+"\t"+(v.busy?"1":"0")+"\t"+
        std::string(recordName(recordResultNames,v.result))+"\t"+std::to_string(v.seconds);
}
inline std::optional<RecordView> decodeRecordView(std::string_view wire){
    std::array<std::string_view,9> f{};RecordView v;std::uint64_t caps=0;
    if(!recordFields(wire,f)||f[0]!="REC_STATE"||!recordDecimal(f[1],v.workspace)||
       !recordDecimal(f[2],v.context)||!v.context||!recordDecimal(f[3],v.revision)||!v.revision||
       !recordDecimal(f[5],caps)||caps>3||(f[6]!="0"&&f[6]!="1"))return {};
    const auto st=recordToken<RecordState>(recordStateNames,f[4]);const auto re=recordToken<RecordResult>(recordResultNames,f[7]);
    if(!recordDecimal(f[8],v.seconds)||!st||!re||(f[6]=="1")!=(*re==RecordResult::pending))return {};
    v.state=*st;v.capabilities=std::uint8_t(caps);v.busy=f[6]=="1";v.result=*re;return v;
}
inline std::string encodeRecordAck(std::string_view prefix,std::uint64_t ticket,RecordResult result){
    return std::string(prefix)+"\t"+std::to_string(ticket)+"\t"+std::string(recordName(recordResultNames,result));
}
inline std::optional<RecordAck> decodeRecordAck(std::string_view wire,std::string_view prefix){
    std::array<std::string_view,3> f{};RecordAck a;
    if(!recordFields(wire,f)||f[0]!=prefix||!recordDecimal(f[1],a.ticket)||!a.ticket)return {};
    const auto r=recordToken<RecordResult>(recordResultNames,f[2]);if(!r||*r==RecordResult::idle)return {};
    a.result=*r;return a;
}

// Internal receipt. No private paths or PCM are serialized.
struct RecordSnapshot {
    std::uint64_t workspace=0,viewSequence=0,intent=0,session=0,seconds=0;
    RecordState state=RecordState::unavailable;
    std::uint8_t capabilities=0;
    bool configured=false,requested=false,stopped=true;
};
class RecordGateway final{
public:
    using Read=std::function<std::optional<RecordSnapshot>()>;
    using Dispatch=std::function<std::uint64_t(RecordOperation,const RecordSnapshot&)>;
    using Cancel=std::function<void(std::uint64_t)>;
    void bind(Read r,Dispatch d,Cancel c){reset();read_=std::move(r);dispatch_=std::move(d);cancel_=std::move(c);}
    bool available()const noexcept{return bool(read_)&&bool(dispatch_)&&bool(cancel_);}
    bool busy()const noexcept{return pending_.has_value();}
    void reset(){if(ownedIntent_&&cancel_)cancel_(ownedIntent_);ownedIntent_=0;pending_.reset();last_.reset();context_=revision_=lastTicket_=0;result_=RecordResult::idle;}
    std::optional<RecordView> state(std::uint64_t workspace){
        if(!observe(workspace))return {};
        return RecordView{workspace,context_,revision_,last_->state,last_->seconds,last_->capabilities,busy(),result_};
    }
    RecordResult begin(RecordRequest q,std::uint64_t w,std::uint64_t now){
        using R=RecordResult;
        if(busy()||!q.ticket||q.workspace!=w||!observe(w)||q.context!=context_||
           !(last_->capabilities&recordBit(q.op)))return R::rejected;
        const auto before=*last_;
        const auto intent=dispatch_(q.op,before);
        if(!intent||intent==before.intent)return R::rejected;
        ownedIntent_=q.op==RecordOperation::start?intent:0;
        lastTicket_=q.ticket;pending_=Pending{q,before,intent,now};result_=R::pending;bump(revision_);
        service(w,now);return result_;
    }
    void service(std::uint64_t w,std::uint64_t now){
        using R=RecordResult;using S=RecordState;
        if(!pending_)return;
        if(!observe(w)){if(ownedIntent_&&cancel_)cancel_(ownedIntent_);ownedIntent_=0;finish(R::outcomeUnknown);return;}
        const auto p=*pending_;const auto& s=*last_;
        if(s.intent!=p.intent){ownedIntent_=0;finish(R::superseded);return;}
        if(p.q.op==RecordOperation::start){
            if(s.session!=p.before.session&&s.session&&s.state==S::recording&&s.requested&&!s.stopped){finish(R::accepted);return;}
            if(!s.requested&&s.stopped){ownedIntent_=0;finish(R::rejected);return;}
        }else{
            if(s.session!=p.before.session){finish(R::superseded);return;}
            if(s.stopped&&s.state==S::ready){finish(R::accepted);return;}
            if(s.stopped&&s.state==S::error){finish(R::rejected);return;}
        }
        if(now>=p.started&&now-p.started>=15000){
            if(ownedIntent_&&cancel_)cancel_(ownedIntent_);
            ownedIntent_=0;finish(R::outcomeUnknown);
        }
    }
    RecordResult result(std::uint64_t ticket)const noexcept{return ticket&&ticket==lastTicket_?result_:RecordResult::unavailable;}
private:
    struct Pending{RecordRequest q;RecordSnapshot before;std::uint64_t intent,started;};
    static void bump(std::uint64_t& n)noexcept{if(n!=UINT64_MAX)++n;}
    bool observe(std::uint64_t w){
        if(!available()||context_==UINT64_MAX||revision_==UINT64_MAX)return false;
        const auto s=read_();if(!s||s->workspace!=w||s->capabilities>3)return false;
        // Seconds ticks never invalidate STOP; accepted project sequence
        // changes do so only when configured capture is idle.
        if(!last_||s->workspace!=last_->workspace||s->configured!=last_->configured||
           (s->stopped&&s->viewSequence!=last_->viewSequence)||
           s->intent!=last_->intent||s->session!=last_->session||
           s->state!=last_->state||s->capabilities!=last_->capabilities||
           s->requested!=last_->requested||s->stopped!=last_->stopped){bump(context_);bump(revision_);}
        else if(s->seconds!=last_->seconds)bump(revision_);
        last_=*s;return true;
    }
    void finish(RecordResult r)noexcept{pending_.reset();result_=r;bump(revision_);}
    Read read_;Dispatch dispatch_;Cancel cancel_;std::optional<RecordSnapshot> last_;std::optional<Pending> pending_;
    std::uint64_t context_=0,revision_=0,lastTicket_=0,ownedIntent_=0;RecordResult result_=RecordResult::idle;
};
}
