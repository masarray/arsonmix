// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerSessionDocument.h"
#include "VstBusLayout.h"
#include "Vst3DescriptionCache.h"
#include "RuntimeVendorCrashJournal.h"
#include "NativeBuiltInFx.h"
#include "RuntimeVst3GraphProcessor.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <atomic>
#include <algorithm>
#include <unordered_map>
#include <string>
#include <vector>

// Prepare ALL owned VST3 processors on CONTROL before the one ChannelId PCM
// publisher commit. Never re-use a previous device epoch's processor.
namespace armix::session {
class NativeMixerSessionFxRestore final {
public:
    using Bank=armix::mixer::DynamicChannelFxLeaseBank;
    using Lease=armix::mixer::LiveChannelFxGraph::InstanceLease;
    // A preprepared external owner is consumed only by the existing bank
    // factory. Built-ins and ordinary legacy callers retain their paths.
    using ExternalFactory=std::function<juce::String(const StoredInsert&,
        const armix::shows::BinaryState&,std::unique_ptr<juce::AudioProcessor>&)>;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
    class IsolatedBatch final {
    public:
        // Existing mixer-session IO thread only. No main-process vendor
        // instantiation, no callback and no additional host thread.
        juce::String stage(const MixerSessionDocument& doc,
                const std::vector<armix::shows::BinaryState>& states,
                const juce::File& executable,double rate,int frames,
                const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{}) {
            if(!entries_.empty())return "Runtime restore batch already used";
            rate_=rate;frames_=frames;executable_=executable;
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
            std::unordered_map<std::string,const armix::shows::BinaryState*> byHash;
            for(const auto& state:states)
                if(!byHash.emplace(state.sha256.toStdString(),&state).second)
                    return "Duplicate mixer vendor-state blob identity";
            for(const auto& insert:doc.inserts){
                if(armix::builtin_fx::findNativeBuiltInFx(insert.catalogId))continue;
                if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
                const auto found=byHash.find(insert.sha256.toStdString());
                if(found==byHash.end()||found->second->bytes.isEmpty()||
                   found->second->bytes.getSize()>armix::storage::NativePresetArchive::maxStateBytes||
                   juce::SHA256(found->second->bytes).toHexString()!=insert.sha256)
                    return "Missing or corrupt isolated VST3 state: "+insert.catalogId;
                const auto desc=cache.find(insert.path,insert.uid,insert.name);
                if(!desc)return "Isolated VST3 scan cache required: "+insert.catalogId;
                if(insert.instanceId.isEmpty()||entries_.count(insert.instanceId.toStdString()))
                    return "Duplicate or missing isolated VST3 instance identity";
                auto worker=std::make_unique<armix::vst::RuntimeVst3Process>();
                if(!worker->start(executable,*desc,rate,frames,found->second->bytes))
                    return "Isolated VST3 worker launch failed: "+insert.catalogId;
                while(!worker->serviceStartup()){
                    if(worker->startupFailed()||std::chrono::steady_clock::now()>=deadline)
                        return "Isolated VST3 restore failed or timed out: "+insert.catalogId;
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
                entries_.emplace(insert.instanceId.toStdString(),Entry{insert,*desc,std::move(worker)});
            }
            return {};
        }
        // CONTROL only after IO completion. Consume one exact stable owner.
        juce::String take(const StoredInsert& insert,const armix::shows::BinaryState& state,
                std::unique_ptr<juce::AudioProcessor>& out) {
            const auto found=entries_.find(insert.instanceId.toStdString());
            if(found==entries_.end())return "Isolated VST3 prepared owner missing";
            auto& e=found->second;
            if(e.insert.channel!=insert.channel||e.insert.slot!=insert.slot||
               e.insert.catalogId!=insert.catalogId||e.insert.path!=insert.path||
               e.insert.uid!=insert.uid||e.insert.name!=insert.name||
               e.insert.sha256!=insert.sha256||state.sha256!=insert.sha256)
                return "Isolated VST3 prepared identity changed";
            using Proxy=armix::vst::RuntimeVst3GraphProcessor;
            auto proxy=Proxy::create(executable_,e.description,rate_,frames_,state.bytes,
                std::move(e.worker),Proxy::Host::Fallback::silence);
            if(!proxy)return "Isolated VST3 prepared worker no longer ready";
            entries_.erase(found);
            out=std::move(proxy);return {};
        }
    private:
        struct Entry {
            StoredInsert insert;
            juce::PluginDescription description;
            std::unique_ptr<armix::vst::RuntimeVst3Process> worker;
        };
        std::unordered_map<std::string,Entry> entries_;
        juce::File executable_;
        double rate_=0.;
        int frames_=0;
    };
#endif
    // One factory for persisted inserts and hardware-independent editor instances.
    static juce::String prepareProcessor(const StoredInsert& insert,
            const armix::shows::BinaryState* state,
            juce::AudioPluginFormatManager& formats,double sampleRate,int frames,
            std::unique_ptr<juce::AudioProcessor>& out) {
        if(const auto* builtIn=armix::builtin_fx::findNativeBuiltInFx(insert.catalogId)) {
            auto processor=builtIn->prepare(sampleRate,frames,
                state?state->bytes.getData():nullptr,
                state?static_cast<int>(state->bytes.getSize()):0);
            // An explicitly supplied empty blob was rejected before the
            // registry was introduced, even though its data pointer is null.
            if(!processor || (state && state->bytes.isEmpty()))return builtIn->restoreRejected;
            out=std::move(processor);
            return {};
        }
        auto* format=formats.getFormat(0);
        if(!format || !format->fileMightContainThisPluginType(insert.path))
            return "Saved VST3 unavailable: "+insert.catalogId;
        armix::startup::RuntimeVendorCrashJournal::Operation vendorGuard(
            armix::startup::RuntimeVendorCrashJournal::process(),insert.path,"SESSION_OR_EDITOR_PREPARE");
        if(!vendorGuard)return "VST3 recovery journal unavailable or vendor operation busy";
        const auto chosen=armix::vst::DescriptionCache::resolve(*format,insert.path,insert.uid,insert.name);
        if(!chosen)return "Saved VST3 identity not found: "+insert.catalogId;
        juce::String pluginError;
        auto processor=formats.createPluginInstance(*chosen,sampleRate,frames,pluginError);
        if(!processor)return "VST3 instance unavailable: "+pluginError;
        const auto layout=armix::vst::prepareStereoEffectLayout(*processor);
        if(layout.isNotEmpty())return "Saved VST3 stereo layout rejected: "+layout;
        processor->prepareToPlay(sampleRate,frames);
        if(state)processor->setStateInformation(state->bytes.getData(),
            static_cast<int>(state->bytes.getSize()));
        out=std::move(processor);
        return {};
    }
    static juce::String prepare(const MixerSessionDocument& doc,
             const std::vector<armix::shows::BinaryState>& states,
             juce::AudioPluginFormatManager& formats,double sampleRate,
             int frames,std::uint64_t epoch,std::uint64_t pcmRevision,
             std::shared_ptr<Bank>& result,const ExternalFactory* external=nullptr) {
        if(!(sampleRate>=8000.&&sampleRate<=384000.)||frames<32||
           frames>armix::mixer::PreparedMixerBlock::hardFrameLimit||
           epoch==0||pcmRevision==0)
            return "Invalid driver/epoch for VST3 restoration";
        std::vector<Bank::Assignment> assignments;
        assignments.reserve(doc.roster.size());
        // Index ONCE. A large dynamic mixer must not rescan every channel
        // against all VST3 inserts and binary states at every restart.
        // Manifest validity is established by Codec; preserve slot order.
        std::unordered_map<std::uint64_t,std::vector<const StoredInsert*>> byChannel;
        std::unordered_map<std::string,const armix::shows::BinaryState*> byHash;
        byChannel.reserve(doc.roster.size());
        byHash.reserve(states.size());
        for(const auto& insert:doc.inserts)
            byChannel[insert.channel.value].push_back(&insert);
        for(const auto& state:states)
            if(!byHash.emplace(state.sha256.toStdString(),&state).second)
                return "Duplicate mixer vendor-state blob identity";
        try {
            for(const auto& ch:doc.roster.channels()) {
                Bank::Assignment lane;
                lane.id=ch.id;lane.format=ch.format;
                if(std::find(doc.rackBypassed.begin(),doc.rackBypassed.end(),ch.id)
                   !=doc.rackBypassed.end())
                    lane.rackBypassed=std::make_shared<std::atomic<bool>>(true);
                const auto laneIt=byChannel.find(ch.id.value);
                if(laneIt!=byChannel.end())
                for(const StoredInsert* stored:laneIt->second) {
                    const auto& insert=*stored;
                    if(insert.slot!=lane.inserts.size())
                        return "Saved FX slots are not contiguous";
                    const auto found=byHash.find(insert.sha256.toStdString());
                    if(found==byHash.end())
                        return "Missing saved VST3 state";
                    const auto& state=*found->second;
                    if(state.bytes.getSize()>8U*1024U*1024U||
                       juce::SHA256(state.bytes).toHexString()!=insert.sha256)
                        return "Missing or corrupt saved VST3 state";
                    std::unique_ptr<juce::AudioProcessor> processor;
                    const auto error=external&&!armix::builtin_fx::findNativeBuiltInFx(insert.catalogId)?
                        (*external)(insert,state,processor):
                        prepareProcessor(insert,&state,formats,sampleRate,frames,processor);
                    if(error.isNotEmpty())return error;
                    if(!processor)return "Saved FX prepared owner unavailable";
                    if(auto* native=dynamic_cast<armix::mixer::RealtimeNativeFxControl*>(processor.get());
                       native&&native->bypassToSilence()&&ch.role!=armix::mixer::ChannelRole::fxReturn)
                        return "Saved wet-only processor requires FX Return channel";
                    const int latency=processor->getLatencySamples();
                    if(latency<0||
                       latency>armix::dsp::StereoLatencyDelay::maximumSamples)
                        return "Saved FX latency exceeds graph PDC budget";
                    // The durable .smix catalog ID and plugin state are unchanged.
                    // Old sessions may still contain the historic visible label;
                    // show the current built-in product name after each restore.
                    // Do not canonicalize external VST3 names or other inserts.
                    const juce::String displayName=insert.catalogId==
                        armix::builtin_fx::ChannelHarmonyProcessor::catalogIdentity
                            ? processor->getName() : insert.name;
                    auto owner=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                        std::move(processor),insert.catalogId,displayName,
                        armix::mixer::PreparedMixerBlock::hardFrameLimit,
                        insert.instanceId);
                    owner->bypassRequested.store(insert.bypass,std::memory_order_release);
                    lane.inserts.push_back(std::move(owner));
                }
                assignments.push_back(std::move(lane));
            }
            Bank prepared;
            const auto fault=Bank::prepare(epoch,pcmRevision,assignments,prepared);
            if(fault!=Bank::Fault::none)
                return "Saved native FX lease rejected: "+
                     juce::String(static_cast<int>(fault));
            result=std::make_shared<Bank>(std::move(prepared));
            return {};
        }catch(const std::exception& ex) {
            return "VST3 restore rejected: "+juce::String(ex.what());
        }catch(...) {return "VST3 restore aborted without PCM mutation";}
    }
};
} // namespace armix::session
