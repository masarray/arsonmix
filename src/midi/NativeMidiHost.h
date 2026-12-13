// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiIo.h"
#include "NativeMidiFeedback.h"
#include "../../engine/midi/MidiMcuSurface.h"
#include "NativeMidiProfile.h"
#include "../../engine/midi/MidiMixerScalar.h"
namespace armix::midi {
// Resolve only a selectable cue in the same accepted epoch/graph as the mapping.
// A different or stale PFL readback must never select a route.
inline bool midiPflEligible(const juce::var& pfl,std::uint64_t epoch,
                            std::uint64_t graph,std::uint64_t channel){
    const auto eligible=pfl.getProperty("eligible",{});
    const auto* rows=eligible.getArray();
    return epoch&&graph&&channel&&rows&&pfl.getProperty("selectable",{})==juce::var(true)&&
        pfl.getProperty("deviceEpoch",{})==juce::var(token(epoch))&&
        pfl.getProperty("graphRevision",{})==juce::var(token(graph))&&rows->contains(juce::var(token(channel)));
}
template<class DeviceWorker=DeviceIo,class StoreWorker=MappingStore,class FeedbackWorker=FeedbackIo> class BasicNativeMidiHost {
    struct Descriptor {
        uint64_t id=0;Target target;juce::String label;
        bool admitted=false,seen=false;double last=0;uint64_t revision=1;
    };
    using Key=std::tuple<uint64_t,Param,uint64_t,bool,uint64_t,uint64_t,FxIdentity,uint64_t,ShowIdentity,bool,bool>;
    static Key key(Target t){return {t.channel,t.param,t.insert,t.banked,t.edge,t.destination,t.fx,t.actionId,t.show,t.selected,t.focused};}
    static Target target(uint64_t session,const Key& k){return {session,std::get<0>(k),std::get<1>(k),std::get<2>(k),std::get<3>(k),std::get<4>(k),std::get<5>(k),std::get<6>(k),std::get<7>(k),std::get<8>(k),std::get<9>(k),std::get<10>(k)};}
    static uint64_t insertToken(const juce::var& v){
        if(!v.isString())return 0;
        const auto s=v.toString();if(!s.startsWith("g5c-"))return 0;
        const auto n=parseToken(juce::var(s.substring(4)));return n&&*n<=999999999999999999ULL?*n:0;
    }
    juce::File home_;
    LearnCoordinator coordinator_;
    EndpointPump pump_{coordinator_};
    Lane<DeviceWorker,DeviceJob,DeviceReply> device_;
    Lane<StoreWorker,StoreJob,StoreReply> disk_;
    FeedbackService<FeedbackWorker> feedback_;
    McuSurface mcu_;
    uint64_t mainChannel_=0;
    bool mcuInput(uint64_t binding)const noexcept{return feedback_.mcu()&&feedback_.input()==binding;}
    void fenceMcu(){if(feedback_.mcu())for(const auto& f:pump_.watermarks())if(f.binding==feedback_.input())mcu_.fence(f.sequence);}
    std::shared_ptr<std::atomic<uint64_t>> fxFence_=std::make_shared<std::atomic<uint64_t>>(1);
    std::optional<Target> browseFx_;
public:
    struct PendingAction {Target target;uint64_t context=0,epoch=0,graph=0,roster=0;};
private:
    std::vector<PendingAction> actions_;
    bool panicQueued_=false,showQueued_=false,showBrowseRequested_=false;
    void invalidateFx()noexcept{fxFence_->fetch_add(1,std::memory_order_acq_rel);}
    Lane<ProfileStore,ProfileJob,ProfileReply> profileDisk_;
    std::vector<juce::String> profileNames_;
    bool profileBusy_=false,profileListed_=false;
    juce::String profileRequest_;
    uint64_t profileBinding_=0,profileContext_=0,profileSession_=0,profileRevision_=0;
    std::optional<MappingTicket> profileApply_;
    std::vector<DeviceRow> devices_;
    Identities identities_;
    std::map<Key,Descriptor> targets_;
    std::map<uint64_t,Key> targetIds_;
    juce::String wantedUuid_,loadedUuid_,message_,enableRequest_,editRequest_;
    uint64_t session_=0,context_=1,sequence_=0,descriptorSerial_=0,generation_=0,nextScan_=0;
    uint64_t workspace_=0,epoch_=0,graph_=0,roster_=0,lastArmMs_=0;
    bool requested_=false,loaded_=false,allowed_=false,dirty_=false,scanBusy_=false,storeBusy_=false,loadFailed_=false,shutdown_=false;
    std::optional<MappingTicket> submitted_;
    std::optional<DeviceJob> queuedEnable_;
    std::set<uint64_t> autoAttempted_;
    bool outputHold_=false,autoReconnect_=true;
    juce::String seedUuid_;juce::var seed_;
    std::vector<juce::var> acks_;
    bool bankMode_=false;
    size_t bankPage_=0;
    std::vector<uint64_t> bankChannels_;
    uint64_t selectedChannel_=0;
    bool followSelection_=false;
    uint64_t followToken_=1,followSerial_=0;
    void stopFollow()noexcept{if(followSelection_){followSelection_=false;++followToken_;followSerial_=0;}}
    std::optional<Target> focusedFx_;
    juce::String focusedLabel_;
    Layer activeLayer()const noexcept{return focusedFx_?Layer::focused:bankMode_?Layer::bank:(selectedChannel_||followSelection_)?Layer::selected:Layer::fixed;}
    std::map<uint64_t,juce::String> surfaceChannels_;
    std::set<Key> fixedMapped_;
    void rebuildFixed(){fixedMapped_.clear();for(const auto& m:coordinator_.accepted().entries())if(!surfaceRelative(m.target))fixedMapped_.insert(key(m.target));}
    size_t bankCount()const noexcept{return (bankChannels_.size()+7)/8;}
    std::optional<Target> resolved(Target t)const {
        if(!surfaceRelative(t))return t;
        if(!valid(t))return {};
        if(t.focused){
            if(!focusedFx_)return {};
            t.channel=focusedFx_->channel;t.insert=focusedFx_->insert;t.focused=false;
        }else if(t.selected){
            if(bankMode_||!selectedChannel_)return {};
            t.channel=selectedChannel_;t.selected=false;
        }else{
            if(!bankMode_)return {};
            const auto pos=bankPage_*8+size_t(t.channel-1);
            if(pos>=bankChannels_.size())return {};
            t.channel=bankChannels_[pos];t.banked=false;
        }
        if(fixedMapped_.count(key(t)))return {};
        return t;
    }
    static const char* op(Param p){switch(p){case Param::fader:return "SET_FADER";case Param::pan:return "SET_PAN";case Param::mute:return "SET_MUTE";case Param::solo:return "SET_SOLO";case Param::fxRackBypass:return "SET_FX_RACK_BYPASS";case Param::fxSlotBypass:return "SET_FX_SLOT_BYPASS";case Param::globalFxBypass:return "SET_GLOBAL_FX_BYPASS";case Param::inputTrim:return "SET_INPUT_GAIN";case Param::wireSum:return "SET_WIRE_SUM_GAIN";case Param::sendGain:return "SET_WIRE_GAIN";case Param::sendEnabled:return "SET_SEND_ENABLED";case Param::fxParameter:return "SET_FX_PARAMETER";case Param::fxParameterToggle:return "SET_FX_PARAMETER_TOGGLE";case Param::soundPadTrigger:return "TRIGGER_SOUND_PAD";case Param::playerPlay:return "PLAYER_PLAY";case Param::playerPause:return "PLAYER_PAUSE";case Param::playerStop:return "PLAYER_STOP";case Param::playerNext:return "PLAYER_NEXT";case Param::panic:return "PANIC_MUTE";case Param::streamArm:return "STREAM_ARM";case Param::streamDisarm:return "STREAM_DISARM";case Param::showRecall:return "SHOW_RECALL";case Param::pflToggle:return "SET_PFL";}return "";}
    static const char* suffix(Param p){switch(p){case Param::fader:return "Fader";case Param::pan:return "Pan";case Param::mute:return "Mute";case Param::solo:return "Solo";case Param::fxRackBypass:return "FX Rack Power";case Param::fxSlotBypass:return "FX Insert Power";case Param::globalFxBypass:return "Global FX Power";case Param::inputTrim:return "Input Gain";case Param::wireSum:return "WIRE Sum Gain";case Param::sendGain:return "Send Level";case Param::sendEnabled:return "Send ON";case Param::fxParameter:return "FX Parameter";case Param::fxParameterToggle:return "FX Toggle";case Param::soundPadTrigger:return "SoundPad";case Param::playerPlay:return "Player Play";case Param::playerPause:return "Player Pause";case Param::playerStop:return "Player Stop";case Param::playerNext:return "Player Next";case Param::panic:return "PANIC - Stop all output";case Param::streamArm:return "STREAM - Arm";case Param::streamDisarm:return "STREAM - Disarm";case Param::showRecall:return "Show Recall";case Param::pflToggle:return "PFL";}return "";}
    static const char* phase(LearnPhase p){switch(p){case LearnPhase::armed:return "armed";case LearnPhase::candidate:return "candidate";case LearnPhase::pending:return "pending";default:return "idle";}}
    void note(const juce::String& msg){message_=msg;dirty_=true;}
    void ack(const juce::String& request,bool ok,const juce::String& msg={}){
        if(request.isEmpty())return;
        auto a=object();put(a,"requestId",request);put(a,"ok",ok);put(a,"message",msg.substring(0,128));
        if(acks_.size()<32)acks_.push_back(a);
    }
    void bump(){
        ++context_;feedback_.invalidate();fenceMcu();invalidateFx();browseFx_.reset();actions_.clear();panicQueued_=false;showQueued_=false;
        if(loaded_) (void)coordinator_.changeContext(context_);
        coordinator_.setLayer(activeLayer());
        coordinator_.fenceQueued(pump_.watermarks());
        for(auto& [k,d]:targets_){d.admitted=false;d.seen=false;}
        dirty_=true;
    }
    Descriptor* descriptor(Target t){
        if(t.session!=session_)return nullptr;
        const auto it=targets_.find(key(t));return it==targets_.end()?nullptr:&it->second;
    }
    Descriptor* descriptor(uint64_t id){
        const auto it=targetIds_.find(id);if(it==targetIds_.end())return nullptr;
        return descriptor(target(session_,it->second));
    }
    Descriptor* ensure(Target t,const juce::String& label){
        if(auto* d=descriptor(t))return d;
        if(targets_.size()>=2048)return nullptr;
        const auto k=key(t);
        auto [it,ok]=targets_.emplace(k,Descriptor{++descriptorSerial_,t,label});
        if(!ok)return nullptr;
        targetIds_.emplace(it->second.id,k);dirty_=true;return &it->second;
    }
    bool trusted(const DeviceRow& d)const{
        const auto it=identities_.find(d.id);return it==identities_.end()||sameDevice(it->second,d.info);
    }
    bool acceptedEndpointReady(const DeviceRow& d)const{
        return d.inbox&&d.inbox->ready()&&trusted(d);
    }
    bool deviceReady(uint64_t id)const{
        return std::any_of(devices_.begin(),devices_.end(),[&](const DeviceRow& d){return d.id==id&&acceptedEndpointReady(d);});
    }
    bool submitScan(DeviceJob j={}){
        if(scanBusy_||!device_.submit(std::move(j)))return false;
        scanBusy_=true;return true;
    }
    void collectDevices(){
        auto r=device_.take();if(!r)return;
        scanBusy_=false;
        if(!r->scanValid){
            if(r->enable){note("MIDI controller scan failed. Try again.");ack(enableRequest_,false,message_);enableRequest_.clear();}
            return; // preserve unrelated healthy admitted endpoints
        }
        // Worker can reconnect several ports in one scan. Admit fresh
        // leases in allocation order, not hash/device-name order.
        std::sort(r->rows.begin(),r->rows.end(),[](const DeviceRow& a,const DeviceRow& b){
            const auto ag=a.inbox?a.inbox->generation():UINT64_MAX;
            const auto bg=b.inbox?b.inbox->generation():UINT64_MAX;
            return ag!=bg?ag<bg:a.id<b.id;
        });
        for(const auto& old:devices_)if(old.inbox&&std::none_of(r->rows.begin(),r->rows.end(),[&](const DeviceRow& d){return d.inbox==old.inbox;}))
            pump_.detach(old.id,old.inbox->generation());
        for(auto& d:r->rows)if(d.inbox){
            if(!trusted(d)){d.inbox->closeAdmission();d.inbox.reset();continue;}
            const bool existing=std::any_of(devices_.begin(),devices_.end(),[&](const DeviceRow& o){return o.inbox==d.inbox;});
            if(!existing&&!pump_.attach(d.inbox)){d.inbox->closeAdmission();d.inbox.reset();}
            else {
                identities_.emplace(d.id,d.info);
                if(!existing)coordinator_.fenceQueued({{d.id,d.inbox->generation(),d.inbox->watermark()}});
            }
        }
        bool changed=devices_.size()!=r->rows.size();
        if(!changed)for(size_t i=0;i<devices_.size();++i)
            if(devices_[i].id!=r->rows[i].id||devices_[i].inbox!=r->rows[i].inbox){changed=true;break;}
        devices_=std::move(r->rows);dirty_|=changed;if(changed)invalidateFx();
        if(r->enable){const bool ok=r->ok&&deviceReady(r->enable);
            note(ok?"Controller ready.":"Controller could not be opened. Reconnect and enable again.");
            ack(enableRequest_,ok,message_);enableRequest_.clear();}
    }
    void collectStore(){
        auto r=disk_.take();if(!r)return;
        storeBusy_=false;
        if(r->ticket){
            const auto result=coordinator_.complete(*r->ticket,r->ok);submitted_.reset();
            if(result==CommitResult::stale&&loadedUuid_==wantedUuid_)(void)coordinator_.reconcile(session_,context_);
            const bool ok=result==CommitResult::applied||result==CommitResult::stale;
            if(ok){invalidateFx();const auto before=fixedMapped_;rebuildFixed();if(activeLayer()!=Layer::fixed&&before!=fixedMapped_)coordinator_.invalidateBankedSources();}
            if(profileApply_&&*profileApply_==*r->ticket){
                profileApply_.reset();
                if(result==CommitResult::applied&&loadedUuid_==wantedUuid_){bankMode_=std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),[](const Mapping& m){return m.target.banked;});selectedChannel_=0;stopFollow();focusedFx_.reset();focusedLabel_.clear();bankPage_=0;bump();}
            }
            note(ok?"Mapping saved.":"Mapping not saved. Previous assignment preserved.");
            ack(editRequest_,ok,message_);editRequest_.clear();
        }else if(r->uuid==wantedUuid_&&r->session==session_){
            loadFailed_=!r->ok;loaded_=r->ok&&coordinator_.activate(session_,context_,r->revision,r->rows);
            if(loaded_){
                loadedUuid_=r->uuid;autoReconnect_=r->autoReconnect;rebuildFixed();
                bankMode_=std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),[](const Mapping& m){return m.target.banked;});
                bankPage_=0;bankChannels_.clear();selectedChannel_=0;stopFollow();focusedFx_.reset();focusedLabel_.clear();surfaceChannels_.clear();coordinator_.setLayer(activeLayer());
                autoAttempted_.clear();identities_.clear();
                for(const auto& d:devices_)if(d.inbox&&d.inbox->ready())identities_.emplace(d.id,d.info);
                // Loaded exact identity overrides any untrusted current port.
                for(const auto& [id,info]:r->identities)identities_.insert_or_assign(id,info);
                for(auto& d:devices_)if(d.inbox&&!trusted(d)){pump_.detach(d.id,d.inbox->generation());d.inbox.reset();}
                coordinator_.fenceQueued(pump_.watermarks());
                note("MIDI ready.");
            }else note("MIDI mapping file unavailable. Existing file preserved.");
        }
        dirty_=true;
    }
    void collectProfiles(){
        if(auto r=profileDisk_.take()){
            profileBusy_=false;dirty_=true;
            if(r->ok)profileNames_=std::move(r->names);
            if(r->kind==ProfileJob::Kind::load){
                const bool current=r->ok&&loaded_&&allowed_&&loadedUuid_==wantedUuid_&&
                    profileSession_==session_&&profileContext_==context_&&profileRevision_==coordinator_.revision()&&
                    !storeBusy_&&!coordinator_.ticket()&&deviceReady(profileBinding_)&&
                    std::none_of(r->rows.begin(),r->rows.end(),[&](const Mapping& m){return int(m.source.channel)==feedback_.reservedChannel();});
                if(current)if(auto t=coordinator_.applyProfile(r->rows,profileBinding_,profileRevision_)){
                    profileApply_=t;editRequest_=profileRequest_;profileRequest_.clear();
                    coordinator_.fenceQueued(pump_.watermarks());savePending();return;
                }
                ack(profileRequest_,false,"Profile not applied. Check mapping conflicts or controller state.");
            }else if(r->kind==ProfileJob::Kind::save)ack(profileRequest_,r->ok,r->ok?"Controller profile saved.":"Profile not saved. Choose a unique name.");
            profileRequest_.clear();
        }
        if(!profileListed_&&!profileBusy_&&profileDisk_.submit(ProfileJob{ProfileJob::Kind::list,home_,{}, {}})){
            profileListed_=true;profileBusy_=true;dirty_=true;
        }
    }
    void savePending(){
        const auto t=coordinator_.ticket();
        if(!t||submitted_||storeBusy_)return;
        const auto* rows=coordinator_.candidate(*t);if(!rows)return;
        if(disk_.submit(StoreJob{home_,loadedUuid_,session_,t,*rows,identities_})){
            submitted_=t;storeBusy_=true;note(juce::String::fromUTF8("Saving mapping\xe2\x80\xa6"));
        }
    }
    // A per-target revision, derived from real accepted raw value, not the
    // roster-wide live revision (which would reset unrelated pickup).
    template<class Engine> struct Port {
        BasicNativeMidiHost& host;Engine& engine;
        Target mcuTarget(uint8_t strip,Param param)const noexcept{
            if(strip==8)return {host.session_,host.mainChannel_,param};
            return {host.session_,uint64_t(strip)+1,param,0,true};
        }
        bool surfacePacket(const Packet& packet,uint64_t now){
            if(!host.mcuInput(packet.binding))return false;
            const auto word=uint32_t(packet.status)|(uint32_t(packet.a)<<8)|(uint32_t(packet.b)<<16);
            if(host.feedback_.echoExpected(word,now))return true;
            const auto command=host.mcu_.receive(packet);if(!command)return true;
            if(command->kind==McuKind::touch){if(host.feedback_.ready())host.feedback_.invalidate();return true;}
            if(!host.feedback_.ready()||!host.allowed_||!host.bankMode_||host.coordinator_.phase()!=LearnPhase::idle)return true;
            if(command->kind==McuKind::bank){
                const auto count=host.bankCount();
                if(command->value<0&&host.bankPage_){--host.bankPage_;host.bump();}
                else if(command->value>0&&host.bankPage_+1<count){++host.bankPage_;host.bump();}
                return true;
            }
            const auto param=command->kind==McuKind::fader?Param::fader:command->kind==McuKind::pan?Param::pan:command->kind==McuKind::mute?Param::mute:Param::solo;
            const auto t=mcuTarget(command->strip,param);
            if(!t.channel||(command->strip==8&&host.fixedMapped_.count(key(t))))return true;
            const auto value=read(t);if(!value)return true;
            const auto next=param==Param::fader?command->value:param==Param::pan?std::clamp(value->value+command->value,0.,1.):value->value>=.5?0.:1.;
            (void)apply({t,host.context_,value->revision,packet.binding,packet.generation,next});
            return true;
        }
        std::vector<uint32_t> mcuFeedback(){
            std::vector<uint32_t> words;words.reserve(33);
            for(uint8_t i=0;i<9;++i){
                const auto f=mcuTarget(i,Param::fader);
                if(host.mcu_.motorAllowed(i)&&f.channel&&(i!=8||!host.fixedMapped_.count(key(f))))if(auto a=read(f))words.push_back(mcuFaderWord(i,a->value));
                if(i==8)continue;
                if(auto a=read(mcuTarget(i,Param::pan)))words.push_back(mcuRingWord(i,a->value));
                for(auto p:{Param::mute,Param::solo})if(auto a=read(mcuTarget(i,p)))words.push_back(mcuLedWord(i,p,a->value>=.5));
            }
            return words;
        }
        bool trigger(Target t){
            auto* d=host.descriptor(t);
            if(!triggerParam(t.param)||!host.allowed_||!host.loaded_||!d||!d->admitted||host.panicQueued_||(host.showQueued_&&t.param!=Param::panic)||
               engine.dryRoutingLabEpoch()!=host.epoch_||engine.outputArmRevision()!=host.graph_)return false;
            if(t.param==Param::panic){host.actions_.clear();host.panicQueued_=true;host.invalidateFx();}
            else if((host.outputHold_&&t.param!=Param::playerPause&&t.param!=Param::playerStop&&t.param!=Param::streamDisarm&&t.param!=Param::showRecall)||host.actions_.size()>=128)return false;
            if(t.param==Param::showRecall){if(!engine.allOutputsDisarmed())return false;host.showQueued_=true;host.invalidateFx();}
            host.actions_.push_back({t,host.context_,host.epoch_,host.graph_,host.roster_});return true;
        }
        std::optional<MixerScalar> scalar(Target t){
            if(host.panicQueued_||host.showQueued_)return {};
            auto* d=host.descriptor(t);
            if(!host.allowed_||!host.loaded_||!d||!d->admitted)return {};
            const auto actual=host.resolved(t);if(!actual)return {};t=*actual;
            auto s=send(t.param)?engine.nativeMidiSendScalar(typename Engine::MidiChannelId{t.channel},t.edge,t.destination):
                (t.param==Param::fxSlotBypass||t.param==Param::globalFxBypass)?
                engine.nativeMidiFxScalar(typename Engine::MidiChannelId{t.channel},t.param,t.insert):
                engine.nativeMidiScalar(typename Engine::MidiChannelId{t.channel});
            if(!s||s->epoch!=host.epoch_||s->graph!=host.graph_||s->roster!=host.roster_)return {};
            return s;
        }
        std::optional<Accepted> read(Target t){
            if(host.panicQueued_||host.showQueued_)return {};
            if(fxParameter(t.param)){
                auto* d=host.descriptor(t);
                if(!host.allowed_||!host.loaded_||!d||!d->admitted)return {};
                const auto actual=host.resolved(t);if(!actual)return {};
                auto s=engine.nativeMidiFxParameterRead(*actual,host.epoch_,host.graph_,host.roster_);
                if(!s||!std::isfinite(s->value))return {};
                if(d->seen&&d->last!=s->value)++d->revision;
                d->last=s->value;d->seen=true;s->revision=d->revision;return s;
            }
            auto s=scalar(t);if(!s)return {};
            const auto actual=host.resolved(t);if(!actual)return {};
            auto* d=host.descriptor(*actual);if(!d||!d->admitted)return {};
            const auto raw=rawScalar(*s,t.param);
            if(!std::isfinite(raw))return {};
            if(d->seen&&d->last!=raw)++d->revision;
            d->last=raw;d->seen=true;
            return Accepted{normalized(*s,t.param),d->revision};
        }
        std::optional<Accepted> apply(ControlWrite w){
            if(w.context!=host.context_)return {};
            const auto current=read(w.target);
            if(!current||current->revision!=w.expectedRevision)return {};
            if(fxParameter(w.target.param)){
                if(!current->pendingTicket&&std::abs(current->value-w.value)<1e-7)return current;
                const auto generation=host.fxFence_->load(std::memory_order_acquire);
                const auto actual=host.resolved(w.target);if(!actual||!engine.nativeMidiFxParameterWrite(*actual,host.epoch_,host.graph_,host.roster_,w.value,host.fxFence_,generation))return {};
                return read(w.target); // queued ticket plus actual readback, never synthetic acceptance
            }
            const auto s=scalar(w.target);
            const auto actual=host.resolved(w.target);
            if(!s||!actual||!applyScalar(engine,*actual,*s,w.value))return {};
            return read(w.target); // accepted roster readback, not optimistic GUI
        }
    };
