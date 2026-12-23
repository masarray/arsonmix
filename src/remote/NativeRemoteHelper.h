// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LanTransport.h"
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
        if(!commands_.tryPush(q)){pendingCount_.fetch_sub(1,std::memory_order_release);return 0;}
        return q.sequence;
    }
private:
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
    void run(LanInvite invite,std::string name)noexcept{
        using namespace std::chrono_literals;
        bool ok=false;
        try{
            LanClient c;
            if(c.connectPinned(invite,name,&stop_)){
                phase_.store(HelperPhase::awaitingApproval,std::memory_order_release);
                if(c.awaitApproval(&stop_)){
                    phase_.store(HelperPhase::active,std::memory_order_release);
                    ok=true;auto refreshAt=Clock::now();bool forceReceipt=false;
                    while(!stop_.load(std::memory_order_acquire)){
                        Intent q;
                        if(commands_.tryPop(q)){
                            pendingCount_.fetch_sub(1,std::memory_order_acq_rel);
                            if(!acknowledge(c,q)){ok=false;break;}
                            forceReceipt=true;refreshAt=Clock::now();
                        }
                        if(Clock::now()>=refreshAt){
                            if(!refresh(c,forceReceipt)){ok=false;break;}
                            const auto view=readback();
                            refreshAt=Clock::now()+(view&&view->rows.size()<=16?150ms:350ms);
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
    armix::rt::SpscQueue<Intent,32> commands_;
    armix::rt::SpscQueue<HelperAck,64> acks_;
    std::uint64_t serial_=0,viewSerial_=0; // respective single owners
};
} // namespace armix::remote
