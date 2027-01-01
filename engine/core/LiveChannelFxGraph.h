// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PreparedMixerBlock.h"
#include "FxBypassEnvelope.h"
#include "StereoLatencyDelay.h"
#include "RealtimeNativeFxControl.h"
#include "ImmerSIBIdlePolicy.h"
#include "FxTimingSampler.h"
#include "FxWorkloadEvidence.h"
#include "PerformanceObservation.h"
#include "FxLifecyclePolicy.h"
#include <chrono>
#include <stdexcept>
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

// P1J: routing plans are replaceable; vendor FX instances are NOT routing
// plans. Identical catalog ID + same device epoch reuses the exact instance
// (parameters, state, reverb tail, and private MIDI scratch) across revisions.
// All shared_ptr bookkeeping occurs on CONTROL thread. Audio callback reads
// immutable raw pointers and does no refcounting/allocation/locking.
// An atomic try-enter prevents concurrent processing if a backend violates
// single-render-callback ordering. Contention FAILS CLOSED, no spinning.
namespace armix::mixer {
class LiveChannelFxGraph final {
public:
    static constexpr int channels=stripCount;
    static constexpr int fxSlots=stripCount+auxBusCount;
    static constexpr int maxInsertsPerStrip=8; // fixed capacity, no RT allocation
    using Processor=juce::AudioProcessor;

    // An unavailable saved insert still owns its exact catalog/slot/state.
    // Only a serial lane may receive dry PCM; a wet return never leaks dry.
    enum class RestoreMode : std::uint8_t { ready, dryOnSerial, silent };

    struct FxInstance final : juce::AudioProcessorListener {
        std::unique_ptr<Processor> processor;
        RealtimeNativeFxControl* nativeControl=nullptr; // bound once OFF realtime
        bool continuousBypassProcessing=false; // prepared once; no dynamic cast in RT
        bool silenceBypass=false; // immutable for this prepared processor lease
        const RestoreMode restoreMode;
        const bool faultDryEligible; // verified external stereo effect, never inferred in AUDIO
        juce::MidiBuffer midi;
        const juce::String catalogId;
        const juce::String name;
        const juce::String instanceId; // stable through MOVE; never a slot index
        const int latencySamples;
        std::atomic<bool> latencyChanged{false};
        // Vendor editor beginChangeGesture -> atomic index; never allocate,
        // call JS or touch the JUCE message loop from a parameter callback.
        std::atomic<int> lastTouchedParameter{-1};
        std::atomic<bool> hostHotkeyWrite{false};
        armix::dsp::StereoLatencyDelay dryDelay;
        std::atomic<bool> bypassRequested{false};
        armix::dsp::FxBypassEnvelope bypassFade; // RT exclusive state
        std::vector<float> dryLeft,dryRight; // CONTROL allocation
        // A per-process allocation namespace prevents a deleted legacy
        // insert's g5c-1, g5c-2, ... token from being recycled on restart.
        // Preserve the existing <=18-digit .smix token format. A 40-bit
        // random namespace and 18-bit monotonic local range keep independent
        // processes from routinely reusing the same identities.
        static constexpr std::uint64_t idRange=std::uint64_t{1}<<18;
        static constexpr std::uint64_t idMask=idRange-1;
        static std::uint64_t freshIdBase() noexcept {
            const juce::Uuid uuid;
            const auto* bytes=uuid.getRawData();
            std::uint64_t prefix=0;
            for(unsigned i=0;i<5;++i)prefix=(prefix<<8)|bytes[i];
            return (std::uint64_t{1}<<58)|(prefix<<18);
        }
        inline static std::atomic<std::uint64_t> nextId{freshIdBase()+1};
        static std::uint64_t allocateInstanceId() noexcept {
            auto id=nextId.load(std::memory_order_relaxed);
            for(;;){
                // Never walk linearly into another process's namespace.
                const auto next=(id&idMask)==idMask?freshIdBase()+1:id+1;
                if(nextId.compare_exchange_weak(id,next,std::memory_order_relaxed))return id;
            }
        }
        std::atomic_flag processing=ATOMIC_FLAG_INIT;
        std::atomic<unsigned> contention{0};
        std::atomic<unsigned> exceptions{0}; // nonzero permanently latches this owner
        std::atomic<bool> invalidPcm{false}; // returned NaN/Inf, not a thrown exception
        bool processFaulted() const noexcept {
            return exceptions.load(std::memory_order_acquire)!=0 ||
                   invalidPcm.load(std::memory_order_acquire);
        }
        armix::rt::FxTimingSampler processTiming;
        armix::rt::FxWorkloadEvidence workloadEvidence;
        armix::rt::PerformanceObservation performanceObservation;
        double performanceNsPerFrame=0.;
        // Lease-local: survives MOVE and accepted graph revisions, not a new DSP owner.
        bool nativeExactIdleAdmitted=false; // explicit native processor contract
        bool immerseIdleAdmitted=false; // CONTROL only, exact trusted native identity
        armix::dsp::ImmerSIBIdlePolicy immerseIdle;
        armix::rt::FxIdleCapability idleCapability=armix::rt::FxIdleCapability::conservative;
        std::atomic<bool> dspSleeping{false};
        std::atomic<std::uint64_t> dspProcessedBlocks{0},dspSleepBlocks{0};
        std::atomic<std::uint64_t> dspParkedBypassBlocks{0};
        std::atomic<std::uint64_t> dspLastUs{0},dspWorstUs{0};
        // Monotonic lease counters. CONTROL only reads; the existing
        // processing gate guarantees a single writer, so avoid locked RMW.
        std::atomic<std::uint64_t> dspTotalUs{0},dspProcessedFrames{0},dspSleepFrames{0};
        static void addRealtimeCounter(std::atomic<std::uint64_t>& counter,
                                       std::uint64_t delta) noexcept {
            counter.store(counter.load(std::memory_order_relaxed)+delta,
                          std::memory_order_relaxed);
        }

