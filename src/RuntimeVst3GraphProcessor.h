// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "RuntimeVst3Process.h"
#include "../engine/core/RealtimeNativeFxControl.h"
#include "../engine/core/PerformanceObservation.h"
#include <stdexcept>
#include <utility>
#include <optional>

namespace armix::vst {
// Qualification adapter for the real mixer FxInstance/ChannelId graph.
// Vendor code lives exclusively in a child. This object has the existing
// AudioPluginInstance identity and lifetime, not a second render graph.
// CONTROL creates and services workers; AUDIO alone owns host_, transition
// and PCM. The generation pointer is published once and acknowledged before
// the previous mapping can be destroyed. No refcount or OS wait on AUDIO.
// Mixer admission and editor/state transactions use the accepted graph.
class RuntimeVst3GraphProcessor final : public juce::AudioPluginInstance,
                                        public mixer::RealtimeNativeFxControl {
public:
    using Host=RuntimeFxHost<RuntimeVst3Shared::maxFrames>;
    using Clock=std::chrono::steady_clock;
    using QuantumAdapter=RuntimeFxQuantumAdapter<RuntimeVst3Shared::maxFrames>;
    enum class QuantumMode { fixed, variable };
    static std::unique_ptr<RuntimeVst3GraphProcessor> create(
            const juce::File& executable,const juce::PluginDescription& description,
            double rate,int frames,const juce::MemoryBlock& acceptedState,
            std::unique_ptr<RuntimeVst3Process> prepared,Host::Fallback fallback,
            QuantumMode mode=QuantumMode::variable) {
        if(!prepared||!prepared->ready()||acceptedState.isEmpty()||
           prepared->shared()->pcm.latencyChanged.load(std::memory_order_acquire)||
           prepared->shared()->rate!=rate||
           prepared->shared()->frames!=static_cast<std::uint32_t>(frames)||
           !(mode==QuantumMode::variable?QuantumAdapter::preparedLatency(static_cast<std::uint32_t>(frames),
                prepared->shared()->latency.load(std::memory_order_acquire)):
                Host::preparedLatency(static_cast<std::uint32_t>(frames),
                prepared->shared()->latency.load(std::memory_order_acquire))))return {};
        std::vector<RuntimeParameterIdentity> identities;
        if(!prepared->readParameterIdentities(identities))return {};
        return std::unique_ptr<RuntimeVst3GraphProcessor>(
            new RuntimeVst3GraphProcessor(executable,description,rate,frames,
                                          acceptedState,std::move(prepared),fallback,std::move(identities),mode));
    }
    ~RuntimeVst3GraphProcessor() override {
        if(pending_)pending_->retireWithoutWait();
        if(active_)active_->retireWithoutWait();
    }
    const juce::String getName() const override{return description_.name;}
    void fillInPluginDescription(juce::PluginDescription& out) const override {out=description_;}
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int frames) override {
        if(rate!=rate_||frames!=frames_)throw std::invalid_argument("Runtime VST3 requires new prepared owner");
    }
    // CONTROL before attaching this fresh proxy to any render graph.
    void prepareSerialFaultFallback() {
        host_.prepareAlignedDry();
        fallback_=Host::Fallback::alignedDry;
    }
    void releaseResources() override {
        // FxInstance retires only after the final reader. Worker teardown is
        // the control-side owner destructor, never the audio callback.
    }
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 0.;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return {};}
    void changeProgramName(int,const juce::String&) override{}
    bool hasEditor() const override{return false;}
    juce::AudioProcessorEditor* createEditor() override{return nullptr;}
    void getStateInformation(juce::MemoryBlock& out) override {
        // A save consumes an explicitly requested worker receipt, NOT the
        // last recovery checkpoint. No IPC, wait or vendor call here.
        if(!stateSnapshotQuiescent())throw std::runtime_error("Isolated state receipt unavailable");
        out=checkpoint_;
        // Vendor-originated scalar notifications may race the copy.
        // A stable editor lifetime is allowed; a stale revision is not.
        if(!stateSnapshotQuiescent()){
            invalidateFreshState();out.reset();
            throw std::runtime_error("Isolated state changed during capture");
        }
        invalidateFreshState();
    }
    // Used by both automatic live checkpoints and explicit Save. This
    // consumes only the current, generation/revision-bound worker receipt.
    bool captureQualifiedSessionState(juce::MemoryBlock& out) noexcept {
        out.reset();
        if(!stateSnapshotQuiescent())return false;
        try {
            getStateInformation(out);
            if(!out.isEmpty()&&out.getSize()<=8U*1024U*1024U)return true;
        }catch(...){}
        out.reset();
        return false;
    }
    void setStateInformation(const void*,int) override {
        throw std::runtime_error("Isolated state restore requires a prepared worker");
    }
    void consumeRealtimeEdits() noexcept override{}
    bool requiresContinuousBypassProcessing() const noexcept override{return true;}
    // CONTROL only. Ordinary vendor DSP snapshots are still not advertised
    // as live-safe: the existing capture gate/transaction remains authoritative.
    bool stateSnapshotQuiescent() const noexcept override {
        return freshStateReady_&&!parameterWorkPending()&&!needsReprepare()&&fault()==Host::Fault::none&&
            !pending_&&!editorCommand_&&editorResult_!=EditorResult::pending&&!closeRequested_&&active_->ready()&&
            !active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)&&
            (!orbitActive()||(active_->shared()->orbitHeld.load(std::memory_order_acquire)&&
                              active_->shared()->orbitCaptureHold.load(std::memory_order_acquire)))&&
            active_->shared()->parameterRevision.load(std::memory_order_acquire)==freshStateRevision_&&
            Clock::now()<freshStateExpires_;
    }
    // CONTROL-only dirty hint. Worker listeners increment parameterRevision
    // for both vendor editor changes and non-parameter state notifications.
    // Keep generation too, as a replaced process starts a new revision epoch.
    bool consumeSessionCheckpointChange() noexcept {
        const auto* shared=active_?active_->shared():nullptr;
        if(!shared)return false;
        const auto generation=workerGeneration_.load(std::memory_order_acquire);
        const auto revision=shared->parameterRevision.load(std::memory_order_acquire);
        if(generation==checkpointObservedGeneration_&&revision==checkpointObservedRevision_)
            return false;
        checkpointObservedGeneration_=generation;checkpointObservedRevision_=revision;
        return true;
    }
    enum class FreshState {pending,ready,rejected};
    FreshState requestFreshState() {
        if(needsReprepare()||fault()!=Host::Fault::none||pending_||!active_->ready()||
           active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire))
            return FreshState::rejected;
        // An explicitly requested close already owns the CONTROL mailbox.
        // Wait for its receipt, rather than rejecting the next Save/Show
        // while the vendor HWND is asynchronously closing.
        if(closeRequested_||editorCommand_==2)return FreshState::pending;
        if(stateSnapshotQuiescent())return FreshState::ready;
        if(editorCommand_||editorResult_==EditorResult::pending||closeRequested_||parameterWorkPending())return FreshState::pending;
        invalidateFreshState();
        if(!active_->beginFreshStateCapture())return FreshState::rejected;
        editorCommand_=4;
        return FreshState::pending;
    }
    // Project snapshots have a different lifetime from a strict rack/Show
    // receipt. The worker already checks that the complete plugin state was
    // stable DURING getStateInformation. An edit after that snapshot is a
    // new revision, not a reason to discard this exact project's bytes.
    // No stale recovery checkpoint, no vendor call or IPC wait on CONTROL.
    FreshState captureProjectSnapshot(std::uint64_t ticket,juce::MemoryBlock& out) {
        out.reset();
        if(!ticket||needsReprepare()||fault()!=Host::Fault::none||pending_||
           !active_||!active_->ready()||
           active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire))
            return FreshState::rejected;
        const auto generation=workerGeneration_.load(std::memory_order_acquire);
        if(projectTicket_!=ticket||projectGeneration_!=generation){
            projectState_.reset();projectTicket_=ticket;projectGeneration_=generation;
        }
        if(!projectState_.isEmpty()&&Clock::now()<projectStateExpires_){
            out=std::move(projectState_);return FreshState::ready;
        }
        if(editorCommand_||editorResult_==EditorResult::pending||closeRequested_||parameterWorkPending())
            return FreshState::pending;
        invalidateFreshState();
        if(!active_->beginFreshStateCapture())return FreshState::rejected;
        projectInFlightTicket_=ticket;projectInFlightGeneration_=generation;
        editorCommand_=9;
        return FreshState::pending;
    }
    // Graceful shutdown never starts a replacement process or retries a
    // failed plugin. Only service exact healthy owner's editor-close/state
    // mailbox before its lifetime ends; a terminal failure preserves HEAD.
    FreshState serviceShutdownStateCapture() {
        if(!active_||!active_->shared()||pending_||offeredToAudio_||
           runtimeUnavailableForControl()||!active_->serviceMessageHealth(true)||
           active_->controllerStalled()||
           active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire))
            return FreshState::rejected;
        serviceEditorControl();
        return requestFreshState();
    }
    // CONTROL-only stable-ID surface. Do not expose fake JUCE hosted
    // parameters: vendor text conversion and sustained Orbit gestures are
    // separate contracts. All scalar automation uses the same bounded queue.
    bool parameterControlReady() const noexcept {
        return !needsReprepare()&&fault()==Host::Fault::none&&!pending_&&active_->ready()&&
            !active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire);
    }
    std::vector<armix::hotkey::FxParameterTarget> browseParameters() const {
        std::vector<armix::hotkey::FxParameterTarget> result;
        if(!parameterControlReady())return result;
        result.reserve(parameters_.size());
        for(const auto& p:parameters_){
            const auto value=parameterValue(p.identity);
            if(std::isfinite(value)&&value>=0.f&&value<=1.f)
                result.push_back({p.identity.id,p.identity.name,p.identity.index,p.identity.steps,
                    p.identity.discrete&&p.identity.steps==2,value});
        }
        return result;
    }
    int lastTouchedParameter() const noexcept {
        return parameterControlReady()?active_->shared()->lastTouched.load(std::memory_order_acquire):-1;
    }
    bool parameterOperationAllowed(const juce::String& id,const juce::String& operation) const {
        if(!parameterControlReady())return false;
        for(const auto& p:parameters_)if(p.identity.id==id){
            float ignored=0.f;
            return armix::hotkey::FxParameterPolicy::desiredNormalized(parameterValue(p.identity),
                p.identity.steps,p.identity.discrete,operation,ignored);
        }
        return false;
    }
    bool queueParameterOperation(const juce::String& id,const juce::String& operation) {
        if(!parameterControlReady())return false;
        for(std::size_t i=0;i<parameters_.size();++i){
            auto& p=parameters_[i];if(p.identity.id!=id)continue;
            // Repeated presses compose against the pending intent, not a
            // stale readback. One latest scalar per stable parameter.
            const bool staleMidi=p.dirty&&p.midiTicket&&(!p.midiFence||
                p.midiFence->load(std::memory_order_acquire)!=p.midiGeneration);
            const auto before=(p.dirty&&!staleMidi)?p.desired:
                (editorCommand_==5&&inflightParameter_==i?inflightMidiValue_:parameterValue(p.identity));
            float next=0.f;
            if(!armix::hotkey::FxParameterPolicy::desiredNormalized(before,p.identity.steps,
                   p.identity.discrete,operation,next))return false;
            if(staleMidi)++rejectedParameterWrites_;
            p.desired=next;p.dirty=true;p.midiTicket=0;p.midiFence.reset();p.settledTicket=0;invalidateFreshState();
            return true;
        }
        return false;
    }
    // Absolute automation and relative hotkeys share the same latest-value
    // slot and correlated worker receipt. No new mailbox, timer or RT work.
    // This is a CONTROL-only intent, not an acknowledgement or a fake JUCE
    // parameter. The caller must still verify its leased ChannelId/instance.
    bool queueParameterValue(const juce::String& id,float normalized) {
        if(!std::isfinite(normalized)||normalized<0.f||normalized>1.f||
           !parameterControlReady())return false;
        for(auto& p:parameters_)if(p.identity.id==id){
            p.desired=normalized;p.dirty=true;p.midiTicket=0;p.midiFence.reset();p.settledTicket=0;invalidateFreshState();
            return true;
        }
        return false;
    }
    // Real worker readback and pending intent are deliberately separate.
    struct MidiParameterReadback {
        float value=0,pendingValue=0,settledValue=0;
        uint64_t pendingTicket=0,settledTicket=0;bool settledOk=false;int steps=0;
    };
    std::optional<MidiParameterReadback> midiParameterReadback(const juce::String& id,bool toggle)const{
        if(!parameterControlReady())return {};
        for(size_t i=0;i<parameters_.size();++i){
            const auto& p=parameters_[i];if(p.identity.id!=id)continue;
            if(toggle!=(p.identity.discrete&&p.identity.steps==2))return {};
            MidiParameterReadback s;s.value=parameterValue(p.identity);
            if(!std::isfinite(s.value)||s.value<0||s.value>1)return {};
            s.steps=p.identity.discrete?p.identity.steps:0;
            s.settledTicket=p.settledTicket;s.settledOk=p.settledOk;s.settledValue=p.settledValue;
            if(p.dirty){
                if(!p.midiTicket||!p.midiFence||p.midiFence->load(std::memory_order_acquire)!=p.midiGeneration)return {};
                s.pendingTicket=p.midiTicket;s.pendingValue=p.desired;
            }else if(editorCommand_==5&&inflightParameter_==i){
                if(!inflightMidiTicket_)return {};
                s.pendingTicket=inflightMidiTicket_;s.pendingValue=inflightMidiValue_;
            }
            return s;
        }
        return {};
    }
    bool queueMidiParameterValue(const juce::String& id,bool toggle,float normalized,
            const std::shared_ptr<std::atomic<uint64_t>>& fence,uint64_t generation){
        const auto current=midiParameterReadback(id,toggle);
        if(!current||!fence||fence->load(std::memory_order_acquire)!=generation||
           !std::isfinite(normalized)||normalized<0||normalized>1||midiSerial_==UINT64_MAX)return false;
        for(auto& p:parameters_)if(p.identity.id==id){
            if(current->steps>1&&current->steps<100000){
                const auto steps=float(current->steps-1);normalized=std::round(normalized*steps)/steps;
            }
            p.desired=normalized;p.dirty=true;p.midiTicket=++midiSerial_;p.midiFence=fence;p.midiGeneration=generation;
            invalidateFreshState();return true;
        }
        return false;
    }
    std::uint64_t acceptedParameterWrites() const noexcept{return acceptedParameterWrites_;}
    std::uint64_t rejectedParameterWrites() const noexcept{return rejectedParameterWrites_;}
    // Operator BYPASS and unknown vendor fault fallback are distinct.
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        if(pcm.getNumChannels()!=2){
            reprepare_.store(true,std::memory_order_release);pcm.clear();return;
        }
        const auto count=pcm.getNumSamples();
        if(count==0)return;
        if(count>frames_||(!variable_&&count!=frames_)){
            // An oversized period cannot inherit old queued wet PCM. Only
            // a later compatible period may admit a fresh isolated owner.
            if(!quantumMismatch_.exchange(true,std::memory_order_acq_rel)){
                if(variable_)variable_->reset();
                if(!host_.interruptTimeline())
                    reprepare_.store(true,std::memory_order_release);
                previousWet_=false;remaining_=0;lastL_=lastR_=0.f;
            }
            pcm.clear();return;
        }
        if(reprepare_.load(std::memory_order_acquire)){pcm.clear();return;}
        quantumMismatch_.store(false,std::memory_order_release);
        auto* left=pcm.getWritePointer(0);auto* right=pcm.getWritePointer(1);
        if(variable_){
            if(!variable_->render(left,right,static_cast<std::uint32_t>(count),
                [this](float* l,float* r) noexcept {renderQuantum(l,r);})){
                reprepare_.store(true,std::memory_order_release);pcm.clear();
            }
        }else renderQuantum(left,right);
    }
    enum class EditorResult {idle,pending,accepted,rejected};
    bool editorControlReady() const noexcept {
        return active_&&active_->ready()&&!offeredToAudio_&&!reprepare_.load(std::memory_order_acquire);
    }
    bool editorSupported() const noexcept {
        return active_&&active_->shared()&&active_->shared()->editorAvailable.load(std::memory_order_acquire);
    }
    bool editorFaultedForControl() const noexcept {
        return editorFaulted_||(active_&&active_->controllerStalled()&&active_->shared()&&
            active_->shared()->editorOpen.load(std::memory_order_acquire));
    }
    bool beginEditorOpen() {
        if(editorResult_==EditorResult::pending)return true; // coalesce exact-owner focus intent
        if(!editorControlReady()||!editorSupported()||closeRequested_||editorCommand_==1)return false;
        // A user click can grant foreground permission to the worker. Denial
        // must not make otherwise visible native windows fail admission.
        (void)AllowSetForegroundWindow(active_->workerPid());
        // A checkpoint/parameter receipt is not an editor failure. Accept
        // the exact owner's navigation intent and serialize it on CONTROL.
        invalidateFreshState();
        editorResult_=EditorResult::pending;
        return true;
    }
    EditorResult pollEditorOpen() noexcept {
        const auto result=editorResult_;
        if(result!=EditorResult::pending)editorResult_=EditorResult::idle;
        return result;
    }
    void requestEditorClose() noexcept {
        closeRequested_=true;
        if(editorResult_==EditorResult::pending)editorResult_=EditorResult::rejected;
    }
    enum class OrbitResult {idle,pending,accepted,rejected};
    bool beginOrbit(const RuntimeOrbitRequest& request) {
        if(orbitResult_==OrbitResult::pending||orbitStopRequested_||
           !parameterControlReady()||!request.valid())return false;
        invalidateFreshState();
        orbitState_=juce::var();orbitResult_=OrbitResult::pending;
        queuedOrbit_=request;orbitSlot_=request.slot;
        return true;
    }
    OrbitResult pollOrbit(juce::var& state) {
        const auto result=orbitResult_;
        if(result!=OrbitResult::pending){
            state=std::move(orbitState_);orbitState_=juce::var();orbitResult_=OrbitResult::idle;
        }
        return result;
    }
    bool orbitActive() const noexcept {
        return active_->ready()&&active_->shared()->orbitActive.load(std::memory_order_acquire)!=0;
    }
    bool orbitBusyOrActive() const noexcept {
        return active_->ready()&&(orbitActive()||orbitStopRequested_||queuedOrbit_||editorCommand_==7||editorCommand_==8);
    }
    void requestOrbitStop() noexcept {
        if(queuedOrbit_){queuedOrbit_.reset();orbitResult_=OrbitResult::rejected;}
        if(orbitBusyOrActive()){invalidateFreshState();orbitStopRequested_=true;}
    }
    bool preparedQuantumMatches(int frames) const noexcept {
        return frames==frames_&&!needsReprepare();
    }
    // Detached graph capture has no AUDIO tick. Poll only this healthy
    // worker's existing CONTROL protocol; never synthesize a PCM block.
    FreshState prepareDetachedStateCapture() {
        if(needsReprepare()||fault()!=Host::Fault::none||pending_)return FreshState::rejected;
        if(active_->shared()->editorOpen.load(std::memory_order_acquire)){
            requestEditorClose();
            serviceRecovery();
            return FreshState::pending;
        }
        serviceRecovery();
        return requestFreshState();
    }
    // Only the detached retained-owner transaction may call this method,
    // with both graph render and processor permits held. A latency fault
    // revokes PCM, not the authoritative worker's current binary state.
    // Never relax the ordinary live Save/Show receipt gate.
    // Detached workspace recovery only, never a fresh Save/Show receipt.
    // The accepted checkpoint belongs to this exact logical owner, and is
    // updated only from verified worker receipts on CONTROL.
    bool copyDetachedRecoveryCheckpoint(juce::MemoryBlock& out) const {
        out.reset();
        if(!runtimeUnavailableForControl()||checkpoint_.isEmpty()||
           checkpoint_.getSize()>8U*1024U*1024U)return false;
        out=checkpoint_;
        return true;
    }
    FreshState captureDetachedState(juce::MemoryBlock& out) {
        out.reset();
        if(reprepare_.load(std::memory_order_acquire))return FreshState::rejected;
        // The explicit detached transaction holds BOTH render permits.
        // A dead same-format worker must not wait for a physical callback
        // that cannot run until Apply has captured and restored the graph.
        // Adopt only the already prepared fresh generation, then obtain
        // its actual binary receipt; the old checkpoint is never a Save.
        const bool ordinaryRecovery=!latencyReprepare_.load(std::memory_order_acquire)&&
            !active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)&&
            (fault()!=Host::Fault::none||pending_||offeredToAudio_);
        // A latency notification can precede a worker crash. The dead
        // generation no longer owns authoritative state; recover the last
        // verified checkpoint through the normal supervisor, then request
        // a NEW receipt from the recovered owner (never serialize old bytes).
        if(ordinaryRecovery||latencyFromCheckpoint_||!active_->ready()){
            if(quantumMismatch_.load(std::memory_order_acquire))return FreshState::rejected;
            serviceRecovery();
            // The caller holds BOTH render permits. A same-instance parked
            // timeline can be settled without any device callback or new DLL.
            (void)host_.resumeParkedTimeline();
            if(offeredToAudio_&&(!latencyReprepare_.load(std::memory_order_acquire)||
                                latencyFromCheckpoint_||!active_->ready())){
                adoptOfferedAtExclusiveBoundary();
                serviceRecovery();
            }
            if(reprepare_.load(std::memory_order_acquire)||recoveryExhaustedForControl())
                return FreshState::rejected;
            // A genuinely changed PDC cannot enter the old prepared owner.
            // A verified replacement may nevertheless supply a new binary
            // receipt for detached Apply at a newly negotiated format.
            if(latencyFromCheckpoint_||!active_->ready())
                return captureDetachedCandidate(out);
            if(!latencyReprepare_.load(std::memory_order_acquire)&&
               (fault()!=Host::Fault::none||pending_||offeredToAudio_))
                return FreshState::pending;
        }
        if(offeredToAudio_){
            // No AUDIO reader can enter under the caller's permits. Settle
            // a completed adoption first. Otherwise only revoke a latency
            // candidate if its ORIGINAL authoritative source is still
            // healthy. Preserve a normal crash-recovery offer for reattach.
            if(receipt_.load(std::memory_order_acquire)!=0){
                serviceRecovery();
                if(offeredToAudio_)return FreshState::pending;
            }else{
                if(!latencyReprepare_.load(std::memory_order_acquire)||
                   latencyFromCheckpoint_||!active_->ready())return FreshState::rejected;
                if(!offered_.exchange(nullptr,std::memory_order_acq_rel))return FreshState::pending;
                offeredToAudio_=false;discardLatencyCandidate();
            }
        }
        const bool latency=latencyReprepare_.load(std::memory_order_acquire)||
            active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire);
        if(!latency){
            const auto status=prepareDetachedStateCapture();
            // A vendor notification may have arrived during the control
            // poll, after the initial latency test. Retry the detached path.
            if(status==FreshState::rejected&&!reprepare_.load(std::memory_order_acquire)&&
               (!active_->ready()||pending_||offeredToAudio_||
                latencyReprepare_.load(std::memory_order_acquire)||
                active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)))
                return FreshState::pending;
            if(status==FreshState::ready){
                // A worker listener may invalidate the scalar revision
                // during the copy. Retry the actual receipt, not stale bytes.
                try{getStateInformation(out);}
                catch(const std::runtime_error&){out.reset();return FreshState::pending;}
            }
            return status;
        }
        latencyReprepare_.store(true,std::memory_order_release);
        invalidateFreshState();
        if(latencyFromCheckpoint_||!active_->ready())return FreshState::rejected;
        // A detached session restores at its newly verified device format.
        // Do not start/retain a speculative worker at the obsolete format.
        if(pending_)discardLatencyCandidate();
        if(active_->shared()->editorOpen.load(std::memory_order_acquire))
            requestEditorClose();
        if(latencyStateReady_&&Clock::now()>=latencyStateExpires_)latencyStateReady_=false;
        serviceLatencyStateCapture();
        // The source can independently die during the state request.
        // Next detached poll enters supervised recovery, not a terminal NACK.
        if(latencyFromCheckpoint_||!active_->ready())return FreshState::pending;
        if(!latencySourceCurrent())return FreshState::pending;
        out=checkpoint_;
        if(!latencySourceCurrent()||Clock::now()>=latencyStateExpires_||out.isEmpty()){
            out.reset();latencyStateReady_=false;return FreshState::pending;
        }
        // Single-use receipt. Keep recovery checkpoint but require a new
        // verified capture for any subsequent detached transaction.
        latencyStateReady_=false;
        return FreshState::ready;
    }
    bool needsReprepare() const noexcept{return reprepare_.load(std::memory_order_acquire)||
        latencyReprepare_.load(std::memory_order_acquire);}
    Host::Fault fault() const noexcept{return host_.fault();}
    // CONTROL status includes revocation even before the next PCM block.
    // Do not latch FxInstance::processFaulted: its callback must continue
    // advancing the fallback timeline and adopt a valid replacement.
    bool runtimeUnavailableForControl() const noexcept {
        return needsReprepare()||fault()!=Host::Fault::none||
            !active_||!active_->shared()||active_->shared()->pcm.revoked();
    }
    bool recoveryExhaustedForControl() const noexcept {
        return recoveryBudget_.exhausted()&&!pending_&&!offeredToAudio_&&runtimeUnavailableForControl();
    }
    auto workerPerformance(std::uint64_t token) const noexcept{return workerPerformance_.snapshot(token);}
    std::uint64_t workerPerformanceGeneration() const noexcept{return workerGeneration_.load(std::memory_order_acquire);}
    // CONTROL-only, nonwaiting; use the existing control tick. No per-FX
    // timer/thread. Retry rate is bounded even for permanently broken DLLs.
    void serviceRecovery() {
        // Adoption alone is not recovery: a broken DLL can start normally
        // then hang on its very first processBlock. Require a generation-
        // matched valid wet receipt before reopening the restart budget.
        const auto proven=wetProofGeneration_.load(std::memory_order_acquire);
        if(!offeredToAudio_&&proven!=lastProvenGeneration_&&
           proven==workerGeneration_.load(std::memory_order_acquire)){
            lastProvenGeneration_=proven;
            recoveryBudget_.verifiedWet();
        }
        // AUDIO owns the offered mapping until its exact receipt, including
        // latency recovery. Keep its mapping pinned but continue supervision:
        // a worker can die while the device has no callback to consume it.
        if(offeredToAudio_){
            const int receipt=receipt_.exchange(0,std::memory_order_acq_rel);
            if(!receipt){
                if(pending_&&!pending_->serviceMessageHealth())pending_->requestTermination();
                return;
            }
            offeredToAudio_=false;
            if(receipt==1){
                active_->retireWithoutWait();
                active_=std::move(pending_);
                editorFaulted_=false;
                observedStateRevision_=active_->shared()->parameterRevision.load(std::memory_order_acquire);
                latencyFromCheckpoint_=false;latencyStateReady_=false;latencyCandidateVerified_=false;
                captureAfterClose_=false;invalidateFreshState();
                latencyReprepare_.store(false,std::memory_order_release);
                return;
            }
            // AUDIO rejected the offered mapping, so it was never adopted.
            // The old mapping/PDC is still authoritative. Retry at a bounded
            // rate (e.g. the candidate itself changed latency before adoption).
            discardLatencyCandidate();
            return;
        }
        // A latency change is not a crashed vendor. Keep its message thread
        // alive to capture the edited state; AUDIO retains the old PDC fallback.
        if(!reprepare_.load(std::memory_order_acquire)&&
           (latencyReprepare_.load(std::memory_order_acquire)||
            (!pending_&&active_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)))){
            latencyReprepare_.store(true,std::memory_order_release);
            invalidateFreshState();
            if(!latencyFromCheckpoint_){
                // Invalidate BEFORE polling a newer receipt. Otherwise an
                // updated checkpoint can accidentally authorize an older
                // already-started candidate in the same CONTROL tick.
                if(pending_&&!latencySourceCurrent())discardLatencyCandidate();
                serviceLatencyStateCapture();
            }
            serviceLatencyCandidate();
            return;
        }
        if(reprepare_.load(std::memory_order_acquire)){
            abandonControlGeneration();
            active_->requestTermination();
            if(pending_)pending_->requestTermination();
            return;
        }
        if(pending_){
            if(pending_->serviceStartup()){
                std::vector<RuntimeParameterIdentity> identities;
                // A replacement that dies or revokes latency during startup
                // is not a permanent incompatibility of the accepted owner.
                // Retain the verified checkpoint and retry at bounded cadence.
                if(!pending_->readParameterIdentities(identities)||
                   !pending_->serviceMessageHealth()||
                   pending_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)){
                    discardLatencyCandidate();return;
                }
                const bool same=identities.size()==parameters_.size()&&
                    std::equal(identities.begin(),identities.end(),parameters_.begin(),
                        [](const auto& id,const auto& p){return id==p.identity;});
                if(!same){
                    pending_->requestTermination();
                    reprepare_.store(true,std::memory_order_release);return;
                }
                if(pending_->shared()->latency.load(std::memory_order_acquire)!=vendorLatency_){
                    // Healthy replacement restored from verified checkpoint,
                    // but the immutable lease/PDC now needs a new owner.
                    latencyFromCheckpoint_=true;
                    latencyCandidateVerified_=true;
                    latencyReprepare_.store(true,std::memory_order_release);return;
                }
                offeredToAudio_=true;
                offeredWake_=pending_->wakeHandle();
                offered_.store(pending_->shared(),std::memory_order_release);
                return;
            }
            if(pending_->startupFailed()){
                pending_->requestTermination();
                if(!pending_->running()){
                    pending_.reset();nextAttempt_=Clock::now()+std::chrono::seconds(2);
                }
            }
            return;
        }
        // A live DSP timeline can remain active even if the controller is
        // slow. A transport discontinuity parks at a returned DSP boundary;
        // keep the same vendor instance/GUI if it proves progress.
        if((fault()==Host::Fault::none||fault()==Host::Fault::missedDeadline)&&
           active_->serviceMessageHealth(true)&&active_->serviceTimelineRecovery()){
            serviceEditorControl();return;
        }
        // CONTROL liveness is authoritative even with no PCM callbacks
        // (paused driver, offline capture, or a dead controller). Retire
        // the generation, start its replacement without waiting for AUDIO,
        // and keep the old mapping until exact adoption receipt.
        abandonControlGeneration();
        active_->requestTermination();
        // Persistent incompatible callbacks stay fail-silent without
        // launching workers repeatedly. A matching callback permits the
        // normal checkpoint-based replacement, never a stale wet receipt.
        if(active_->running()||quantumMismatch_.load(std::memory_order_acquire)||
           Clock::now()<nextAttempt_||!recoveryBudget_.tryLaunch())return;
        nextAttempt_=Clock::now()+std::chrono::seconds(2);
        auto candidate=std::make_unique<RuntimeVst3Process>();
        if(candidate->start(executable_,description_,rate_,frames_,checkpoint_,vendorLatency_))
            pending_=std::move(candidate);
    }
    // CONTROL only. Same-latency recovery swaps only the mailbox and
    // preserves the existing dry history, variable quantum FIFO and lease.
    // Only a genuinely different PDC needs canonical graph publication.
    bool latencyReplacementRequired() const noexcept {
        return latencyReprepare_.load(std::memory_order_acquire)&&!offeredToAudio_&&
            latencyCandidateVerified_&&pending_&&
            pending_->shared()->latency.load(std::memory_order_acquire)!=vendorLatency_;
    }
    std::unique_ptr<RuntimeVst3GraphProcessor> takeLatencyReplacement(bool allowChangedPdc=true) {
        if(!allowChangedPdc||!latencyReplacementRequired()||candidateCapturePending_||
           reprepare_.load(std::memory_order_acquire))return {};
        if(!pending_->ready()||pending_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)||
           (!latencyFromCheckpoint_&&!latencySourceCurrent())){
            discardLatencyCandidate();return {};
        }
        // The normal live graph publisher owns PDC change. Never transfer
        // a candidate with an outstanding detached CONTROL command.
        if(candidateStateCurrent())checkpoint_=std::move(candidateState_);
        candidateState_.reset();
        latencyCandidateVerified_=false;
        nextAttempt_=Clock::now()+std::chrono::seconds(2);
        auto replacement=create(executable_,description_,rate_,frames_,checkpoint_,std::move(pending_),fallback_,
            variable_?QuantumMode::variable:QuantumMode::fixed);
        if(replacement){
            // PDC migration is internal to the logical insert, not a manual
            // replacement. Preserve crash history and require new wet proof.
            replacement->recoveryBudget_=recoveryBudget_;
            replacement->wetProofGeneration_.store(0,std::memory_order_relaxed);
            replacement->lastProvenGeneration_=0;
            replacement->unprovenGeneration_=1;
        }
        return replacement;
    }
    // CONTROL, fresh unpublished replacement only. Continue feeding the
    // worker but hold its output locally while the canonical PDC migrates.
    // A finite sample countdown (not a retained graph pointer) also works
    // if an explicit stopped edit supersedes this graph.
    void prepareRecoveryRetimeHold(int frames) noexcept {
        recoveryHoldFrames_=std::max(0,frames);
    }
    // CONTROL visibility for exact generation regression; never expose
    // worker mappings to the WebView or an external callback.
    const RuntimeVst3Shared* activeSharedForControl() const noexcept{return active_->shared();}
    bool replacementOfferedForControl() const noexcept{return offeredToAudio_;}
    const RuntimeVst3Shared* pendingSharedForControl() const noexcept{return pending_?pending_->shared():nullptr;}