public:
    explicit BasicNativeMidiHost(juce::File home):home_(std::move(home)){acks_.reserve(32);actions_.reserve(128);}
    ~BasicNativeMidiHost(){shutdown();}
    void importPortable(const juce::String& uuid,const juce::var& data){
        // Only called after the workspace Open has committed. Disk validation
        // and missing-file seed happen on the existing serialized I/O lane.
        if(!shutdown_&&sessionUuid(uuid)&&data.isObject()){
            requested_=true;seedUuid_=uuid;seed_=data;loadFailed_=false;
        }
    }
    std::vector<PendingAction> takeActions(){if(actions_.empty())return {};auto next=std::move(actions_);actions_.clear();actions_.reserve(128);panicQueued_=false;showQueued_=false;return next;}
    bool actionCurrent(const PendingAction& a){const auto* d=descriptor(a.target);return allowed_&&loaded_&&d&&d->admitted&&a.context==context_&&a.epoch==epoch_&&a.graph==graph_&&a.roster==roster_;}
    bool requested()const noexcept{return requested_;}
    bool active()const noexcept{return requested_&&!shutdown_;}
    bool hasReadyInput()const{
        return active()&&std::any_of(devices_.begin(),devices_.end(),[&](const DeviceRow& d){return acceptedEndpointReady(d);});
    }
    bool hasShowMappings()const noexcept{
        return loaded_&&std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),[](const auto& m){return m.target.param==Param::showRecall;});
    }
    bool takeShowBrowse()noexcept{const auto wanted=showBrowseRequested_;showBrowseRequested_=false;return wanted;}
    void showInventoryResult(bool ok){if(coordinator_.phase()==LearnPhase::idle)note(ok?"Saved Shows refreshed.":"Show list unavailable. Try Shows again.");}
    int cadenceMs()const noexcept{return pump_.active()||storeBusy_||queuedEnable_||!enableRequest_.isEmpty()?10:100;}
    void shutdown(){
        if(shutdown_)return;
        shutdown_=true;
        for(auto& d:devices_)if(d.inbox)d.inbox->closeAdmission();
        // Persistence and endpoint teardown own no ConsoleWindow references.
        invalidateFx();feedback_.shutdown();profileDisk_.shutdown();disk_.shutdown();device_.shutdown();
    }
    // Called from existing accepted console projection only, not MIDI ingress.
    template<class Engine> void observe(const juce::var& snapshot,Engine& engine,const std::vector<ActionOption>& actions={}){
        if(!requested_||!loaded_||loadedUuid_!=wantedUuid_||!allowed_)return;
        const auto g=snapshot.getProperty("graph",{}),dev=snapshot.getProperty("device",{});
        const auto cap=g.getProperty("capabilities",{});
        const auto authority=snapshot.getProperty("mixerSession",{}).getProperty("authority",{}).toString();
        const auto rows=g.getProperty("channels",{});const auto* arr=rows.getArray();
        const auto ep=parseToken(dev.getProperty("epoch",{})),gr=parseToken(g.getProperty("revision",{})),rr=parseToken(g.getProperty("rosterRevision",{}));
        if(!ep||!gr||!rr||!*ep||!*gr||!*rr||!arr||authority!="CHANNEL_ID"||
           !bool(cap.getProperty("callbackOwnsChannelIds",false))){
            if(epoch_||graph_||roster_){bump();epoch_=graph_=roster_=0;}return;
        }
        if(epoch_!=*ep||graph_!=*gr||roster_!=*rr){bump();epoch_=*ep;graph_=*gr;roster_=*rr;}
        // Reconcile the bounded descriptor pool against the actual roster.
        // Deleted, unmapped targets cannot consume capacity forever. Keep
        // IDs for live controls, durable mappings and an in-flight edit.
        std::map<Key,juce::String> liveTargets;
        mainChannel_=0;
        std::vector<uint64_t> orderedInputs;
        std::map<uint64_t,juce::String> names,surfaceChannels;
        const auto supported=cap.getProperty("supportedOps",{});const auto* ops=supported.getArray();
        const auto pfl=snapshot.getProperty("nativePfl",{});
        if(ops)for(const auto& row:*arr){
            const auto id=parseToken(row.getProperty("id",{}));const auto role=row.getProperty("role",{}).toString();
            if(!id||!*id||(role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN"&&role!="MAIN"&&role!="MONITOR"))continue;
            names.emplace(*id,row.getProperty("name",{}).toString());
            // MONITOR has no admitted channel fader/pan owner. Its accepted
            // parallel SEND EdgeIds use the existing native wire authority.
            // Include the destination identity without fabricating controls.
            if(role=="MONITOR")continue;
            const auto channel=typename Engine::MidiChannelId{*id};
            const auto fresh=[&](const auto& s){return s&&s->epoch==epoch_&&s->graph==graph_&&s->roster==roster_;};
            if(role=="MAIN"){
                mainChannel_=*id;
                for(const auto& action:actions){
                    Target t{session_,*id,action.param,0,false,0,0,{},action.id,action.show};
                    if(triggerParam(t.param)&&valid(t))liveTargets.emplace(key(t),juce::String(action.label).substring(0,128));
                }
                const auto global=engine.nativeMidiFxScalar(channel,Param::globalFxBypass,0);
                if(fresh(global)&&global->fxBypassAvailable&&snapshot.getProperty("globalFxBypassed",{}).isBool())
                    liveTargets.emplace(Key{*id,Param::globalFxBypass,0,false,0,0,{},0,{},false,false},"Global FX Power");
            }
            const auto inserts=row.getProperty("inserts",{});
            if(const auto* slots=inserts.getArray())for(const auto& slot:*slots){
                const auto insert=insertToken(slot.getProperty("id",{}));
                if(!insert||!slot.getProperty("bypassed",{}).isBool())continue;
                const auto fx=engine.nativeMidiFxScalar(channel,Param::fxSlotBypass,insert);
                if(fresh(fx)&&fx->fxBypassAvailable)
                    liveTargets.emplace(Key{*id,Param::fxSlotBypass,insert,false,0,0,{},0,{},false,false},
                        (row.getProperty("name",{}).toString()+juce::String::fromUTF8(" \xc2\xb7 ")+slot.getProperty("name",{}).toString()+juce::String::fromUTF8(" \xc2\xb7 Power")).substring(0,128));
            }
            if(browseFx_&&browseFx_->channel==*id){
                for(const auto& option:engine.nativeMidiFxParameterList(channel,browseFx_->insert,epoch_,graph_,roster_)){
                    Target t{session_,*id,option.toggle?Param::fxParameterToggle:Param::fxParameter,browseFx_->insert,false,0,0,option.identity};
                    if(valid(t))liveTargets.emplace(key(t),(row.getProperty("name",{}).toString()+juce::String::fromUTF8(" \xc2\xb7 ")+juce::String(option.label)).substring(0,128));
                }
            }
            const auto live=engine.nativeMidiScalar(channel);
            if(!live||live->epoch!=epoch_||live->graph!=graph_||live->roster!=roster_)continue;
            if(role=="MAIN"){
                if(live->mainHost)for(auto p:{Param::fader,Param::mute})
                    liveTargets.emplace(Key{*id,p,0,false,0,0,{},0,{},false,false},juce::String::fromUTF8("MAIN \xc2\xb7 ")+suffix(p));
                continue;
            }
            if(midiPflEligible(pfl,epoch_,graph_,*id)){
                const auto label=(row.getProperty("name",{}).toString()+juce::String::fromUTF8(" \xc2\xb7 PFL")).substring(0,128);
                liveTargets.emplace(key(Target{session_,*id,Param::pflToggle}),label);
            }
            if(role=="INPUT")orderedInputs.push_back(*id);
            surfaceChannels.emplace(*id,row.getProperty("name",{}).toString().substring(0,128));
            for(auto p:{Param::fader,Param::pan,Param::mute,Param::solo,Param::fxRackBypass,Param::inputTrim,Param::wireSum})if(
                p==Param::fxRackBypass?(live->rackBypassAvailable&&row.getProperty("fxRackBypassed",{}).isBool()):
                ops->contains(juce::var(op(p)))&&
                (p!=Param::inputTrim||live->trimAvailable)&&(p!=Param::wireSum||live->sumAvailable)){
                const auto label=(row.getProperty("name",{}).toString()+juce::String::fromUTF8(" \xc2\xb7 ")+suffix(p)).substring(0,128);
                liveTargets.emplace(Key{*id,p,0,false,0,0,{},0,{},false,false},label);
            }
        }
        // Pin uses exact live insert identity. Deletion never auto-adopts a
        // replacement; an explicitly re-pinned instance must match catalog/ID.
        if(focusedFx_){
            const auto pin=liveTargets.find(key(*focusedFx_));
            if(pin==liveTargets.end()){
                focusedFx_.reset();focusedLabel_.clear();bump();
            }else{
                if(focusedLabel_!=pin->second){focusedLabel_=pin->second;dirty_=true;}
                for(const auto& option:engine.nativeMidiFxParameterList(typename Engine::MidiChannelId{focusedFx_->channel},focusedFx_->insert,epoch_,graph_,roster_)){
                    Target t{session_,1,option.toggle?Param::fxParameterToggle:Param::fxParameter,0,false,0,0,option.identity};
                    t.focused=true;
                    if(valid(t)&&resolved(t))liveTargets.emplace(key(t),(juce::String::fromUTF8("Focus \xc2\xb7 ")+juce::String(option.label)).substring(0,128));
                }
            }
        }
        // Retain durable FX targets even when their browser is closed.
        for(const auto& m:coordinator_.accepted().entries())if(fxParameter(m.target.param)&&!m.target.focused){
            const auto name=names.find(m.target.channel);
            if(name!=names.end()&&engine.nativeMidiFxParameterRead(m.target,epoch_,graph_,roster_)){
                auto* d=descriptor(m.target);
                liveTargets.emplace(key(m.target),d?d->label:(name->second+juce::String::fromUTF8(" \xc2\xb7 ")+juce::String(m.target.fx.parameter.data())).substring(0,128));
            }
        }
        const auto edges=g.getProperty("edges",{});
        if(ops&&edges.isArray())for(const auto& edge:*edges.getArray()){
            if(!edge.getProperty("primaryOutput",{}).isBool()||bool(edge.getProperty("primaryOutput",true)))continue;
            const auto id=parseToken(edge.getProperty("edgeId",{})),from=parseToken(edge.getProperty("from",{})),to=parseToken(edge.getProperty("to",{}));
            if(!id||!*id||!from||!*from||!to||!*to)continue;
            const auto s=engine.nativeMidiSendScalar(typename Engine::MidiChannelId{*from},*id,*to);
            if(!s||!s->sendAvailable||s->epoch!=epoch_||s->graph!=graph_||s->roster!=roster_)continue;
            for(auto p:{Param::sendGain,Param::sendEnabled})if(ops->contains(juce::var(op(p)))){
                const auto label=names.find(*from),destination=names.find(*to);
                if(label==names.end()||destination==names.end())continue;
                liveTargets.emplace(key(Target{session_,*from,p,0,false,*id,*to}),(label->second+juce::String::fromUTF8(" \xe2\x86\x92 ")+destination->second+juce::String::fromUTF8(" \xc2\xb7 ")+suffix(p)).substring(0,128));
            }
        }
        if(surfaceChannels!=surfaceChannels_){surfaceChannels_=std::move(surfaceChannels);dirty_=true;}
        if(selectedChannel_&&!surfaceChannels_.count(selectedChannel_)){selectedChannel_=0;bump();}
        if(orderedInputs!=bankChannels_){
            bankChannels_=std::move(orderedInputs);
            if(bankPage_>=bankCount())bankPage_=bankCount()?bankCount()-1:0;
            if(bankMode_)bump();else dirty_=true;
        }
        if(bankMode_)for(size_t i=1;i<=8;++i)for(auto p:{Param::fader,Param::pan,Param::mute,Param::solo}){
            Target slot{session_,i,p,0,true};const auto actual=resolved(slot);
            if(!actual)continue;
            const auto found=liveTargets.find(key(*actual));if(found==liveTargets.end())continue;
            liveTargets.emplace(key(slot),"Bank "+token(i)+juce::String::fromUTF8(" \xc2\xb7 ")+found->second);
        }
        if(selectedChannel_&&!bankMode_)for(auto p:{Param::fader,Param::pan,Param::mute,Param::solo}){
            Target slot{session_,1,p};slot.selected=true;
            const auto actual=resolved(slot);if(!actual)continue;
            const auto found=liveTargets.find(key(*actual));if(found==liveTargets.end())continue;
            liveTargets.emplace(key(slot),(juce::String::fromUTF8("Selected \xc2\xb7 ")+found->second).substring(0,128));
        }
        std::set<Key> retained;
        const auto retain=[&](const Registry& r){for(const auto& m:r.entries())
            retained.insert(key(m.target));};
        retain(coordinator_.accepted());
        if(auto ticket=coordinator_.ticket())if(const auto* candidate=coordinator_.candidate(*ticket))retain(*candidate);
        if(coordinator_.phase()!=LearnPhase::idle){
            const auto t=coordinator_.learningTarget();retained.insert(key(t));
        }
        for(auto it=targets_.begin();it!=targets_.end();){
            if(!liveTargets.count(it->first)&&!retained.count(it->first)){
                targetIds_.erase(it->second.id);it=targets_.erase(it);dirty_=true;
            }else{
                if(!liveTargets.count(it->first)&&it->second.admitted){it->second.admitted=false;dirty_=true;}
                ++it;
            }
        }
        // Restore mapped descriptors first. Never recycle a descriptor ID.
        for(const auto& k:retained)(void)ensure(target(session_,k),
            juce::String::fromUTF8("Unavailable \xc2\xb7 ")+token(std::get<0>(k))+juce::String::fromUTF8(" \xc2\xb7 ")+suffix(std::get<1>(k)));
        for(const auto& [k,label]:liveTargets)if(auto* d=ensure(target(session_,k),label)){
            if(!d->admitted||d->label!=label)dirty_=true;
            d->admitted=true;d->label=label;
        }
    }
    template<class Engine> void tick(Engine& e,const juce::String& uuid,uint64_t workspace,bool allowed,uint64_t now,bool outputHold=false){
        if(!active())return;
        collectDevices();collectStore();
        if(uuid!=wantedUuid_||workspace!=workspace_||allowed!=allowed_||outputHold!=outputHold_){
            if(uuid!=wantedUuid_||workspace!=workspace_){loadFailed_=false;stopFollow();focusedFx_.reset();focusedLabel_.clear();selectedChannel_=0;}
            wantedUuid_=uuid;workspace_=workspace;allowed_=allowed;outputHold_=outputHold;bump();
        }
        // A pending store completion belongs to the old UUID. Never dispatch
        // from it while a different workspace is active.
        const bool seedWanted=seed_.isObject()&&seedUuid_==wantedUuid_;
        if(seed_.isObject()&&!seedWanted){seed_=juce::var{};seedUuid_.clear();}
        if(loaded_&&(loadedUuid_!=wantedUuid_||seedWanted)&&!storeBusy_&&!coordinator_.ticket()){
            loaded_=false;loadedUuid_.clear();targets_.clear();targetIds_.clear();
            ++session_;bump();loadFailed_=false;message_=juce::String::fromUTF8("Loading MIDI mappings\xe2\x80\xa6");
        }
        if(seedWanted&&!storeBusy_)loadFailed_=false;
        if(!loaded_&&!storeBusy_&&!coordinator_.ticket()&&!loadFailed_&&sessionUuid(wantedUuid_)){
            if(!session_)++session_;
            if(disk_.submit(StoreJob{home_,wantedUuid_,session_,{},Registry{},Identities{},seedWanted?seed_:juce::var{}})){
                if(seedWanted){seed_=juce::var{};seedUuid_.clear();}
                storeBusy_=true;dirty_=true;
            }
        }
        collectProfiles();
        // After touch knowledge is lost, require explicit MCU re-enable.
        if(feedback_.mcu()&&feedback_.ready()&&(!allowed_||!deviceReady(feedback_.input()))) (void)feedback_.disable({});
        // Restore a previously mapped stable Windows interface once, using
        // the exact persisted identity. A missing/ambiguous fallback never
        // opens silently and a driver error never creates a retry storm.
        if(autoReconnect_&&loaded_&&loadedUuid_==wantedUuid_&&!queuedEnable_&&!scanBusy_&&enableRequest_.isEmpty()){
            for(const auto& d:devices_)if(!deviceReady(d.id)&&trusted(d)&&d.info.stable()&&!autoAttempted_.count(d.id)&&
               std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),[&](const Mapping& m){return m.source.binding==d.id;})){
                autoAttempted_.insert(d.id);queuedEnable_=DeviceJob{d.id,++generation_,d.info};break;
            }
        }
        if(!scanBusy_&&queuedEnable_){
            if(submitScan(*queuedEnable_)){queuedEnable_.reset();nextScan_=now+1000;}
        }else if(!scanBusy_&&now>=nextScan_&&submitScan())nextScan_=now+1000;
        if(!seedWanted&&loaded_&&loadedUuid_==wantedUuid_&&allowed_&&epoch_&&graph_&&roster_){
            // Readback is also fenced immediately by the actual producer,
            // not just the 12 Hz UI snapshot. No stale pending input survives.
            if(e.dryRoutingLabEpoch()!=epoch_||e.outputArmRevision()!=graph_){if(feedback_.mcu()&&feedback_.ready())(void)feedback_.disable({});bump();epoch_=graph_=roster_=0;}
            else {
                Port<Engine> port{*this,e};
                const auto before=coordinator_.phase();
                const auto status=coordinator_.statusRevision();
                const auto drain=pump_.drain(context_,now,port,256,std::chrono::microseconds{1000},feedback_.reservedChannel());
                // Mixer scalar readback already has its own publication.
                // MIDI projection changes only on pickup/admission/edit,
                // not on every received fader sample.
                if(status!=coordinator_.statusRevision())dirty_=true;
                if(drain.fenced){invalidateFx();note("MIDI controller disconnected or overloaded. Enable it again.");}
                if(coordinator_.phase()!=before){
                    dirty_=true;
                    if(coordinator_.phase()==LearnPhase::candidate){lastArmMs_=now;note("Already assigned. Replace or cancel.");}
                }
            }
        }else {
            if(feedback_.mcu()&&feedback_.ready())(void)feedback_.disable({});
            if(pump_.discard(now).fenced)note("MIDI controller disconnected or overloaded. Enable it again.");
        }
        if((coordinator_.phase()==LearnPhase::armed||coordinator_.phase()==LearnPhase::candidate)&&
           now>=lastArmMs_&&now-lastArmMs_>30000){
            (void)coordinator_.cancel();note("MIDI Learn timed out. Try again.");
        }
        savePending();
        const auto reservedBefore=feedback_.reservedChannel();const auto mcuBefore=feedback_.mcu();
        feedback_.tick(now,loaded_&&loadedUuid_==wantedUuid_&&allowed_&&epoch_&&graph_&&roster_&&
            coordinator_.phase()==LearnPhase::idle&&deviceReady(feedback_.input()),[&](uint64_t input,uint8_t channel){
            Port<Engine> port{*this,e};
            if(feedback_.mcu())return bankMode_?port.mcuFeedback():std::vector<uint32_t>{};
            std::map<uint16_t,uint32_t> unique;std::set<uint16_t> ambiguous;
            for(const auto& m:coordinator_.accepted().entries())if(m.source.binding==input&&!triggerParam(m.target.param)&&(!surfaceRelative(m.target)||layer(m.target)==activeLayer())&&(binary(m.target.param)||feedback_.mode()==FeedbackMode::cc)){
                const auto value=port.read(m.target);
                const bool bypass=m.target.param==Param::fxRackBypass||m.target.param==Param::fxSlotBypass||m.target.param==Param::globalFxBypass;
                const auto position=value?std::clamp((value->value-m.response.lower())/m.response.span(),0.,1.):0.;
                const auto word=binary(m.target.param)?feedbackWord(m.source,channel,value&&(bypass?value->value<.5:value->value>=.5)):
                    value&&m.source.family==Family::cc&&m.mode!=Mode::cc14?feedbackValueWord(m.source,channel,m.response.inverted?1.-position:position):0;
                if(!word)continue;
                const auto address=static_cast<uint16_t>(word&0xffffu);
                if(!unique.emplace(address,word).second)ambiguous.insert(address);
            }
            std::vector<uint32_t> words;words.reserve(128);
            for(const auto& [address,word]:unique)if(!ambiguous.count(address)&&words.size()<128)words.push_back(word);
            return words;
        });
        if((reservedBefore>=0&&feedback_.reservedChannel()<0)||(mcuBefore&&!feedback_.mcu()))coordinator_.fenceQueued(pump_.watermarks());
        if(auto complete=feedback_.takeCompletion())ack(complete->first,complete->second,feedback_.message());
        dirty_|=feedback_.takeDirty();
    }
    void intent(const juce::var& request,uint64_t now){
        if(shutdown_||!request.isObject()||request.getProperty("schemaVersion",{})!=juce::var(1))return;
        const auto id=request.getProperty("requestId",{});const auto req=id.toString();
        if(!parseToken(id)||req=="0")return;
        const auto action=request.getProperty("action",{}).toString();
        if(action=="list"){
            // WebView navigation/reconnect cannot leave a hidden Learn
            // consuming controller gestures. In-flight durable save owns
            // its completion and is never rolled back by a list request.
            if(requested_&&(coordinator_.phase()==LearnPhase::armed||coordinator_.phase()==LearnPhase::candidate))
                (void)coordinator_.cancel();
            requested_=true;dirty_=true;loadFailed_=false;return;
        }
        if(!active())return;
        // Deliberately separate from the edit ACK lane: rapidly changing
        // mixer selection must fence hardware immediately, not wait for a
        // stale Learn/Save response. Session + explicit follow lease + serial.
        if(action=="selectionChanged"){
            const auto p=request.getProperty("payload",{});
            const auto channel=parseToken(p.getProperty("channel",{})),lease=parseToken(p.getProperty("followToken",{})),serial=parseToken(id);
            if(followSelection_&&loaded_&&loadedUuid_==wantedUuid_&&
               parseToken(request.getProperty("expectedSessionId",{}))==std::optional<uint64_t>{session_}&&
               lease==std::optional<uint64_t>{followToken_}&&serial&&*serial>followSerial_&&channel){
                followSerial_=*serial;
                const auto selected=surfaceChannels_.count(*channel)?*channel:0;
                if(selected!=selectedChannel_){selectedChannel_=selected;bump();note(selected?"Following mixer selection.":"Select exactly one channel.");}
            }
            return;
        }
        auto same=[&](const char* k,uint64_t n){return parseToken(request.getProperty(k,{}))==std::optional<uint64_t>{n};};
        if(!same("expectedSessionId",session_)||!same("expectedContextEpoch",context_)||
           !same("expectedMappingRevision",loaded_?coordinator_.revision():0)){
            ack(req,false,"MIDI state changed. Try again.");dirty_=true;return;
        }
        const auto p=request.getProperty("payload",{});
        bool ok=false;juce::String err="MIDI action unavailable.";
        if(action=="enable"){
            const auto idValue=parseToken(p.getProperty("device",{}));
            if(idValue&&enableRequest_.isEmpty()&&!queuedEnable_){
                auto it=std::find_if(devices_.begin(),devices_.end(),[&](const DeviceRow& d){return d.id==*idValue&&trusted(d);});
                if(it!=devices_.end()&&!deviceReady(it->id)){
                    autoAttempted_.insert(it->id);queuedEnable_=DeviceJob{it->id,++generation_,it->info};enableRequest_=req;return;
                }
            }
        }else if(action=="showBrowse"&&loaded_&&allowed_&&coordinator_.phase()==LearnPhase::idle){
            showBrowseRequested_=true;ok=true;note(juce::String::fromUTF8("Refreshing saved Shows\xe2\x80\xa6"));
        }else if(action=="fxBrowse"&&loaded_&&allowed_&&coordinator_.phase()==LearnPhase::idle){
            if(auto t=parseToken(p.getProperty("target",{})))if(auto* d=descriptor(*t);d&&d->admitted&&d->target.param==Param::fxSlotBypass){
                browseFx_=d->target;ok=true;note("Select an admitted FX parameter.");
            }
        }else if((action=="profileSave"||(action=="profileLoad"&&!feedback_.mcu()))&&loaded_&&allowed_&&loadedUuid_==wantedUuid_&&!profileBusy_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            const auto binding=parseToken(p.getProperty("device",{}));const auto name=p.getProperty("name",{}).toString();
            if(binding&&deviceReady(*binding)&&!mcuInput(*binding)&&ProfileStore::validName(name)){
                std::vector<Mapping> rows;
                if(action=="profileSave")for(const auto& m:coordinator_.accepted().entries())if(surfaceRelative(m.target)&&m.source.binding==*binding)rows.push_back(m);
                if((action=="profileLoad"||!rows.empty())&&profileDisk_.submit(ProfileJob{action=="profileSave"?ProfileJob::Kind::save:ProfileJob::Kind::load,home_,name,std::move(rows)})){
                    profileBusy_=true;profileRequest_=req;profileBinding_=*binding;profileSession_=session_;profileContext_=context_;profileRevision_=coordinator_.revision();dirty_=true;return;
                }
            }
            err="Select an enabled controller and a valid surface profile.";
        }else if(action=="feedback"&&loaded_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            const auto enabled=p.getProperty("enabled",{});
            if(enabled.isBool()&&!bool(enabled)&&feedback_.disable(req)){dirty_=true;return;}
            const auto input=parseToken(p.getProperty("device",{})),output=parseToken(p.getProperty("output",{}));
            const auto channel=p.getProperty("channel",{});
            const auto rawMode=p.getProperty("protocol",{});const auto mode=rawMode.isVoid()?juce::String("leds"):rawMode.toString();
            const bool mcu=mode=="mcu",cc=mode=="cc";
            if(enabled.isBool()&&bool(enabled)&&input&&output&&deviceReady(*input)&&(mcu||cc||mode=="leds")&&
               (mcu?(allowed_&&epoch_&&graph_&&roster_&&bankCount()>0):channel.isInt()&&int(channel)>=0&&int(channel)<16)){
                const auto used=std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),
                    [&](const Mapping& m){return mcu?m.source.binding==*input:m.source.channel==int(channel);});
                if(!used&&feedback_.configure(*input,*output,mcu?-1:int(channel),req,mcu?FeedbackMode::mcu:cc?FeedbackMode::cc:FeedbackMode::leds)){
                    if(mcu){
                        stopFollow();selectedChannel_=0;focusedFx_.reset();focusedLabel_.clear();bankMode_=true;bankPage_=0;bump();
                        for(const auto& f:pump_.watermarks())if(f.binding==*input)mcu_.attach(f.binding,f.generation,f.sequence);
                    }
                    dirty_=true;return;
                }
                err=used?(mcu?"MCU requires a dedicated input with no Learn mappings.":"Feedback channel already has input mappings. Select another."):"MIDI output unavailable.";
            }
        }else if(action=="followSelection"&&!feedback_.mcu()&&loaded_&&allowed_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            const auto enabled=p.getProperty("enabled",{});
            const auto channel=parseToken(p.getProperty("channel",{}));
            if(enabled.isBool()&&channel&&(!*channel||surfaceChannels_.count(*channel))){
                if(bool(enabled)){followSelection_=true;++followToken_;followSerial_=0;bankMode_=false;focusedFx_.reset();focusedLabel_.clear();selectedChannel_=*channel;}
                else stopFollow();
                bump();ok=true;note(followSelection_?"Following mixer selection.":"Channel selection pinned.");
            }
        }else if(action=="focusFx"&&!feedback_.mcu()&&loaded_&&allowed_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            if(auto id=parseToken(p.getProperty("target",{}))){
                if(!*id){focusedFx_.reset();focusedLabel_.clear();bump();ok=true;note("FX focus unlocked.");}
                else if(auto* d=descriptor(*id);d&&d->admitted&&d->target.param==Param::fxSlotBypass){
                    const auto pin=d->target;const auto label=d->label;
                    bankMode_=false;selectedChannel_=0;stopFollow();focusedFx_=pin;focusedLabel_=label;bump();
                    ok=true;note("FX focus pinned. Select a parameter.");
                }
            }
        }else if(action=="selectChannel"&&!feedback_.mcu()&&loaded_&&allowed_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            const auto id=parseToken(p.getProperty("channel",{}));
            if(id&&(!*id||surfaceChannels_.count(*id))){
                if(selectedChannel_!=*id||bankMode_||focusedFx_||followSelection_){selectedChannel_=*id;bankMode_=false;stopFollow();focusedFx_.reset();focusedLabel_.clear();bump();}
                ok=true;note(selectedChannel_?"Selected-channel layer active.":"Fixed controls selected.");
            }
        }else if(action=="bank"&&loaded_&&allowed_&&!storeBusy_&&!coordinator_.ticket()&&coordinator_.phase()==LearnPhase::idle){
            const auto page=p.getProperty("page",{}),enabled=p.getProperty("enabled",{});
            if(page.isInt()&&int(page)>=0&&size_t(int(page))<std::max(size_t{1},bankCount())&&enabled.isBool()&&(!feedback_.mcu()||bool(enabled))){
                bankMode_=bool(enabled);selectedChannel_=0;stopFollow();focusedFx_.reset();focusedLabel_.clear();bankPage_=size_t(int(page));bump();ok=true;note(bankMode_?"Bank selected.":"Fixed controls selected.");
            }
        }else if(action=="cancel"){
            ok=coordinator_.cancel();if(ok)note("Learning cancelled.");
        }else if(loaded_&&loadedUuid_==wantedUuid_&&!storeBusy_&&!coordinator_.ticket()){
            const auto mapping=parseToken(p.getProperty("mapping",{}));
            if(action=="learn"||action=="relearn"){
                Descriptor* d=nullptr;uint64_t replace=0;Mode mode=Mode::pickup;Response response{};
                if(action=="learn"){if(auto t=parseToken(p.getProperty("target",{})))d=descriptor(*t);}
                else if(mapping)for(const auto& m:coordinator_.accepted().entries())if(m.id==*mapping){d=descriptor(m.target);replace=m.id;mode=m.mode;response=m.response;break;}
                const auto rawDevice=p.getProperty("device",{});
                const auto selected=parseToken(rawDevice);
                const bool validSelection=rawDevice.isVoid()?std::any_of(devices_.begin(),devices_.end(),[&](const auto& d){return deviceReady(d.id)&&!mcuInput(d.id);}):(selected&&*selected&&deviceReady(*selected)&&!mcuInput(*selected));
                const auto rawMode=p.getProperty("mode",{});
                const bool validMode=rawMode.isVoid()||(rawMode.isInt()&&int(rawMode)>=0&&int(rawMode)<=int(Mode::cc14));
                if(!rawMode.isVoid()&&validMode)mode=static_cast<Mode>(int(rawMode));
                const auto configured=readResponse(p,response);
                if(configured&&validMode&&validSelection&&allowed_&&d&&d->admitted&&coordinator_.phase()==LearnPhase::idle){
                    ok=coordinator_.arm(d->target,pump_.watermarks(),replace,selected.value_or(0),mode,*configured);
                    if(ok){lastArmMs_=now;note("Move your controller.");}
                }err="Move ended or controller unavailable. Try again.";
            }else if(action=="configure"&&mapping){
                const auto raw=p.getProperty("mode",{});const auto response=readResponse(p);
                if(response&&raw.isInt()&&int(raw)>=0&&int(raw)<=int(Mode::cc14)&&
                   coordinator_.configure(*mapping,coordinator_.revision(),static_cast<Mode>(int(raw)),*response)){
                    coordinator_.fenceQueued(pump_.watermarks());editRequest_=req;savePending();return;
                }
                err="Invalid response or conflicting MIDI assignment.";
            }else if(action=="remove"&&mapping){
                if(coordinator_.remove(*mapping,coordinator_.revision())){editRequest_=req;savePending();return;}
            }else if(action=="replace"){
                const auto* d=descriptor(coordinator_.learningTarget());
                if(allowed_&&d&&d->admitted&&coordinator_.replaceConflict()==LearnCoordinator::Result::pending){
                    editRequest_=req;savePending();return;
                }
            }
        }
        ack(req,ok,ok?message_:err);dirty_=true;
    }
    juce::var projection(){
        if(!dirty_||!active())return {};
        dirty_=false;auto o=object();put(o,"schema","arsonmix.midi-projection.v1");
        put(o,"sequence",token(++sequence_));put(o,"session",token(session_));put(o,"context",token(context_));
        put(o,"revision",token(loaded_?coordinator_.revision():0));put(o,"phase",loaded_?phase(coordinator_.phase()):"idle");
        const auto* t=descriptor(coordinator_.learningTarget());put(o,"target",t?t->label:juce::String{});
        juce::Array<juce::var> outputs;
        for(const auto& output:feedback_.outputs()){auto x=object();put(x,"id",token(output.id));put(x,"label",output.info.name.substring(0,128));outputs.add(x);}
        auto feedback=object();put(feedback,"outputs",juce::var(outputs));put(feedback,"input",token(feedback_.input()));
        put(feedback,"protocol",feedback_.mcu()?"mcu":feedback_.mode()==FeedbackMode::cc?"cc":"leds");put(feedback,"output",token(feedback_.output()));put(feedback,"channel",feedback_.reservedChannel());
        put(feedback,"ready",feedback_.ready());put(feedback,"active",feedback_.active());put(feedback,"message",feedback_.message().substring(0,128));
        put(o,"feedback",feedback);
        juce::Array<juce::var> profiles;for(const auto& name:profileNames_)profiles.add(name);put(o,"profileNames",juce::var(profiles));put(o,"profileBusy",profileBusy_);
        put(o,"followSelection",followSelection_);put(o,"followToken",token(followToken_));put(o,"focusFx",true);put(o,"focusedFxLabel",focusedLabel_);put(o,"showBrowse",true);put(o,"selectedChannel",token(selectedChannel_));
        juce::Array<juce::var> choices;
        for(const auto& [id,label]:surfaceChannels_){auto x=object();put(x,"id",token(id));put(x,"label",label);choices.add(x);}
        put(o,"surfaceChannels",juce::var(choices));put(o,"bankEnabled",bankMode_);put(o,"bankPage",int(bankPage_));put(o,"bankCount",int(bankCount()));
        put(o,"message",(!loaded_&&wantedUuid_.isEmpty()?juce::String("Save your mixer once to enable MIDI mapping."):message_).substring(0,128));
        if(loaded_)for(const auto& m:coordinator_.accepted().entries())
            (void)ensure(m.target,juce::String::fromUTF8("Unavailable \xc2\xb7 ")+token(m.target.channel)+juce::String::fromUTF8(" \xc2\xb7 ")+suffix(m.target.param));
        juce::Array<juce::var> ds,ts,ms;
        for(const auto& d:devices_)if(trusted(d)){
            auto x=object();put(x,"id",token(d.id));put(x,"label",d.info.name.substring(0,128));put(x,"connected",true);put(x,"enabled",acceptedEndpointReady(d));ds.add(x);
        }
        if(loaded_)for(const auto& [id,info]:identities_){
            if(ds.size()>=16)break;
            if(std::none_of(devices_.begin(),devices_.end(),[&](const DeviceRow& d){return d.id==id&&trusted(d);})&&
               std::any_of(coordinator_.accepted().entries().begin(),coordinator_.accepted().entries().end(),[&](const Mapping& m){return m.source.binding==id;})){
                auto x=object();put(x,"id",token(id));put(x,"label",info.name.substring(0,128));
                put(x,"connected",false);put(x,"enabled",false);ds.add(x);
            }
        }
        for(const auto& [key,d]:targets_){
            auto x=object();put(x,"id",token(d.id));put(x,"channelId",token(d.target.channel));put(x,"operation",op(d.target.param));
            if(d.target.banked)put(x,"bankSlot",int(d.target.channel));
            if(d.target.selected)put(x,"selectedScope",true);
            if(d.target.focused)put(x,"focusedScope",true);
            if(d.target.edge){put(x,"edgeId",token(d.target.edge));put(x,"destinationId",token(d.target.destination));}
            if(d.target.actionId)put(x,"actionId",token(d.target.actionId));
            if(d.target.param==Param::showRecall)put(x,"showId",juce::String(d.target.show.data()));
            if(d.target.insert)put(x,"insertId","g5c-"+token(d.target.insert));
            if(fxParameter(d.target.param)){put(x,"paramId",juce::String(d.target.fx.parameter.data()));put(x,"catalogId",juce::String(d.target.fx.catalog.data()));}
            put(x,"label",d.label);put(x,"admitted",loaded_&&allowed_&&d.admitted);ts.add(x);
        }
        if(loaded_&&loadedUuid_==wantedUuid_)for(const auto& m:coordinator_.accepted().entries()){
            auto* d=descriptor(m.target);if(!d)d=ensure(m.target,juce::String::fromUTF8("Unavailable \xc2\xb7 ")+token(m.target.channel)+juce::String::fromUTF8(" \xc2\xb7 ")+suffix(m.target.param));
            if(!d)continue;
            auto x=object();put(x,"id",token(m.id));put(x,"device",token(m.source.binding));put(x,"target",token(d->id));
            const auto identity=identities_.find(m.source.binding);
            if(identity!=identities_.end())put(x,"deviceLabel",identity->second.name.substring(0,128));
            put(x,"label",d->label);put(x,"hardware",(m.source.family==Family::pitchBend?juce::String("Pitch Bend"):juce::String(m.source.family==Family::cc?"CC ":"Note ")+juce::String(int(m.source.number)))+juce::String::fromUTF8(" \xc2\xb7 Ch ")+juce::String(int(m.source.channel)+1));
            put(x,"mode",triggerParam(m.target.param)?"Trigger":binary(m.target.param)?"Toggle":relative(m.mode)?"Relative":"Pickup");
            put(x,"encoderMode",int(m.mode));put(x,"low",m.response.low);put(x,"high",m.response.high);put(x,"inverted",m.response.inverted);
            put(x,"status",!d->admitted?"Target unavailable":!deviceReady(m.source.binding)?"Disconnected":coordinator_.tracking(m.source)?"Active":"Waiting for pickup");ms.add(x);
        }
        put(o,"devices",juce::var(ds));put(o,"targets",juce::var(ts));put(o,"mappings",juce::var(ms));return o;
    }
    std::vector<juce::var> takeAcks(){auto a=std::move(acks_);acks_.clear();acks_.reserve(32);return a;}
};
using NativeMidiHost=BasicNativeMidiHost<>;
} // namespace armix::midi