        // Reserve all durable IDs before allocating any missing legacy IDs.
        static void reserveRestoredInstanceId(const juce::String& token) noexcept {
            const auto number=token.startsWith("g5c-")?
                token.substring(4):juce::String{};
            if(number.isNotEmpty() && number.length()<=18 &&
               number.containsOnly("0123456789")) {
                const auto raw=number.getLargeIntValue();
                if(raw>0) {
                    const auto saved=static_cast<std::uint64_t>(raw);
                    auto observed=nextId.load(std::memory_order_relaxed);
                    // Only reserve tokens in the currently allocated
                    // namespace. An unrelated restored/legacy namespace must
                    // never push this process into its deleted ID history.
                    while((saved&~idMask)==(observed&~idMask)&&observed<=saved){
                        const auto next=(saved&idMask)==idMask?freshIdBase()+1:saved+1;
                        if(nextId.compare_exchange_weak(observed,next,std::memory_order_relaxed))break;
                    }
                }
            }
        }

        FxInstance(std::unique_ptr<Processor> p,juce::String id,juce::String label,
                   int maxSamples,juce::String restoredInstance={},bool allowSerialFaultDry=false,
                   RestoreMode restoredMode=RestoreMode::ready)
            : processor(std::move(p)),restoreMode(restoredMode),faultDryEligible(allowSerialFaultDry),catalogId(std::move(id)),name(std::move(label)),
              // A restored .smix insert retains the SAME logical identity.
              // Newly-added FX still receive a fresh per-process token.
              instanceId(restoredInstance.isNotEmpty()?std::move(restoredInstance):
                  "g5c-"+juce::String(static_cast<juce::int64>(
                      allocateInstanceId()))),
              latencySamples(processor?processor->getLatencySamples():0),
              dryLeft(restoredMode==RestoreMode::ready?static_cast<std::size_t>(maxSamples):0),
              dryRight(restoredMode==RestoreMode::ready?static_cast<std::size_t>(maxSamples):0) {
            reserveRestoredInstanceId(instanceId);
            if(!dryDelay.prepare(latencySamples))throw std::invalid_argument("VST3 latency exceeds prepared delay budget");
            if(restoredMode==RestoreMode::ready)midi.ensureSize(1024);
            processTiming.seed(static_cast<std::uint32_t>(instanceId.hashCode()));
            workloadEvidence.prepare(processor?processor->getSampleRate():0.);
            const double profileRate=processor?processor->getSampleRate():0.;
            if(std::isfinite(profileRate)&&profileRate>=8000.&&profileRate<=384000.)
                performanceNsPerFrame=1.e9/profileRate;
            bypassFade.prepare(false,processor?processor->getSampleRate():48000.0,0);
            if(processor){
                nativeControl=dynamic_cast<RealtimeNativeFxControl*>(processor.get());
                if(nativeControl){
                    continuousBypassProcessing=
                        nativeControl->requiresContinuousBypassProcessing();
                    silenceBypass=nativeControl->bypassToSilence();
                    nativeControl->sealForRealtime();
                    nativeExactIdleAdmitted=!silenceBypass && latencySamples==0 && !continuousBypassProcessing &&
                        nativeControl->supportsExactIdle();
                    // Only the fixed, non-moving native ImmerSIB scene contract.
                    // Never infer support for arbitrary VST3, generators or Harmony.
                    immerseIdleAdmitted=catalogId=="armix.builtin.imersip.v1" &&
                        processor->getName()=="ImmerSIB" && latencySamples==0 &&
                        !continuousBypassProcessing;
                }
                idleCapability=nativeExactIdleAdmitted?armix::rt::FxIdleCapability::exactNative:
                    immerseIdleAdmitted?armix::rt::FxIdleCapability::qualifiedTail:
                    armix::rt::FxIdleCapability::conservative;
                processor->addListener(this);
            }
        }
        // Fresh unpublished zero-latency insert only: begin at dry unity,
        // then use the existing sample-wise wet/bypass envelope on first render.
        // Do not change the saved bypass flag or reset an existing DSP lease.
        void primeZeroLatencyLiveInsertFade() noexcept {
            if(latencySamples==0&&!silenceBypass)
                bypassFade.prepare(true,processor?processor->getSampleRate():48000.0,0);
        }
        FxInstance(const FxInstance&)=delete;
        FxInstance& operator=(const FxInstance&)=delete;
        ~FxInstance() noexcept {
            // Shared by old/new immutable snapshots; last owner drops ONLY on
            // control-thread retirement after the final RT reader exits.
            if(processor) {
                processor->removeListener(this);
                try { processor->releaseResources(); }
                catch(...) { /* vendor cleanup cannot unwind graph retirement */ }
            }
        }
        void audioProcessorParameterChanged(juce::AudioProcessor*,int,float) override {}
        void audioProcessorParameterChangeGestureBegin(
                juce::AudioProcessor*,int parameterIndex) override {
            if(!hostHotkeyWrite.load(std::memory_order_acquire))
                lastTouchedParameter.store(parameterIndex,std::memory_order_release);
        }
        void audioProcessorChanged(juce::AudioProcessor* p,
                const juce::AudioProcessorListener::ChangeDetails& details) override {
            if(details.latencyChanged && p && p->getLatencySamples()!=latencySamples)
                latencyChanged.store(true,std::memory_order_release);
        }
        bool supportsLiveStateSnapshot() const noexcept {
            return nativeControl && nativeControl->supportsLiveStateSnapshot();
        }
        bool captureLiveState(juce::MemoryBlock& out) noexcept {
            if(!supportsLiveStateSnapshot()||processFaulted()||
               !nativeControl->stateSnapshotQuiescent())return false;
            try {
                juce::MemoryBlock candidate;
                processor->getStateInformation(candidate);
                if((candidate.getSize()==0&&!nativeControl->preservesEmptyStateSnapshot())||
                   candidate.getSize()>8U*1024U*1024U||
                   processFaulted()||!nativeControl->stateSnapshotQuiescent())return false;
                out=std::move(candidate);
                return true;
            } catch(...) {return false;}
        }
        bool captureLiveSessionState(juce::MemoryBlock& out) noexcept {
            if(!supportsLiveStateSnapshot()||processFaulted())return false;
            try {
                juce::MemoryBlock authored;
                if(nativeControl->captureSessionIntentState(authored)){
                    if(authored.isEmpty()||authored.getSize()>8U*1024U*1024U||processFaulted())
                        return false;
                    out=std::move(authored);return true;
                }
            }catch(...){return false;}
            return captureLiveState(out);
        }
        // G5E: vendor binary state capture is CONTROL only. This is the same
        // fail-closed gate used by realtime processBlock. While control owns
        // the gate, a racing muted callback returns silence without waiting.
        bool tryCaptureState(juce::MemoryBlock& out) noexcept {
            if(!processor || processing.test_and_set(std::memory_order_acquire))
                return false;
            if(processFaulted()) {processing.clear(std::memory_order_release);return false;}
            bool ok=false;
            try {
                // Even under the exclusive processor gate, async EQ edits
                // can still be QUEUED or have an unconsumed completion.
                // Never serialize a stale binary state into a native Show.
                if(nativeControl && !nativeControl->stateSnapshotQuiescent()) {
                    processing.clear(std::memory_order_release);
                    return false;
                }
                juce::MemoryBlock candidate;
                processor->getStateInformation(candidate);
                if(candidate.getSize()<=8U*1024U*1024U) {
                    out=std::move(candidate);
                    ok=true;
                }
            } catch(...) { ok=false; }
            processing.clear(std::memory_order_release);
            return ok;
        }
        void render(float* left,float* right,int samples,bool rackBypassed=false,
                    bool serialFaultDry=false) noexcept {
            if(restoreMode!=RestoreMode::ready) {
                // No vendor/DSP invocation, transition state, lock or allocation.
                if(samples>0&&(restoreMode==RestoreMode::silent||!serialFaultDry)){
                    juce::FloatVectorOperations::clear(left,samples);
                    juce::FloatVectorOperations::clear(right,samples);
                }
                return;
            }
            if(processing.test_and_set(std::memory_order_acquire)) {
                contention.fetch_add(1,std::memory_order_relaxed);
                juce::FloatVectorOperations::clear(left,samples);
                juce::FloatVectorOperations::clear(right,samples);
                return;
            }
            // G5C: atomic request from control; fade and scratch RT-owned.
            // Master rack bypass affects the WET/DRY envelope, never the remembered insert preference.
            const bool requestedBypass=rackBypassed ||
                bypassRequested.load(std::memory_order_relaxed);
            bypassFade.request(requestedBypass);
            if(samples<=0 || static_cast<std::size_t>(samples)>dryLeft.size()) {
                juce::FloatVectorOperations::clear(left,std::max(0,samples));
                juce::FloatVectorOperations::clear(right,std::max(0,samples));
                processing.clear(std::memory_order_release);
                return;
            }
            // Never re-enter a failed vendor. Only an explicitly prepared
            // stereo effect on a serial channel may pass latency-aligned dry.
            // A return/generator/unknown or native wet-only effect stays silent.
            const bool faultDry=serialFaultDry&&faultDryEligible&&!silenceBypass;
            if(processFaulted()) {
                if(faultDry){
                    if(latencySamples!=0)
                        for(int i=0;i<samples;++i)dryDelay.process(left[i],right[i]);
                }else{
                    // Retain chronology if this exact owner later moves from
                    // an FX Return to an ordinary serial channel.
                    if(faultDryEligible&&!silenceBypass&&latencySamples!=0)
                        dryDelay.advanceHistory(left,right,samples);
                    juce::FloatVectorOperations::clear(left,samples);
                    juce::FloatVectorOperations::clear(right,samples);
                }
                processing.clear(std::memory_order_release);
                return;
            }
            if(nativeControl)
                nativeControl->onRealtimeBypass(requestedBypass,
                                                bypassFade.fullyBypassed());
            // Drain at most one native FX control edit even while bypassed.
            // Fully bypassed plugins otherwise never call processBlock, which
            // would strand pending GUI commands until users turned them ON.
            if(nativeControl && bypassFade.fullyBypassed())
                nativeControl->consumeRealtimeEdits();
            const bool fullyBypassed=bypassFade.fullyBypassed();
            const bool fading=bypassFade.transitioning();
            const bool latencyFault=latencyChanged.load(std::memory_order_acquire);
            const bool parkedBypass=continuousBypassProcessing&&requestedBypass&&
                fullyBypassed&&!fading&&!latencyFault&&nativeControl&&
                nativeControl->canSkipParkedBypass();
            const auto action=armix::rt::chooseFxRenderAction(idleCapability,
                continuousBypassProcessing,requestedBypass,fullyBypassed,fading,latencyFault,parkedBypass);
            if(action==armix::rt::FxRenderAction::alignedDry) {
                if(parkedBypass)addRealtimeCounter(dspParkedBypassBlocks,1);
                immerseIdle.reset();
                dspSleeping.store(false,std::memory_order_relaxed);
                dspLastUs.store(0,std::memory_order_relaxed);
                // Settled bypass/fault/qualified parked bypass consumes
                // ONLY delayed dry. Render directly in the caller's PCM:
                // same ring operations, no redundant scratch round trip.
                if(silenceBypass){
                    juce::FloatVectorOperations::clear(left,samples);
                    juce::FloatVectorOperations::clear(right,samples);
                }else if(latencySamples!=0)
                    for(int i=0;i<samples;++i)dryDelay.process(left[i],right[i]);
                processing.clear(std::memory_order_release);return;
            }
            // A fault-eligible serial insert needs the aligned input BEFORE
            // entering untrusted code: a throwing vendor may overwrite PCM.
            // Reuse existing preallocated scratch. Other FX retain fast paths.
            if(!faultDry && !silenceBypass && latencySamples!=0 && !latencyFault && !fading && !fullyBypassed) {
                // Every latent FX, internal or vendor: a steady wet block
                // does not consume delayed dry PCM. Keep its exact history
                // for a future bypass/fault without materializing scratch.
                dryDelay.advanceHistory(left,right,samples);
            } else if(!silenceBypass && latencySamples!=0) {
                for(int i=0;i<samples;++i) {
                    float l=left[i],r=right[i];dryDelay.process(l,r);
                    dryLeft[static_cast<std::size_t>(i)]=l;
                    dryRight[static_cast<std::size_t>(i)]=r;
                }
            } else if(!silenceBypass && (faultDry || fading || (fullyBypassed&&continuousBypassProcessing))) {
                juce::FloatVectorOperations::copy(dryLeft.data(),left,samples);
                juce::FloatVectorOperations::copy(dryRight.data(),right,samples);
            }
            // Harmony alone remains timeline-warm while fully bypassed.
            // The host consumes real PCM, but publishes the exact PDC dry path:
            // no stale pitch history or room tail can leak on reactivation.
            // Only sleep with exact input silence, fully settled bypass and
            // no pending parameter/mode transaction. A queued edit is handled
            // by the regular real processBlock on the very next callback.
            const bool idleStable=action==armix::rt::FxRenderAction::probeTail &&
                nativeControl->stateSnapshotQuiescent();
            if(immerseIdleAdmitted && immerseIdle.shouldSleep(left,right,samples,idleStable)) {
                juce::FloatVectorOperations::clear(left,samples);
                juce::FloatVectorOperations::clear(right,samples);
                dspSleeping.store(true,std::memory_order_relaxed);
                dspLastUs.store(0,std::memory_order_relaxed);
                addRealtimeCounter(dspSleepFrames,static_cast<std::uint64_t>(samples));
                addRealtimeCounter(dspSleepBlocks,1);
                processing.clear(std::memory_order_release);
                return;
            }
            // Exact native idle does not clear or modify the input PCM.
            // The processor owns all state/ACK/meter requirements. A pending
            // edit or non-equivalent input wakes in this very block.
            if(action==armix::rt::FxRenderAction::probeExact &&
               nativeControl->tryExactIdle(left,right,samples)) {
                dspSleeping.store(true,std::memory_order_relaxed);
                dspLastUs.store(0,std::memory_order_relaxed);
                addRealtimeCounter(dspSleepFrames,static_cast<std::uint64_t>(samples));
                addRealtimeCounter(dspSleepBlocks,1);
                processing.clear(std::memory_order_release);
                return;
            }
            dspSleeping.store(false,std::memory_order_relaxed);
            const bool sampled=processTiming.shouldSample();
            const bool silentInput=sampled&&armix::rt::exactSilentStereo(left,right,samples);
            const auto profileToken=armix::rt::PerformanceObservation::current();
            const auto dspStart=std::chrono::steady_clock::now();
            bool dspOk=true;
            try {
                float* planar[]{left,right};
                juce::AudioBuffer<float> buffer(planar,2,samples);
                midi.clear();
                processor->processBlock(buffer,midi);
            } catch(...) {
                // Vendor exceptions must never unwind through the callback.
                exceptions.fetch_add(1,std::memory_order_release);
                dspOk=false;
            }
            // A vendor can return normally with corrupt PCM. Contain it
            // BEFORE the next serial insert, bus sum, meters or output.
            // Built-in native contracts and isolated worker receipts already
            // own their validation; scan only non-native returned blocks.
            if(dspOk&&!nativeControl&&!armix::rt::finiteStereo(left,right,samples)) {
                invalidPcm.store(true,std::memory_order_release);
                dspOk=false;
            }
            if(!dspOk){
                if(faultDry){
                    juce::FloatVectorOperations::copy(left,dryLeft.data(),samples);
                    juce::FloatVectorOperations::copy(right,dryRight.data(),samples);
                }else{
                    juce::FloatVectorOperations::clear(left,samples);
                    juce::FloatVectorOperations::clear(right,samples);
                }
            }
            // Reuse the existing two clock reads for both counters; no
            // extra clock query and no change to ImmerSIB idle admission.
            const auto duration=std::chrono::steady_clock::now()-dspStart;
            const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
            const auto ns=static_cast<std::uint64_t>(std::max<std::int64_t>(0,
                std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count()));
            workloadEvidence.observe(ns,samples);
            // Reuse existing inclusive host interval, never worker CPU.
            if(profileToken&&performanceNsPerFrame>0.)
                performanceObservation.observe(profileToken,ns,static_cast<std::uint64_t>(performanceNsPerFrame*samples),static_cast<std::uint64_t>(samples));
            if(sampled){
                processTiming.record(ns,static_cast<unsigned>(samples),fullyBypassed);
                if(dspOk)workloadEvidence.observeSilence(silentInput&&
                    armix::rt::exactSilentStereo(left,right,samples));
            }
            const auto us=static_cast<std::uint64_t>(std::max<std::int64_t>(0,elapsed));
            dspLastUs.store(us,std::memory_order_relaxed);
            // Single AUDIO writer under the existing lease gate; no CAS spin.
            if(us>dspWorstUs.load(std::memory_order_relaxed))
                dspWorstUs.store(us,std::memory_order_relaxed);
            addRealtimeCounter(dspTotalUs,us);
            addRealtimeCounter(dspProcessedFrames,static_cast<std::uint64_t>(samples));
            addRealtimeCounter(dspProcessedBlocks,1);
            if(immerseIdleAdmitted)
                immerseIdle.rendered(left,right,samples,dspOk && idleStable &&
                    nativeControl->stateSnapshotQuiescent());
            // Fault block is already replaced by the admitted fallback. Never blend corrupt wet PCM.
            if(!dspOk){processing.clear(std::memory_order_release);return;}
            if(silenceBypass){
                if(fullyBypassed){
                    juce::FloatVectorOperations::clear(left,samples);
                    juce::FloatVectorOperations::clear(right,samples);
                } else if(fading)for(int i=0;i<samples;++i){
                    const float gain=bypassFade.next().wet;
                    left[i]*=gain;right[i]*=gain;
                }
            } else if(fullyBypassed){
                juce::FloatVectorOperations::copy(left,dryLeft.data(),samples);
                juce::FloatVectorOperations::copy(right,dryRight.data(),samples);
            } else if(fading)for(int i=0;i<samples;++i) {
                const auto mix=bypassFade.next();
                left[i]=left[i]*mix.wet+dryLeft[static_cast<std::size_t>(i)]*mix.dry;
                right[i]=right[i]*mix.wet+dryRight[static_cast<std::size_t>(i)]*mix.dry;
            }
            processing.clear(std::memory_order_release);
        }
    };
    using InstanceLease=std::shared_ptr<FxInstance>; // CONTROL only; never copy on callback
    using FxRack=std::array<std::shared_ptr<FxInstance>,maxInsertsPerStrip>;
    using FxBank=std::array<FxRack,fxSlots>;

