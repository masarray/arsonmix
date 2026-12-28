// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerSessionDocument.h"
#include "VstBusLayout.h"
#include "Vst3DescriptionCache.h"
#include "RuntimeVendorCrashJournal.h"
#include "NativeBuiltInFx.h"
#include "RuntimeVst3SessionRestoreBatch.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <atomic>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

// Prepare ALL owned VST3 processors on CONTROL before the one ChannelId PCM
// publisher commit. Never re-use a previous device epoch's processor.
namespace armix::session {
// Verified device binding may isolate a rejected built-in state without
// destroying its slot, identity or bytes. This is not the original DSP:
// Ordinary serial effects fail through without changing the saved bypass
// intent. Wet returns and a rejected protective limiter remain silent.
// The original binary stays immutable; never silently substitute a preset.
class SavedBuiltInFxHold final : public juce::AudioProcessor,
                                public armix::mixer::RealtimeNativeFxControl {
    const std::shared_ptr<const juce::MemoryBlock> saved_;
    const bool wet_;
    const bool silence_;
public:
    SavedBuiltInFxHold(std::shared_ptr<const juce::MemoryBlock> saved,bool wet,bool protective=false)
        : AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
              .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
          saved_(std::move(saved)),wet_(wet),silence_(wet||protective) {}
    const juce::String getName() const override {return "Unavailable FX";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Unavailable";}
    void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override {return false;}
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        const auto in=b.getMainInputChannelSet();
        return in==b.getMainOutputChannelSet()&&
            (in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate,int frames) override {setRateAndBufferSizeDetails(rate,frames);}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi) override {if(silence_)pcm.clear();midi.clear();}
    void consumeRealtimeEdits() noexcept override {}
    bool bypassToSilence() const noexcept override {return wet_;}
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    bool preservesEmptyStateSnapshot() const noexcept override {return true;}
    bool restoreHeldForControl() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& out) override {out=*saved_;}
    void setStateInformation(const void*,int) override {} // never overwrite rejected original bytes
};

class NativeMixerSessionFxRestore final {
public:
    using Bank=armix::mixer::DynamicChannelFxLeaseBank;
    using Lease=armix::mixer::LiveChannelFxGraph::InstanceLease;
    // Durable catalog identity from FIELD. An official edition may omit
    // this processor, but that must not turn a built-in into external code.
    // Enumerate known optional IDs; never infer trust from an ID prefix.
    static constexpr auto portableFluxId="armix.builtin.bender.v1";
    static const char* omittedEditionFx(const juce::String& id) {
#if !defined(ARMIX_NATIVE_BENDER_CANDIDATE)
        if(id==portableFluxId)return "ArSon Bender FLUX";
#endif
        juce::ignoreUnused(id);
        return nullptr;
    }
    static bool usesExternalWorker(const juce::String& id) {
        return !omittedEditionFx(id)&&!armix::builtin_fx::findNativeBuiltInFx(id);
    }