private:
    // AUDIO or the detached CONTROL transaction holding both render
    // permits. No synthetic PCM, sequence advance, or history reset.
    void adoptOfferedAtExclusiveBoundary() noexcept {
        if(auto* next=offered_.exchange(nullptr,std::memory_order_acq_rel)){
            const bool replaced=host_.replaceFaultedMailbox(next->pcm,vendorLatency_);
            if(replaced){
                host_.setWakeNotification(&RuntimeVst3Process::signalPcm,offeredWake_);
                unprovenGeneration_=workerGeneration_.fetch_add(1,std::memory_order_release)+1;
            }
            // Release receipt only after host has stopped using old mapping.
            receipt_.store(replaced?1:2,std::memory_order_release);
        }
    }
    void renderQuantum(float* left,float* right) noexcept {
        adoptOfferedAtExclusiveBoundary();
        const auto token=armix::rt::PerformanceObservation::current();
        const auto rendered=host_.render(left,right,static_cast<std::uint32_t>(frames_),token);
        if(unprovenGeneration_&&rendered.result==Host::Result::wet){
            wetProofGeneration_.store(unprovenGeneration_,std::memory_order_release);
            unprovenGeneration_=0; // at most one atomic publication per generation
        }
        if(rendered.workerToken&&rate_>0.)
            workerPerformance_.observe(rendered.workerToken,rendered.workerNs,static_cast<std::uint64_t>(1e9*frames_/rate_),static_cast<std::uint64_t>(frames_));
        if(rendered.result==Host::Result::reprepareRequired)
            reprepare_.store(true,std::memory_order_release);
        // A missed wet block cannot be reconstructed. Bridge from the last
        // emitted sample with a bounded convex ramp, not stale vendor PCM.
        // Recovery uses the same ramp after the parent-aligned delay warmup.
        if(recoveryHoldFrames_>0){
            recoveryHoldFrames_=std::max(0,recoveryHoldFrames_-frames_);
            std::fill_n(left,frames_,0.f);std::fill_n(right,frames_,0.f);
            previousWet_=false;remaining_=0;lastL_=lastR_=0.f;
            return;
        }
        const bool wet=rendered.result==Host::Result::wet;
        if(wet!=previousWet_){
            anchorL_=lastL_;anchorR_=lastR_;remaining_=transitionSamples_;
            previousWet_=wet;
        }
        for(int i=0;i<frames_&&remaining_>0;++i){
            const float a=static_cast<float>(transitionSamples_-remaining_+1)/static_cast<float>(transitionSamples_);
            left[i]=anchorL_*(1.f-a)+left[i]*a;
            right[i]=anchorR_*(1.f-a)+right[i]*a;
            --remaining_;
        }
        lastL_=left[frames_-1];lastR_=right[frames_-1];
    }
    struct ParameterEdit {
        RuntimeParameterIdentity identity;float desired=0.f;bool dirty=false;
        uint64_t midiTicket=0,midiGeneration=0,settledTicket=0;bool settledOk=false;float settledValue=0;
        std::shared_ptr<std::atomic<uint64_t>> midiFence{};
    };
    float parameterValue(const RuntimeParameterIdentity& identity) const noexcept {
        return active_->shared()->parameterValues[static_cast<std::size_t>(identity.index)].load(std::memory_order_acquire);
    }
    void invalidateFreshState() noexcept {
        freshStateReady_=false;
        if(active_)active_->releaseOrbitCaptureHold();
    }
    bool parameterWorkPending() const noexcept {
        return queuedOrbit_||orbitStopRequested_||editorCommand_==7||editorCommand_==8||editorCommand_==5||std::any_of(parameters_.begin(),parameters_.end(),
            [](const auto& p){return p.dirty;});
    }
    // Unacknowledged commands belong to the dead CONTROL generation.
    // Do not replay a setter whose delivery is unknown, even when the
    // replacement has the same stable parameter IDs and accepted PDC.
    // Keep the last verified binary checkpoint, never a stale Save receipt.
    void abandonControlGeneration() noexcept {
        if(editorResult_==EditorResult::pending)editorResult_=EditorResult::rejected;
        if(orbitResult_==OrbitResult::pending)orbitResult_=OrbitResult::rejected;
        orbitStopRequested_=false;queuedOrbit_.reset();orbitState_=juce::var();
        invalidateFreshState();
        projectState_.reset();projectTicket_=projectInFlightTicket_=0;
        if(editorCommand_==5)++rejectedParameterWrites_;
        inflightMidiTicket_=0;
        for(auto& p:parameters_){
            if(p.dirty){p.dirty=false;++rejectedParameterWrites_;}
            p.midiTicket=0;p.midiFence.reset();p.settledTicket=0;p.settledOk=false;
        }
        editorCommand_=0;closeRequested_=false;editorWasOpen_=false;captureAfterClose_=false;
        latencyStateReady_=false;
    }
    bool latencySourceCurrent() const noexcept {
        return latencyStateReady_&&active_->ready()&&!editorCommand_&&editorResult_!=EditorResult::pending&&!closeRequested_&&
            !parameterWorkPending()&&!active_->shared()->editorOpen.load(std::memory_order_acquire)&&
            active_->shared()->parameterRevision.load(std::memory_order_acquire)==latencyStateRevision_;
    }
    bool candidateStateCurrent() const noexcept {
        return latencyFromCheckpoint_&&latencyReplacementRequired()&&!active_->ready()&&
            !candidateCapturePending_&&!candidateState_.isEmpty()&&pending_->ready()&&
            !pending_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)&&
            !pending_->shared()->editorOpen.load(std::memory_order_acquire)&&
            pending_->shared()->parameterRevision.load(std::memory_order_acquire)==candidateStateRevision_&&
            Clock::now()<candidateStateExpires_;
    }
    // Detached CONTROL owns both render permits. The replacement has a
    // different immutable PDC and is NEVER offered to the old PCM host.
    // Poll a generation-specific, single-use binary receipt instead.
    FreshState captureDetachedCandidate(juce::MemoryBlock& out) {
        if(!latencyFromCheckpoint_||!latencyReplacementRequired()||active_->ready())
            return FreshState::pending;
        if(candidateStateCurrent()){
            out=candidateState_;
            if(!candidateStateCurrent()){
                out.reset();candidateState_.reset();return FreshState::pending;
            }
            checkpoint_=std::move(candidateState_);candidateState_.reset();
            return FreshState::ready;
        }
        candidateState_.reset();
        if(!candidateCapturePending_){
            if(!pending_->beginControl(RuntimeVst3Shared::captureState)){
                discardLatencyCandidate();return FreshState::pending;
            }
            candidateCapturePending_=true;
        }
        return FreshState::pending;
    }
    void discardLatencyCandidate() noexcept {
        // Caller has proven the mapping was never adopted by AUDIO.
        pending_.reset();latencyCandidateVerified_=false;
        candidateCapturePending_=false;candidateState_.reset();
        nextAttempt_=Clock::now()+std::chrono::seconds(2);
    }
    void serviceLatencyCandidate() {
        if(!latencyFromCheckpoint_&&!latencySourceCurrent())return;
        if(!pending_){
            if((latencyFromCheckpoint_&&active_->running())||Clock::now()<nextAttempt_||
               (latencyFromCheckpoint_&&!recoveryBudget_.tryLaunch()))return;
            nextAttempt_=Clock::now()+std::chrono::seconds(2);
            auto candidate=std::make_unique<RuntimeVst3Process>();
            if(candidate->start(executable_,description_,rate_,frames_,checkpoint_,vendorLatency_))
                pending_=std::move(candidate);
            return;
        }
        if(!pending_->serviceStartup()){
            if(pending_->startupFailed())discardLatencyCandidate();
            return;
        }
        if(!pending_->serviceMessageHealth()||pending_->shared()->pcm.latencyChanged.load(std::memory_order_acquire)){
            discardLatencyCandidate();return;
        }
        // Read and validate immutable identity once, not on every UI tick
        // while a different-PDC candidate waits for graph admission.
        if(!latencyCandidateVerified_){
            std::vector<RuntimeParameterIdentity> identities;
            if(!pending_->readParameterIdentities(identities)||identities.size()!=parameters_.size()||
               !std::equal(identities.begin(),identities.end(),parameters_.begin(),
                   [](const auto& id,const auto& p){return id==p.identity;})){
                discardLatencyCandidate();return;
            }
            latencyCandidateVerified_=true;
        }
        if(!latencyFromCheckpoint_&&!latencySourceCurrent()){
            discardLatencyCandidate();return;
        }
        // Supervise a detached state command even if device callbacks
        // resume before the next capture poll. A live retime can take the
        // prepared candidate only after this command is terminal.
        if(candidateCapturePending_){
            using Result=RuntimeVst3Process::ControlResult;
            auto receipt=pending_->pollControl();
            if(receipt.result==Result::pending)return;
            candidateCapturePending_=false;
            if(receipt.result==Result::expired){discardLatencyCandidate();return;}
            if(receipt.result==Result::accepted&&!receipt.state.isEmpty()&&
               !pending_->shared()->editorOpen.load(std::memory_order_acquire)&&
               receipt.stateRevision==pending_->shared()->parameterRevision.load(std::memory_order_acquire)){
                candidateState_=std::move(receipt.state);
                candidateStateRevision_=receipt.stateRevision;
                candidateStateExpires_=Clock::now()+std::chrono::seconds(10);
            }
        }
        if(pending_->shared()->latency.load(std::memory_order_acquire)==vendorLatency_&&
           (fault()!=Host::Fault::none||active_->shared()->pcm.revoked())&&
           !quantumMismatch_.load(std::memory_order_acquire)){
            offeredToAudio_=true;
            offeredWake_=pending_->wakeHandle();
                offered_.store(pending_->shared(),std::memory_order_release);
        }
    }
    void serviceLatencyStateCapture() {
        using Result=RuntimeVst3Process::ControlResult;
        invalidateFreshState();
        if(!active_->serviceMessageHealth()){
            // A later independent crash follows the normal last-verified
            // checkpoint recovery policy, never claims a fresh receipt.
            abandonControlGeneration();
            active_->requestTermination();
            latencyFromCheckpoint_=true;
            return;
        }
        if(editorCommand_==6){
            auto receipt=active_->pollControl();
            if(receipt.result==Result::pending)return;
            editorCommand_=0;
            if(receipt.result==Result::expired){active_->requestTermination();return;}
            if(receipt.result==Result::accepted&&!receipt.state.isEmpty()&&
               !active_->shared()->editorOpen.load(std::memory_order_acquire)&&
               receipt.stateRevision==active_->shared()->parameterRevision.load(std::memory_order_acquire)){
                checkpoint_=std::move(receipt.state);latencyStateRevision_=receipt.stateRevision;latencyStateReady_=true;
                latencyStateExpires_=Clock::now()+std::chrono::seconds(10);
            }else{
                latencyStateReady_=false;checkpointNotBefore_=Clock::now()+std::chrono::seconds(1);
            }
            return;
        }
        if(editorCommand_||editorResult_==EditorResult::pending||closeRequested_||parameterWorkPending()){
            serviceEditorControl();return;
        }
        if(active_->shared()->editorOpen.load(std::memory_order_acquire))return; // preserve editor intent
        if(latencyStateReady_&&active_->shared()->parameterRevision.load(std::memory_order_acquire)==latencyStateRevision_)return;
        latencyStateReady_=false;
        if(Clock::now()>=checkpointNotBefore_&&active_->beginControl(RuntimeVst3Shared::captureState))editorCommand_=6;
    }
    void serviceEditorControl() {
        using Result=RuntimeVst3Process::ControlResult;
        const auto revision=active_->shared()->parameterRevision.load(std::memory_order_acquire);
        if(revision!=observedStateRevision_){
            observedStateRevision_=revision;
            // Vendor-originated non-parameter/state edits also need a
            // checkpoint. Coalesce without pushing an existing retry back.
            if(!captureAfterClose_){
                captureAfterClose_=true;
                checkpointNotBefore_=Clock::now()+std::chrono::milliseconds(250);
            }
        }
        // A stale single-use Save receipt must not suppress a later
        // recovery checkpoint after expiry or a vendor revision change.
        if(freshStateReady_&&(Clock::now()>=freshStateExpires_||
           active_->shared()->parameterRevision.load(std::memory_order_acquire)!=freshStateRevision_))
            invalidateFreshState();
        if(!projectState_.isEmpty()&&Clock::now()>=projectStateExpires_)projectState_.reset();
        if(editorCommand_){
            auto receipt=active_->pollControl(true);
            if(receipt.result==Result::pending){
                if(editorResult_==EditorResult::pending&&active_->controllerStalled()){
                    editorFaulted_=true;editorResult_=EditorResult::rejected;
                    // A rejected first open can still return a real HWND.
                    // Retain the CONTROL slot and close a late window on
                    // this generation, never revoke its independent PCM.
                    // A failed focus of an already-open editor is different.
                    if(editorCommand_==1&&!editorAlreadyOpen_)closeRequested_=true;
                }
                return;
            }
            const int command=std::exchange(editorCommand_,0);
            if(command==1){
                const bool opened=receipt.result==Result::accepted&&active_->shared()->editorOpen.load(std::memory_order_acquire);
                if(editorResult_==EditorResult::pending){
                    editorFaulted_=!opened;
                    editorResult_=opened&&!closeRequested_?EditorResult::accepted:EditorResult::rejected;
                }else if(opened&&!closeRequested_){
                    // A late focus of an existing editor can clear the
                    // transient warning, but cannot rewrite its receipt.
                    editorFaulted_=false;
                }
            }
            if(command==7){
                orbitResult_=receipt.result==Result::accepted?OrbitResult::accepted:OrbitResult::rejected;
                orbitState_=std::move(receipt.orbitState);
                if(receipt.result!=Result::accepted&&orbitActive())orbitStopRequested_=true;
                if(!orbitActive()){captureAfterClose_=true;checkpointNotBefore_=Clock::now()+std::chrono::milliseconds(250);}
            }
            if(command==8){
                if(receipt.result!=Result::accepted||orbitActive()){
                    abandonControlGeneration();active_->requestTermination();return;
                }
                orbitStopRequested_=false;captureAfterClose_=true;
                checkpointNotBefore_=Clock::now()+std::chrono::milliseconds(250);
            }
            if(command==5){
                auto& parameter=parameters_[inflightParameter_];
                parameter.settledTicket=inflightMidiTicket_;
                parameter.settledOk=inflightMidiTicket_&&receipt.result==Result::accepted;
                parameter.settledValue=parameterValue(parameter.identity);
                inflightMidiTicket_=0;
                if(receipt.result==Result::accepted){
                    ++acceptedParameterWrites_;
                    captureAfterClose_=true;
                    checkpointNotBefore_=Clock::now()+std::chrono::milliseconds(250);
                }else ++rejectedParameterWrites_;
            }
            if(receipt.result==Result::expired){
                abandonControlGeneration();active_->requestTermination();return;
            }
            if(command==2&&receipt.result==Result::accepted){
                editorFaulted_=false;captureAfterClose_=true;
            }
            if(command==9){
                // The accepted worker receipt is a coherent point-in-time
                // state from THIS exact generation/ticket, even if the GUI
                // subsequently moved. Release the Orbit state hold now.
                active_->releaseOrbitCaptureHold();
                if(projectInFlightTicket_==projectTicket_&&
                   projectInFlightGeneration_==projectGeneration_&&
                   projectGeneration_==workerGeneration_.load(std::memory_order_acquire)&&
                   receipt.result==Result::accepted&&!receipt.state.isEmpty()){
                    // This exact worker snapshot is also the latest verified
                    // recovery state, even if the editor stays open. Keep
                    // future revision-driven checkpoint scheduling intact.
                    checkpoint_=receipt.state;
                    projectState_=std::move(receipt.state);
                    projectStateExpires_=Clock::now()+std::chrono::seconds(10);
                }
                projectInFlightTicket_=0;
            }
            const bool stateCommand=command==3||command==4;
            const bool validState=stateCommand&&receipt.result==Result::accepted&&!receipt.state.isEmpty()&&
                receipt.stateRevision==active_->shared()->parameterRevision.load(std::memory_order_acquire);
            if(command==4&&!validState)invalidateFreshState();
            if(stateCommand&&!validState){
                // A rejected/empty/raced capture is not a new checkpoint.
                // Preserve the last good bytes and retry off AUDIO at a
                // bounded rate; a returned error must not lose recovery intent.
                captureAfterClose_=true;
                checkpointNotBefore_=Clock::now()+std::chrono::seconds(1);
            }
            if(validState){
                checkpoint_=std::move(receipt.state);
                captureAfterClose_=false;
                if(command==4){
                    if(!parameterWorkPending()&&(!orbitActive()||
                       (active_->shared()->orbitHeld.load(std::memory_order_acquire)&&
                        active_->shared()->orbitCaptureHold.load(std::memory_order_acquire)))){
                        freshStateReady_=true;freshStateRevision_=receipt.stateRevision;
                        freshStateExpires_=Clock::now()+std::chrono::seconds(10);
                    }else invalidateFreshState();
                }
            }
        }
        const bool open=active_->shared()->editorOpen.load(std::memory_order_acquire)!=0;
        if(open!=editorWasOpen_)invalidateFreshState();
        if(editorWasOpen_&&!open)captureAfterClose_=true;
        editorWasOpen_=open;
        if(active_->controllerStalled()){
            if(editorResult_==EditorResult::pending){editorFaulted_=true;editorResult_=EditorResult::rejected;}
            return; // no new vendor message while the previous owner is stalled
        }
        if(editorResult_==EditorResult::pending&&!closeRequested_){
            if(editorControlReady()&&active_->beginControl(RuntimeVst3Shared::openEditor)){
                editorAlreadyOpen_=open;
                editorCommand_=1;
            }else if(!editorControlReady())editorResult_=EditorResult::rejected;
        }else if(orbitStopRequested_){
            if(!orbitActive())orbitStopRequested_=false;
            else{
                RuntimeOrbitRequest request;request.action=RuntimeOrbitRequest::stop;request.slot=orbitSlot_;
                if(active_->beginOrbit(request))editorCommand_=8;
                else {abandonControlGeneration();active_->requestTermination();return;}
            }
        }else if(closeRequested_){
            if(!open){closeRequested_=false;editorFaulted_=false;}
            else if(active_->beginControl(RuntimeVst3Shared::closeEditor)){
                editorCommand_=2;closeRequested_=false;
            }
        }else if(queuedOrbit_){
            const auto request=*queuedOrbit_;queuedOrbit_.reset();
            if(parameterControlReady()&&active_->beginOrbit(request))editorCommand_=7;
            else orbitResult_=OrbitResult::rejected;
        }else if(!parameters_.empty()&&parameterWorkPending()){
            // One command per control tick, round-robin over bounded latest
            // scalar intents. Never overwrite an in-flight worker receipt.
            for(std::size_t n=0;n<parameters_.size();++n){
                const auto i=(parameterCursor_+n)%parameters_.size();
                auto& p=parameters_[i];if(!p.dirty)continue;
                if(p.midiTicket&&(!p.midiFence||p.midiFence->load(std::memory_order_acquire)!=p.midiGeneration)){
                    p.settledTicket=p.midiTicket;p.settledOk=false;p.midiTicket=0;p.midiFence.reset();p.dirty=false;
                    ++rejectedParameterWrites_;continue;
                }
                if(active_->beginControl(RuntimeVst3Shared::writeParameter,
                       static_cast<std::uint32_t>(p.identity.index),p.desired)){
                    p.dirty=false;inflightParameter_=i;editorCommand_=5;
                    inflightMidiTicket_=p.midiTicket;inflightMidiValue_=p.desired;p.midiTicket=0;p.midiFence.reset();
                    parameterCursor_=(i+1)%parameters_.size();
                }
                break;
            }
        }else if(!latencyReprepare_.load(std::memory_order_acquire)&&captureAfterClose_&&!freshStateReady_&&!open&&!orbitActive()&&
                 Clock::now()>=checkpointNotBefore_&&active_->beginControl(RuntimeVst3Shared::captureState)){
            editorCommand_=3;captureAfterClose_=false;
        }
    }
    RuntimeVst3GraphProcessor(const juce::File& executable,
            const juce::PluginDescription& description,double rate,int frames,
            const juce::MemoryBlock& checkpoint,std::unique_ptr<RuntimeVst3Process> prepared,
            Host::Fallback fallback,std::vector<RuntimeParameterIdentity> identities,QuantumMode mode)
        : juce::AudioPluginInstance(BusesProperties()
                .withInput("Input",juce::AudioChannelSet::stereo(),true)
                .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
          executable_(executable),description_(description),rate_(rate),frames_(frames),
          checkpoint_(checkpoint),active_(std::move(prepared)),fallback_(fallback),
          vendorLatency_(active_->shared()->latency.load(std::memory_order_acquire)),
          host_(active_->shared()->pcm,static_cast<std::uint32_t>(frames_),
                fallback_,vendorLatency_,Host::LatePolicy::preserveTimeline),
          variable_(mode==QuantumMode::variable?std::make_unique<QuantumAdapter>(static_cast<std::uint32_t>(frames_)):nullptr),
          transitionSamples_(std::clamp(static_cast<int>(rate_*0.0015),16,256)) {
        host_.setWakeNotification(&RuntimeVst3Process::signalPcm,active_->wakeHandle());
        observedStateRevision_=active_->shared()->parameterRevision.load(std::memory_order_acquire);
        parameters_.reserve(identities.size());
        for(auto& identity:identities)parameters_.push_back({std::move(identity)});
        setRateAndBufferSizeDetails(rate_,frames_);
        setLatencySamples(static_cast<int>(variable_?
            QuantumAdapter::preparedLatency(static_cast<std::uint32_t>(frames_),vendorLatency_):
            host_.latencySamples()));
    }
    const juce::File executable_;
    const juce::PluginDescription description_;
    const double rate_;
    const int frames_;
    juce::MemoryBlock checkpoint_; // last verified worker binary, never a fresh save
    std::unique_ptr<RuntimeVst3Process> active_,pending_;
    Host::Fallback fallback_; // set only before the first publication
    const std::uint32_t vendorLatency_;
    Host host_;
    armix::rt::PerformanceObservation workerPerformance_;
    std::atomic<std::uint64_t> workerGeneration_{1},wetProofGeneration_{1};
    std::uint64_t unprovenGeneration_=0; // exclusive PCM/detached adoption owner
    std::uint64_t lastProvenGeneration_=1; // CONTROL only
    std::unique_ptr<QuantumAdapter> variable_; // prepared once on CONTROL
    std::atomic<RuntimeVst3Shared*> offered_{nullptr};
    HANDLE offeredWake_=nullptr; // published with offered_, retained until adoption receipt
    std::atomic<int> receipt_{0};
    std::atomic<bool> reprepare_{false},quantumMismatch_{false},latencyReprepare_{false};
    bool latencyFromCheckpoint_=false,latencyStateReady_=false,latencyCandidateVerified_=false;
    std::uint64_t latencyStateRevision_=0;
    // Only allocated when a detached changed-PDC recovery receipt exists.
    juce::MemoryBlock candidateState_;
    bool candidateCapturePending_=false;
    std::uint64_t candidateStateRevision_=0;
    Clock::time_point candidateStateExpires_{};
    static_assert(std::atomic<RuntimeVst3Shared*>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    bool offeredToAudio_=false;
    int editorCommand_=0;
    EditorResult editorResult_=EditorResult::idle;
    bool editorFaulted_=false,editorAlreadyOpen_=false;
    OrbitResult orbitResult_=OrbitResult::idle;
    juce::var orbitState_;
    std::optional<RuntimeOrbitRequest> queuedOrbit_;
    int orbitSlot_=-1;
    bool orbitStopRequested_=false;
    bool closeRequested_=false,captureAfterClose_=false,editorWasOpen_=false;
    bool freshStateReady_=false;
    juce::MemoryBlock projectState_;
    std::uint64_t projectTicket_=0,projectGeneration_=0,projectInFlightTicket_=0,projectInFlightGeneration_=0;
    Clock::time_point projectStateExpires_{};
    Clock::time_point freshStateExpires_{},checkpointNotBefore_{},latencyStateExpires_{};
    std::uint64_t freshStateRevision_=0,observedStateRevision_=0;
    std::uint64_t checkpointObservedGeneration_=0,checkpointObservedRevision_=0;
    std::vector<ParameterEdit> parameters_;
    std::size_t parameterCursor_=0,inflightParameter_=0;
    std::uint64_t acceptedParameterWrites_=0,rejectedParameterWrites_=0,midiSerial_=0,inflightMidiTicket_=0;
    float inflightMidiValue_=0;
    Clock::time_point nextAttempt_{};
    RuntimeFxRecoveryBudget recoveryBudget_;
    const int transitionSamples_;
    int remaining_=0,recoveryHoldFrames_=0;
    bool previousWet_=false;
    float anchorL_=0.f,anchorR_=0.f,lastL_=0.f,lastR_=0.f;
};
} // namespace armix::vst
#endif
