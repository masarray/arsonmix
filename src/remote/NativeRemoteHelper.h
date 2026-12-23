// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LanTransport.h"
#include "NativeRemoteHelperDetail.h"
#include "NativeRemoteParamGateway.h"
#include "../../engine/remote/RemoteWireCodec.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include <atomic>
#include <chrono>
#include <thread>
#include <memory>
#include <vector>
#include <unordered_set>

namespace armix::remote {
struct HelperRow final {
    std::uint64_t channel=0;
    juce::String name,role;
    float faderDb=-60,pan=0;
    bool mute=false,solo=false,known=false,stereo=false,clip=false;
    std::optional<float> peakL,peakR;
    std::array<bool,4> permitted{};
    std::array<std::uint64_t,4> fences{};
    bool operator==(const HelperRow&)const=default;
};
struct HelperReadback final {
    Revision context{};
    std::uint64_t revision=0;
    bool live=false;
    std::vector<HelperRow> rows;
};
struct HelperAck final {std::uint64_t ticket=0;bool accepted=false;std::uint64_t minReadbackRevision=0;};
struct HelperParamRow final {juce::String id,name;float normalized=0;int steps=0;bool toggle=false,canWrite=false;
    bool operator==(const HelperParamRow&)const=default;};
struct HelperParamView final {
    ParamSelection selection;Revision context{};std::uint64_t revision=0,fence=0;bool live=false;
    std::vector<HelperParamRow> rows;
};
inline bool sameParameterSelection(const ParamSelection& a,const ParamSelection& b)noexcept{
    return a.channel==b.channel&&a.instance.view()==b.instance.view()&&a.catalog.view()==b.catalog.view();
}
enum class HelperPhase : std::uint8_t {connecting,awaitingApproval,active,ended,failed};

// Worker owns only its own socket and parsed presentation snapshots.
// CONTROL thread supplies typed final intents; no GUI peer or engine pointer
// on this worker. Cancellation is atomic and never waits for TLS/socket I/O.
class NativeRemoteHelper final {
public:
    static std::shared_ptr<NativeRemoteHelper> start(LanInvite invite,std::string name){
        auto owner=std::shared_ptr<NativeRemoteHelper>(new NativeRemoteHelper);
        try {std::thread([owner,invite=std::move(invite),name=std::move(name)]()mutable{
            owner->run(std::move(invite),std::move(name));}).detach();}
        catch(...){return {};}
        return owner;
    }
    void stop()noexcept{stop_.store(true,std::memory_order_release);}
    bool done()const noexcept{return done_.load(std::memory_order_acquire);}
    bool incompatible()const noexcept{return incompatible_.load(std::memory_order_acquire);}
    HelperPhase phase()const noexcept{return phase_.load(std::memory_order_acquire);}
    std::shared_ptr<const HelperReadback> readback()const noexcept{return state_.load(std::memory_order_acquire);}
    bool takeAck(HelperAck& a)noexcept{return acks_.tryPop(a);}
    bool takeDetailAck(HelperDetailAck& a)noexcept{return detailAcks_.tryPop(a);}
    void selectDetail(std::uint64_t channel)noexcept{selectedDetail_.store(channel,std::memory_order_release);}
    std::shared_ptr<const HelperDetailReadback> detail()const noexcept{return detail_.load(std::memory_order_acquire);}
    // Single CONTROL producer. Host values/fences come exclusively from last
    // received readback, never from a desired knob value or a helper UI claim.
    std::uint64_t submit(std::uint64_t channel,Operation op,std::variant<double,bool> value){
        const auto view=readback();
        const auto i=index(op);
        if(stop_.load()||phase()!=HelperPhase::active||!view||!view->live||!i||serial_==UINT64_MAX)return 0;
        const auto row=std::find_if(view->rows.begin(),view->rows.end(),[&](const auto& r){return r.channel==channel;});
        if(row==view->rows.end()||!row->known||!row->permitted[*i]||!row->fences[*i])return 0;
        Intent q;q.observed=view->context;q.sequence=++serial_;q.operation=op;q.channel={channel};
        q.value=value;
        if(op==Operation::faderDb&&!scalarInRange(q,-60.,row->role=="GROUP"||row->role=="FX_RETURN"?12.:10.))return 0;
        if(op==Operation::pan&&!scalarInRange(q,-1.,1.))return 0;
        if((op==Operation::mute||op==Operation::solo)&&!std::holds_alternative<bool>(value))return 0;
        q.observedControlGeneration=row->fences[*i];q.value=value;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush({false,q,{}})){pendingCount_.fetch_sub(1,std::memory_order_release);return 0;}
        return q.sequence;
    }
    std::uint64_t submitDetail(DetailIntent q){
        const auto view=detail();
        if(stop_.load()||phase()!=HelperPhase::active||!view||!view->live||view->channel!=q.channel||
           selectedDetail_.load(std::memory_order_acquire)!=q.channel||view->revision<minDetailReady_.load(std::memory_order_acquire)||serial_==UINT64_MAX)return 0;
        q.observed=view->context;q.fence=view->fence;q.sequence=++serial_;
        if(!admittedDetailCommand(*view,q))return 0;
        bool expected=false;
        if(!detailBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush({true,{},q})){
            pendingCount_.fetch_sub(1,std::memory_order_release);detailBusy_.store(false,std::memory_order_release);return 0;
        }
        return q.sequence;
    }
    void selectParam(const ParamSelection& s){selectedParam_.store(s.valid()?std::make_shared<ParamSelection>(s):nullptr,std::memory_order_release);}
    std::shared_ptr<const HelperParamView> paramView()const noexcept{return paramView_.load(std::memory_order_acquire);}
    bool takeParamAck(HelperDetailAck& ack)noexcept{return paramAcks_.tryPop(ack);}
    std::uint64_t submitParam(ParamIntent q){
        const auto view=paramView();const auto selected=selectedParam_.load(std::memory_order_acquire);
        if(stop_.load()||phase()!=HelperPhase::active||!view||!view->live||!selected||
           !sameParameterSelection(*selected,q.selection)||!sameParameterSelection(view->selection,q.selection)||
           view->revision<minParamReady_.load(std::memory_order_acquire)||serial_==UINT64_MAX)return 0;
        const auto id=NativeRemoteParamGateway::jstr(q.parameter);
        if(!std::any_of(view->rows.begin(),view->rows.end(),[&](const auto& r){return r.id==id&&r.canWrite;}))return 0;
        q.sequence=++serial_;q.observed=view->context;q.fence=view->fence;
        if(!q.valid())return 0;
        bool expected=false;if(!paramBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        pendingCount_.fetch_add(1,std::memory_order_release);
        Command cmd;cmd.parameter=true;cmd.param=q;
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1,std::memory_order_release);paramBusy_.store(false,std::memory_order_release);return 0;}
        return q.sequence;
    }