    // A preprepared external owner is consumed only by the existing bank
    // factory. Built-ins and ordinary legacy callers retain their paths.
    using ExternalFactory=std::function<juce::String(const StoredInsert&,
        const armix::shows::BinaryState&,std::unique_ptr<juce::AudioProcessor>&)>;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
    using IsolatedBatch=armix::vst::RuntimeVst3SessionRestoreBatch;
#endif
    // One factory for persisted inserts and hardware-independent editor instances.
    static juce::String prepareProcessor(const StoredInsert& insert,
            const armix::shows::BinaryState* state,
            juce::AudioPluginFormatManager& formats,double sampleRate,int frames,
            std::unique_ptr<juce::AudioProcessor>& out,bool* faultDryEligible=nullptr) {
        if(faultDryEligible)*faultDryEligible=false;
        if(insert.stateUnavailable)return "Remove unavailable FX before restoring: "+insert.catalogId;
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
        if(omittedEditionFx(insert.catalogId))return "FX is not included in this edition";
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
        if(faultDryEligible)*faultDryEligible=chosen->pluginFormatName=="VST3"&&!chosen->isInstrument;
        out=std::move(processor);
        return {};
    }
    static juce::String prepare(const MixerSessionDocument& doc,
             const std::vector<armix::shows::BinaryState>& states,
             juce::AudioPluginFormatManager& formats,double sampleRate,
             int frames,std::uint64_t epoch,std::uint64_t pcmRevision,
             std::shared_ptr<Bank>& result,const ExternalFactory* external=nullptr,
             juce::StringArray* heldBuiltIns=nullptr) {
        if(!(sampleRate>=8000.&&sampleRate<=384000.)||frames<32||
           frames>armix::mixer::PreparedMixerBlock::hardFrameLimit||
           epoch==0||pcmRevision==0)
            return "Invalid driver/epoch for VST3 restoration";
        juce::StringArray held;
        // Shared immutable rejected blobs: cloned slots cannot multiply the
        // saved-state budget. The AUDIO path never accesses these pointers.
        std::unordered_map<std::string,std::shared_ptr<const juce::MemoryBlock>> heldStates;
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
            // Validate each referenced blob once before any processor is
            // constructed. Cloned racks share state bytes, not FX owners.
            // Reject a corrupt later insert before entering vendor code.
            std::unordered_set<std::string> verified;
            verified.reserve(states.size());
            for(const auto& insert:doc.inserts){
                if(insert.stateUnavailable)return "Remove unavailable FX before restoring: "+insert.catalogId;
                if(omittedEditionFx(insert.catalogId)&&(insert.path.isNotEmpty()||insert.uid!=0))
                    return "Saved built-in FX identity was modified";
                const auto found=byHash.find(insert.sha256.toStdString());
                if(found==byHash.end())return "Missing saved VST3 state";
                if(!verified.insert(found->first).second)continue;
                const auto& state=*found->second;
                if(state.bytes.getSize()>8U*1024U*1024U||
                   juce::SHA256(state.bytes).toHexString()!=insert.sha256)
                    return "Missing or corrupt saved VST3 state";
            }
            // Mixed old/new manifests can contain an absent ID before a
            // later durable g5c-N. Reserve the entire durable namespace
            // first; never relax duplicate-owner rejection in the bank.
            std::unordered_set<std::string> durableIds;
            for(const auto& insert:doc.inserts)if(insert.instanceId.isNotEmpty()) {
                if(!durableIds.insert(insert.instanceId.toStdString()).second)
                    return "Duplicate saved FX instance identity";
                armix::mixer::LiveChannelFxGraph::FxInstance::reserveRestoredInstanceId(insert.instanceId);
            }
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
                    std::unique_ptr<juce::AudioProcessor> processor;
                    bool faultDryEligible=false;
                    const auto* builtIn=armix::builtin_fx::findNativeBuiltInFx(insert.catalogId);
                    const auto* omitted=omittedEditionFx(insert.catalogId);
                    const auto* localName=omitted?omitted:(builtIn?builtIn->name:nullptr);
                    // FLUX sessions move between FIELD and the installer.
                    // A verified but unsupported FX state/device format is
                    // local to its serial slot, not a routing failure.
                    const bool canHold=localName&&(omitted||heldBuiltIns||insert.catalogId==portableFluxId);
                    juce::String error;
                    try {
                        error=external&&!builtIn&&!omitted?(*external)(insert,state,processor):
                            prepareProcessor(insert,&state,formats,sampleRate,frames,processor,&faultDryEligible);
                    } catch(const std::bad_alloc&) {throw;}
                    catch(...) {
                        if(!canHold||!builtIn)throw;
                        error=builtIn->prepareException;
                    }
                    bool heldSlot=false;
                    using RestoreMode=armix::mixer::LiveChannelFxGraph::RestoreMode;
                    auto restoreMode=RestoreMode::ready;
                    if(error.isNotEmpty()||!processor) {
                        // No fallbacks for corrupt manifest/hash, missing state,
                        // untrusted VST3, graph, or hardware validation errors.
                        const bool isolatedHold=heldBuiltIns&&external&&!localName&&
                            error.startsWith("DEVICE_APPLY_FX_HOLD: ");
                        if(!canHold&&!isolatedHold)
                            return error.isNotEmpty()?error:juce::String("Saved FX prepared owner unavailable");
                        // Never leak unprocessed SEND into a parallel return.
                        // Keep a failed limiter protective rather than expose
                        // full-level MAIN unexpectedly. Other serial FX must
                        // not turn a valid source into permanent silence.
                        const bool wet=armix::mixer::isWetReturnCatalog(insert.catalogId.toStdString())||
                            ch.role==armix::mixer::ChannelRole::fxReturn;
                        // An unavailable external worker has no proven dry
                        // behavior (it can be an instrument or a limiter).
                        const bool protective=isolatedHold||insert.catalogId=="armix.builtin.limiter.v1";
                        auto& original=heldStates[insert.sha256.toStdString()];
                        if(!original)original=std::make_shared<const juce::MemoryBlock>(state.bytes);
                        processor=std::make_unique<SavedBuiltInFxHold>(original,wet,protective);
                        processor->prepareToPlay(sampleRate,frames);
                        heldSlot=true;faultDryEligible=false;
                        // Bind the existing immutable RT hold mode to the same
                        // validated result as the retained state. Do not render
                        // an unavailable insert through the ordinary bypass fade.
                        restoreMode=(wet||protective)?RestoreMode::silent:RestoreMode::dryOnSerial;
                        held.add(juce::String(ch.name)+" / "+juce::String(static_cast<int>(insert.slot+1))+
                            " "+(localName?juce::String(localName):insert.name)+
                            (wet||protective?" [silent hold]: ":" [dry fallback]: ")+error);
                    }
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
                    const juce::String displayName=heldSlot?
                        (localName?juce::String(localName):insert.name)+(omitted?" [not installed]":" [restore failed]"):
                        (insert.catalogId==armix::builtin_fx::ChannelHarmonyProcessor::catalogIdentity
                         ||(builtIn&&(insert.name.endsWith(" [restore failed]")||
                            insert.name.endsWith(" [not installed]"))))
                            ? processor->getName() : insert.name;
                    auto owner=std::make_shared<armix::mixer::LiveChannelFxGraph::FxInstance>(
                        std::move(processor),insert.catalogId,displayName,
                        armix::mixer::PreparedMixerBlock::hardFrameLimit,
                        insert.instanceId,faultDryEligible,restoreMode);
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
            if(heldBuiltIns)*heldBuiltIns=std::move(held);
            return {};
        }catch(const std::exception& ex) {
            return "VST3 restore rejected: "+juce::String(ex.what());
        }catch(...) {return "VST3 restore aborted without PCM mutation";}
    }
};
} // namespace armix::session
