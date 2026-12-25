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
// Finite, host-only transport. No media bytes, names, filesystem paths or
// generic actions leave the existing Player control owner.
enum class PlayerTransportOperation : std::uint8_t {play,pause,stop,previous,next};
enum class PlayerTransportState : std::uint8_t {empty,preparing,ready,playing,paused,stopped,ended,error};
enum class PlayerTransportResult : std::uint8_t {idle,pending,accepted,rejected,unavailable,outcomeUnknown,superseded};
inline constexpr std::uint8_t playerTransportBit(PlayerTransportOperation op)noexcept{
    const auto n=static_cast<unsigned>(op);return n<5?std::uint8_t(1u<<n):0;
}
struct PlayerTransportView final {
    std::uint64_t workspace=0,context=0,revision=0;
    PlayerTransportState state=PlayerTransportState::empty;
    std::uint8_t capabilities=0;
    bool busy=false;
    PlayerTransportResult result=PlayerTransportResult::idle;
    bool allows(PlayerTransportOperation op)const noexcept{return context&&!busy&&(capabilities&playerTransportBit(op))!=0;}
};
struct PlayerTransportAck final {std::uint64_t ticket=0;PlayerTransportResult result=PlayerTransportResult::unavailable;};
struct PlayerTransportRequest final {std::uint64_t ticket=0,workspace=0,context=0;PlayerTransportOperation op=PlayerTransportOperation::play;};