private:
    struct Command {bool edit=false;Intent scalar{};DetailIntent detail{};bool parameter=false;ParamIntent param{};};
    using Clock=std::chrono::steady_clock;
    static constexpr std::array<Operation,4> operations{Operation::faderDb,Operation::pan,Operation::mute,Operation::solo};
    static std::optional<std::size_t> index(Operation op){
        for(std::size_t i=0;i<operations.size();++i)if(operations[i]==op)return i;
        return {};
    }
    static bool extractRevision(const juce::var& json,Revision& rev){
        using armix::native_mixer::decimalId;
        auto w=decimalId(json.getProperty("workspace",{}),true),d=decimalId(json.getProperty("device",{})),
            g=decimalId(json.getProperty("graph",{})),r=decimalId(json.getProperty("roster",{}));
        if(!w||!d||!g||!r)return false;
        rev={*w,*d,*g,*r};return true;
    }
    static bool rowFrom(const juce::var& src,HelperRow& row){
        using armix::native_mixer::decimalId;
        using armix::native_mixer::finiteNumber;
        const auto id=decimalId(src.getProperty("id",{}));
        const auto name=src.getProperty("name",{}),role=src.getProperty("role",{});
        const auto db=finiteNumber(src.getProperty("faderDb",{})),pan=finiteNumber(src.getProperty("pan",{}));
        const auto mute=src.getProperty("mute",{}),solo=src.getProperty("solo",{}),known=src.getProperty("known",{});
        if(!id||!name.isString()||!role.isString()||name.toString().length()>32||
           !db||*db< -60||*db>12||!pan||std::abs(*pan)>1||!mute.isBool()||!solo.isBool()||!known.isBool())return false;
        row.channel=*id;row.name=name.toString();row.role=role.toString();row.faderDb=float(*db);
        row.pan=float(*pan);row.mute=bool(mute);row.solo=bool(solo);row.known=bool(known);
        row.stereo=src.getProperty("stereo",{})==juce::var(true);
        const auto l=finiteNumber(src.getProperty("peakLDb",{})),r=finiteNumber(src.getProperty("peakRDb",{}));
        if(l&&*l>=-60&&*l<=0&&(!row.stereo||(r&&*r>=-60&&*r<=0))){
            row.peakL=float(*l);if(row.stereo)row.peakR=float(*r);
            row.clip=src.getProperty("clip",{})==juce::var(true);
        }
        if(row.role!="INPUT"&&row.role!="GROUP"&&row.role!="FX_RETURN"&&row.role!="MAIN")return false;
        for(std::size_t i=0;i<operations.size();++i){
            const auto prefix=juce::String(std::string(wireOperation(operations[i])));
            auto f=decimalId(src.getProperty(juce::Identifier(prefix+"Fence"),{}),true);
            const auto allowed=src.getProperty(juce::Identifier(prefix+"Allowed"),{});
            if(!f||!allowed.isBool())return false;
            row.fences[i]=*f;row.permitted[i]=bool(allowed)&&*f!=0&&row.known;
        }
        return true;
    }
    static std::string encode(const Intent& q){
        const auto& r=q.observed;
        std::string scalar;
        if(const auto* b=std::get_if<bool>(&q.value))scalar=*b?"true":"false";
        else{
            std::array<char,64> chars{};
            const auto result=std::to_chars(chars.data(),chars.data()+chars.size(),std::get<double>(q.value),std::chars_format::general,12);
            if(result.ec!=std::errc{})return {};
            scalar.assign(chars.data(),result.ptr);
        }
        return "SET\t"+std::to_string(q.sequence)+"\t"+std::to_string(r.workspace)+"\t"+
            std::to_string(r.device)+"\t"+std::to_string(r.graph)+"\t"+std::to_string(r.roster)+"\t"+
            std::to_string(q.observedControlGeneration)+"\t"+std::string(wireOperation(q.operation))+"\t"+
            std::to_string(q.channel.value)+"\t0\t"+
            scalar;
    }
    bool exchange(LanClient& c,std::string_view message,LanFrame& answer){
        LanFrame request;return LanFrame::make(message,request)&&c.exchange(request,answer,&stop_);
    }
    void unavailable(){
        auto prior=readback();if(prior&&!prior->live)return;
        auto next=prior?std::make_shared<HelperReadback>(*prior):std::make_shared<HelperReadback>();
        next->live=false;next->revision=++viewSerial_;
        state_.store(next,std::memory_order_release);
    }
    bool acknowledge(LanClient& c,const Intent& q){
        LanFrame answer;if(!exchange(c,encode(q),answer))return false;
        const auto prefix="ACK\t"+std::to_string(q.sequence)+"\t";
        if(!answer.view().starts_with(prefix))return false;
        // Only ACCEPTED is proven by the owner's later readback. Unknown or
        // superseded is not painted successful. Never replay automatically.
        return acks_.tryPush({q.sequence,answer.view().substr(prefix.size())=="ACCEPTED",viewSerial_+1});
    }
    bool refresh(LanClient& c,bool& forceReceipt){
        using namespace std::chrono_literals;
        auto next=std::make_shared<HelperReadback>();
        std::unordered_set<std::uint64_t> ids;
        for(std::uint64_t page=0;page<64&&!stop_.load();++page){
            LanFrame a;
            // Prioritize actual user input while updating very large mixers.
            // If new intent is pending, return to the command loop without
            // publishing a partial mixed-revision snapshot.
            if(page&&pendingCount_.load(std::memory_order_acquire)>0)return true;
            if(!exchange(c,"STATE\t"+std::to_string(page),a))return false;
            if(a.view()=="STATE_UNAVAILABLE"){unavailable();return true;}
            if(a.view()=="WAIT_STATE"){std::this_thread::sleep_for(65ms);if(!exchange(c,"STATE\t"+std::to_string(page),a))return false;}
            if(a.view()=="STATE_UNAVAILABLE"||a.view()=="WAIT_STATE"){unavailable();return true;}
            const auto j=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
            if(j.getProperty("schema",{})!=juce::var("arsonlink.state.v2")){
                incompatible_.store(true,std::memory_order_release);return false;
            }
            Revision context;const auto pageN=armix::native_mixer::decimalId(j.getProperty("page",{}),true);
            const auto more=j.getProperty("moreChannels",{});const auto rows=j.getProperty("channels",{});
            const auto status=j.getProperty("status",{}).toString();
            if(!extractRevision(j,context)||!pageN||*pageN!=page||!more.isBool()||!rows.isArray()||rows.size()>16||
               (status!="READY"&&status!="VIEW_ONLY")){unavailable();return true;}
            if(page==0){next->context=context;next->live=status=="READY";}
            if(context!=next->context||next->live!=(status=="READY")){unavailable();return true;}
            for(const auto& src:*rows.getArray()){
                HelperRow row;if(!rowFrom(src,row)||!ids.insert(row.channel).second){unavailable();return true;}
                next->rows.push_back(std::move(row));
            }
            if(!bool(more)){
                const auto prior=readback();
                if(forceReceipt||!prior||prior->context!=next->context||prior->live!=next->live||prior->rows!=next->rows){
                    next->revision=++viewSerial_;state_.store(next,std::memory_order_release);
                }
                forceReceipt=false;return true;
            }
            std::this_thread::sleep_for(60ms);
        }
        unavailable();return !stop_.load();
    }
    bool refreshDetail(LanClient& c,std::uint64_t channel,bool& forceReceipt){
        using namespace std::chrono_literals;
        auto next=std::make_shared<HelperDetailReadback>();
        for(std::uint64_t page=0;page<=32&&!stop_.load();++page){
            if(selectedDetail_.load(std::memory_order_acquire)!=channel||
               (page&&pendingCount_.load(std::memory_order_acquire)>0))return true;
            LanFrame a;
            if(!exchange(c,"DETAIL\t"+std::to_string(channel)+"\t"+std::to_string(page),a))return false;
            bool more=false;
            const auto j=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
            if(a.view()=="DETAIL_UNAVAILABLE"||!appendDetailPage(*next,j,channel,page,more)){
                auto prior=detail();
                if(forceReceipt||!prior||prior->channel!=channel||prior->live){
                    auto unavailable=std::make_shared<HelperDetailReadback>();unavailable->channel=channel;
                    unavailable->revision=++detailSerial_;
                    if(finishDetail_){finishDetail_=false;detailBusy_.store(false,std::memory_order_release);}
                    detail_.store(unavailable,std::memory_order_release);
                }
                forceReceipt=false;
                return true;
            }
            if(!more){
                if(selectedDetail_.load(std::memory_order_acquire)!=channel)return true;
                auto prior=detail();
                if(forceReceipt||!prior||!next->sameView(*prior)){
                    next->revision=++detailSerial_;
                    if(finishDetail_){finishDetail_=false;detailBusy_.store(false,std::memory_order_release);}
                    detail_.store(next,std::memory_order_release);
                }
                forceReceipt=false;
                return true;
            }
        }
        return !stop_.load();
    }
    bool editResponse(std::string_view response,std::uint64_t seq,std::string_view prefix,bool& forceDetail,bool& forceState){
        const auto key=std::string(prefix)+"\t"+std::to_string(seq)+"\t";
        if(!response.starts_with(key))return false;
        const auto status=response.substr(key.size());
        if(status=="PENDING")return true;
        if(status!="ACCEPTED"&&status!="REJECTED"&&status!="OUTCOME_UNKNOWN"&&status!="REJECTED_REPLAY"&&status!="UNKNOWN")return false;
        // Terminal receipt, not optimistic success; deliver only against a
        // subsequent detail readback revision from this worker.
        minDetailReady_.store(detailSerial_+1,std::memory_order_release);
        if(!detailAcks_.tryPush({seq,status=="ACCEPTED",detailSerial_+1}))return false;
        activeEdit_.reset();finishDetail_=true;forceDetail=true;forceState=true;
        return true;
    }
    bool refreshParam(LanClient& c,const ParamSelection& selected,bool& force){
        LanFrame a;if(!exchange(c,encodeParamState(selected),a))return false;
        auto next=std::make_shared<HelperParamView>();next->selection=selected;
        if(a.view()!="PARAM_UNAVAILABLE"){
            const auto j=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
            using armix::native_mixer::decimalId;using armix::native_mixer::finiteNumber;
            auto channel=decimalId(j.getProperty("channel",{}));auto fence=decimalId(j.getProperty("fence",{}));
            const auto rows=j.getProperty("rows",{});
            if(j.getProperty("schema",{})!=juce::var("arsonlink.params.v1")||!channel||*channel!=selected.channel||
               !fence||!detailRevision(j,next->context)||j.getProperty("instance",{})!=juce::var(NativeRemoteParamGateway::jstr(selected.instance))||
               j.getProperty("catalog",{})!=juce::var(NativeRemoteParamGateway::jstr(selected.catalog))||
               !detailBool(j,"live")||!rows.isArray()||rows.size()>128)return false;
            next->fence=*fence;next->live=true;
            for(const auto& item:*rows.getArray()){
                HelperParamRow row;
                const auto value=finiteNumber(item.getProperty("value",{}));const auto steps=item.getProperty("steps",{});
                if(!detailText(item,"id",row.id,128,true)||row.id.isEmpty()||!detailText(item,"name",row.name,48)||
                   !value||*value<0||*value>1||!steps.isInt()||int(steps)<0||int(steps)>1024)return false;
                if(std::any_of(next->rows.begin(),next->rows.end(),[&](const auto& r){return r.id==row.id;}))return false;
                row.normalized=float(*value);row.steps=int(steps);row.toggle=detailBool(item,"toggle");row.canWrite=detailBool(item,"canWrite");
                next->rows.push_back(std::move(row));
            }
        }
        auto current=selectedParam_.load(std::memory_order_acquire);
        if(!current||!sameParameterSelection(*current,selected))return true;
        const auto prior=paramView();
        if(force||!prior||!sameParameterSelection(prior->selection,selected)||prior->context!=next->context||
           prior->fence!=next->fence||prior->live!=next->live||prior->rows!=next->rows){
            next->revision=++paramSerial_;
            if(finishParam_){finishParam_=false;paramBusy_.store(false,std::memory_order_release);}
            paramView_.store(next,std::memory_order_release);
        }
        force=false;return true;
    }
    bool paramResponse(std::string_view response,std::uint64_t seq,std::string_view prefix,bool& force){
        const auto key=std::string(prefix)+"\t"+std::to_string(seq)+"\t";
        if(!response.starts_with(key))return false;
        const auto status=response.substr(key.size());
        if(status=="PENDING")return true;
        if(status!="ACCEPTED"&&status!="REJECTED"&&status!="OUTCOME_UNKNOWN"&&status!="UNKNOWN")return false;
        minParamReady_.store(paramSerial_+1,std::memory_order_release);
        if(!paramAcks_.tryPush({seq,status=="ACCEPTED",paramSerial_+1}))return false;
        activeParam_.reset();finishParam_=true;force=true;return true;
    }
    void run(LanInvite invite,std::string name)noexcept{
        using namespace std::chrono_literals;
        bool ok=false;
        try{
            LanClient c;
            if(c.connectPinned(invite,name,&stop_)){
                phase_.store(HelperPhase::awaitingApproval,std::memory_order_release);
                if(c.awaitApproval(&stop_)){
                    phase_.store(HelperPhase::active,std::memory_order_release);
                    ok=true;auto refreshAt=Clock::now(),detailAt=refreshAt,resultAt=refreshAt,paramAt=refreshAt,paramResultAt=refreshAt;
                    bool forceReceipt=false,forceDetail=false,forceParam=false;std::shared_ptr<const ParamSelection> priorParam;std::uint64_t priorSelection=0;
                    while(!stop_.load(std::memory_order_acquire)){
                        const auto selection=selectedDetail_.load(std::memory_order_acquire);
                        if(selection!=priorSelection){priorSelection=selection;forceDetail=true;detailAt=Clock::now();}
                        auto selectedParam=selectedParam_.load(std::memory_order_acquire);
                        if(selectedParam!=priorParam){priorParam=selectedParam;forceParam=true;paramAt=Clock::now();}
                        Command q;
                        if(commands_.tryPop(q)){
                            pendingCount_.fetch_sub(1,std::memory_order_acq_rel);
                            if(q.parameter){
                                LanFrame answer;activeParam_=q.param.sequence;
                                if(!exchange(c,encodeParam(q.param),answer)||
                                   !paramResponse(answer.view(),q.param.sequence,"PARAM_ACK",forceParam)){ok=false;break;}
                                paramResultAt=Clock::now()+100ms;
                            }else if(q.edit){
                                LanFrame answer;activeEdit_=q.detail.sequence;
                                if(!exchange(c,encodeDetailEdit(q.detail),answer)||
                                   !editResponse(answer.view(),q.detail.sequence,"EDIT_ACK",forceDetail,forceReceipt)){ok=false;break;}
                                resultAt=Clock::now()+150ms;
                            }else{
                                if(!acknowledge(c,q.scalar)){ok=false;break;}
                                forceReceipt=true;refreshAt=Clock::now();
                            }
                        }
                        if(activeEdit_&&Clock::now()>=resultAt){
                            LanFrame answer;const auto seq=*activeEdit_;
                            if(!exchange(c,"RESULT\t"+std::to_string(seq),answer)||
                               !editResponse(answer.view(),seq,"EDIT_RESULT",forceDetail,forceReceipt)){ok=false;break;}
                            resultAt=Clock::now()+200ms;
                        }
                        if(activeParam_&&Clock::now()>=paramResultAt){
                            LanFrame answer;const auto seq=*activeParam_;
                            if(!exchange(c,"PRESULT\t"+std::to_string(seq),answer)||
                               !paramResponse(answer.view(),seq,"PARAM_RESULT",forceParam)){ok=false;break;}
                            paramResultAt=Clock::now()+150ms;
                        }
                        if(selectedParam&&(forceParam||Clock::now()>=paramAt)){
                            if(!refreshParam(c,*selectedParam,forceParam)){ok=false;break;}
                            paramAt=Clock::now()+500ms;
                        }else if(!selectedParam&&finishParam_){finishParam_=false;paramBusy_.store(false,std::memory_order_release);}
                        // A selected detail is a bounded independent view.
                        // Do not fetch it when the drawer is closed.
                        if(selection&&(forceDetail||Clock::now()>=detailAt)){
                            if(!refreshDetail(c,selection,forceDetail)){ok=false;break;}
                            detailAt=Clock::now()+450ms;
                        }else if(!selection&&finishDetail_){finishDetail_=false;detailBusy_.store(false,std::memory_order_release);}
                        if(forceReceipt||Clock::now()>=refreshAt){
                            if(!refresh(c,forceReceipt)){ok=false;break;}
                            const auto view=readback();
                            refreshAt=Clock::now()+(selection?250ms:view&&view->rows.size()<=16?150ms:350ms);
                        }
                        std::this_thread::sleep_for(5ms);
                    }
                }
            }
        }catch(...){}
        try{unavailable();}catch(...){}
        phase_.store(ok||stop_.load()?HelperPhase::ended:HelperPhase::failed,std::memory_order_release);
        done_.store(true,std::memory_order_release);
    }
    std::atomic<HelperPhase> phase_{HelperPhase::connecting};
    std::atomic<bool> stop_{false},done_{false},incompatible_{false};
    std::atomic<unsigned> pendingCount_{0};
    std::atomic<std::shared_ptr<const HelperReadback>> state_;
    armix::rt::SpscQueue<Command,32> commands_;
    armix::rt::SpscQueue<HelperAck,64> acks_;
    armix::rt::SpscQueue<HelperDetailAck,32> detailAcks_;
    std::atomic<std::shared_ptr<const HelperDetailReadback>> detail_;
    std::atomic<std::uint64_t> selectedDetail_{0},minDetailReady_{0};std::atomic<bool> detailBusy_{false};
    std::optional<std::uint64_t> activeEdit_;bool finishDetail_=false;std::uint64_t detailSerial_=0;
    std::atomic<std::shared_ptr<const ParamSelection>> selectedParam_;
    std::atomic<std::shared_ptr<const HelperParamView>> paramView_;
    armix::rt::SpscQueue<HelperDetailAck,32> paramAcks_;
    std::atomic<bool> paramBusy_{false};std::atomic<std::uint64_t> minParamReady_{0};
    std::optional<std::uint64_t> activeParam_;bool finishParam_=false;std::uint64_t paramSerial_=0;
    std::uint64_t serial_=0,viewSerial_=0; // respective single owners
};
} // namespace armix::remote