    explicit LiveChannelFxGraph(const PreparedRenderGraph& plan,int frames,int pluginQuantum=512)
        : block_(std::make_unique<PreparedMixerBlock>(plan,frames)),
          pluginQuantum_(std::clamp(pluginQuantum,32,PreparedMixerBlock::hardFrameLimit)) {
        for(int i=0;i<channels;++i)
            controls_.setPreparedCoefficients(i,plan.leftGain[i],plan.rightGain[i]);
    }

    LiveChannelFxGraph(const LiveChannelFxGraph&)=delete;
    LiveChannelFxGraph& operator=(const LiveChannelFxGraph&)=delete;
    ~LiveChannelFxGraph() noexcept=default;

    int capacity() const noexcept{return block_?block_->capacity():0;}
    int maxFramesPerPlugin() const noexcept {return pluginQuantum_;}
    // MS3A: one immutable output destination pair per published topology.
    // These are callback indices within the verified active output mask,
    // never invented adjacent physical pin numbers.
    bool setMainOutputPair(int left,int right,int count) noexcept {
        if(left<0||right<0||left>=count||right>=count||left==right)return false;
        mainOutputLeft_=left;mainOutputRight_=right;
        return true;
    }
    int mainOutputLeft() const noexcept{return mainOutputLeft_;}
    int mainOutputRight() const noexcept{return mainOutputRight_;}
    // MS3B: independent MONITOR stereo bus with 10 CH + 4 AUX POST sends.
    // One prepared FX render produces both hardware destinations.
    bool setMonitorOutputBus(int left,int right,int outputCount,
                             const std::array<float,fxSlots>& gains) noexcept {
        if(left<0||right<0||left>=outputCount||right>=outputCount||
           left==right||left==mainOutputLeft_||left==mainOutputRight_||
           right==mainOutputLeft_||right==mainOutputRight_)return false;
        for(float v:gains)if(!std::isfinite(v)||v<0.f||v>1.f)return false;
        monitorLeft_=left;monitorRight_=right;
        monitorGains_=gains;monitorEnabled_=true;
        for(int i=0;i<fxSlots;++i)
            monitorGainTargets_[i].store(gains[i],std::memory_order_relaxed);
        block_->prepareMonitorGains(gains); // unpublished graph/control only
        return true;
    }
    bool monitorEnabled() const noexcept{return monitorEnabled_;}
    int monitorOutputLeft() const noexcept{return monitorLeft_;}
    int monitorOutputRight() const noexcept{return monitorRight_;}
    const std::array<float,fxSlots>& monitorGains() const noexcept{return monitorGains_;}
    // Existing verified independent MONITOR source lane. Only the scalar
    // changes; MAIN stays untouched, no graph rebuild or vendor lifecycle.
    bool setMonitorSendGain(int lane,float gain) noexcept {
        if(!monitorEnabled_||lane<0||lane>=fxSlots||
           !std::isfinite(gain)||gain<0.f||gain>1.f)return false;
        monitorGainTargets_[lane].store(gain,std::memory_order_release);
        monitorGains_[lane]=gain; // CONTROL-only Show/status readback
        return true;
    }
    bool switchPhysicalSource(int strip,SourceMode mode,int left,int right) noexcept {
        return block_&&block_->setPhysicalSource(strip,mode,left,right);
    }
    // M1: native realtime send fader on an EXISTING validated AUX POST edge.
    // Same prepared graph, no VST instance change or global mute.
    bool setAuxBusGain(int bus,float gain) noexcept {
        return block_&&block_->setAuxBusGain(bus,gain);
    }
    bool setAuxSendGain(int source,int bus,SendTap tap,float gain) noexcept {
        return block_ && block_->setAuxSendGain(source,bus,tap,gain);
    }
    bool setAuxSendGain(int source,int bus,float gain) noexcept {
        return setAuxSendGain(source,bus,SendTap::postFader,gain);
    }
    int activeInserts() const noexcept{return activeInserts_;}
    bool hasRuntimeFxFault() const noexcept {
        for(const auto& rack:processors_)for(const auto& fx:rack)
            if(fx&&fx->processFaulted())return true;
        return false;
    }
    bool setStripControl(int channel,float gain,float pan,
                         bool mono,bool mute,bool solo) noexcept {
        return controls_.set(channel,gain,pan,mono,mute,solo);
    }
    int insertsOn(int strip) const noexcept {
        return strip>=0&&strip<fxSlots?counts_[strip]:0;
    }
    const juce::String& insertName(int strip,int position=0) const noexcept {
        static const juce::String empty;
        return strip>=0&&strip<fxSlots&&position>=0&&position<counts_[strip]
            ?processors_[strip][position]->name:empty;
    }
    const juce::String& insertId(int strip,int position=0) const noexcept {
        static const juce::String empty;
        return strip>=0&&strip<fxSlots&&position>=0&&position<counts_[strip]
            ?processors_[strip][position]->catalogId:empty;
    }
    const juce::String& insertInstanceId(int strip,int position=0) const noexcept {
        static const juce::String empty;
        return strip>=0&&strip<fxSlots&&position>=0&&position<counts_[strip]
            ?processors_[strip][position]->instanceId:empty;
    }
    bool insertBypassed(int strip,int position) const noexcept {
        return strip>=0&&strip<fxSlots&&position>=0&&position<counts_[strip]
            ?processors_[strip][position]->bypassRequested.load(std::memory_order_relaxed):false;
    }
    bool setInsertBypass(int strip,int position,const juce::String& token,
                         bool bypass) noexcept {
        if(strip<0||strip>=fxSlots||position<0||position>=counts_[strip]||
           token.isEmpty())return false;
        auto* fx=processors_[strip][position].get();
        if(!fx||fx->instanceId!=token)return false;
        fx->bypassRequested.store(bypass,std::memory_order_release);
        return true;
    }
    // One atomic rack override per channel. Individual slot bypass flags stay
    // unchanged; ON restores the previous enabled/disabled combination.
    // Prepared M4 graph and ChannelId owner share a single physical A/B gate.
    // The pointer is installed before publication and never changed on RT.
    void bindGlobalRackOverride(const std::atomic<bool>* flag) noexcept {
        globalRackOverride_=flag;
    }
    bool setRackBypass(int strip,bool bypass) noexcept {
        if(strip<0||strip>=fxSlots)return false;
        rackBypassed_[strip].store(bypass,std::memory_order_release);
        return true;
    }
    bool rackBypassed(int strip) const noexcept {
        return strip>=0&&strip<fxSlots &&
            rackBypassed_[strip].load(std::memory_order_acquire);
    }
    // Same opaque token used by the native BYPASS ACK. A vendor editor takes
    // an owner lease ONLY on the message thread, never in process().
    InstanceLease leaseInsert(int strip,int position,const juce::String& token) const noexcept {
        if(strip<0||strip>=fxSlots||position<0||position>=counts_[strip]||
           token.isEmpty())return {};
        const auto& fx=processors_[strip][position];
        return fx&&fx->instanceId==token?fx:InstanceLease{};
    }
    const Processor* instanceProcessor(int strip,int position=0) const noexcept {
        return strip>=0&&strip<fxSlots&&position>=0&&position<counts_[strip]
            ?processors_[strip][position]->processor.get():nullptr;
    }

