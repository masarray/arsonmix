// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>
#include "../native_mixer/NativeAudioPinDraft.h"

namespace armix::remote {
// CONTROL-thread only. All device authority and hardware lifecycle remain in
// NativeDeviceApplyCoordinator. This gateway accepts only host-issued choices;
// it never opens, scans, or writes a device, waits on a driver, or touches PCM.
class NativeRemoteDeviceGateway final {
public:
    using Inventory = std::function<juce::var()>;
    using Build = std::function<juce::var(const juce::var&,const juce::String&,const juce::String&,
        const juce::String&,double,int,const juce::String&)>;
    using Apply = std::function<void(const juce::var&)>;
    using Cancel = std::function<void(const juce::String&)>;
    using LocalOwns = std::function<bool()>;
    enum class Result { unknown,pending,acceptedLive,acceptedMuted,rejected,restoredLive,
        restoredMuted,needsRemap,recoveryRequired,deviceReadyMixerPending,superseded,outcomeUnknown };
    enum class ChoiceKind : std::uint8_t { endpoint,format,pins };
    struct Choice {
        std::uint64_t backend{},capture{},playback{};
        ChoiceKind kind=ChoiceKind::endpoint;
        std::uint64_t rateToken{},bufferToken{},inputMask{},outputMask{};
    };
    struct Receipt {
        Result result=Result::unknown;
        bool activeOpen=false, authorized=false, mixerBound=false, outputMuted=true, stale=true;
        double rate=0; int buffer=0;
    };
    explicit NativeRemoteDeviceGateway(Inventory read={},Build build={},Apply apply={},Cancel cancel={},LocalOwns local={})
      : read_(std::move(read)),build_(std::move(build)),apply_(std::move(apply)),cancel_(std::move(cancel)),local_(std::move(local)) {}
    static const char* name(Result r) noexcept {
        switch(r){case Result::pending:return "PENDING";case Result::acceptedLive:return "ACCEPTED_LIVE";
        case Result::acceptedMuted:return "ACCEPTED_MUTED";case Result::rejected:return "REJECTED";
        case Result::restoredLive:return "RESTORED_LIVE";case Result::restoredMuted:return "RESTORED_MUTED";
        case Result::needsRemap:return "NEEDS_REMAP";case Result::recoveryRequired:return "RECOVERY_REQUIRED";
        case Result::deviceReadyMixerPending:return "DEVICE_READY_MIXER_PENDING";
        case Result::superseded:return "SUPERSEDED";case Result::outcomeUnknown:return "OUTCOME_UNKNOWN";
        default:return "UNKNOWN";}
    }
    bool busy()const noexcept{return receipt_.result==Result::pending;}
    std::uint64_t revision()const noexcept{return revision_;}
    bool ownsRequest(const juce::String& id)const{return busy()&&!id.isEmpty()&&id==requestId_;}
    Receipt result(std::uint64_t ticket)const noexcept{return ticket&&ticket==ticket_?receipt_:Receipt{};}
    // Revoke a not-yet-dispatched intent, or cancel only an already queued
    // native request if the injected owner still has that exact request ID.
    // An actual driver operation already running is never rolled back here.
    void reset(){
        abandon(Result::superseded);ticket_=0;receipt_={};signature_.clear();choices_.clear();
    }
    void localChanged(){
        abandon(Result::superseded);signature_.clear();choices_.clear();
    }
    juce::var state(std::uint64_t workspace,bool granted) {
        if(!granted||!read_)return {};
        const auto inventory=read_();
        refresh(workspace,inventory);
        const auto active=inventory.getProperty("active",{});
        juce::var packet(new juce::DynamicObject());
        auto& d=*packet.getDynamicObject();
        d.setProperty("schema","arsonlink.io.v1");d.setProperty("revision",decimal(revision_));
        d.setProperty("canSelect",ready(inventory)&&!choices_.empty()&&!busy()&&!locallyOwned()&&build_&&apply_);
        d.setProperty("truncated",truncated_);d.setProperty("driverReadbackStale",!ready(inventory));
        d.setProperty("backend",label(active.getProperty("backend",{})));
        d.setProperty("capture",label(active.getProperty("captureDevice",{})));
        d.setProperty("playback",label(active.getProperty("playbackDevice",{})));
        d.setProperty("open",active.getProperty("open",{})==juce::var(true));
        d.setProperty("authorized",ready(inventory)&&active.getProperty("authorized",{})==juce::var(true));
        d.setProperty("outputMuted",active.getProperty("outputMuted",{})!=juce::var(false));
        d.setProperty("rate",number(active.getProperty("rate",{}),0,384000));
        d.setProperty("buffer",number(active.getProperty("buffer",{}),0,8192));
        juce::Array<juce::var> rows;
        for(const auto& b:choices_){
            juce::var r(new juce::DynamicObject());auto& o=*r.getDynamicObject();
            o.setProperty("token",decimal(b.token));o.setProperty("name",label(b.name));
            o.setProperty("separate",b.separate);
            o.setProperty("active",active.getProperty("backend",{})==juce::var(b.name));
            juce::Array<juce::var> ins,outs;
            for(const auto& e:b.capture)ins.add(endpoint(e,active.getProperty("backend",{})==juce::var(b.name)&&active.getProperty("captureDevice",{})==juce::var(e.name)));
            for(const auto& e:b.playback)outs.add(endpoint(e,active.getProperty("backend",{})==juce::var(b.name)&&active.getProperty("playbackDevice",{})==juce::var(e.name)));
            o.setProperty("capture",juce::var(ins));o.setProperty("playback",juce::var(outs));rows.add(r);
        }
        d.setProperty("choices",juce::var(rows));
        // Capabilities belong to the currently opened, verified driver only.
        // New endpoint selection still negotiates driver defaults first.
        if(const auto draft=armix::native_mixer::AudioPinDraft::read(inventory)){
            juce::var hardware(new juce::DynamicObject());auto& h=*hardware.getDynamicObject();
            const auto allowed=ready(inventory)&&!busy()&&!locallyOwned()&&build_&&apply_;
            h.setProperty("canFormat",allowed);h.setProperty("canPins",allowed&&active.getProperty("authorized",{})==juce::var(true));
            h.setProperty("rates",formatList(active.getProperty("rates",{}),8000,384000,false));
            h.setProperty("buffers",formatList(active.getProperty("buffers",{}),16,8192,true));
            for(std::size_t side=0;side<2;++side){
                juce::Array<juce::var> names;
                for(const auto& n:draft->names[side])names.add(label(n));
                h.setProperty(side?"outputNames":"inputNames",juce::var(names));
                h.setProperty(side?"enabledOutputs":"enabledInputs",armix::native_mixer::AudioPinDraft::pins(draft->installed[side]));
            }
            d.setProperty("hardware",hardware);
        }
        return packet;
    }
    bool begin(std::uint64_t ticket,std::uint64_t workspace,std::uint64_t rev,
               Choice choice,bool granted,double now){
        if(!ticket||!granted||!read_||!build_||!apply_||busy()||locallyOwned())return false;
        // Never authorize stale selection merely because its index still fits.
        const auto inventory=read_();
        refresh(workspace,inventory);
        if(!ready(inventory)||rev==0||rev!=revision_)return false;
        auto selected=resolve(choice);
        if(!selected)return false;
        const auto active=inventory.getProperty("active",{});
        const bool same=active.getProperty("open",{})==juce::var(true)&&
           active.getProperty("backend",{})==juce::var(selected->backend)&&
           active.getProperty("captureDevice",{})==juce::var(selected->capture)&&
           active.getProperty("playbackDevice",{})==juce::var(selected->playback);
        // Endpoint, format and pin-mask transactions are intentionally
        // distinct. A different device has not yet advertised capabilities.
        if(choice.kind==ChoiceKind::endpoint){
            if(same||choice.rateToken||choice.bufferToken||choice.inputMask||choice.outputMask)return false;
        }else if(!same||!advancedRequest(inventory,choice,*selected,"arsonlink-validate").isObject())return false;
        if(serial_==std::numeric_limits<std::uint64_t>::max())return false;
        requestId_="arsonlink-io-"+decimal(++serial_);
        ticket_=ticket;workspace_=workspace;pendingRevision_=rev;pendingChoice_=choice;pendingSelected_=*selected;
        started_=now;dispatched_=false;receipt_={};receipt_.result=Result::pending;
        return true; // caller sends PENDING before the next CONTROL service
    }
    // The host must invoke service after delivering PENDING and only from its
    // CONTROL owner. No remote transport worker or audio callback may invoke it.
    void service(std::uint64_t workspace,bool granted,double now){
        if(!busy())return;
        if(!granted||workspace!=workspace_||locallyOwned()){
            abandon(Result::superseded);return;
        }
        // Native queue waits at most 24s; never forge success if ACK is absent.
        if(now-started_>30000.){
            abandon(Result::outcomeUnknown);return;
        }
        if(dispatched_)return;
        const auto inventory=read_();
        refresh(workspace,inventory);
        auto selected=resolve(pendingChoice_);
        if(!ready(inventory)||pendingRevision_!=revision_||!selected){
            abandon(Result::rejected);return;
        }
        auto request=choiceRequest(inventory,pendingChoice_,*selected,requestId_);
        if(!request.isObject()||request.getProperty("action",{})!=juce::var(pendingChoice_.kind==ChoiceKind::pins?"nativeAudioPinsApply":"audioDeviceApply")||
           request.getProperty("requestId",{})!=juce::var(requestId_)||
           request.getProperty("expectedDeviceGeneration",{})!=inventory.getProperty("active",{}).getProperty("deviceGeneration",{})){
            abandon(Result::rejected);return;
        }
        const auto cfg=request.getProperty("config",{});
        pendingRate_=double(cfg.getProperty("sampleRate",{}));pendingBuffer_=int(cfg.getProperty("bufferSize",{}));
        if(pendingChoice_.kind!=ChoiceKind::endpoint){
            const auto inputs=maskFrom(cfg.getProperty("enabledInputs",{})),outputs=maskFrom(cfg.getProperty("enabledOutputs",{}));
            if(!inputs||!outputs){abandon(Result::rejected);return;}
            pendingInputMask_=*inputs;pendingOutputMask_=*outputs;
        }
        dispatched_=true; // nested JUCE dispatch must not re-enter this request
        apply_(request);
    }
    bool acceptAck(const juce::var& ack){
        if(!busy()||!dispatched_||ack.getProperty("requestId",{})!=juce::var(requestId_))return false;
        const auto state=ack.getProperty("state",{}).toString();
        const auto ok=ack.getProperty("ok",{});
        if(!ok.isBool())return false;
        const auto active=ack.getProperty("active",{});
        Receipt r;
        r.activeOpen=active.getProperty("open",{})==juce::var(true);
        r.stale=active.getProperty("driverReadbackStale",{})!=juce::var(false);
        r.authorized=!r.stale&&active.getProperty("authorized",{})==juce::var(true);
        r.mixerBound=ack.getProperty("mixerBound",{})==juce::var(true);
        r.outputMuted=ack.getProperty("outputMuted",{})!=juce::var(false);
        r.rate=number(active.getProperty("rate",{}),0,384000);
        r.buffer=int(number(active.getProperty("buffer",{}),0,8192));
        const bool exact=active.getProperty("backend",{})==juce::var(pendingSelected_.backend)&&
            active.getProperty("captureDevice",{})==juce::var(pendingSelected_.capture)&&
            active.getProperty("playbackDevice",{})==juce::var(pendingSelected_.playback);
        const bool formatExact=pendingChoice_.kind==ChoiceKind::endpoint||
            (r.rate==pendingRate_&&r.buffer==pendingBuffer_);
        const bool masksExact=pendingChoice_.kind==ChoiceKind::endpoint||matchesMasks(active,pendingInputMask_,pendingOutputMask_);
        if(ok==juce::var(true)){
            // Native acceptance is not proof of a physically audible speaker.
            // Only fresh actual state can qualify a live bound, unmuted route.
            if(exact&&formatExact&&masksExact&&state=="ACCEPTED_LIVE"&&r.activeOpen&&r.authorized&&r.mixerBound&&!r.outputMuted)
                r.result=Result::acceptedLive;
            else if(exact&&formatExact&&masksExact&&state=="ACCEPTED_MUTED"&&r.activeOpen&&!r.stale&&r.outputMuted)
                r.result=Result::acceptedMuted;
            else r.result=Result::outcomeUnknown;
        }else if(state=="RESTORED_LIVE")r.result=Result::restoredLive;
        else if(state=="RESTORED_MUTED")r.result=Result::restoredMuted;
        else if(state=="NEEDS_REMAP")r.result=Result::needsRemap;
        else if(state=="RECOVERY_REQUIRED")r.result=Result::recoveryRequired;
        else if(state=="DEVICE_READY_MIXER_PENDING")r.result=Result::deviceReadyMixerPending;
        else if(state=="SUPERSEDED")r.result=Result::superseded;
        else if(state=="REJECTED")r.result=Result::rejected;
        else r.result=Result::outcomeUnknown;
        receipt_=r;signature_.clear();choices_.clear();return true;
    }
private:
    struct Endpoint {std::uint64_t token;juce::String name;};
    struct Backend {std::uint64_t token;juce::String name;bool separate;std::vector<Endpoint> capture,playback;};
    struct Selected {juce::String backend,capture,playback;};
    static constexpr std::size_t maxBackends=8,maxEndpoints=48,maxInventoryBackends=64,maxInventoryEndpoints=256;
    static juce::String decimal(std::uint64_t x){return juce::String(std::to_string(x));}
    static juce::String label(const juce::var& x){return x.toString().replaceCharacters("\r\n\t","   ").substring(0,48);}
    static double number(const juce::var& v,double minimum,double maximum){
        const double n=double(v);
        return (v.isInt()||v.isInt64()||v.isDouble())&&std::isfinite(n)&&n>=minimum&&n<=maximum?n:0.;
    }
    static bool ready(const juce::var& inv){
        const auto active=inv.getProperty("active",{}),gen=active.getProperty("deviceGeneration",{});
        const double g=double(gen);
        return inv.getProperty("driverReadbackStale",{})==juce::var(false)&&
            active.getProperty("driverReadbackStale",{})==juce::var(false)&&
            (gen.isInt()||gen.isInt64()||gen.isDouble())&&std::isfinite(g)&&g>=0&&std::floor(g)==g;
    }
    static juce::var formatList(const juce::var& values,double minimum,double maximum,bool integral){
        juce::Array<juce::var> result;
        if(values.isArray())for(const auto& v:*values.getArray()){
            const auto n=number(v,minimum,maximum);
            if(n>0&&(!integral||std::floor(n)==n)&&!result.contains(juce::var(n))&&result.size()<64)result.add(n);
        }
        return juce::var(result);
    }
    static std::optional<std::uint64_t> maskFrom(const juce::var& values){
        const auto mask=armix::native_mixer::AudioPinDraft::parseMask(values,64);
        return mask?std::optional<std::uint64_t>(mask->to_ullong()):std::nullopt;
    }
    static bool matchesMasks(const juce::var& a,std::uint64_t in,std::uint64_t out){
        return maskFrom(a.getProperty("enabledInputs",{}))==std::optional<std::uint64_t>(in)&&
               maskFrom(a.getProperty("enabledOutputs",{}))==std::optional<std::uint64_t>(out);
    }
    juce::var advancedRequest(const juce::var& inventory,Choice choice,const Selected& selected,const juce::String& id){
        using Draft=armix::native_mixer::AudioPinDraft;
        auto draft=Draft::read(inventory);if(!draft)return {};
        const auto& a=draft->opened;
        if(a.getProperty("backend",{})!=juce::var(selected.backend)||
           a.getProperty("captureDevice",{})!=juce::var(selected.capture)||
           a.getProperty("playbackDevice",{})!=juce::var(selected.playback))return {};
        if(choice.kind==ChoiceKind::pins){
            if(choice.rateToken||choice.bufferToken||a.getProperty("authorized",{})!=juce::var(true))return {};
            draft->staged={Draft::Mask(choice.inputMask),Draft::Mask(choice.outputMask)};
            for(std::size_t side=0;side<2;++side)for(int i=draft->names[side].size();i<64;++i)
                if(draft->staged[side].test(std::size_t(i)))return {};
            return draft->request(id); // canonical same-format pin owner
        }
        if(choice.kind!=ChoiceKind::format||choice.inputMask||choice.outputMask)return {};
        const auto rates=formatList(a.getProperty("rates",{}),8000,384000,false),buffers=formatList(a.getProperty("buffers",{}),16,8192,true);
        if((choice.rateToken&&choice.rateToken>std::uint64_t(rates.size()))||
           (choice.bufferToken&&choice.bufferToken>std::uint64_t(buffers.size())))return {};
        const auto rate=choice.rateToken?double(rates[int(choice.rateToken-1)]):double(a.getProperty("rate",{}));
        const auto buffer=choice.bufferToken?int(double(buffers[int(choice.bufferToken-1)])):int(a.getProperty("buffer",{}));
        if(rate==double(a.getProperty("rate",{}))&&buffer==int(a.getProperty("buffer",{})))return {};
        auto request=build_(inventory,selected.backend,selected.capture,selected.playback,rate,buffer,id);
        auto config=request.getProperty("config",{});auto* cfg=config.getDynamicObject();if(!cfg)return {};
        // Format-only apply must not reset the operator's existing pin mask.
        cfg->setProperty("enableAllDevicePins",false);cfg->removeProperty("useStereoPlayback");
        cfg->setProperty("enabledInputs",Draft::pins(draft->installed[0]));
        cfg->setProperty("enabledOutputs",Draft::pins(draft->installed[1]));
        return request;
    }
    juce::var choiceRequest(const juce::var& inventory,Choice choice,const Selected& selected,const juce::String& id){
        if(choice.kind==ChoiceKind::endpoint)return build_(inventory,selected.backend,selected.capture,selected.playback,0.,0,id);
        return advancedRequest(inventory,choice,selected,id);
    }
    bool locallyOwned()const{return local_&&local_();}
    static juce::var endpoint(const Endpoint& e,bool active){
        juce::var p(new juce::DynamicObject());p.getDynamicObject()->setProperty("token",decimal(e.token));
        p.getDynamicObject()->setProperty("name",label(e.name));p.getDynamicObject()->setProperty("active",active);return p;
    }
    static bool rawName(const juce::var& v,int length){
        return v.isString()&&v.toString().isNotEmpty()&&v.toString().length()<=length;
    }
    void refresh(std::uint64_t workspace,const juce::var& inv){
        const auto active=inv.getProperty("active",{}),types=inv.getProperty("types",{});
        juce::Array<juce::var> sig{juce::var(decimal(workspace)),types,active.getProperty("deviceGeneration",{}),
            active.getProperty("backend",{}),active.getProperty("captureDevice",{}),active.getProperty("playbackDevice",{}),
            active.getProperty("open",{}),active.getProperty("rate",{}),active.getProperty("buffer",{}),
            active.getProperty("rates",{}),active.getProperty("buffers",{}),active.getProperty("inputNames",{}),
            active.getProperty("outputNames",{}),active.getProperty("enabledInputs",{}),active.getProperty("enabledOutputs",{}),
            active.getProperty("authorized",{}),juce::var(ready(inv))};
        auto next=juce::JSON::toString(juce::var(sig),true);
        if(next==signature_)return;
        signature_=std::move(next);choices_.clear();truncated_=false;
        if(revision_==std::numeric_limits<std::uint64_t>::max()){signature_.clear();return;}
        ++revision_;
        if(!ready(inv)||!types.isArray())return;
        const auto& list=*types.getArray();if(std::size_t(list.size())>maxInventoryBackends){truncated_=true;return;}std::size_t count=0;std::uint64_t token=0;
        for(const auto& row:list){
            const auto raw=row.getProperty("name",{}),separate=row.getProperty("separate",{});
            if(!rawName(raw,160)||!separate.isBool())continue;
            if(std::count_if(list.begin(),list.end(),[&](const auto& r){return r.getProperty("name",{})==raw;})!=1)continue;
            if(choices_.size()>=maxBackends){truncated_=true;break;}
            Backend b{++token,raw.toString(),bool(separate),{},{}};
            const auto collect=[&](const juce::var& values,std::vector<Endpoint>& output){
                if(!values.isArray())return;
                const auto& arr=*values.getArray();
                if(std::size_t(arr.size())>maxInventoryEndpoints){truncated_=true;return;}
                for(const auto& v:arr){
                    if(!rawName(v,250)||std::count(arr.begin(),arr.end(),v)!=1)continue;
                    if(count>=maxEndpoints){truncated_=true;break;}
                    output.push_back({++token,v.toString()});++count;
                }
            };
            // Output choices are always considered first.
            collect(row.getProperty("outputs",{}),b.playback);
            collect(row.getProperty("inputs",{}),b.capture);
            if(!b.playback.empty()&&(b.separate||!b.capture.empty()))choices_.push_back(std::move(b));
        }
    }
    std::optional<Selected> resolve(Choice c)const{
        const auto b=std::find_if(choices_.begin(),choices_.end(),[&](const auto& r){return r.token==c.backend;});
        if(b==choices_.end()||!c.playback)return {};
        const auto out=std::find_if(b->playback.begin(),b->playback.end(),[&](const auto& e){return e.token==c.playback;});
        if(out==b->playback.end())return {};
        juce::String capture;
        if(c.capture){
            const auto in=std::find_if(b->capture.begin(),b->capture.end(),[&](const auto& e){return e.token==c.capture;});
            if(in==b->capture.end())return {};
            capture=in->name;
        }
        if(!b->separate&&capture!=out->name)return {};
        return Selected{b->name,capture,out->name};
    }
    void abandon(Result why){
        if(!busy())return;
        receipt_={};receipt_.result=why;
        if(dispatched_&&cancel_)cancel_(requestId_);
    }
    Inventory read_;Build build_;Apply apply_;Cancel cancel_;LocalOwns local_;
    std::uint64_t serial_=0,ticket_=0,workspace_=0,revision_=0,pendingRevision_=0;
    Choice pendingChoice_{};Selected pendingSelected_{};double started_=0;bool dispatched_=false,truncated_=false;
    double pendingRate_=0.;int pendingBuffer_=0;std::uint64_t pendingInputMask_=0,pendingOutputMask_=0;
    Receipt receipt_;juce::String signature_,requestId_;std::vector<Backend> choices_;
};
} // namespace armix::remote
