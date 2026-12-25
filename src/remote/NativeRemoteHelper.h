// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LanTransport.h"
#include "NativeRemoteHelperDetail.h"
#include "NativeRemotePluginCatalog.h"
#include "NativeRemoteParamGateway.h"
#include "NativeRemoteRosterGateway.h"
#include "NativeRemoteDeviceGateway.h"
#include "NativeRemoteBrowserTransport.h"
#include "../../engine/remote/RemotePhysicalInputContract.h"
#include "../../engine/remote/RemoteWireCodec.h"
#include "../../engine/remote/RemotePlayerTransport.h"
#include "../../engine/remote/RemoteRecord.h"
#include "NativeRemoteSceneGateway.h"
#include "../../engine/remote/RemoteDlmsControl.h"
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
struct HelperAuxView final {juce::var data;std::uint64_t revision=0;bool live=false;};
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
    bool deviceAvailable()const noexcept{return deviceAvailable_.load(std::memory_order_acquire);}
    bool rosterAvailable()const noexcept{return rosterAvailable_.load(std::memory_order_acquire);}
    HelperPhase phase()const noexcept{return phase_.load(std::memory_order_acquire);}
    std::shared_ptr<const HelperReadback> readback()const noexcept{return state_.load(std::memory_order_acquire);}
    bool takeAck(HelperAck& a)noexcept{return acks_.tryPop(a);}
    bool takeDetailAck(HelperDetailAck& a)noexcept{return detailAcks_.tryPop(a);}
    void selectNativeSnapshot(bool selected)noexcept{nativeSelected_.store(selected,std::memory_order_release);}
    std::shared_ptr<const HelperAuxView> nativeSnapshot()const noexcept{return nativeView_.load(std::memory_order_acquire);}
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
    enum class PluginScanStatus : std::uint8_t {idle,requested,started,rejected};
    PluginScanStatus pluginScanStatus()const noexcept{return pluginScanStatus_.load(std::memory_order_acquire);}
    juce::var pluginCatalogView()const{
        if(phase()!=HelperPhase::active)return {};
        const auto view=nativeSnapshot();if(!view)return {};
        auto catalog=view->data.getProperty("remoteFxCatalog",{});
        if(!catalog.isObject())return {};
        const auto status=pluginScanStatus();
        if(status==PluginScanStatus::idle)return catalog;
        catalog=catalog.clone();auto& d=*catalog.getDynamicObject();
        if(status==PluginScanStatus::requested||status==PluginScanStatus::started){
            d.setProperty("remoteCanScan",false);
            d.setProperty("message",status==PluginScanStatus::requested?"Waiting for host scan":"Host scan started; waiting for status");
        }else if(status==PluginScanStatus::rejected)
            d.setProperty("message","Host could not start scan. Retry when ready.");
        return catalog;
    }
    std::uint64_t requestPluginScan(){
        const auto view=nativeSnapshot();
        if(stop_.load()||phase()!=HelperPhase::active||!view||serial_==UINT64_MAX||
           view->data.getProperty("remoteFxCatalog",{}).getProperty("remoteCanScan",{})!=juce::var(true))return 0;
        const auto workspace=armix::native_mixer::decimalId(view->data.getProperty("workspaceGeneration",{}),true);
        if(!workspace)return 0;
        auto status=pluginScanStatus_.load(std::memory_order_acquire);
        if(status==PluginScanStatus::requested||status==PluginScanStatus::started)return 0;
        if(!pluginScanStatus_.compare_exchange_strong(status,PluginScanStatus::requested,std::memory_order_acq_rel))return 0;
        Command cmd;cmd.pluginScan=true;cmd.pluginWorkspace=*workspace;cmd.pluginSequence=++serial_;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1,std::memory_order_release);pluginScanStatus_.store(PluginScanStatus::rejected);return 0;}
        return cmd.pluginSequence;
    }
    void selectRoster(bool selected)noexcept{rosterSelected_.store(selected,std::memory_order_release);}
    std::shared_ptr<const HelperAuxView> rosterView()const noexcept{return rosterView_.load(std::memory_order_acquire);}
    bool takeRosterAck(HelperDetailAck& ack)noexcept{return rosterAcks_.tryPop(ack);}
    std::uint64_t submitRoster(RosterIntent q){
        const auto v=rosterView();if(stop_.load()||phase()!=HelperPhase::active||!rosterSelected_.load()||
            !v||!v->live||v->revision<minRosterReady_.load()||serial_==UINT64_MAX)return 0;
        if(!detailRevision(v->data,q.observed))return 0;
        const auto fence=armix::native_mixer::decimalId(v->data.getProperty("fence",{}));
        if(!fence)return 0;q.fence=*fence;q.sequence=++serial_;
        if(encodeRosterEdit(q).empty())return 0;
        bool expect=false;if(!rosterBusy_.compare_exchange_strong(expect,true))return 0;
        pendingCount_.fetch_add(1,std::memory_order_release);Command cmd;cmd.roster=true;cmd.rosterIntent=q;
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1);rosterBusy_.store(false);return 0;}
        return q.sequence;
    }
    // On demand: no browser polls while its Remote tab is hidden.
    bool browserTransportAvailable()const noexcept{return browserTransportAvailable_.load(std::memory_order_acquire);}
    void selectBrowserTransport(bool selected)noexcept{browserSelected_.store(selected,std::memory_order_release);}
    std::shared_ptr<const BrowserTransportView> browserTransportView()const noexcept{return browserView_.load(std::memory_order_acquire);}
    bool takeBrowserTransportAck(BrowserTransportAck& ack)noexcept{return browserAcks_.tryPop(ack);}
    std::uint64_t submitBrowserToggle(){
        const auto v=browserTransportView();
        if(stop_.load()||phase()!=HelperPhase::active||!browserSelected_.load()||!v||!v->ready||v->busy||serial_==UINT64_MAX)return 0;
        bool expected=false;if(!browserBusy_.compare_exchange_strong(expected,true))return 0;
        Command cmd;cmd.browserToggle=true;cmd.browserIntent={++serial_,v->workspace,v->context,v->revision};
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1,std::memory_order_release);browserBusy_.store(false);return 0;}
        return cmd.browserIntent.sequence;
    }
    std::uint64_t submitPhysicalInput(PhysicalInputIntent q){
        const auto v=nativeSnapshot();
        if(stop_.load()||phase()!=HelperPhase::active||!rosterAvailable()||!v||!v->live||serial_==UINT64_MAX)return 0;
        const auto p=armix::native_mixer::MixerProjection::read(v->data);
        if(!p||!p->admitted||!p->liveRosterVerified||p->logicalOnly||q.observed!=Revision{p->workspace,p->epoch,p->revision,p->roster})return 0;
        bool expected=false;if(!rosterBusy_.compare_exchange_strong(expected,true))return 0;
        q.sequence=++serial_;
        if(!q.valid()){rosterBusy_.store(false);return 0;}
        Command cmd;cmd.roster=true;cmd.physicalInput=true;cmd.physical=q;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1);rosterBusy_.store(false);return 0;}
        return q.sequence;
    }
    std::uint64_t submitPhysicalBusOutput(PhysicalBusOutputIntent q){
        const auto v=nativeSnapshot();
        if(stop_.load()||phase()!=HelperPhase::active||!rosterAvailable()||!v||!v->live||serial_==UINT64_MAX)return 0;
        const auto p=armix::native_mixer::MixerProjection::read(v->data);
        if(!p||!p->admitted||!p->liveRosterVerified||p->logicalOnly||q.observed!=Revision{p->workspace,p->epoch,p->revision,p->roster})return 0;
        bool expected=false;if(!rosterBusy_.compare_exchange_strong(expected,true))return 0;
        q.sequence=++serial_;
        if(!q.valid()){rosterBusy_.store(false);return 0;}
        Command cmd;cmd.roster=true;cmd.physicalBus=true;cmd.bus=q;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1);rosterBusy_.store(false);return 0;}
        return q.sequence;
    }
    bool sceneViewAvailable()const noexcept{return sceneAvailable_.load(std::memory_order_acquire);}
    void selectScenes(bool selected)noexcept{
        if(sceneSelected_.exchange(selected,std::memory_order_acq_rel)!=selected){
            sceneAvailable_.store(false,std::memory_order_release);sceneView_.store({},std::memory_order_release);
        }
    }
    std::shared_ptr<const SceneView> sceneView()const noexcept{return sceneView_.load(std::memory_order_acquire);}
    bool takeSceneAck(SceneAck& ack)noexcept{return sceneAcks_.tryPop(ack);}
    std::uint64_t submitSceneAction(SceneAction action,std::uint64_t token=0){
        const auto view=sceneView();
        if(stop_.load()||phase()!=HelperPhase::active||!sceneSelected_.load()||!sceneViewAvailable()||
           !view||!view->allows(action,token)||serial_==UINT64_MAX)return 0;
        bool expected=false;if(!sceneBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        Command q;q.scene=true;q.sceneRequest={++serial_,view->workspace,view->context,token,action};
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(q)){pendingCount_.fetch_sub(1,std::memory_order_release);sceneBusy_.store(false,std::memory_order_release);return 0;}
        return q.sceneRequest.ticket;
    }
    bool playerTransportAvailable()const noexcept{return playerAvailable_.load(std::memory_order_acquire);}
    void selectPlayerTransport(bool selected)noexcept{
        if(playerSelected_.exchange(selected,std::memory_order_acq_rel)!=selected){
            playerAvailable_.store(false,std::memory_order_release);playerView_.store({},std::memory_order_release);
        }
    }
    std::shared_ptr<const PlayerTransportView> playerTransportView()const noexcept{return playerView_.load(std::memory_order_acquire);}
    bool takePlayerTransportAck(PlayerTransportAck& a)noexcept{return playerAcks_.tryPop(a);}
    std::uint64_t submitPlayerTransport(PlayerTransportOperation op){
        const auto view=playerTransportView();
        if(stop_.load()||phase()!=HelperPhase::active||!playerSelected_.load()||
           !playerTransportAvailable()||!view||!view->allows(op)||serial_==UINT64_MAX)return 0;
        bool expected=false;if(!playerBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        Command q;q.player=true;q.playerRequest={++serial_,view->workspace,view->context,op};
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(q)){pendingCount_.fetch_sub(1,std::memory_order_release);playerBusy_.store(false,std::memory_order_release);return 0;}
        return q.playerRequest.ticket;
    }
    bool recordViewAvailable()const noexcept{return recordAvailable_.load(std::memory_order_acquire);}
    void selectRecord(bool selected)noexcept{
        if(recordSelected_.exchange(selected,std::memory_order_acq_rel)!=selected){
            recordAvailable_.store(false,std::memory_order_release);recordView_.store({},std::memory_order_release);
        }
    }
    std::shared_ptr<const RecordView> recordView()const noexcept{return recordView_.load(std::memory_order_acquire);}
    bool takeRecordAck(RecordAck& a)noexcept{return recordAcks_.tryPop(a);}
    std::uint64_t submitRecord(RecordOperation op){
        const auto view=recordView();
        if(stop_.load()||phase()!=HelperPhase::active||!recordSelected_.load()||
           !recordViewAvailable()||!view||!view->allows(op)||serial_==UINT64_MAX)return 0;
        bool expected=false;if(!recordBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        Command q;q.record=true;q.recordRequest={++serial_,view->workspace,view->context,op};
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(q)){pendingCount_.fetch_sub(1,std::memory_order_release);recordBusy_.store(false,std::memory_order_release);return 0;}
        return q.recordRequest.ticket;
    }
    bool dlmsAvailable()const noexcept{return dlmsAvailable_.load(std::memory_order_acquire);}
    void selectDlms(bool selected)noexcept{
        if(dlmsSelected_.exchange(selected,std::memory_order_acq_rel)!=selected){
            dlmsAvailable_.store(false,std::memory_order_release);dlmsView_.store({},std::memory_order_release);
        }
    }
    std::shared_ptr<const DlmsView> dlmsView()const noexcept{return dlmsView_.load(std::memory_order_acquire);}
    bool takeDlmsAck(DlmsAck& ack)noexcept{return dlmsAcks_.tryPop(ack);}
    std::uint64_t submitDlmsPrepare(){return submitDlms(DlmsField::prepare,0,0.);}
    std::uint64_t submitDlms(DlmsField field,std::uint64_t token,double value){
        const auto view=dlmsView();
        if(stop_.load()||phase()!=HelperPhase::active||!dlmsSelected_.load()||!dlmsAvailable()||
           !view||!dlmsValueAllowed(field,value)||serial_==UINT64_MAX)return 0;
        if(field==DlmsField::prepare){if(!view->preparable||token!=0)return 0;}
        else if(!view->editable||!token||token>view->rows.size())return 0;
        bool expected=false;if(!dlmsBusy_.compare_exchange_strong(expected,true,std::memory_order_acq_rel))return 0;
        Command cmd;cmd.dlms=true;cmd.dlmsRequest={++serial_,view->workspace,view->epoch,view->revision,token,field,value};
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1,std::memory_order_release);dlmsBusy_.store(false,std::memory_order_release);return 0;}
        return cmd.dlmsRequest.ticket;
    }
    void selectDevice(bool selected)noexcept{deviceSelected_.store(selected,std::memory_order_release);}
    std::shared_ptr<const HelperAuxView> deviceView()const noexcept{return deviceView_.load(std::memory_order_acquire);}
    bool takeDeviceAck(HelperDetailAck& ack)noexcept{return deviceAcks_.tryPop(ack);}
    std::uint64_t submitDevice(NativeRemoteDeviceGateway::Choice choice){
        const auto v=deviceView();if(stop_.load()||phase()!=HelperPhase::active||!deviceSelected_.load()||!v||!v->live||
           v->revision<minDeviceReady_.load()||serial_==UINT64_MAX||!detailBool(v->data,"canSelect")||!choice.backend||!choice.playback)return 0;
        const auto w=armix::native_mixer::decimalId(v->data.getProperty("workspace",{}),true),
            rev=armix::native_mixer::decimalId(v->data.getProperty("revision",{}));
        if(!w||!rev)return 0;
        bool expected=false;if(!deviceBusy_.compare_exchange_strong(expected,true))return 0;
        Command cmd;cmd.device=true;cmd.deviceChoice=choice;cmd.deviceWorkspace=*w;cmd.deviceRevision=*rev;cmd.deviceSequence=++serial_;
        pendingCount_.fetch_add(1,std::memory_order_release);
        if(!commands_.tryPush(cmd)){pendingCount_.fetch_sub(1);deviceBusy_.store(false);return 0;}
        return cmd.deviceSequence;
    }