    // Immutable in the RT callback. Caller uses an unpublished graph and
    // preserves epoch, sample-rate, quantum and plugin identity externally.
    // A move reuses the SAME FxInstance from another position of this lane.
    // Never reuse an instance twice in one new rack.
    bool reuseAt(int strip,int target,const LiveChannelFxGraph& previous,
                 int previousPosition,const juce::String& catalogId) {
        if(strip<0||strip>=fxSlots||target!=counts_[strip]||
           target<0||target>=maxInsertsPerStrip||
           previousPosition<0||previousPosition>=previous.counts_[strip]||
           catalogId.isEmpty()||previous.pluginQuantum_!=pluginQuantum_)
            return false;
        const auto& original=previous.processors_[strip][previousPosition];
        if(!original||original->catalogId!=catalogId)return false;
        for(int i=0;i<counts_[strip];++i)
            if(processors_[strip][i]==original)return false;
        // Reusing the first retained plugin also carries its channel-level
        // rack override; no resume-to-ON during a compatible reconfigure.
        if(target==0)rackBypassed_[strip].store(
            previous.rackBypassed(strip),std::memory_order_relaxed);
        processors_[strip][target]=original; // shared_ptr CONTROL only
        ++counts_[strip];++activeInserts_;
        return true;
    }
    bool reuse(int strip,const LiveChannelFxGraph& previous,
               const juce::String& catalogId) {
        return reuseAt(strip,0,previous,0,catalogId);
    }
    bool installAt(int strip,int position,std::unique_ptr<Processor> processor,
                   const juce::String& name,const juce::String& catalogId={}) {
        if(strip<0||strip>=fxSlots||position!=counts_[strip]||
           position<0||position>=maxInsertsPerStrip||!processor)
            return false;
        processors_[strip][position]=std::make_shared<FxInstance>(
            std::move(processor),catalogId,name,pluginQuantum_);
        ++counts_[strip];++activeInserts_;
        return true;
    }
    bool install(int strip,std::unique_ptr<Processor> processor,
                 const juce::String& name,const juce::String& catalogId={}) {
        return installAt(strip,0,std::move(processor),name,catalogId);
    }

