// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LanTransport.h"
#include "NativeRemoteEditGateway.h"
#include "NativeRemoteParamGateway.h"
#include "NativeRemoteRosterGateway.h"
#include "NativeRemoteDeviceGateway.h"
#include "NativeRemoteCanonicalView.h"
#include "NativeRemoteBrowserTransport.h"
#include "../../engine/remote/RemoteWireCodec.h"
#include "../../engine/remote/RemotePlayerTransport.h"
#include "NativeRemoteSceneGateway.h"
#include "../../engine/remote/RemoteRecord.h"
#include "../../engine/remote/RemoteDlmsControl.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace armix::remote {
// CONTROL owner adapter. A real ConsoleWindow supplies approvedNativeSnapshot,
// handleApprovedNativeControl and exact terminal ACK callbacks. This class
// never touches the engine from a worker and never dispatches generic actions.
class NativeRemoteHelpHost final {
    using Projection=armix::native_mixer::MixerProjection;
    using Value=std::variant<double,bool>;
    using TargetKey=std::tuple<Operation,std::uint64_t,std::uint64_t>;
    struct Fence {Value last{};std::uint64_t generation=0,legacyRevision=0;bool initialized=false,localEditing=false;};
    struct Pending {
        Intent intent;
        juce::String id;
        std::uint64_t started=0,legacyRevision=0;
        enum class Result { awaiting,accepted,rejected } result=Result::awaiting;
    };
public:
    using Snapshot=std::function<juce::var()>;
    using Dispatch=std::function<void(const juce::var&)>;
    using LocalOwns=std::function<bool(const ControlTarget&)>;
    NativeRemoteHelpHost(Snapshot snapshot,Dispatch dispatch,LocalOwns owns={},
                         NativeRemoteEditGateway::Catalog catalog={},NativeRemoteEditGateway::LocalOwns detailOwns={},
                         NativeRemoteParamGateway::Read paramRead={},NativeRemoteParamGateway::Write paramWrite={},
                         NativeRemoteRosterGateway::LocalOwns rosterOwns={},
                         NativeRemoteDeviceGateway::Inventory deviceInventory={},NativeRemoteDeviceGateway::Build deviceBuild={},
                         NativeRemoteDeviceGateway::Apply deviceApply={},NativeRemoteDeviceGateway::Cancel deviceCancel={},
                         NativeRemoteDeviceGateway::LocalOwns deviceOwns={}):
        snapshot_(std::move(snapshot)),dispatch_(std::move(dispatch)),localOwns_(std::move(owns)),
        viewCatalog_(catalog),viewDetailOwns_(detailOwns),viewRosterOwns_(rosterOwns),edits_(std::move(catalog),std::move(detailOwns)),params_(std::move(paramRead),std::move(paramWrite)),roster_(rosterOwns),device_(deviceInventory,std::move(deviceBuild),std::move(deviceApply),std::move(deviceCancel),std::move(deviceOwns)){
        rosterEnabled_=bool(rosterOwns);deviceEnabled_=bool(deviceInventory);
        edits_.paramAvailable=[this](auto channel,const auto& instance,const auto& catalog){ParamSelection s;s.channel=channel;
            return s.instance.assign(instance.toStdString())&&s.catalog.assign(catalog.toStdString())&&params_.available(s);};
    }
    void setPluginScan(std::function<bool()> start){pluginScan_=std::move(start);}
    ~NativeRemoteHelpHost(){stop();}
    NativeRemoteHelpHost(const NativeRemoteHelpHost&)=delete;
    NativeRemoteHelpHost& operator=(const NativeRemoteHelpHost&)=delete;