private:
    struct Command {bool edit=false;Intent scalar{};DetailIntent detail{};bool parameter=false;ParamIntent param{};bool roster=false;RosterIntent rosterIntent{};bool physicalInput=false;PhysicalInputIntent physical{};bool physicalBus=false;PhysicalBusOutputIntent bus{};bool device=false;NativeRemoteDeviceGateway::Choice deviceChoice{};
        bool browserToggle=false;BrowserTransportIntent browserIntent{};
        std::uint64_t deviceWorkspace=0,deviceRevision=0,deviceSequence=0;
        bool pluginScan=false;std::uint64_t pluginWorkspace=0,pluginSequence=0;
        bool player=false;PlayerTransportRequest playerRequest{};
        bool record=false;RecordRequest recordRequest{};
        bool scene=false;SceneRequest sceneRequest{};
        bool dlms=false;DlmsRequest dlmsRequest{};};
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
    bool refreshRoster(LanClient& c,bool& force){
        auto next=std::make_shared<HelperAuxView>();juce::Array<juce::var> rows;Revision context;std::uint64_t fence=0;
        for(std::uint64_t page=0;page<32;++page){
            if(!rosterSelected_.load()||(page&&pendingCount_.load()>0))return true;
            LanFrame a;if(!exchange(c,"ROSTER\t"+std::to_string(page),a))return false;
            if(a.view()=="ROSTER_UNAVAILABLE"){next->live=false;break;}
            auto obj=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
            Revision r;const auto f=armix::native_mixer::decimalId(obj.getProperty("fence",{})),pn=armix::native_mixer::decimalId(obj.getProperty("page",{}),true);
            const auto pageRows=obj.getProperty("rows",{}),more=obj.getProperty("more",{});
            if(obj.getProperty("schema",{})!=juce::var("arsonlink.roster.v1")||!f||!pn||*pn!=page||!detailRevision(obj,r)||!pageRows.isArray()||!more.isBool())return false;
            if(!page){next->data=obj;context=r;fence=*f;}
            if(context!=r||fence!=*f)return true;
            for(const auto& row:*pageRows.getArray())rows.add(row);
            if(rows.size()>1024)return false;
            if(!bool(more)){next->data.getDynamicObject()->setProperty("rows",juce::var(rows));next->live=true;break;}
        }
        if(!rosterSelected_.load())return true;
        const auto prior=rosterView();
        if(force||!prior||prior->live!=next->live||juce::JSON::toString(prior->data,true)!=juce::JSON::toString(next->data,true)){
            next->revision=++rosterSerial_;if(finishRoster_){finishRoster_=false;rosterBusy_.store(false);}
            rosterView_.store(next,std::memory_order_release);
        }
        force=false;return true;
    }
    bool rosterResponse(std::string_view response,std::uint64_t seq,std::string_view prefix,bool& force){
        const auto key=std::string(prefix)+"\t"+std::to_string(seq)+"\t";if(!response.starts_with(key))return false;
        const auto status=response.substr(key.size());if(status=="PENDING")return true;
        if(status!="ACCEPTED"&&status!="REJECTED"&&status!="OUTCOME_UNKNOWN"&&status!="UNKNOWN")return false;
        minRosterReady_.store(rosterSerial_+1);
        if(!rosterAcks_.tryPush({seq,status=="ACCEPTED",rosterSerial_+1}))return false;
        activeRoster_.reset();finishRoster_=true;force=true;return true;
    }
    bool refreshDevice(LanClient& c,bool& force){
        LanFrame frame;if(!exchange(c,"IOSTATE",frame))return false;
        auto next=std::make_shared<HelperAuxView>();
        if(frame.view()!="IO_UNAVAILABLE"){
            next->data=juce::JSON::parse(juce::String::fromUTF8(frame.bytes.data(),int(frame.size)));
            const auto& j=next->data;
            if(j.getProperty("schema",{})!=juce::var("arsonlink.io.v1")||
               !armix::native_mixer::decimalId(j.getProperty("workspace",{}),true)||
               !armix::native_mixer::decimalId(j.getProperty("revision",{}))||
               !j.getProperty("choices",{}).isArray()||j.getProperty("choices",{}).size()>8)return false;
            next->live=true;
        }
        if(!deviceSelected_.load())return true;
        const auto prior=deviceView();
        if(force||!prior||prior->live!=next->live||juce::JSON::toString(prior->data,true)!=juce::JSON::toString(next->data,true)){
            next->revision=++deviceSerial_;if(finishDevice_){finishDevice_=false;deviceBusy_.store(false);}
            deviceView_.store(next,std::memory_order_release);
        }
        force=false;return true;
    }
    bool refreshBrowserTransport(LanClient& c){
        LanFrame answer;if(!exchange(c,"BSTATE",answer))return false;
        const auto raw=answer.view();const auto view=decodeBrowserTransportView(raw);
        if(view){
            browserTransportAvailable_.store(true,std::memory_order_release);
            const auto prior=browserTransportView();
            if(!prior||*prior!=*view)browserView_.store(std::make_shared<BrowserTransportView>(*view),std::memory_order_release);
        }else{
            // Older peers and phone role never advertised this capability.
            if(raw=="ERROR\tINVALID_REQUEST"||raw=="ERROR\tPHONE_ROLE_REJECTED")browserUnsupported_=true;
            else if(raw!="BSTATE_UNAVAILABLE")return false;
            browserTransportAvailable_.store(false,std::memory_order_release);
            browserView_.store({},std::memory_order_release);
        }
        if(finishBrowser_){finishBrowser_=false;browserBusy_.store(false,std::memory_order_release);}
        return true;
    }
    bool browserTransportResponse(std::string_view response,std::uint64_t sequence,std::string_view prefix){
        const auto ack=decodeBrowserTransportAck(response,prefix);if(!ack||ack->ticket!=sequence)return false;
        if(ack->result==BrowserTransportResult::pending)return true;
        if(!browserAcks_.tryPush(*ack))return false;
        activeBrowser_.reset();finishBrowser_=true;return true;
    }
    bool deviceResponse(std::string_view response,std::uint64_t seq,std::string_view prefix,bool& force){
        const auto key=std::string(prefix)+"\t"+std::to_string(seq)+"\t";if(!response.starts_with(key))return false;
        const auto status=response.substr(key.size());if(status=="PENDING")return true;
        const bool accepted=status=="ACCEPTED_LIVE"||status=="ACCEPTED_MUTED";
        minDeviceReady_.store(deviceSerial_+1);
        if(!deviceAcks_.tryPush({seq,accepted,deviceSerial_+1}))return false;
        activeDevice_.reset();finishDevice_=true;force=true;return true;
    }
    static bool nativeNumber(std::string_view text,std::uint64_t& out){
        if(text.empty()||text.size()>20)return false;
        const auto result=std::from_chars(text.data(),text.data()+text.size(),out);
        return result.ec==std::errc{}&&result.ptr==text.data()+text.size();
    }
    void clearNativeDraft(){nativeBytes_.clear();nativeSerial_=nativePage_=nativeCount_=0;}
    void unavailableNative(){
        clearNativeDraft();const auto prior=nativeSnapshot();
        if(prior&&prior->data.isObject()){auto next=std::make_shared<HelperAuxView>();next->revision=++nativeViewSerial_;nativeView_.store(next,std::memory_order_release);}
    }
    // One bounded chunk per worker iteration; no network I/O on CONTROL.
    bool refreshNativePart(LanClient& c){
        LanFrame a;auto request="NVIEW\t"+std::to_string(nativeSerial_)+"\t"+std::to_string(nativePage_);
        // Avoid retransmitting the stable installed plug-in list with every
        // meter/strip update. Cache only the last complete accepted snapshot.
        if(!nativeSerial_&&!nativePage_){
            const auto prior=nativeSnapshot();
            if(prior&&prior->data.getProperty("remoteFxCatalog",{}).isObject()){
                const auto revision=prior->data.getProperty("remoteFxCatalogRevision",{}).toString().toStdString();
                if(NativeRemotePluginCatalog::validRevision(revision))request+="\t"+revision;
            }
        }
        if(!exchange(c,request,a))return false;
        const auto raw=a.view();
        // A bounded host rate limit is not an authority loss. Retain the
        // last completed view and retry the same initial request later.
        if(raw=="WAIT_NVIEW")return true;
        const auto split=raw.find('\n');
        if(raw=="NVIEW_UNAVAILABLE"||!raw.starts_with("NVIEW\t")||split==std::string_view::npos){unavailableNative();return true;}
        auto header=raw.substr(6,split-6);std::array<std::uint64_t,3> n{};
        for(std::size_t i=0;i<n.size();++i){const auto t=header.find('\t');if((i==2)!=(t==std::string_view::npos)||
            !nativeNumber(header.substr(0,t),n[i])){unavailableNative();return true;}
            if(t!=std::string_view::npos)header.remove_prefix(t+1);}
        const auto payload=raw.substr(split+1);
        constexpr std::size_t maxBytes=2*1024*1024, maxChunk=12000;
        if(!n[0]||n[1]!=nativePage_||n[2]==0||n[2]>176||n[1]>=n[2]||
           payload.empty()||payload.size()>maxChunk||nativeBytes_.size()>maxBytes-payload.size()||
           (nativeSerial_&&(nativeSerial_!=n[0]||nativeCount_!=n[2]))){
            unavailableNative();return true;
        }
        if(!nativeSerial_){nativeSerial_=n[0];nativeCount_=n[2];}
        nativeBytes_.append(payload);++nativePage_;
        if(nativePage_!=nativeCount_)return true;
        juce::var data;
        const auto result=juce::JSON::parse(juce::String::fromUTF8(nativeBytes_.data(),int(nativeBytes_.size())),data);
        clearNativeDraft();
        const auto projection=armix::native_mixer::MixerProjection::read(data);
        if(result.failed()||!data.isObject()||!data.getProperty("remoteViewScope",{}).isObject()||
           !projection||!projection->remoteView){unavailableNative();return true;}
        const auto revision=data.getProperty("remoteFxCatalogRevision",{}).toString().toStdString();
        if(NativeRemotePluginCatalog::validRevision(revision)&&!data.getProperty("remoteFxCatalog",{}).isObject()){
            const auto prior=nativeSnapshot();
            if(!prior||prior->data.getProperty("remoteFxCatalogRevision",{}).toString().toStdString()!=revision||
               !prior->data.getProperty("remoteFxCatalog",{}).isObject()){unavailableNative();return true;}
            data.getDynamicObject()->setProperty("remoteFxCatalog",prior->data.getProperty("remoteFxCatalog",{}));
        }
        // A start ACK is not completion. On the next full accepted inventory
        // the host's actual worker state takes ownership of the Scan button.
        if(pluginScanStatus_.load(std::memory_order_acquire)==PluginScanStatus::started)
            pluginScanStatus_.store(PluginScanStatus::idle,std::memory_order_release);
        auto next=std::make_shared<HelperAuxView>();next->data=std::move(data);
        next->live=projection->admitted&&projection->liveRosterVerified&&!projection->logicalOnly;next->revision=++nativeViewSerial_;
        nativeView_.store(next,std::memory_order_release);return true;
    }
    bool refreshScenes(LanClient& c){
        LanFrame answer;if(!exchange(c,"SCSTATE",answer))return false;
        const auto raw=answer.view();
        if(raw=="SCENE_UNAVAILABLE"||raw.starts_with("ERROR\t")){
            sceneAvailable_.store(false,std::memory_order_release);sceneView_.store({},std::memory_order_release);return true;
        }
        const auto json=juce::JSON::parse(juce::String::fromUTF8(raw.data(),static_cast<int>(raw.size())));
        const auto next=decodeSceneView(json);if(!next)return false;
        // Canonical recall replaced the workspace: discard old partial view
        // and cached plugin presentation even if the catalog hash is unchanged.
        const auto native=nativeSnapshot();
        if(native){const auto w=armix::native_mixer::decimalId(native->data.getProperty("workspaceGeneration",{}),true);
            if(w&&*w!=next->workspace)unavailableNative();}
        const auto old=sceneView();
        if(!old||old->workspace!=next->workspace||old->revision!=next->revision)
            sceneView_.store(std::make_shared<const SceneView>(*next),std::memory_order_release);
        sceneAvailable_.store(true,std::memory_order_release);return true;
    }
    bool sceneResponse(std::string_view wire,std::uint64_t ticket,std::string_view prefix,bool& force){
        const auto ack=decodeSceneAck(wire,prefix);if(!ack||ack->ticket!=ticket)return false;
        if(ack->result==SceneResult::pending)return true;
        activeScene_.reset();force=true;finishScene_=*ack;return true;
    }
    bool refreshDlms(LanClient& c){
        LanFrame answer;if(!exchange(c,"DLMS_GET",answer))return false;
        const auto raw=answer.view();auto v=decodeDlmsView(raw);
        if(v){
            const auto prior=dlmsView();
            if(!prior||*prior!=*v)dlmsView_.store(std::make_shared<DlmsView>(std::move(*v)),std::memory_order_release);
            dlmsAvailable_.store(true,std::memory_order_release);
        }else{
            if(raw!="DLMS_UNAVAILABLE"&&!raw.starts_with("ERROR\t"))return false;
            dlmsAvailable_.store(false,std::memory_order_release);dlmsView_.store({},std::memory_order_release);
        }
        return true;
    }
    bool refreshPlayerTransport(LanClient& c){
        LanFrame answer;if(!exchange(c,"PLYSTATE",answer))return false;
        const auto wire=answer.view();
        if(wire=="PLY_UNAVAILABLE"||wire.starts_with("ERROR\t")){
            playerAvailable_.store(false,std::memory_order_release);playerView_.store({},std::memory_order_release);return true;
        }
        const auto next=decodePlayerTransportView(wire);if(!next)return false;
        const auto old=playerTransportView();
        if(!old||old->workspace!=next->workspace||old->revision!=next->revision)
            playerView_.store(std::make_shared<const PlayerTransportView>(*next),std::memory_order_release);
        playerAvailable_.store(true,std::memory_order_release);return true;
    }
    bool playerTransportResponse(std::string_view wire,std::uint64_t ticket,std::string_view prefix,bool& force){
        const auto ack=decodePlayerTransportAck(wire,prefix);if(!ack||ack->ticket!=ticket)return false;
        if(ack->result==PlayerTransportResult::pending)return true;
        activePlayer_.reset();force=true;finishPlayer_=*ack;return true;
    }
    bool refreshRecord(LanClient& c){
        LanFrame answer;if(!exchange(c,"RECSTATE",answer))return false;
        const auto wire=answer.view();
        if(wire=="REC_UNAVAILABLE"||wire.starts_with("ERROR\t")){
            recordAvailable_.store(false,std::memory_order_release);recordView_.store({},std::memory_order_release);return true;
        }
        const auto next=decodeRecordView(wire);if(!next)return false;
        const auto old=recordView();
        if(!old||old->workspace!=next->workspace||old->revision!=next->revision)
            recordView_.store(std::make_shared<const RecordView>(*next),std::memory_order_release);
        recordAvailable_.store(true,std::memory_order_release);return true;
    }
    bool recordResponse(std::string_view wire,std::uint64_t ticket,std::string_view prefix,bool& force){
        const auto ack=decodeRecordAck(wire,prefix);if(!ack||ack->ticket!=ticket)return false;
        if(ack->result==RecordResult::pending)return true;
        activeRecord_.reset();force=true;finishRecord_=*ack;return true;
    }
    void run(LanInvite invite,std::string name)noexcept{
        using namespace std::chrono_literals;
        bool ok=false;
        try{
            LanClient c;
            if(invite.auth==LanAuth::supportPake?c.connectShortSupport(invite,name,&stop_):invite.auth==LanAuth::supportPsk?c.connectSupport(invite,name,&stop_):
                invite.auth==LanAuth::phonePinned?c.connectPhone(invite,name,&stop_):c.connectPinned(invite,name,&stop_)){
                phase_.store(HelperPhase::awaitingApproval,std::memory_order_release);
                if(c.awaitApproval(&stop_)){
                    LanFrame caps;
                    if(exchange(c,"CAPS",caps)&&caps.view().size()==8&&caps.view().starts_with("CAPS\t")&&caps.view()[6]=='\t'){
                        deviceAvailable_.store(caps.view()[5]=='1',std::memory_order_release);
                        rosterAvailable_.store(caps.view()[7]=='1',std::memory_order_release);
                    }
                    phase_.store(HelperPhase::active,std::memory_order_release);
                    ok=true;auto refreshAt=Clock::now(),detailAt=refreshAt,resultAt=refreshAt,paramAt=refreshAt,paramResultAt=refreshAt,rosterAt=refreshAt,rosterResultAt=refreshAt,deviceAt=refreshAt,deviceResultAt=refreshAt;
                    auto nativeAt=refreshAt,browserAt=refreshAt,browserResultAt=refreshAt;bool priorBrowser=false;
                    auto playerAt=refreshAt,playerResultAt=refreshAt;bool priorPlayer=false,forcePlayer=false;
                    auto recordAt=refreshAt,recordResultAt=refreshAt;bool priorRecord=false,forceRecord=false;
                    auto sceneAt=refreshAt,sceneResultAt=refreshAt;bool priorScene=false,forceScene=false;
                    auto dlmsAt=refreshAt;bool priorDlms=false;
                    bool forceReceipt=false,forceDetail=false,forceParam=false,forceRoster=false,forceDevice=false;bool priorRoster=false,priorDevice=false;std::shared_ptr<const ParamSelection> priorParam;std::uint64_t priorSelection=0;
                    while(!stop_.load(std::memory_order_acquire)){
                        const auto selection=selectedDetail_.load(std::memory_order_acquire);
                        if(selection!=priorSelection){priorSelection=selection;forceDetail=true;detailAt=Clock::now();}
                        auto selectedParam=selectedParam_.load(std::memory_order_acquire);
                        if(selectedParam!=priorParam){priorParam=selectedParam;forceParam=true;paramAt=Clock::now();}
                        const bool rosterSelected=rosterSelected_.load(),deviceSelected=deviceSelected_.load();
                        if(rosterSelected!=priorRoster){priorRoster=rosterSelected;forceRoster=true;rosterAt=Clock::now();}
                        if(deviceSelected!=priorDevice){priorDevice=deviceSelected;forceDevice=true;deviceAt=Clock::now();}
                        const bool browserSelected=browserSelected_.load(std::memory_order_acquire);
                        if(browserSelected!=priorBrowser){priorBrowser=browserSelected;browserAt=Clock::now();}
                        const bool sceneSelected=sceneSelected_.load(std::memory_order_acquire);
                        if(sceneSelected!=priorScene){priorScene=sceneSelected;forceScene=true;sceneAt=Clock::now();}
                        const bool playerSelected=playerSelected_.load(std::memory_order_acquire);
                        if(playerSelected!=priorPlayer){priorPlayer=playerSelected;forcePlayer=true;playerAt=Clock::now();}
                        const bool recordSelected=recordSelected_.load(std::memory_order_acquire);
                        if(recordSelected!=priorRecord){priorRecord=recordSelected;forceRecord=true;recordAt=Clock::now();}
                        const bool dlmsSelected=dlmsSelected_.load(std::memory_order_acquire);
                        if(dlmsSelected!=priorDlms){priorDlms=dlmsSelected;dlmsAt=Clock::now();}
                        Command q;
                        if(commands_.tryPop(q)){
                            pendingCount_.fetch_sub(1,std::memory_order_acq_rel);
                            if(q.dlms){
                                LanFrame answer;
                                if(!exchange(c,encodeDlmsRequest(q.dlmsRequest),answer)){ok=false;break;}
                                const auto ack=decodeDlmsAck(answer.view());
                                if(!ack||ack->ticket!=q.dlmsRequest.ticket){ok=false;break;}
                                // Terminal native receipt plus the latest host
                                // snapshot. A subsequent local edit may already
                                // have changed the value; never replay.
                                if(dlmsSelected&&!refreshDlms(c)){ok=false;break;}
                                if(!dlmsAcks_.tryPush(*ack)){ok=false;break;}
                                dlmsBusy_.store(false,std::memory_order_release);dlmsAt=Clock::now()+700ms;
                            }else if(q.browserToggle){
                                LanFrame answer;activeBrowser_=q.browserIntent.sequence;
                                if(!exchange(c,encodeBrowserToggle(q.browserIntent),answer)||!browserTransportResponse(answer.view(),q.browserIntent.sequence,"BROWSER_ACK")){ok=false;break;}
                                browserResultAt=Clock::now()+120ms;
                            }else if(q.scene){
                                LanFrame answer;activeScene_=q.sceneRequest.ticket;
                                if(!exchange(c,encodeSceneRequest(q.sceneRequest),answer)||
                                   !sceneResponse(answer.view(),q.sceneRequest.ticket,"SC_ACK",forceScene)){ok=false;break;}
                                sceneResultAt=Clock::now()+200ms;
                            }else if(q.player){
                                LanFrame answer;activePlayer_=q.playerRequest.ticket;
                                if(!exchange(c,encodePlayerTransportRequest(q.playerRequest),answer)||
                                   !playerTransportResponse(answer.view(),q.playerRequest.ticket,"PLY_ACK",forcePlayer)){ok=false;break;}
                                playerResultAt=Clock::now()+150ms;
                            }else if(q.record){
                                LanFrame answer;activeRecord_=q.recordRequest.ticket;
                                if(!exchange(c,encodeRecordRequest(q.recordRequest),answer)||
                                   !recordResponse(answer.view(),q.recordRequest.ticket,"REC_ACK",forceRecord)){ok=false;break;}
                                recordResultAt=Clock::now()+150ms;
                            }else if(q.device){
                                LanFrame answer;activeDevice_=q.deviceSequence;
                                const auto& choice=q.deviceChoice;
                                const bool advanced=choice.kind!=NativeRemoteDeviceGateway::ChoiceKind::endpoint;
                                auto wire=std::string(advanced?"IOSET2\t":"IOSET\t")+std::to_string(q.deviceSequence)+"\t"+std::to_string(q.deviceWorkspace)+"\t"+
                                    std::to_string(q.deviceRevision)+"\t"+std::to_string(choice.backend)+"\t"+
                                    std::to_string(choice.capture)+"\t"+std::to_string(choice.playback);
                                if(advanced)wire+="\t"+std::to_string(static_cast<unsigned>(choice.kind))+"\t"+
                                    std::to_string(choice.rateToken)+"\t"+std::to_string(choice.bufferToken)+"\t"+
                                    std::to_string(choice.inputMask)+"\t"+std::to_string(choice.outputMask);
                                if(!exchange(c,wire,answer)||!deviceResponse(answer.view(),q.deviceSequence,"IO_ACK",forceDevice)){ok=false;break;}
                                deviceResultAt=Clock::now();
                            }else if(q.roster){
                                LanFrame answer;const auto sequence=q.physicalBus?q.bus.sequence:q.physicalInput?q.physical.sequence:q.rosterIntent.sequence;activeRoster_=sequence;
                                if(!exchange(c,q.physicalBus?encodePhysicalBusOutput(q.bus):q.physicalInput?encodePhysicalInput(q.physical):encodeRosterEdit(q.rosterIntent),answer)||
                                   !rosterResponse(answer.view(),sequence,"ROSTER_ACK",forceRoster)){ok=false;break;}
                                rosterResultAt=Clock::now()+150ms;
                            }else if(q.parameter){
                                LanFrame answer;activeParam_=q.param.sequence;
                                if(!exchange(c,encodeParam(q.param),answer)||
                                   !paramResponse(answer.view(),q.param.sequence,"PARAM_ACK",forceParam)){ok=false;break;}
                                paramResultAt=Clock::now()+100ms;
                            }else if(q.edit){
                                LanFrame answer;activeEdit_=q.detail.sequence;
                                if(!exchange(c,encodeDetailEdit(q.detail),answer)||
                                   !editResponse(answer.view(),q.detail.sequence,"EDIT_ACK",forceDetail,forceReceipt)){ok=false;break;}
                                resultAt=Clock::now()+150ms;
                            }else if(q.pluginScan){
                                LanFrame answer;const auto prefix="PLUGIN_SCAN_ACK\t"+std::to_string(q.pluginSequence)+"\t";
                                if(!exchange(c,"PLUGIN_SCAN\t"+std::to_string(q.pluginSequence)+"\t"+std::to_string(q.pluginWorkspace),answer)||
                                   !answer.view().starts_with(prefix)){ok=false;break;}
                                const auto result=answer.view().substr(prefix.size());
                                if(result!="STARTED"&&result!="REJECTED"){ok=false;break;}
                                pluginScanStatus_.store(result=="STARTED"?PluginScanStatus::started:PluginScanStatus::rejected,std::memory_order_release);
                                // Discard any in-flight frozen old catalogue so
                                // the next complete receipt reflects scan state.
                                clearNativeDraft();nativeAt=Clock::now();
                            }else{
                                if(!acknowledge(c,q.scalar)){ok=false;break;}
                                forceReceipt=true;refreshAt=Clock::now();
                            }
                        }
                        if(dlmsSelected&&!pendingCount_.load(std::memory_order_acquire)&&Clock::now()>=dlmsAt){
                            if(!refreshDlms(c)){ok=false;break;}dlmsAt=Clock::now()+700ms;
                        }else if(!dlmsSelected&&dlmsView())dlmsView_.store({},std::memory_order_release);
                        if(activeBrowser_&&Clock::now()>=browserResultAt){
                            LanFrame answer;const auto seq=*activeBrowser_;
                            if(!exchange(c,"BRESULT\t"+std::to_string(seq),answer)||
                               !browserTransportResponse(answer.view(),seq,"BROWSER_RESULT")){ok=false;break;}
                            browserResultAt=Clock::now()+180ms;
                        }
                        if(browserSelected&&!browserUnsupported_&&!pendingCount_.load(std::memory_order_acquire)&&
                           (finishBrowser_||Clock::now()>=browserAt)){
                            if(!refreshBrowserTransport(c)){ok=false;break;}
                            browserAt=Clock::now()+700ms;
                        }else if(!browserSelected){
                            // Do not allow a stale tab snapshot to survive close/reopen.
                            if(browserTransportView())browserView_.store({},std::memory_order_release);
                            if(finishBrowser_){finishBrowser_=false;browserBusy_.store(false,std::memory_order_release);}
                        }
                        if(activeScene_&&Clock::now()>=sceneResultAt){
                            LanFrame answer;const auto ticket=*activeScene_;
                            if(!exchange(c,"SCRESULT\t"+std::to_string(ticket),answer)||
                               !sceneResponse(answer.view(),ticket,"SC_RESULT",forceScene)){ok=false;break;}
                            sceneResultAt=Clock::now()+300ms;
                        }
                        if(finishScene_||(sceneSelected&&(forceScene||Clock::now()>=sceneAt))){
                            if(!refreshScenes(c)){ok=false;break;}
                            if(finishScene_){
                                const auto receipt=*finishScene_;finishScene_.reset();
                                if(!sceneAcks_.tryPush(receipt)){ok=false;break;}
                                sceneBusy_.store(false,std::memory_order_release);
                            }
                            forceScene=false;sceneAt=Clock::now()+900ms;
                        }
                        if(activePlayer_&&Clock::now()>=playerResultAt){
                            LanFrame answer;const auto ticket=*activePlayer_;
                            if(!exchange(c,"PLYRESULT\t"+std::to_string(ticket),answer)||
                               !playerTransportResponse(answer.view(),ticket,"PLY_RESULT",forcePlayer)){ok=false;break;}
                            playerResultAt=Clock::now()+200ms;
                        }
                        if(finishPlayer_||(playerSelected&&!pendingCount_.load(std::memory_order_acquire)&&(forcePlayer||Clock::now()>=playerAt))){
                            if(!refreshPlayerTransport(c)){ok=false;break;}
                            if(finishPlayer_){
                                const auto receipt=*finishPlayer_;finishPlayer_.reset();
                                if(!playerAcks_.tryPush(receipt)){ok=false;break;}
                                playerBusy_.store(false,std::memory_order_release);
                            }
                            forcePlayer=false;playerAt=Clock::now()+500ms;
                        }
                        if(activeRecord_&&Clock::now()>=recordResultAt){
                            LanFrame answer;const auto ticket=*activeRecord_;
                            if(!exchange(c,"RECRESULT\t"+std::to_string(ticket),answer)||
                               !recordResponse(answer.view(),ticket,"REC_RESULT",forceRecord)){ok=false;break;}
                            recordResultAt=Clock::now()+200ms;
                        }
                        if(finishRecord_||(recordSelected&&!pendingCount_.load(std::memory_order_acquire)&&(forceRecord||Clock::now()>=recordAt))){
                            if(!refreshRecord(c)){ok=false;break;}
                            if(finishRecord_){
                                const auto receipt=*finishRecord_;finishRecord_.reset();
                                if(!recordAcks_.tryPush(receipt)){ok=false;break;}
                                recordBusy_.store(false,std::memory_order_release);
                            }
                            forceRecord=false;recordAt=Clock::now()+500ms;
                        }
                        if(activeDevice_&&Clock::now()>=deviceResultAt){
                            LanFrame answer;auto seq=*activeDevice_;
                            if(!exchange(c,"IORESULT\t"+std::to_string(seq),answer)||
                               !deviceResponse(answer.view(),seq,"IO_RESULT",forceDevice)){ok=false;break;}
                            deviceResultAt=Clock::now()+350ms;
                        }
                        if(deviceSelected&&(forceDevice||Clock::now()>=deviceAt)){
                            if(!refreshDevice(c,forceDevice)){ok=false;break;}
                            deviceAt=Clock::now()+1200ms;
                        }else if(!deviceSelected&&finishDevice_){finishDevice_=false;deviceBusy_.store(false);}
                        if(activeRoster_&&Clock::now()>=rosterResultAt){
                            LanFrame answer;auto seq=*activeRoster_;
                            if(!exchange(c,"ROSTER_RESULT\t"+std::to_string(seq),answer)||
                               !rosterResponse(answer.view(),seq,"ROSTER_RESULT",forceRoster)){ok=false;break;}
                            rosterResultAt=Clock::now()+200ms;
                        }
                        if(rosterSelected&&(forceRoster||Clock::now()>=rosterAt)){
                            if(!refreshRoster(c,forceRoster)){ok=false;break;}
                            rosterAt=Clock::now()+650ms;
                        }else if(!rosterSelected&&finishRoster_){finishRoster_=false;rosterBusy_.store(false);}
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
                        if(!nativeSelected_.load(std::memory_order_acquire)){unavailableNative();}
                        else if(!pendingCount_.load(std::memory_order_acquire)&&(nativeSerial_||Clock::now()>=nativeAt)){
                            if(!refreshNativePart(c)){ok=false;break;}
                            if(!nativeSerial_)nativeAt=Clock::now()+150ms;
                        }
                        std::this_thread::sleep_for(5ms);
                    }
                }
            }
        }catch(...){}
        try{unavailable();unavailableNative();}catch(...){}
        browserTransportAvailable_.store(false,std::memory_order_release);browserView_.store({},std::memory_order_release);
        browserBusy_.store(false,std::memory_order_release);
        playerAvailable_.store(false,std::memory_order_release);playerView_.store({},std::memory_order_release);playerBusy_.store(false,std::memory_order_release);
        recordAvailable_.store(false,std::memory_order_release);recordView_.store({},std::memory_order_release);recordBusy_.store(false,std::memory_order_release);
        sceneAvailable_.store(false,std::memory_order_release);sceneView_.store({},std::memory_order_release);sceneBusy_.store(false,std::memory_order_release);
        dlmsAvailable_.store(false,std::memory_order_release);dlmsBusy_.store(false,std::memory_order_release);dlmsView_.store({},std::memory_order_release);
        phase_.store(ok||stop_.load()?HelperPhase::ended:HelperPhase::failed,std::memory_order_release);
        done_.store(true,std::memory_order_release);
    }
    std::atomic<HelperPhase> phase_{HelperPhase::connecting};
    std::atomic<bool> stop_{false},done_{false},incompatible_{false},deviceAvailable_{false},rosterAvailable_{false};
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
    std::atomic<bool> rosterSelected_{false},rosterBusy_{false};std::atomic<std::uint64_t> minRosterReady_{0};
    std::atomic<std::shared_ptr<const HelperAuxView>> rosterView_;
    armix::rt::SpscQueue<HelperDetailAck,32> rosterAcks_;
    std::optional<std::uint64_t> activeRoster_;bool finishRoster_=false;std::uint64_t rosterSerial_=0;
    std::atomic<bool> deviceSelected_{false},deviceBusy_{false};std::atomic<std::uint64_t> minDeviceReady_{0};
    std::atomic<std::shared_ptr<const HelperAuxView>> deviceView_;
    armix::rt::SpscQueue<HelperDetailAck,32> deviceAcks_;
    std::optional<std::uint64_t> activeDevice_;bool finishDevice_=false;std::uint64_t deviceSerial_=0;
    std::atomic<bool> browserSelected_{false},browserTransportAvailable_{false},browserBusy_{false};
    std::atomic<std::shared_ptr<const BrowserTransportView>> browserView_;
    armix::rt::SpscQueue<BrowserTransportAck,32> browserAcks_;
    std::optional<std::uint64_t> activeBrowser_;bool finishBrowser_=false,browserUnsupported_=false;
    std::atomic<bool> sceneSelected_{false},sceneBusy_{false},sceneAvailable_{false};
    std::atomic<std::shared_ptr<const SceneView>> sceneView_;
    armix::rt::SpscQueue<SceneAck,32> sceneAcks_;
    std::optional<std::uint64_t> activeScene_;std::optional<SceneAck> finishScene_;
    std::atomic<bool> playerSelected_{false},playerBusy_{false},playerAvailable_{false};
    std::atomic<std::shared_ptr<const PlayerTransportView>> playerView_;
    armix::rt::SpscQueue<PlayerTransportAck,32> playerAcks_;
    std::optional<std::uint64_t> activePlayer_;std::optional<PlayerTransportAck> finishPlayer_;
    std::atomic<bool> recordSelected_{false},recordBusy_{false},recordAvailable_{false};
    std::atomic<std::shared_ptr<const RecordView>> recordView_;
    armix::rt::SpscQueue<RecordAck,32> recordAcks_;
    std::optional<std::uint64_t> activeRecord_;std::optional<RecordAck> finishRecord_;
    std::atomic<bool> dlmsSelected_{false},dlmsAvailable_{false},dlmsBusy_{false};
    std::atomic<std::shared_ptr<const DlmsView>> dlmsView_;
    armix::rt::SpscQueue<DlmsAck,32> dlmsAcks_;
    std::atomic<bool> nativeSelected_{false};
    std::atomic<PluginScanStatus> pluginScanStatus_{PluginScanStatus::idle};
    std::atomic<std::shared_ptr<const HelperAuxView>> nativeView_;
    std::string nativeBytes_;std::uint64_t nativeSerial_=0,nativePage_=0,nativeCount_=0,nativeViewSerial_=0;
    std::uint64_t serial_=0,viewSerial_=0; // respective single owners
};
} // namespace armix::remote