inline constexpr std::array<std::string_view,8> playerStateNames{"EMPTY","PREPARING","READY","PLAYING","PAUSED","STOPPED","ENDED","ERROR"};
inline constexpr std::array<std::string_view,7> playerResultNames{"IDLE","PENDING","ACCEPTED","REJECTED","UNAVAILABLE","OUTCOME_UNKNOWN","SUPERSEDED"};
inline constexpr std::array<std::string_view,5> playerOpNames{"PLAY","PAUSE","STOP","PREVIOUS","NEXT"};
template<class E,std::size_t N> inline std::optional<E> playerToken(const std::array<std::string_view,N>& names,std::string_view token){
    for(std::size_t i=0;i<N;++i)if(names[i]==token)return static_cast<E>(i);
    return {};
}
template<class E,std::size_t N> inline std::string_view playerName(const std::array<std::string_view,N>& names,E value){
    const auto i=static_cast<std::size_t>(value);return i<N?names[i]:std::string_view{};
}
inline bool playerDecimal(std::string_view s,std::uint64_t& out)noexcept{
    if(s.empty()||s.size()>20||(s.size()>1&&s.front()=='0'))return false;
    const auto r=std::from_chars(s.data(),s.data()+s.size(),out);return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
template<std::size_t N> inline bool playerFields(std::string_view wire,std::array<std::string_view,N>& fields)noexcept{
    if(wire.size()>256)return false;
    for(std::size_t i=0;i<N;++i){
        const auto pos=wire.find('\t');
        if(i+1==N){if(pos!=std::string_view::npos||wire.empty())return false;fields[i]=wire;return true;}
        if(pos==std::string_view::npos||!pos)return false;
        fields[i]=wire.substr(0,pos);wire.remove_prefix(pos+1);
    }
    return false;
}
inline std::string encodePlayerTransportRequest(const PlayerTransportRequest& r){
    const auto op=playerName(playerOpNames,r.op);if(!r.ticket||!r.context||op.empty())return {};
    return "PLYSET\t"+std::to_string(r.ticket)+"\t"+std::to_string(r.workspace)+"\t"+std::to_string(r.context)+"\t"+std::string(op);
}
inline std::optional<PlayerTransportRequest> decodePlayerTransportRequest(std::string_view wire){
    std::array<std::string_view,5> f{};PlayerTransportRequest q;
    if(!playerFields(wire,f)||f[0]!="PLYSET"||!playerDecimal(f[1],q.ticket)||!q.ticket||
       !playerDecimal(f[2],q.workspace)||!playerDecimal(f[3],q.context)||!q.context)return {};
    const auto op=playerToken<PlayerTransportOperation>(playerOpNames,f[4]);if(!op)return {};q.op=*op;return q;
}
inline std::string encodePlayerTransportView(const PlayerTransportView& v){
    return "PLY_STATE\t"+std::to_string(v.workspace)+"\t"+std::to_string(v.context)+"\t"+std::to_string(v.revision)+"\t"+
        std::string(playerName(playerStateNames,v.state))+"\t"+std::to_string(v.capabilities)+"\t"+(v.busy?"1":"0")+"\t"+
        std::string(playerName(playerResultNames,v.result));
}
inline std::optional<PlayerTransportView> decodePlayerTransportView(std::string_view wire){
    std::array<std::string_view,8> f{};PlayerTransportView v;std::uint64_t caps=0;
    if(!playerFields(wire,f)||f[0]!="PLY_STATE"||!playerDecimal(f[1],v.workspace)||
       !playerDecimal(f[2],v.context)||!v.context||!playerDecimal(f[3],v.revision)||!v.revision||
       !playerDecimal(f[5],caps)||caps>31||(f[6]!="0"&&f[6]!="1"))return {};
    const auto st=playerToken<PlayerTransportState>(playerStateNames,f[4]);const auto re=playerToken<PlayerTransportResult>(playerResultNames,f[7]);
    if(!st||!re||(f[6]=="1")!=(*re==PlayerTransportResult::pending))return {};
    v.state=*st;v.capabilities=std::uint8_t(caps);v.busy=f[6]=="1";v.result=*re;return v;
}
inline std::string encodePlayerTransportAck(std::string_view prefix,std::uint64_t ticket,PlayerTransportResult result){
    return std::string(prefix)+"\t"+std::to_string(ticket)+"\t"+std::string(playerName(playerResultNames,result));
}
inline std::optional<PlayerTransportAck> decodePlayerTransportAck(std::string_view wire,std::string_view prefix){
    std::array<std::string_view,3> f{};PlayerTransportAck a;
    if(!playerFields(wire,f)||f[0]!=prefix||!playerDecimal(f[1],a.ticket)||!a.ticket)return {};
    const auto r=playerToken<PlayerTransportResult>(playerResultNames,f[2]);if(!r||*r==PlayerTransportResult::idle)return {};
    a.result=*r;return a;
}

// Internal host state only; the helper receives PlayerTransportView above.
// Current/selected/targets are private catalogue row identities, not paths.
struct PlayerTransportSnapshot final {
    std::uint64_t workspace=0,deviceEpoch=0,deckGeneration=0,transitionCommit=0,queueRevision=0;
    PlayerTransportState state=PlayerTransportState::empty;
    int activeSet=-1,current=-1,selected=-1,pending=-1,playTarget=-1,previousTarget=-1,nextTarget=-1;
    std::uint8_t capabilities=0;
    bool preparingTransition=false,failedTransition=false;
    bool operator==(const PlayerTransportSnapshot&)const noexcept=default;
};

// CONTROL-only adapter. No decoder or audio callback waits. A Play/Next is
// accepted only after real PLAYING and the expected committed host row.
// The transition commit serial distinguishes a queued repeat of CURRENT from
// the old still-playing deck; equal A/B decoder generations are insufficient.
class PlayerTransportGateway final {
public:
    using Read=std::function<std::optional<PlayerTransportSnapshot>()>;
    using Dispatch=std::function<bool(PlayerTransportOperation)>;
    void bind(Read read,Dispatch dispatch){read_=std::move(read);dispatch_=std::move(dispatch);reset();}
    bool available()const noexcept{return bool(read_)&&bool(dispatch_);}
    bool busy()const noexcept{return bool(pending_);}
    void reset()noexcept{
        pending_.reset();last_.reset();context_=revision_=lastTicket_=0;result_=PlayerTransportResult::idle;
    }
    void localChanged()noexcept{
        // Local same-domain intent wins; never replay after a newer action.
        if(pending_)finish(PlayerTransportResult::superseded);
        last_.reset();bump(context_);bump(revision_);
    }
    std::optional<PlayerTransportView> state(std::uint64_t workspace){
        if(!observe(workspace))return {};
        return PlayerTransportView{workspace,context_,revision_,last_->state,last_->capabilities,busy(),result_};
    }
    PlayerTransportResult begin(PlayerTransportRequest q,std::uint64_t workspace,std::uint64_t now){
        using R=PlayerTransportResult;using O=PlayerTransportOperation;
        if(!available()||busy()||!q.ticket||q.workspace!=workspace||!observe(workspace)||
           q.context!=context_||!(last_->capabilities&playerTransportBit(q.op)))return R::rejected;
        const auto baseline=*last_;
        int expected=-1;
        switch(q.op){
            case O::play:expected=baseline.playTarget;break;
            case O::previous:expected=baseline.previousTarget;break;
            case O::next:expected=baseline.nextTarget;break;
            default:break;
        }
        if((q.op==O::play||q.op==O::previous||q.op==O::next)&&expected<0)return R::rejected;
        pending_=Pending{q,baseline,expected,now};lastTicket_=q.ticket;result_=R::pending;bump(revision_);
        if(!dispatch_(q.op)){finish(R::rejected);return result_;}
        service(workspace,now);return result_;
    }
    void service(std::uint64_t workspace,std::uint64_t now){
        using R=PlayerTransportResult;using O=PlayerTransportOperation;using S=PlayerTransportState;
        if(!pending_)return;
        if(!observe(workspace)){finish(R::outcomeUnknown);return;}
        const auto p=*pending_;const auto& s=*last_;
        if(s.workspace!=p.baseline.workspace||s.deviceEpoch!=p.baseline.deviceEpoch||
           s.activeSet!=p.baseline.activeSet){finish(R::superseded);return;}
        if(p.request.op==O::pause&&s.state==S::paused){finish(R::accepted);return;}
        if(p.request.op==O::stop&&s.state==S::stopped&&!s.preparingTransition){finish(R::accepted);return;}
        if(p.request.op==O::play||p.request.op==O::previous||p.request.op==O::next){
            const bool genuine=s.transitionCommit!=p.baseline.transitionCommit||
                s.deckGeneration!=p.baseline.deckGeneration||p.baseline.state!=S::playing;
            if(s.state==S::playing&&genuine&&s.current==p.expected&&s.pending<0&&!s.preparingTransition){
                finish(R::accepted);return;
            }
            if(s.state==S::error||s.failedTransition){finish(R::rejected);return;}
        }
        if(now>=p.started&&now-p.started>=10000)finish(R::outcomeUnknown);
    }
    PlayerTransportResult result(std::uint64_t ticket)const noexcept{
        return ticket&&ticket==lastTicket_?result_:PlayerTransportResult::unavailable;
    }
private:
    struct Pending {PlayerTransportRequest request;PlayerTransportSnapshot baseline;int expected=-1;std::uint64_t started=0;};
    static void bump(std::uint64_t& n)noexcept{if(n!=UINT64_MAX)++n;}
    bool observe(std::uint64_t workspace){
        if(!available()||context_==UINT64_MAX||revision_==UINT64_MAX)return false;
        auto s=read_();if(!s||s->workspace!=workspace||s->capabilities>31)return false;
        if(!last_||*last_!=*s){last_=*s;bump(context_);bump(revision_);}
        return true;
    }
    void finish(PlayerTransportResult r)noexcept{pending_.reset();result_=r;bump(revision_);}
    Read read_;Dispatch dispatch_;std::optional<PlayerTransportSnapshot> last_;std::optional<Pending> pending_;
    std::uint64_t context_=0,revision_=0,lastTicket_=0;PlayerTransportResult result_=PlayerTransportResult::idle;
};
}