    // One actual physical -> FX -> PRE send -> fader -> POST send -> BUS ->
    // master path. FX lifetimes are external to the immutable routing plan.
    // R0: an existing multi-insert CH1 rack is invoked from the SAME native
    // routing render graph. Its callback-scoped lifetime is separately pinned
    // by the host's LiveGraphHandoff cycle. Never allocate/copy/retain it here.
    // No duplicate CH1 native insert may execute at the same time.
    using ExternalStripFx=void(*)(void*,int,float*,float*,int) noexcept;
    bool process(const float* const* physical,int inputs,
                 float* left,float* right,int frames,
                 RenderLevels* levels=nullptr,
                 void* externalContext=nullptr,
                 ExternalStripFx externalFx=nullptr,
                 float* monitorL=nullptr,float* monitorR=nullptr,
                 bool allowUnmappedMonitor=false) noexcept {
        auto channelFx=[this,externalContext,externalFx]
          (int strip,float* l,float* r,int samples) noexcept {
            if(strip<0||strip>=fxSlots)return;
            const int count=counts_[strip]; // immutable, prepared OFF RT
            const bool rackOff=(globalRackOverride_ &&
                globalRackOverride_->load(std::memory_order_acquire)) ||
                rackBypassed_[strip].load(std::memory_order_acquire);
            if(count>0) {
                for(int slot=0;slot<count;++slot) {
                    auto* instance=processors_[strip][slot].get();
                    instance->render(l,r,samples,rackOff); // existing 8ms fade; no RT allocation
                }
            } else if(strip==0 && externalFx)
                // The legacy CH1 callback owns its own per-slot smooth rack
                // bypass. Never skip it abruptly or strip out its FX tail.
                externalFx(externalContext,strip,l,r,samples);
        };
        // Suppress only the explicitly missing sink, not the graph.
        // A half-pair is never writable, even in the degraded path.
        if(monitorEnabled_&&(!monitorL||!monitorR)&&
           !(allowUnmappedMonitor&&!monitorL&&!monitorR))return false;
        return block_->process(physical,inputs,left,right,frames,channelFx,levels,
                               &controls_,monitorEnabled_?&monitorGains_:nullptr,
                               monitorL,monitorR,
                               monitorEnabled_?&monitorGainTargets_:nullptr);
    }

private:
    std::unique_ptr<PreparedMixerBlock> block_;
    RealtimeStripControls controls_ {};
    FxBank processors_ {};
    std::array<std::uint8_t,fxSlots> counts_ {};
    std::array<std::atomic<bool>,fxSlots> rackBypassed_{}; // CONTROL write; one RT read per lane
    const std::atomic<bool>* globalRackOverride_=nullptr; // prepared before publication
    int activeInserts_=0;
    int pluginQuantum_=512;
    int mainOutputLeft_=0,mainOutputRight_=1;
    int monitorLeft_=-1,monitorRight_=-1;
    bool monitorEnabled_=false;
    std::array<float,fxSlots> monitorGains_{}; // control-only accepted readback
    std::array<std::atomic<float>,fxSlots> monitorGainTargets_{}; // RT read
};
} // namespace armix::mixer