    void setBrowserTransport(NativeRemoteBrowserTransport::Read read,NativeRemoteBrowserTransport::Start start){browserTransport_.configure(std::move(read),std::move(start));}
    bool begin(std::string address){return beginSession(std::move(address),LanAuth::pinnedInvite);}
    bool beginSupport(std::string address){return beginSession(std::move(address),LanAuth::supportPsk);}
    bool beginShortSupport(std::string address,std::string password={},std::uint16_t preferredPort=0){return beginSession(std::move(address),LanAuth::supportPake,std::move(password),preferredPort);}
    bool beginPhone(std::string address){return beginSession(std::move(address),LanAuth::phonePinned);}
    bool beginSession(std::string address,LanAuth auth,std::string password={},std::uint16_t preferredPort=0){
        if(!snapshot_||!dispatch_||generation_==UINT64_MAX||(session_&&!session_->done()))return false;
        auto candidate=auth==LanAuth::supportPake?LanSession::startShortSupport(std::move(address),std::move(password),preferredPort):auth==LanAuth::supportPsk?LanSession::startSupport(std::move(address)):
            auth==LanAuth::phonePinned?LanSession::startPhone(std::move(address)):LanSession::start(std::move(address));
        if(!candidate)return false;
        phone_=auth==LanAuth::phonePinned;
        session_=std::move(candidate);++generation_;
        pending_.reset();edits_.reset();params_.reset();roster_.reset();device_.reset();browserTransport_.reset();player_.reset();record_.reset();recordGranted_=false;scene_.reset();nativeView_.clear();scopeBootstrap_=false;granted_=false;scope_.clear();fences_.clear();
        nextFence_=0;lastSequence_=0;expiresAt_=0;workspace_=0;lastStateAt_=0;lastDeviceTicket_=0;lastNativeViewAt_=0;
        return true;
    }
    std::uint64_t generation()const noexcept{return generation_;}
    bool done()const noexcept{return !session_||session_->done();}
    LanPhase phase()const noexcept{return session_?session_->phase():LanPhase::ended;}
    bool invite(LanInvite& out)const{return session_&&session_->invite(out);}
    std::string helperLabel()const{return session_?session_->helperLabel():std::string{};}
    // Prototype approval binds all existing implemented input/group/return
    // controls in this workspace. Label it limitedTest until MAIN, device,
    // routing/FX, project and offline logical command coverage is completed.
    bool approve(bool includeRecord=false){
        if(!session_||session_->phase()!=LanPhase::awaitingConsent||granted_)return false;
        const auto p=read();const auto raw=snapshot_?snapshot_():juce::var{};
        const auto workspace=armix::native_mixer::decimalId(raw.getProperty("workspaceGeneration",{}),true);
        if(!workspace||((!p||!p->admitted||!p->liveRosterVerified)&&(!deviceEnabled_||phone_)))return false;
        scope_.clear();scopeBootstrap_=!p||!p->admitted||!p->liveRosterVerified;
        if(p)for(const auto& c:p->channels)if(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN"||(!phone_&&c.role=="MAIN"))
            scope_.push_back(ChannelId{c.id});
        workspace_=*workspace;
        expiresAt_=now()+2*60*60*1000; // explicit prototype session limit
        granted_=true;recordGranted_=includeRecord&&!phone_&&record_.available();
        if(session_->approve())return true;
        granted_=false;recordGranted_=false;scope_.clear();return false;
    }
    void decline()noexcept{
        granted_=false;pending_.reset();edits_.reset();params_.reset();roster_.reset();device_.reset();browserTransport_.reset();player_.reset();record_.reset();recordGranted_=false;scene_.reset();nativeView_.clear();scopeBootstrap_=false;if(session_)session_->decline();
    }
    bool stopIfUnused()noexcept{return !granted_&&session_&&session_->stopIfUnused();}
    void stop()noexcept{
        // CONTROL lease dies immediately. No blocking network join or audio change.
        granted_=false;pending_.reset();edits_.reset();params_.reset();roster_.reset();device_.reset();browserTransport_.reset();player_.reset();record_.reset();recordGranted_=false;scene_.reset();nativeView_.clear();scopeBootstrap_=false;if(session_)session_->stop();
    }
    void setRecordTransport(RecordGateway::Read read,RecordGateway::Dispatch dispatch,RecordGateway::Cancel cancel){record_.bind(std::move(read),std::move(dispatch),std::move(cancel));}
    void setSceneTransport(NativeRemoteSceneGateway::Read read,NativeRemoteSceneGateway::Dispatch dispatch){scene_.bind(std::move(read),std::move(dispatch));}
    void noteLocalSceneIntent(){if(granted_&&!remoteDispatching_)scene_.localChanged();}
    bool acceptSceneReceipt(const juce::String& event,const juce::var& ack){
        if(!granted_||phone_)return false;
        const auto receipt=scene_.accept(event,ack);if(!receipt.matched)return false;
        if(receipt.recallAccepted){
            // Exact remote Recall reached canonical acceptance and may have
            // replaced the workspace. Rebind this owner-granted support lease
            // only to that accepted projection, never to an arbitrary local Open.
            const auto raw=snapshot_?snapshot_():juce::var{};
            const auto next=armix::native_mixer::decimalId(raw.getProperty("workspaceGeneration",{}),true);
            const auto p=Projection::read(raw);
            if(!next||!p||p->workspace!=*next||!p->admitted||!p->liveRosterVerified||p->logicalOnly){
                scene_.markRecallUnknown();return true;
            }
            // Invalidate all queued pre-recall mutations/fences. Sequence
            // remains monotonic across the same authenticated connection.
            pending_.reset();edits_.reset();params_.reset();roster_.reset();device_.reset();browserTransport_.reset();player_.reset();record_.reset();
            nativeView_.clear();fences_.clear();scope_.clear();workspace_=*next;scopeBootstrap_=false;
            for(const auto& c:p->channels)if(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN"||c.role=="MAIN")
                scope_.push_back(ChannelId{c.id});
            lastStateAt_=0;lastDeviceTicket_=0;lastNativeViewAt_=0;
            scene_.adoptRecallWorkspace(workspace_);
        }
        return true;
    }
    void setDlmsControl(DlmsGateway::Read read,DlmsGateway::Write write){dlms_.bind(std::move(read),std::move(write));}
    void setPlayerTransport(PlayerTransportGateway::Read read,PlayerTransportGateway::Dispatch dispatch){player_.bind(std::move(read),std::move(dispatch));}
    void noteLocalPlayerIntent(){if(granted_&&!remoteDispatching_)player_.localChanged();}
    bool ownsDeviceRequest(const juce::String& id)const{return device_.ownsRequest(id);}
    bool ownsBusRequest(const juce::String& id)const{
        return granted_&&!phone_&&session_&&session_->active()&&!session_->done()&&now()<expiresAt_&&roster_.ownsBusRequest(id);
    }
    void localDeviceIntent(const juce::String& id){if(granted_&&!device_.ownsRequest(id))device_.localChanged();}
    bool remoteDispatching()const noexcept{return remoteDispatching_;}
    // Feed local canonical scalar intents at the real owner, not from a
    // network callback. For continuous GUI gestures the begin/end hooks
    // below must additionally be connected before broad product admission.
    void noteLocalIntent(const juce::var& request){
        if(!granted_||remoteDispatching_)return;
        if(request.getProperty("operation",{})==juce::var("LINKED_SCALAR")){
            const auto changes=request.getProperty("changes",{});
            if(changes.isArray()&&changes.size()<=1024)for(const auto& change:*changes.getArray()){
                // Only canonical scalar children, not recursive batches.
                if(change.getProperty("operation",{})!=juce::var("LINKED_SCALAR"))noteLocalIntent(change);
            }
            return;
        }
        if(request.getProperty("action",{}).toString()=="routingM4Control"&&
           request.getProperty("channel",{})==juce::var(-1)){
            const auto p=read();if(!p)return;
            const auto parameter=request.getProperty("parameter",{}).toString();
            if(parameter=="masterGain"||parameter=="masterMute")
                if(auto* f=findFence({parameter=="masterGain"?Operation::faderDb:Operation::mute,ChannelId{p->main},0}))rotate(*f);
            return;
        }
        const auto rosterAction=request.getProperty("action",{}).toString();
        if(rosterAction=="routingNativeTrackCreate"||rosterAction=="routingNativeBusCreate"||
           rosterAction=="routingNativeTrackDelete"||rosterAction=="routingNativeBusDelete"||rosterAction=="arsonlinkNativeIdentitySet"||rosterAction=="routingNativeSourcePatch"||rosterAction=="routingPhysicalBusOutput")
            roster_.localChanged(armix::native_mixer::decimalId(request.getProperty("channelId",{})).value_or(0));
        const auto fxAction=request.getProperty("action",{}).toString();
        if(fxAction=="routingFxEditor"){
            if(auto channel=armix::native_mixer::decimalId(request.getProperty("channelId",{})))params_.localChanged(*channel);
            return; // revoke queued remote parameter writes before local editor opens
        }
        if(fxAction=="routingNativeFxRackBypass"||fxAction=="routingNativeFxInsertBypass"){
            if(auto channel=armix::native_mixer::decimalId(request.getProperty("channelId",{}))){edits_.localChanged(*channel);params_.localChanged(*channel);}
            return;
        }
        const auto id=armix::native_mixer::decimalId(request.getProperty("targetChannelId",{}));
        if(!id)return;
        const auto op=request.getProperty("operation",{}).toString().toStdString();
        if(op=="SET_INPUT_GAIN"||op=="SET_INPUT_POLARITY"||op=="SET_PROCESSING_FORMAT")roster_.localChanged(*id);
        if(op=="LOAD_INSERT"||op=="REMOVE_INSERT"||op=="MOVE_INSERT"||op=="APPLY_WIRE_TRANSACTION"||
           op=="SET_WIRE_GAIN"||op=="SET_SEND_ENABLED"||op=="SET_PROCESSING_FORMAT"){edits_.localChanged(*id);params_.localChanged(*id);}
        for(const auto candidate:{Operation::faderDb,Operation::pan,Operation::mute,Operation::solo,
                                 Operation::sendGain,Operation::sendEnabled}){
            if(op!=wireOperation(candidate))continue;
            const auto edge=sendOperation(candidate)?armix::native_mixer::decimalId(
                request.getProperty("payload",{}).getProperty("edgeId",{})):std::optional<std::uint64_t>(0);
            if(!edge)return;
            if(auto* f=findFence({candidate,ChannelId{*id},*edge}))rotate(*f);
            return;
        }
    }
    void localGesture(const ControlTarget& key,bool active){
        if(!granted_)return;
        if(!inScope(key.channel))return;
        const auto p=read();if(!p)return;
        if(auto* f=observeFence(*p,key)){
            if(f->localEditing==active)return;
            rotate(*f);f->localEditing=active;
        }
    }
    // Called by the canonical deliverApprovedMixerAck on the same CONTROL
    // thread. Suppress this ACK from the desktop's request-id UI gate; the
    // desktop later receives normal actual readback.
    bool acceptAck(const juce::var& ack){
        if(edits_.acceptAck(ack)||roster_.acceptAck(ack)||device_.acceptAck(ack))return true;
        if(!pending_||ack.getProperty("requestId",{})!=juce::var(pending_->id))return false;
        if(pending_->result==Pending::Result::awaiting){
            bool accepted=false;
            if(pending_->legacyRevision){
                accepted=ack.getProperty("ok",{})==juce::var(true)&&
                    ack.getProperty("channel",{})==juce::var(-1)&&
                    ack.getProperty("deviceEpoch",{}).toString()==armix::native_mixer::decimalText(pending_->intent.observed.device)&&
                    ack.getProperty("routingRevision",{}).toString()==armix::native_mixer::decimalText(pending_->legacyRevision)&&
                    ack.getProperty("parameter",{})==juce::var(pending_->intent.operation==Operation::faderDb?"masterGain":"masterMute");
            }else accepted=ack.getProperty("status",{})==juce::var("ACCEPTED");
            pending_->result=accepted?Pending::Result::accepted:Pending::Result::rejected;
        }
        return true;
    }
    // Call from the existing JUCE message timer, once per tick. One bounded
    // network request or pending receipt; no loops/waits for I/O.
    void pump(){
        if(!granted_||!session_)return;
        if(session_->done()||now()>=expiresAt_){stop();return;}
        if(!session_->active())return;
        if(scopeBootstrap_||device_.busy()){
            const auto raw=snapshot_?snapshot_():juce::var{};
            const auto workspace=armix::native_mixer::decimalId(raw.getProperty("workspaceGeneration",{}),true);
            if(!workspace||*workspace!=workspace_){stop();return;}
            if(scopeBootstrap_)if(const auto p=Projection::read(raw);p){
                // A newly staged detached workspace can appear before the
                // device. Same approved workspace only; finish bootstrap at
                // the first real live authority, not at an offline snapshot.
                for(const auto& c:p->channels)if((c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN"||(!phone_&&c.role=="MAIN"))&&!inScope(ChannelId{c.id}))scope_.push_back(ChannelId{c.id});
                if(p->admitted&&p->liveRosterVerified)scopeBootstrap_=false;
            }
            if(device_.busy())device_.service(*workspace,granted_,double(now()));
        }
        if(browserTransport_.busy()){
            const auto workspace=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            if(!workspace||*workspace!=workspace_){stop();return;}
            browserTransport_.service(*workspace);
        }
        if(scene_.busy())scene_.service(workspace_,now());
        if(player_.busy())player_.service(workspace_,now());
        if(record_.busy())record_.service(workspace_,now());
        if(edits_.busy())edits_.service(read(),double(now()));
        if(params_.busy())params_.service(read(),[this](auto id){return inScope(id);},double(now()));
        if(roster_.busy())roster_.service(read(),snapshot_(),double(now()));
        if(pending_){settlePending();return;}
        LanFrame frame;
        if(!session_->takeRequest(frame))return;
        std::uint64_t channel=0,page=0,sequence=0;
        if(frame.view()=="CAPS"){reply(std::string("CAPS\t")+(!phone_&&deviceEnabled_?"1":"0")+"\t"+(!phone_&&rosterEnabled_?"1":"0"));return;}
        // Phone control is a separate session policy, not a support token.
        // Only page readback and the explicitly authorized scalar subset
        // can reach the existing canonical owner. No admin/detail or raw action.
        if(phone_){
            const auto cmd=decodeWire(frame.view(),generation_);
            if(cmd.kind==WireKind::state){publishState(cmd.page);return;}
            if(cmd.kind!=WireKind::invalid&&phoneOperation(cmd.intent.operation)){dispatchScalar(cmd.intent);return;}
            reply("ERROR\tPHONE_ROLE_REJECTED");return;
        }
        if(frame.view()=="RECSTATE"){
            const auto state=recordGranted_?record_.state(workspace_):std::nullopt;
            reply(state?encodeRecordView(*state):"REC_UNAVAILABLE");return;
        }
        if(frame.view().starts_with("RECRESULT\t")){
            if(!recordDecimal(frame.view().substr(10),sequence)||!sequence){reply("ERROR\tINVALID_RECORD");return;}
            reply(encodeRecordAck("REC_RESULT",sequence,recordGranted_?record_.result(sequence):RecordResult::unavailable));return;
        }
        if(frame.view().starts_with("RECSET\t")){
            const auto q=decodeRecordRequest(frame.view());
            if(!q){reply("ERROR\tINVALID_RECORD");return;}
            auto result=RecordResult::rejected;
            const auto w=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            if(recordGranted_&&w&&*w==workspace_&&!scene_.recallPending()&&q->ticket>lastSequence_&&q->workspace==workspace_){
                lastSequence_=q->ticket;result=record_.begin(*q,workspace_,now());
            }
            reply(encodeRecordAck("REC_ACK",q->ticket,result));return;
        }
        if(frame.view()=="SCSTATE"){
            const auto state=scene_.state(workspace_);
            if(!state){reply("SCENE_UNAVAILABLE");return;}
            const auto wire=juce::JSON::toString(encodeSceneView(*state),true).toStdString();
            reply(wire.size()<=LanFrame::limit?wire:"SCENE_UNAVAILABLE");return;
        }
        if(frame.view().starts_with("SCRESULT\t")){
            if(!playerDecimal(frame.view().substr(9),sequence)||!sequence){reply("ERROR\tINVALID_SCENE");return;}
            reply(encodeSceneAck("SC_RESULT",sequence,scene_.result(sequence)));return;
        }
        if(frame.view().starts_with("SCSET\t")){
            const auto q=decodeSceneRequest(frame.view());
            if(!q){reply("ERROR\tINVALID_SCENE");return;}
            auto result=SceneResult::rejected;
            if(q->ticket>lastSequence_&&q->workspace==workspace_){
                lastSequence_=q->ticket;
                // Graph capture/replacement must not overlap an already
                // admitted device/rack/roster/transport transaction.
                if(q->action==SceneAction::browse||(!edits_.busy()&&!params_.busy()&&!roster_.busy()&&!device_.busy()&&!browserTransport_.busy()&&!player_.busy())){
                    remoteDispatching_=true;
                    struct ResetSceneDispatch{bool& flag;~ResetSceneDispatch(){flag=false;}} reset{remoteDispatching_};
                    result=scene_.begin(*q,generation_,workspace_,now());
                }
            }
            reply(encodeSceneAck("SC_ACK",q->ticket,result));return;
        }
        if(frame.view()=="DLMS_GET"){
            const auto state=dlms_.state(workspace_);
            const auto encoded=state?encodeDlmsView(*state):std::string{};
            reply(!encoded.empty()&&encoded.size()<=LanFrame::limit?std::string_view(encoded):"DLMS_UNAVAILABLE");return;
        }
        if(frame.view().starts_with("DLMS_SET\t")){
            const auto q=decodeDlmsRequest(frame.view());if(!q){reply("ERROR\tINVALID_DLMS");return;}
            DlmsAck receipt{q->ticket,false,0};
            if(q->ticket>lastSequence_&&q->workspace==workspace_){
                lastSequence_=q->ticket;if(!scene_.recallPending())receipt=dlms_.apply(*q,workspace_);
            }
            reply(encodeDlmsAck(receipt));return;
        }
        if(frame.view()=="PLYSTATE"){
            const auto state=player_.state(workspace_);
            reply(state?encodePlayerTransportView(*state):"PLY_UNAVAILABLE");return;
        }
        if(frame.view().starts_with("PLYRESULT\t")){
            if(!playerDecimal(frame.view().substr(10),sequence)||!sequence){reply("ERROR\tINVALID_PLAYER");return;}
            reply(encodePlayerTransportAck("PLY_RESULT",sequence,player_.result(sequence)));return;
        }
        if(frame.view().starts_with("PLYSET\t")){
            const auto q=decodePlayerTransportRequest(frame.view());
            if(!q){reply("ERROR\tINVALID_PLAYER");return;}
            auto result=PlayerTransportResult::rejected;
            if(!scene_.recallPending()&&q->ticket>lastSequence_&&q->workspace==workspace_){
                lastSequence_=q->ticket;
                remoteDispatching_=true;
                struct ResetPlayerDispatch{bool& flag;~ResetPlayerDispatch(){flag=false;}} reset{remoteDispatching_};
                result=player_.begin(*q,workspace_,now());
            }
            reply(encodePlayerTransportAck("PLY_ACK",q->ticket,result));return;
        }
        if(frame.view().starts_with("NVIEW\t")){publishNativeView(frame.view());return;}
        // Support-only Browser operation. Workspace authority exists even
        // when PCM is unavailable; only the host runtime owns its mailbox.
        if(frame.view()=="BSTATE"){
            const auto current=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            const auto v=current&&*current==workspace_?browserTransport_.state(*current):std::nullopt;
            reply(v?encodeBrowserTransportView(*v):"BSTATE_UNAVAILABLE");return;
        }
        if(frame.view().starts_with("BSET\t")){
            const auto q=decodeBrowserToggle(frame.view());if(!q){reply("ERROR\tINVALID_BROWSER_TRANSPORT");return;}
            const auto current=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            auto result=BrowserTransportResult::rejected;
            if(!scene_.recallPending()&&current&&*current==workspace_&&q->sequence>lastSequence_&&q->workspace==workspace_){
                lastSequence_=q->sequence;
                result=browserTransport_.begin(*q,workspace_);
            }
            reply(encodeBrowserTransportAck("BROWSER_ACK",q->sequence,result));return;
        }
        if(frame.view().starts_with("BRESULT\t")&&browserTransportNumber(frame.view().substr(8),sequence)&&sequence){
            const auto current=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            reply(encodeBrowserTransportAck("BROWSER_RESULT",sequence,current&&*current==workspace_?
                browserTransport_.result(sequence):BrowserTransportResult::outcomeUnknown));return;
        }
        if(frame.view()=="IOSTATE"){
            const auto w=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            if(!deviceEnabled_||!w||*w!=workspace_){reply("IO_UNAVAILABLE");return;}
            auto state=device_.state(workspace_,granted_);if(!state.isObject()){reply("IO_UNAVAILABLE");return;}
            auto& io=*state.getDynamicObject();io.setProperty("workspace",armix::native_mixer::decimalText(workspace_));
            io.setProperty("busy",device_.busy());io.setProperty("result",NativeRemoteDeviceGateway::name(device_.result(lastDeviceTicket_).result));
            auto wire=juce::JSON::toString(state,true).toStdString();if(wire.size()>LanFrame::limit){reply("IO_UNAVAILABLE");return;}reply(wire);return;
        }
        if(frame.view().starts_with("IORESULT\t")&&decimal(frame.view().substr(9),sequence)&&sequence){
            reply("IO_RESULT\t"+std::to_string(sequence)+"\t"+NativeRemoteDeviceGateway::name(device_.result(sequence).result));return;
        }
        if(frame.view().starts_with("IOSET\t")||frame.view().starts_with("IOSET2\t")){
            std::uint64_t w=0,rev=0;NativeRemoteDeviceGateway::Choice choice;
            const auto base=[&](const auto& f){return decimal(f[1],sequence)&&decimal(f[2],w)&&decimal(f[3],rev)&&
                decimal(f[4],choice.backend)&&decimal(f[5],choice.capture)&&decimal(f[6],choice.playback)&&sequence;};
            bool decoded=false;
            if(frame.view().starts_with("IOSET2\t")){
                std::array<std::string_view,12> f{};std::uint64_t kind=0;
                decoded=paramFields(frame.view(),f)&&base(f)&&decimal(f[7],kind)&&kind>=1&&kind<=2&&
                    decimal(f[8],choice.rateToken)&&decimal(f[9],choice.bufferToken)&&
                    decimal(f[10],choice.inputMask)&&decimal(f[11],choice.outputMask);
                if(decoded)choice.kind=static_cast<NativeRemoteDeviceGateway::ChoiceKind>(kind);
            }else{
                std::array<std::string_view,7> f{};decoded=paramFields(frame.view(),f)&&base(f);
            }
            if(!decoded){reply("ERROR\tINVALID_IO");return;}
            bool accepted=false;const auto current=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            if(!scene_.recallPending()&&deviceEnabled_&&current&&*current==workspace_&&sequence>lastSequence_&&w==workspace_){
                lastSequence_=sequence;accepted=device_.begin(sequence,w,rev,choice,granted_,double(now()));if(accepted)lastDeviceTicket_=sequence;
            }
            reply("IO_ACK\t"+std::to_string(sequence)+"\t"+(accepted?"PENDING":"REJECTED"));return;
        }
        if(decodeRosterPage(frame.view(),page)){
            const auto p=read();
            const auto view=rosterEnabled_&&p&&p->workspace==workspace_?roster_.state(*p,snapshot_(),page,[this](auto id){return inScope(id);},true):std::nullopt;
            if(!view){reply("ROSTER_UNAVAILABLE");return;}
            const auto wire=juce::JSON::toString(*view,true).toStdString();
            if(wire.size()>LanFrame::limit){reply("ROSTER_UNAVAILABLE");return;}reply(wire);return;
        }
        if(decodeRosterResult(frame.view(),sequence)){
            if(auto created=roster_.created(sequence);created&&!inScope(ChannelId{created}))scope_.push_back(ChannelId{created});
            reply("ROSTER_RESULT\t"+std::to_string(sequence)+"\t"+std::string(NativeRemoteRosterGateway::name(roster_.result(sequence))));return;
        }
        if(frame.view().starts_with("PINPUT\t")){
            const auto q=decodePhysicalInput(frame.view());if(!q){reply("ERROR\tINVALID_PHYSICAL_INPUT");return;}
            auto result=NativeRemoteRosterGateway::Result::rejected;
            if(rosterEnabled_&&!device_.busy()&&!scene_.recallPending()&&q->sequence>lastSequence_){
                lastSequence_=q->sequence;const auto p=read();
                if(p&&p->workspace==workspace_){
                    auto started=roster_.beginPhysical(*p,snapshot_(),*q,[this](auto id){return inScope(id);},double(now()));
                    if(started.request.isObject()){
                        remoteDispatching_=true;
                        struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
                        dispatch_(started.request);result=roster_.result(q->sequence);
                    }
                }
            }
            reply("ROSTER_ACK\t"+std::to_string(q->sequence)+"\t"+std::string(NativeRemoteRosterGateway::name(result)));return;
        }
        if(frame.view().starts_with("PBUS\t")){
            const auto q=decodePhysicalBusOutput(frame.view());if(!q){reply("ERROR\tINVALID_PHYSICAL_BUS");return;}
            auto result=NativeRemoteRosterGateway::Result::rejected;
            if(rosterEnabled_&&!phone_&&!device_.busy()&&!scene_.recallPending()&&q->sequence>lastSequence_){
                lastSequence_=q->sequence;const auto p=read();
                if(p&&p->workspace==workspace_){
                    auto started=roster_.beginBus(*p,snapshot_(),*q,[this](auto id){return inScope(id);},double(now()));
                    if(started.request.isObject()){
                        remoteDispatching_=true;
                        struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
                        dispatch_(started.request);result=roster_.result(q->sequence);
                    }
                }
            }
            reply("ROSTER_ACK\t"+std::to_string(q->sequence)+"\t"+std::string(NativeRemoteRosterGateway::name(result)));return;
        }
        if(frame.view().starts_with("ROSTER_EDIT\t")){
            const auto q=decodeRosterEdit(frame.view());if(!q){reply("ERROR\tINVALID_ROSTER");return;}
            auto result=NativeRemoteRosterGateway::Result::rejected;
            if(!scene_.recallPending()&&rosterEnabled_&&q->sequence>lastSequence_){
                lastSequence_=q->sequence;const auto p=read();
                if(p&&p->workspace==workspace_){
                    auto started=roster_.begin(*p,snapshot_(),*q,[this](auto id){return inScope(id);},true,double(now()));
                    if(started.request.isObject()){
                        remoteDispatching_=true;
                        struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
                        dispatch_(started.request);result=roster_.result(q->sequence);
                    }
                }
            }
            reply("ROSTER_ACK\t"+std::to_string(q->sequence)+"\t"+std::string(NativeRemoteRosterGateway::name(result)));return;
        }
        ParamSelection selected;
        if(decodeParamState(frame.view(),selected)){
            const auto p=read();
            const auto detail=p&&p->workspace==workspace_?params_.state(*p,selected,[this](auto id){return inScope(id);}):std::nullopt;
            if(!detail){reply("PARAM_UNAVAILABLE");return;}
            const auto wire=juce::JSON::toString(*detail,true).toStdString();
            if(wire.size()>LanFrame::limit){reply("PARAM_UNAVAILABLE");return;}reply(wire);return;
        }
        if(decodeParamResult(frame.view(),sequence)){
            reply("PARAM_RESULT\t"+std::to_string(sequence)+"\t"+std::string(NativeRemoteParamGateway::name(params_.result(sequence))));return;
        }
        if(frame.view().starts_with("PSET\t")){
            const auto q=decodeParam(frame.view());if(!q){reply("ERROR\tINVALID_PARAM");return;}
            auto result=NativeRemoteParamGateway::Result::rejected;
            if(!scene_.recallPending()&&q->sequence>lastSequence_){lastSequence_=q->sequence;const auto p=read();
                if(p&&p->workspace==workspace_)result=params_.begin(*p,*q,[this](auto id){return inScope(id);},double(now()));}
            reply("PARAM_ACK\t"+std::to_string(q->sequence)+"\t"+std::string(NativeRemoteParamGateway::name(result)));return;
        }
        if(frame.view().starts_with("PLUGIN_SCAN\t")){
            std::array<std::string_view,3> f{};std::uint64_t w=0;
            if(!paramFields(frame.view(),f)||!decimal(f[1],sequence)||!sequence||!decimal(f[2],w)){
                reply("ERROR\tINVALID_PLUGIN_SCAN");return;
            }
            bool started=false;
            const auto current=armix::native_mixer::decimalId(snapshot_().getProperty("workspaceGeneration",{}),true);
            if(!scene_.recallPending()&&pluginScan_&&current&&*current==workspace_&&w==workspace_&&sequence>lastSequence_){
                lastSequence_=sequence;
                if(viewCatalog_&&viewCatalog_().getProperty("scanning",false)!=juce::var(true))
                    started=pluginScan_(); // actual host worker starts; never accept a folder/path
            }
            reply("PLUGIN_SCAN_ACK\t"+std::to_string(sequence)+"\t"+(started?"STARTED":"REJECTED"));return;
        }
        if(decodeDetailPage(frame.view(),channel,page)){
            const auto p=read();if(!p||p->workspace!=workspace_){reply("DETAIL_UNAVAILABLE");return;}
            const auto detail=edits_.state(*p,channel,page,[this](auto id){return inScope(id);});
            if(!detail){reply("DETAIL_UNAVAILABLE");return;}
            const auto wire=juce::JSON::toString(*detail,true).toStdString();
            if(wire.size()>LanFrame::limit){reply("DETAIL_UNAVAILABLE");return;}
            reply(wire);return;
        }
        if(decodeDetailResult(frame.view(),sequence)){
            reply("EDIT_RESULT\t"+std::to_string(sequence)+"\t"+std::string(NativeRemoteEditGateway::name(edits_.result(sequence))));
            return;
        }
        if(frame.view().starts_with("EDIT\t")){
            const auto q=decodeDetailEdit(frame.view());
            if(!q){reply("ERROR\tINVALID_EDIT");return;}
            dispatchDetail(*q);return;
        }
        const auto cmd=decodeWire(frame.view(),generation_);
        if(cmd.kind==WireKind::invalid){reply("ERROR\tINVALID_REQUEST");return;}
        if(cmd.kind==WireKind::state){publishState(cmd.page);return;}
        dispatchScalar(cmd.intent);
    }
private:
    static std::uint64_t now()noexcept {
        using namespace std::chrono;
        return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }
    static TargetKey key(const ControlTarget& t){return {t.operation,t.channel.value,t.edge};}
    static ControlTarget target(const Intent& q){return {q.operation,q.channel,q.edge};}
    static Revision revision(const Projection& p){return {p.workspace,p.epoch,p.revision,p.roster};}
    bool inScope(ChannelId id)const {return std::find(scope_.begin(),scope_.end(),id)!=scope_.end();}
    std::optional<Projection> read()const {
        if(!snapshot_)return {};
        return Projection::read(snapshot_());
    }
    Fence* findFence(const ControlTarget& t){
        const auto it=fences_.find(key(t));return it==fences_.end()?nullptr:&it->second;
    }
    void rotate(Fence& f){
        if(nextFence_==UINT64_MAX){stop();f.generation=0;return;}
        f.generation=++nextFence_;
    }
    static std::optional<Value> valueOf(const Projection& p,const ControlTarget& t){
        const auto* c=p.find(t.channel.value);
        if(!c||!c->known)return {};
        switch(t.operation){
            case Operation::faderDb:return Value(double(c->db));
            case Operation::pan:return Value(double(c->pan));
            case Operation::mute:return Value(c->mute);
            case Operation::solo:return Value(c->solo);
            case Operation::sendGain:
            case Operation::sendEnabled:
                for(const auto& e:p.edges)if(e.id==t.edge&&e.from==t.channel.value&&!e.primary&&e.enabled)
                    return t.operation==Operation::sendGain?Value(e.gain):Value(e.sendEnabled);
                return {};
        }
        return {};
    }
    Fence* observeFence(const Projection& p,const ControlTarget& t){
        const auto value=valueOf(p,t);if(!value)return nullptr;
        auto* found=findFence(t);
        if(!found){
            // Bound to accepted graph maxima, no client-created arbitrary keys.
            if(fences_.size()>=40000)return nullptr;
            found=&fences_.try_emplace(key(t)).first->second;
        }
        const auto editing=localOwns_?localOwns_(t):found->localEditing;
        const auto legacy=t.channel.value==p.main?p.legacyRevision:0;
        if(!found->initialized||found->last!=*value||found->localEditing!=editing||found->legacyRevision!=legacy){
            rotate(*found);found->last=*value;found->initialized=true;found->localEditing=editing;found->legacyRevision=legacy;
        }
        return found->generation?found:nullptr;
    }
    static mixer::ChannelRole role(const juce::String& label){
        using R=mixer::ChannelRole;
        if(label=="GROUP")return R::group;if(label=="FX_RETURN")return R::fxReturn;
        if(label=="MAIN")return R::main;if(label=="MONITOR")return R::monitor;
        return R::input;
    }
    static std::vector<mixer::ChannelStripDefinition> acceptedRows(const Projection& p){
        std::vector<mixer::ChannelStripDefinition> rows;rows.reserve(p.channels.size());
        std::unordered_map<std::uint64_t,std::size_t> byId;byId.reserve(p.channels.size());
        for(const auto& c:p.channels){
            byId.emplace(c.id,rows.size());mixer::ChannelStripDefinition row;
            row.id={c.id};row.role=role(c.role);rows.push_back(std::move(row));
        }
        for(const auto& e:p.edges){
            if(!e.enabled)continue;
            const auto at=byId.find(e.from);
            if(at!=byId.end())rows[at->second].sends.push_back({ChannelId{e.to},float(e.gain),
                e.tap=="PRE_FADER",0.f,e.primary,e.id,e.sendEnabled});
        }
        return rows;
    }
    static constexpr bool phoneOperation(Operation op) noexcept {return op==Operation::faderDb||op==Operation::pan||op==Operation::mute;}
    bool available(const Projection& p,const Intent& q)const{
        const auto* c=p.find(q.channel.value);
        const auto op=wireOperation(q.operation);
        return (!phone_||phoneOperation(q.operation))&&p.admitted&&p.liveRosterVerified&&!p.logicalOnly&&c&&inScope(q.channel)&&!op.empty()&&
            p.allows(*c,juce::String(std::string(op)))&&p.workspace==workspace_;
    }
    bool reply(std::string_view text){
        LanFrame frame;
        if(!session_||!session_->active()||!LanFrame::make(text,frame)||!session_->respond(frame)){
            stop();return false;
        }
        return true;
    }
    void ack(std::uint64_t seq,std::string_view status){
        (void)reply("ACK\t"+std::to_string(seq)+"\t"+std::string(status));
    }
    void dispatchDetail(const DetailIntent& q){
        const auto response=[&](std::string_view status){reply("EDIT_ACK\t"+std::to_string(q.sequence)+"\t"+std::string(status));};
        if(q.sequence<=lastSequence_){response("REJECTED_REPLAY");return;}
        lastSequence_=q.sequence;
        if(scene_.recallPending()){response("REJECTED");return;}
        const auto p=read();
        if(!p||p->workspace!=workspace_||!granted_||!session_->active()){response("REJECTED");return;}
        auto started=edits_.begin(*p,q,[this](auto id){return inScope(id);},double(now()));
        if(!started.request.isObject()){response("REJECTED");return;}
        if(q.kind==DetailKind::removeFx||q.kind==DetailKind::moveFx||q.kind==DetailKind::slotPower||q.kind==DetailKind::rackPower)params_.localChanged(q.channel);
        remoteDispatching_=true;
        struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
        dispatch_(started.request);
        response(NativeRemoteEditGateway::name(edits_.result(q.sequence)));
    }
    void dispatchScalar(const Intent& q){
        const auto consumed=lastSequence_;
        if(!q.sequence||q.sequence<=consumed){ack(q.sequence,"REJECTED_REPLAY");return;}
        lastSequence_=q.sequence;
        if(scene_.recallPending()){ack(q.sequence,"REJECTED_NOT_AVAILABLE");return;}
        const auto p=read();
        if(!p||!available(*p,q)){ack(q.sequence,"REJECTED_NOT_AVAILABLE");return;}
        const auto rev=revision(*p);
        if(rev!=q.observed){ack(q.sequence,"REJECTED_STALE_REVISION");return;}
        // Resolve only an actual target; current canonical graph owns identities.
        auto* fence=observeFence(*p,target(q));
        if(!fence){ack(q.sequence,"REJECTED_TARGET");return;}
        const auto rows=acceptedRows(*p);const Grant grant{Role::mix,workspace_,generation_,
            expiresAt_,scope_,{},!phone_,!phone_&&p->mainAvailable};
        AcceptedFrame frame{rev,rows,generation_,consumed,now()};
        frame.localControl={rev,target(q),fence->generation,fence->localEditing};
        const auto authorization=authorizeMutation(grant,frame,q);
        if(authorization!=Fault::none){
            ack(q.sequence,authorization==Fault::localOwner?"REJECTED_LOCAL_EDIT":
                authorization==Fault::staleControl?"REJECTED_REFRESH":"REJECTED_POLICY");return;
        }
        if(q.channel.value==p->main){
            // Reuse actual native UI builder for the physically admitted MAIN key.
            armix::native_mixer::MixerIntentGate builder;
            const auto value=std::holds_alternative<double>(q.value)?juce::var(std::get<double>(q.value)):juce::var(std::get<bool>(q.value));
            auto request=builder.begin(*p,q.channel.value,juce::String(std::string(wireOperation(q.operation))),value,double(now()));
            if(!request.isObject()){ack(q.sequence,"REJECTED_NOT_AVAILABLE");return;}
            if(!granted_||!session_->active())return;
            pending_.emplace(Pending{q,request.getProperty("requestId",{}).toString(),now(),p->legacyRevision});
            remoteDispatching_=true;
            struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
            dispatch_(request);return;
        }
        // Remote cannot supply request id, native arguments, raw operation,
        // channel revision, endpoint path or arbitrary action.
        juce::var request(new juce::DynamicObject()),payload(new juce::DynamicObject());
        auto& out=*request.getDynamicObject();auto& args=*payload.getDynamicObject();
        const auto id="arsonlink-"+juce::String(std::to_string(generation_))+"-"+juce::String(std::to_string(q.sequence));
        out.setProperty("requestId",id);out.setProperty("deviceEpoch",armix::native_mixer::decimalText(rev.device));
        out.setProperty("baseGraphRevision",armix::native_mixer::decimalText(rev.graph));
        out.setProperty("baseRosterRevision",armix::native_mixer::decimalText(rev.roster));
        out.setProperty("targetChannelId",armix::native_mixer::decimalText(q.channel.value));
        out.setProperty("operation",juce::String(std::string(wireOperation(q.operation))));
        const auto* scalar=std::get_if<double>(&q.value);
        if(sendOperation(q.operation)){
            args.setProperty("edgeId",armix::native_mixer::decimalText(q.edge));
            if(scalar)args.setProperty("gainLinear",*scalar);
            else args.setProperty("enabled",std::get<bool>(q.value));
        }else if(q.operation==Operation::faderDb)args.setProperty("valueDb",*scalar);
        else if(scalar)args.setProperty("value",*scalar);
        else args.setProperty("value",std::get<bool>(q.value));
        out.setProperty("payload",payload);
        if(!granted_||!session_->active())return;
        pending_.emplace(Pending{q,id,now()});
        // No remote control thread bypasses the existing dispatcher. Its
        // terminal ACK can synchronously enter acceptAck().
        remoteDispatching_=true;
        struct Reset {bool& flag;~Reset(){flag=false;}} reset{remoteDispatching_};
        dispatch_(request);
    }
    static bool matches(const Value& actual,const Value& desired,Operation op){
        if(actual.index()!=desired.index())return false;
        if(const auto* n=std::get_if<double>(&actual))
            return std::abs(*n-std::get<double>(desired))<=(op==Operation::faderDb?.12:.011);
        return std::get<bool>(actual)==std::get<bool>(desired);
    }
    void settlePending(){
        const auto pending=*pending_;
        if(pending.result==Pending::Result::awaiting){
            if(now()-pending.started>=3000){pending_.reset();ack(pending.intent.sequence,"OUTCOME_UNKNOWN_REFRESH");}
            return;
        }
        pending_.reset();
        if(pending.result==Pending::Result::rejected){ack(pending.intent.sequence,"REJECTED_NATIVE");return;}
        // Actual readback on a later CONTROL iteration, never an optimistic
        // copy of the requested value. An intervening local edit wins.
        const auto p=read();const auto t=target(pending.intent);
        if(!p||revision(*p)!=pending.intent.observed||(pending.legacyRevision&&(!p->mainAvailable||p->legacyRevision!=pending.legacyRevision))){ack(pending.intent.sequence,"ACCEPTED_REFRESH");return;}
        const auto actual=valueOf(*p,t);auto* f=findFence(t);
        if(actual&&f&&f->generation==pending.intent.observedControlGeneration&&
           matches(*actual,pending.intent.value,pending.intent.operation)){
            f->last=*actual;ack(pending.intent.sequence,"ACCEPTED");
        }else{
            if(actual&&f){rotate(*f);f->last=*actual;}
            ack(pending.intent.sequence,"ACCEPTED_SUPERSEDED");
        }
    }
    static juce::String idText(std::uint64_t n){return armix::native_mixer::decimalText(n);}
    void publishNativeView(std::string_view command){
        const auto q=NativeRemoteCanonicalView::decodeRequest(command);
        if(!q||phone_||!granted_||!session_||!session_->active()){reply("NVIEW_UNAVAILABLE");return;}
        const auto tick=now();
        if(!q->serial&&lastNativeViewAt_&&tick-lastNativeViewAt_<50){reply("WAIT_NVIEW");return;}
        const auto raw=snapshot_?snapshot_():juce::var{};
        const auto workspace=armix::native_mixer::decimalId(raw.getProperty("workspaceGeneration",{}),true);
        if(!workspace||*workspace!=workspace_){nativeView_.clear();if(scene_.recallPending()){reply("WAIT_NVIEW");return;}stop();return;}
        if(q->serial){
            // Remaining pages are frozen. Check current CONTROL authority
            // without reparsing/churning the entire projected graph per page.
            const auto graph=raw.getProperty("graph",{}),s=raw.getProperty("mixerSession",{});
            const auto device=raw.getProperty("device",{});
            const bool live=graph.getProperty("capabilities",{}).getProperty("callbackOwnsChannelIds",{})==juce::var(true)&&
                raw.getProperty("retainedOfflineFxPending",false)!=juce::var(true)&&raw.getProperty("nativeShowBusy",false)!=juce::var(true)&&
                s.getProperty("authority",{})==juce::var("CHANNEL_ID")&&s.getProperty("deviceEpoch",{})==device.getProperty("epoch",{})&&
                s.getProperty("routeRevision",{})==graph.getProperty("revision",{})&&s.getProperty("rosterRevision",{})==graph.getProperty("rosterRevision",{});
            auto out=nativeView_.page(*q,generation_,workspace_,tick,live);
            reply(out?std::string_view(*out):std::string_view("NVIEW_UNAVAILABLE"));return;
        }
        lastNativeViewAt_=tick;
        const auto p=Projection::read(raw);
        if(!p){nativeView_.clear();reply("NVIEW_UNAVAILABLE");return;}
        const auto permitted=[this,&p](const armix::native_mixer::ChannelView& c,const juce::String& op){
            for(const auto k:{Operation::faderDb,Operation::pan,Operation::mute,Operation::solo}){
                if(op!=juce::String(std::string(wireOperation(k))))continue;
                const auto* f=observeFence(*p,{k,ChannelId{c.id},0});return f&&!f->localEditing;
            }
            if(op=="REMOTE_BUS_PATCH"||op=="REMOTE_INPUT_PATCH")return rosterEnabled_&&(!viewRosterOwns_||(!viewRosterOwns_(0)&&!viewRosterOwns_(c.id)));
            if(op=="DELETE_CHANNEL"||op=="REMOVE_BUS"||op=="SET_PROCESSING_FORMAT"||op=="SET_INPUT_GAIN"||op=="SET_INPUT_POLARITY"){
                return rosterEnabled_&&(!viewRosterOwns_||(!viewRosterOwns_(0)&&!viewRosterOwns_(c.id)));
            }
            // A transient remote transaction does not change the visible permission.
            // The authoritative gateway still enforces actual structural ownership.
            return !viewDetailOwns_||!viewDetailOwns_(c.id);
        };
        const bool roster=rosterEnabled_&&(!viewRosterOwns_||!viewRosterOwns_(0));
        auto out=nativeView_.request(*q,*p,raw,generation_,workspace_,tick,[this](auto id){return inScope(id);},
            permitted,roster,true,viewCatalog_?viewCatalog_():juce::var{},bool(pluginScan_));
        reply(out?std::string_view(*out):std::string_view("NVIEW_UNAVAILABLE"));
    }
    void publishState(std::uint64_t page){
        const auto tick=now();
        if(lastStateAt_&&tick-lastStateAt_<50){reply("WAIT_STATE");return;}
        lastStateAt_=tick;
        const auto snapshot=snapshot_?snapshot_():juce::var{};
        const auto p=Projection::read(snapshot);
        if(!p){reply("STATE_UNAVAILABLE");return;}
        if(p->workspace!=workspace_){if(scene_.recallPending()){reply("STATE_UNAVAILABLE");return;}stop();return;}
        const auto telemetry=snapshot.getProperty("telemetry",{});
        const auto meters=p->admitted&&p->liveRosterVerified&&telemetry.getProperty("channelMeterGraphRevision",{})==juce::var(idText(p->revision))?
            telemetry.getProperty("channelMeterRmsPeak",{}):juce::var{};
        juce::var packet(new juce::DynamicObject());auto& out=*packet.getDynamicObject();
        out.setProperty("schema","arsonlink.state.v2");
        out.setProperty("status",p->admitted&&p->liveRosterVerified?"READY":"VIEW_ONLY");
        const auto r=revision(*p);
        out.setProperty("workspace",idText(r.workspace));out.setProperty("device",idText(r.device));
        out.setProperty("graph",idText(r.graph));out.setProperty("roster",idText(r.roster));
        out.setProperty("page",idText(page));
        juce::Array<juce::var> channels,edges;
        std::uint64_t ci=0,ei=0;constexpr auto pageChannels=16u,pageEdges=4u;
        for(const auto& c:p->channels){
            if(!inScope(ChannelId{c.id}))continue;
            const auto i=ci++;if(i/pageChannels!=page)continue;
            juce::var row(new juce::DynamicObject());auto& dst=*row.getDynamicObject();
            dst.setProperty("id",idText(c.id));dst.setProperty("name",c.name.substring(0,32));
            dst.setProperty("role",c.role);dst.setProperty("faderDb",c.db);dst.setProperty("pan",c.pan);
            dst.setProperty("mute",c.mute);dst.setProperty("solo",c.solo);
            dst.setProperty("known",c.known);dst.setProperty("stereo",c.stereo);
            const auto meter=meters.getProperty(juce::Identifier(idText(c.id)),{});
            const auto l=armix::native_mixer::finiteNumber(meter.getProperty("peakL",{}));
            const auto right=armix::native_mixer::finiteNumber(meter.getProperty("peakR",{}));
            if(l&&*l>=0&&(!c.stereo||(right&&*right>=0))){
                dst.setProperty("peakLDb",c.peakL);if(c.stereo)dst.setProperty("peakRDb",c.peakR);
                dst.setProperty("clip",c.clip);
            }
            for(const auto op:{Operation::faderDb,Operation::pan,Operation::mute,Operation::solo}){
                const auto name=juce::String(std::string(wireOperation(op)))+"Fence";
                const auto* f=observeFence(*p,{op,ChannelId{c.id},0});
                dst.setProperty(juce::Identifier(name),idText(f?f->generation:0));
                dst.setProperty(juce::Identifier(juce::String(std::string(wireOperation(op)))+"Allowed"),
                    (!phone_||phoneOperation(op))&&p->admitted&&p->liveRosterVerified&&p->allows(c,juce::String(std::string(wireOperation(op))))&&f&&!f->localEditing);
            }
            channels.add(row);
        }
        for(const auto& e:p->edges){
            if(phone_||e.primary||!e.enabled||!inScope(ChannelId{e.from})||!inScope(ChannelId{e.to}))continue;
            const auto i=ei++;if(i/pageEdges!=page)continue;
            juce::var row(new juce::DynamicObject());auto& dst=*row.getDynamicObject();
            dst.setProperty("id",idText(e.id));dst.setProperty("from",idText(e.from));dst.setProperty("to",idText(e.to));
            dst.setProperty("gainLinear",e.gain);dst.setProperty("enabled",e.sendEnabled);
            const auto* a=observeFence(*p,{Operation::sendGain,ChannelId{e.from},e.id});
            const auto* b=observeFence(*p,{Operation::sendEnabled,ChannelId{e.from},e.id});
            dst.setProperty("gainFence",idText(a?a->generation:0));dst.setProperty("enableFence",idText(b?b->generation:0));
            edges.add(row);
        }
        out.setProperty("channels",juce::var(channels));out.setProperty("edges",juce::var(edges));
        out.setProperty("more",ci>(page+1)*pageChannels||ei>(page+1)*pageEdges);
        out.setProperty("moreChannels",ci>(page+1)*pageChannels);
        const auto encoded=juce::JSON::toString(packet,true).toStdString();
        if(encoded.size()>LanFrame::limit){reply("ERROR\tSTATE_TOO_LARGE");return;}
        reply(encoded);
    }
    Snapshot snapshot_;Dispatch dispatch_;LocalOwns localOwns_;
    std::function<bool()> pluginScan_;
    NativeRemoteEditGateway::Catalog viewCatalog_;NativeRemoteEditGateway::LocalOwns viewDetailOwns_;NativeRemoteRosterGateway::LocalOwns viewRosterOwns_;
    NativeRemoteCanonicalView nativeView_;NativeRemoteEditGateway edits_;NativeRemoteParamGateway params_;NativeRemoteRosterGateway roster_;NativeRemoteDeviceGateway device_;
    NativeRemoteBrowserTransport browserTransport_;
    PlayerTransportGateway player_;
    RecordGateway record_;bool recordGranted_=false;
    NativeRemoteSceneGateway scene_;
    DlmsGateway dlms_;
    std::shared_ptr<LanSession> session_;
    std::vector<ChannelId> scope_;
    std::map<TargetKey,Fence> fences_;
    std::optional<Pending> pending_;
    std::uint64_t generation_=0,nextFence_=0,lastSequence_=0,expiresAt_=0,workspace_=0,lastStateAt_=0,lastDeviceTicket_=0,lastNativeViewAt_=0;
    bool granted_=false,remoteDispatching_=false,deviceEnabled_=false,rosterEnabled_=false,scopeBootstrap_=false,phone_=false;
};
} // namespace armix::remote
