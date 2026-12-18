// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "../engine/core/RuntimeFxMailbox.h"
#include "../engine/core/RuntimeFxProcessWin.h"
#include "VstBusLayout.h"
#include "Vst3ScanIsolation.h"
#include "NativePresetArchive.h"
#include "NativeFxParameterHotkey.h"
#include "VstOrbitState.h"
#include "../tools/rappson/HostChrome.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <memory>
#include <cmath>

namespace armix::vst {
// Actual VST3 worker transport. No device manager, secondary mixer, updater
// or WebView in this process. This is not a privilege/security sandbox.
struct RuntimeOrbitRequest final {
    enum Action : std::uint32_t { inspect,start,stop };
    Action action=inspect;
    int slot=-1,shape=-1,azimuth=-1,distance=-1,elevation=-1;
    double seconds=20.,nearValue=20.,farValue=70.;
    bool reverse=false,metres=false;
    bool valid() const noexcept {
        if(action!=inspect&&action!=start&&action!=stop)return false;
        if(slot<0||slot>=8)return false;
        if(action!=start)return shape==-1||armix::core::validOrbitShape(shape);
        return armix::core::validOrbitShape(shape)&&azimuth>=0&&distance>=-1&&elevation>=-1&&
            std::isfinite(seconds)&&seconds>=2.&&seconds<=180.&&
            std::isfinite(nearValue)&&std::isfinite(farValue)&&
            nearValue>=0.&&farValue>=nearValue&&farValue<=(metres?10000.:100.);
    }
};
struct RuntimeVst3Shared final {
    static constexpr std::uint32_t protocol=0x4152583du;
    static constexpr std::size_t maxFrames=8192;
    enum Status : std::uint32_t { starting, ready, failed, stopped };
    std::uint32_t version=protocol,frames=0,minimumLatency=0;
    double rate=0.;
    // Effective prepared latency includes an optional recovery-only pad.
    // Native latency is published separately for diagnosis/verification.
    std::atomic<std::uint32_t> status{starting},stopRequested{0},latency{0},nativeLatency{0};
    // Single CONTROL request owner and single worker message-thread consumer.
    // The DSP thread never touches these fields or waits for a receipt.
    enum Control : std::uint32_t { readParameter,writeParameter,captureState,openEditor,closeEditor,orbitCommand };
    enum ControlStatus : std::uint32_t { controlIdle,controlQueued,controlRunning,controlDone,controlRejected };
    std::atomic<std::uint32_t> controlStatus{controlIdle},parameterCount{0};
    std::atomic<std::uint32_t> messageHeartbeat{0},editorAvailable{0},editorOpen{0};
    std::uint32_t controlKind=readParameter,controlIndex=0;
    float controlValue=0.f,controlReadback=0.f;
    RuntimeOrbitRequest orbitRequest{};
    std::atomic<std::uint32_t> orbitActive{0},orbitCaptureHold{0},orbitHeld{0};
    std::uint64_t controlSequence=0,controlReceipt=0,stateRevision=0;
    // Parameter readbacks are scalar receipts, not PCM or a second command
    // queue. Worker listeners may run on its DSP thread; lock-free stores only.
    static constexpr int maxParameters=armix::hotkey::FxParameterPolicy::maxParameters;
    std::array<std::atomic<float>,maxParameters> parameterValues{};
    std::atomic<std::uint64_t> parameterRevision{0};
    std::atomic<int> lastTouched{-1};
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    RuntimeFxMailbox<maxFrames> pcm;
};
using RuntimeVst3ProcessTransport=RuntimeFxProcessWin<RuntimeVst3Shared>;
struct RuntimeParameterIdentity {
    juce::String id,name;
    int index=-1,steps=0;
    bool discrete=false;
    bool operator==(const RuntimeParameterIdentity&) const = default;
};
inline constexpr const char* runtimeVst3WorkerFlag="--arsonmix-vst3-runtime-worker";
inline bool validRuntimeNonce(const juce::String& nonce) {
    return nonce.length()==32&&nonce.retainCharacters("0123456789abcdefABCDEF")==nonce;
}
inline std::wstring runtimeMappingName(const juce::String& nonce) {
    return std::wstring(L"Local\\ArSonMixRuntimeVst3-")+nonce.toWideCharPointer();
}
inline juce::File runtimeRequestDirectory(const juce::String& nonce) {
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("arsonmix-vst3-runtime-"+nonce);
}

// One control-side prepared process lease. Host audio only sees pcm and
// its RuntimeFxHost, never this object. Launch returns immediately after
// starting the supervised worker; readiness is polled off the audio thread.
class RuntimeVst3Process final {
public:
    RuntimeVst3Process()=default;
    RuntimeVst3Process(const RuntimeVst3Process&)=delete;
    RuntimeVst3Process& operator=(const RuntimeVst3Process&)=delete;
    // Every failed, abandoned or retired prepared owner (including
    // exceptions during graph construction) must be nonwaiting by default.
    // Explicit stopWorker is reserved for attended shutdown/test control.
    ~RuntimeVst3Process(){ retireWithoutWait(); }
    bool start(const juce::File& executable,const juce::PluginDescription& description,
               double rate,int frames,const juce::MemoryBlock& state={},
               std::uint32_t minimumLatency=0) {
        if(transport_.shared()||!std::isfinite(rate)||rate<8000.||rate>384000.||
            frames<1||frames>static_cast<int>(RuntimeVst3Shared::maxFrames)||
            !RuntimeFxHost<RuntimeVst3Shared::maxFrames>::preparedLatency(
                static_cast<std::uint32_t>(frames),minimumLatency)||
            state.getSize()>storage::NativePresetArchive::maxStateBytes||
            description.isInstrument||!juce::File::isAbsolutePath(description.fileOrIdentifier)||
            !ScanIsolation::validDescription(description,description.fileOrIdentifier)||
            !juce::File(description.fileOrIdentifier).exists())return false;
        nonce_=juce::Uuid().toString().removeCharacters("-{}");
        directory_=runtimeRequestDirectory(nonce_);
        if(!validRuntimeNonce(nonce_)||directory_.exists()||directory_.createDirectory().failed())return false;
        ownsDirectory_=true;
        const auto xml=description.createXml()->toString();
        if(xml.getNumBytesAsUTF8()>ScanIsolation::maxBytes||xml.contains("<!")||
            !directory_.getChildFile("plugin.xml").replaceWithText(xml)||
            (state.getSize()&&!directory_.getChildFile("state.bin").replaceWithData(state.getData(),state.getSize()))||
            !transport_.create(runtimeMappingName(nonce_),runtimeMappingName(nonce_)+L"-pcm")) {stop();return false;}
        auto* shared=transport_.shared();
        shared->rate=rate;shared->frames=static_cast<std::uint32_t>(frames);
        shared->minimumLatency=minimumLatency;
        auto args=juce::String(runtimeVst3WorkerFlag)+" "+nonce_;
        if(!transport_.launch(executable.getFullPathName().toWideCharPointer(),args.toWideCharPointer())){
            stop();return false;
        }
        started_=lastHeartbeatAt_=std::chrono::steady_clock::now();
        lastHeartbeat_=0;heartbeatObserved_=false;messageStalled_=false;controlStalled_=false;
        observedResyncTicket_=0;
        return true;
    }
    static juce::String captureInitialStateOnIo(const juce::File& executable,
            const juce::PluginDescription& description,double rate,int frames,juce::MemoryBlock& out) {
        out.reset();
        RuntimeVst3Process worker;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
        if(!worker.start(executable,description,rate,frames))return "Isolated VST3 worker launch failed";
        while(!worker.serviceStartup()){
            if(worker.startupFailed()||std::chrono::steady_clock::now()>=deadline)
                return "Isolated VST3 preparation failed or timed out";
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if(!worker.beginControl(RuntimeVst3Shared::captureState))
            return "Isolated VST3 initial state request rejected";
        for(;;){
            auto receipt=worker.pollControl();
            if(receipt.result!=ControlResult::pending){
                if(!worker.initialStateReceiptCurrent(receipt))
                    return "Isolated VST3 initial state receipt rejected";
                out=std::move(receipt.state);return {};
            }
            if(std::chrono::steady_clock::now()>=deadline||!worker.serviceMessageHealth())
                return "Isolated VST3 initial state timed out";
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    RuntimeVst3Shared* shared() const noexcept {return transport_.shared();}
    HANDLE wakeHandle() const noexcept {return transport_.wakeHandle();}
    static void signalPcm(void* handle) noexcept {if(handle)(void)SetEvent(handle);}
    bool running() const noexcept {return transport_.running();}
    std::uint32_t workerPid() const noexcept {return transport_.pid();}
    bool ready() const noexcept {
        return !terminationRequested_&&!controlExpired_&&running()&&shared()&&
            !shared()->pcm.workerRevoked.load(std::memory_order_acquire)&&
            !shared()->stopRequested.load(std::memory_order_acquire)&&
            shared()->status.load(std::memory_order_acquire)==RuntimeVst3Shared::ready;
    }
    // CONTROL polling only. A non-returning constructor/state restore is
    // bounded even before an audio owner exists.
    bool serviceStartup() noexcept {
        if(ready())return true;
        if(startupFailed())requestTermination();
        return false;
    }
    bool startupFailed() const noexcept {
        return !shared()||terminationRequested_||!running()||
            shared()->status.load(std::memory_order_acquire)==RuntimeVst3Shared::failed||
            (!ready()&&std::chrono::steady_clock::now()-started_>=std::chrono::seconds(15));
    }
    void requestTermination() noexcept {
        if(terminationRequested_)return;
        terminationRequested_=true;
        if(auto* s=shared()){
            s->pcm.workerRevoked.store(1,std::memory_order_release);
            s->stopRequested.store(1,std::memory_order_release);
        }
        transport_.requestTermination();
    }
    // CONTROL poll only. A stuck editor/controller may leave DSP alive.
    // A heartbeat timeout is independent of PCM receipt/deadline failures.
    // Active PCM and controller liveness are independent. A hung GUI must
    // not kill otherwise valid audio. Startup/retiming still use strict mode.
    bool serviceMessageHealth(bool preserveLiveDsp=false) noexcept {
        if(!ready())return false;
        const auto now=std::chrono::steady_clock::now();
        const auto beat=shared()->messageHeartbeat.load(std::memory_order_acquire);
        if(!heartbeatObserved_||beat!=lastHeartbeat_){
            heartbeatObserved_=true;lastHeartbeat_=beat;lastHeartbeatAt_=now;messageStalled_=false;return true;
        }
        const auto budget=controlPending_&&controlKind_==RuntimeVst3Shared::openEditor?
            std::chrono::seconds(15):std::chrono::seconds(5);
        if(now-lastHeartbeatAt_>=budget){
            messageStalled_=true;
            if(preserveLiveDsp)return true;
            requestTermination();return false;
        }
        return true;
    }
    bool controllerStalled() const noexcept {return messageStalled_||controlStalled_;}
    // CONTROL only: wait for a real DSP boundary, not a single missed receipt.
    // Timeout is measured from observed park request, never from GUI polling.
    bool serviceTimelineRecovery() noexcept {
        using Box=RuntimeFxMailbox<RuntimeVst3Shared::maxFrames>;
        auto& box=shared()->pcm;
        const auto ticket=box.resync.load(std::memory_order_acquire);
        const auto phase=Box::phaseOf(ticket);
        if(phase==Box::resyncFailed)return false;
        if(phase!=Box::parkRequested)return true;
        const auto now=std::chrono::steady_clock::now();
        if(ticket!=observedResyncTicket_){observedResyncTicket_=ticket;resyncObservedAt_=now;return true;}
        if(now-resyncObservedAt_<std::chrono::seconds(1))return true;
        // A worker that parked or a new gap wins; no stale watchdog can
        // terminate an already recovered timeline.
        return !box.failParkRequest(ticket);
    }
    enum class ControlResult { idle,pending,accepted,rejected,expired };
    struct ControlReceipt {
        ControlResult result=ControlResult::idle;
        std::uint64_t sequence=0;
        float value=0.f;
        juce::MemoryBlock state;
        juce::var orbitState;
        std::uint64_t stateRevision=0;
    };
    // Initial state must belong to the same live worker generation and
    // parameter revision. All new-owner admission paths share this fence;
    // never seed recovery with bytes captured before a vendor parameter edit.
    bool initialStateReceiptCurrent(const ControlReceipt& receipt) const noexcept {
        return receipt.result==ControlResult::accepted&&receipt.sequence!=0&&
            receipt.sequence==controlSequence_&&controlKind_==RuntimeVst3Shared::captureState&&
            !controlPending_&&!receipt.state.isEmpty()&&ready()&&
            !shared()->pcm.latencyChanged.load(std::memory_order_acquire)&&
            receipt.stateRevision==shared()->parameterRevision.load(std::memory_order_acquire);
    }
    // Startup metadata is read once per generation. Only the existing
    // stable-ID hotkey surface is exposed (no invented vendor text/units).
    bool readParameterIdentities(std::vector<RuntimeParameterIdentity>& out) const {
        if(!ready())return false;
        const auto file=directory_.getChildFile("parameters.xml");
        juce::String xml;
        if(file.isSymbolicLink()||!storage::BoundedDataInput::text(file,256*1024,xml)||xml.contains("<!"))return false;
        auto root=juce::XmlDocument::parse(xml);
        if(!root||!root->hasTagName("PARAMETERS")||
           root->getNumChildElements()>RuntimeVst3Shared::maxParameters)return false;
        const auto count=shared()->parameterCount.load(std::memory_order_acquire);
        std::vector<RuntimeParameterIdentity> staged;
        for(auto* node=root->getFirstChildElement();node;node=node->getNextElement()){
            RuntimeParameterIdentity item{node->getStringAttribute("id"),node->getStringAttribute("name"),
                node->getIntAttribute("index",-1),node->getIntAttribute("steps",0),
                node->getBoolAttribute("discrete")};
            if(!node->hasTagName("P")||node->getNumChildElements()!=0||
               !armix::hotkey::FxParameterPolicy::validId(item.id)||item.name.length()>100||
               item.index<0||item.index>=RuntimeVst3Shared::maxParameters||
               static_cast<std::uint32_t>(item.index)>=count||item.steps<1||
               std::any_of(staged.begin(),staged.end(),[&](const auto& p){return p.id==item.id||p.index==item.index;}))
                return false;
            staged.push_back(std::move(item));
        }
        out=std::move(staged);
        return true;
    }
    // CONTROL only, never wait on the worker or overwrite a pending command.
    // For a timeout, retire the generation before starting another worker.
    bool beginOrbit(const RuntimeOrbitRequest& request) {
        return beginControl(RuntimeVst3Shared::orbitCommand,0,0.f,&request);
    }
    bool beginFreshStateCapture() {
        return beginControl(RuntimeVst3Shared::captureState,0,0.f,nullptr,true);
    }
    void releaseOrbitCaptureHold() noexcept {
        if(auto* s=shared();s&&s->orbitCaptureHold.load(std::memory_order_acquire))
            s->orbitCaptureHold.store(0,std::memory_order_release);
    }
    bool beginControl(RuntimeVst3Shared::Control kind,std::uint32_t index=0,float value=0.f,
                      const RuntimeOrbitRequest* orbit=nullptr,bool holdOrbit=false) {
        if(!ready()||messageStalled_||controlPending_||controlSequence_==std::numeric_limits<std::uint64_t>::max())return false;
        auto* s=shared();
        if(s->controlStatus.load(std::memory_order_acquire)!=RuntimeVst3Shared::controlIdle)return false;
        const bool parameter=kind==RuntimeVst3Shared::readParameter||
                             kind==RuntimeVst3Shared::writeParameter;
        if(parameter&&(index>=s->parameterCount.load(std::memory_order_acquire)||
            !std::isfinite(value)||value<0.f||value>1.f))return false;
        if(kind==RuntimeVst3Shared::openEditor&&!s->editorAvailable.load(std::memory_order_acquire))return false;
        if(!parameter&&kind!=RuntimeVst3Shared::captureState&&
           kind!=RuntimeVst3Shared::openEditor&&kind!=RuntimeVst3Shared::closeEditor&&
           kind!=RuntimeVst3Shared::orbitCommand)return false;
        if((kind==RuntimeVst3Shared::orbitCommand)!=(orbit!=nullptr)||
           (holdOrbit&&kind!=RuntimeVst3Shared::captureState))return false;
        if(orbit){
            if(!orbit->valid())return false;
            const auto file=directory_.getChildFile("orbit-state.json");
            if((file.exists()||file.isSymbolicLink())&&!file.deleteFile())return false;
            s->orbitRequest=*orbit;
        }
        if(kind==RuntimeVst3Shared::captureState) {
            const auto file=directory_.getChildFile("captured-state.bin");
            if(file.exists()&&!file.deleteFile())return false;
            s->orbitCaptureHold.store(holdOrbit?1u:0u,std::memory_order_release);
        }
        s->controlKind=kind;s->controlIndex=index;s->controlValue=value;
        s->controlSequence=++controlSequence_;
        controlKind_=kind;controlPending_=true;controlStalled_=false;
        controlStarted_=std::chrono::steady_clock::now();
        s->controlStatus.store(RuntimeVst3Shared::controlQueued,std::memory_order_release);
        return true;
    }
    ControlReceipt pollControl(bool preserveLiveDsp=false) {
        ControlReceipt out;
        if(!controlPending_)return out;
        out.sequence=controlSequence_;
        auto* s=shared();
        if(!s||!running()){
            releaseOrbitCaptureHold();
            controlPending_=false;controlExpired_=true;out.result=ControlResult::expired;
            return out; // never reuse a slot that vendor code may still own
        }
        const auto status=s->controlStatus.load(std::memory_order_acquire);
        if(status!=RuntimeVst3Shared::controlDone&&status!=RuntimeVst3Shared::controlRejected){
            const auto budget=controlKind_==RuntimeVst3Shared::openEditor?std::chrono::seconds(15):std::chrono::seconds(5);
            if(std::chrono::steady_clock::now()-controlStarted_>=budget){
                controlStalled_=true;
                if(!preserveLiveDsp){
                    releaseOrbitCaptureHold();controlPending_=false;controlExpired_=true;
                    out.result=ControlResult::expired;return out;
                }
                // Keep the exact command reserved. Audio can continue; no
                // overwrite or vendor re-entry while its message thread is busy.
            }
            out.result=ControlResult::pending;return out;
        }
        controlStalled_=false; // consume completed receipt even after delayed host poll
        if(s->controlReceipt!=controlSequence_){
            releaseOrbitCaptureHold();
            controlPending_=false;controlExpired_=true;out.result=ControlResult::expired;
            return out;
        }
        out.result=status==RuntimeVst3Shared::controlDone?ControlResult::accepted:ControlResult::rejected;
        if(out.result==ControlResult::accepted){
            if(controlKind_==RuntimeVst3Shared::captureState){
                const auto file=directory_.getChildFile("captured-state.bin");
                if(file.isSymbolicLink()||!storage::BoundedDataInput::read(file,
                   static_cast<juce::int64>(storage::NativePresetArchive::maxStateBytes),out.state,true))
                    out.result=ControlResult::rejected;
                out.stateRevision=s->stateRevision;
                (void)file.deleteFile();
            }else if(controlKind_==RuntimeVst3Shared::orbitCommand){
                const auto file=directory_.getChildFile("orbit-state.json");
                juce::String json;
                if(file.isSymbolicLink()||!storage::BoundedDataInput::text(file,256*1024,json)){
                    out.result=ControlResult::rejected;
                }else{
                    out.orbitState=juce::JSON::parse(json);
                    if(!out.orbitState.isObject()||
                       !out.orbitState.getProperty("active",{}).isBool()||
                       !out.orbitState.getProperty("error",{}).isString())
                        out.result=ControlResult::rejected;
                }
                (void)file.deleteFile();
            }else if(controlKind_==RuntimeVst3Shared::readParameter||
                     controlKind_==RuntimeVst3Shared::writeParameter) {
                out.value=s->controlReadback;
                if(!std::isfinite(out.value)||out.value<0.f||out.value>1.f)
                    out.result=ControlResult::rejected;
            }
        }
        if(out.result!=ControlResult::accepted)releaseOrbitCaptureHold();
        controlPending_=false;
        s->controlStatus.store(RuntimeVst3Shared::controlIdle,std::memory_order_release);
        return out;
    }
    // A stopped worker's mapping remains alive until this prepared owner
    // is retired. Never free it while the graph can still call render().
    bool stopWorker() noexcept {
        if(auto* s=shared()){
            s->pcm.workerRevoked.store(1,std::memory_order_release);
            s->stopRequested.store(1,std::memory_order_release);
        }
        signalPcm(wakeHandle());
        (void)transport_.waitForExit(200); // graceful vendor release or bounded job kill
        return transport_.stop();
    }
    void retireWithoutWait() noexcept {
        requestTermination();
        transport_.closeWithoutWait();
        if(ownsDirectory_){directory_.deleteRecursively();ownsDirectory_=false;}
    }
    void stop() noexcept {
        (void)stopWorker();
        transport_.close();
        if(ownsDirectory_){directory_.deleteRecursively();ownsDirectory_=false;}
        controlPending_=false;controlExpired_=false;terminationRequested_=false;controlSequence_=0;
    }
private:
    RuntimeVst3ProcessTransport transport_;
    juce::String nonce_;
    juce::File directory_;
    bool ownsDirectory_=false;
    std::chrono::steady_clock::time_point started_{},controlStarted_{},lastHeartbeatAt_{};
    std::uint32_t lastHeartbeat_=0;
    bool heartbeatObserved_=false,messageStalled_=false,controlStalled_=false;
    std::uint64_t observedResyncTicket_=0;
    std::chrono::steady_clock::time_point resyncObservedAt_{};
    RuntimeVst3Shared::Control controlKind_=RuntimeVst3Shared::readParameter;
    std::uint64_t controlSequence_=0;
    bool controlPending_=false,controlExpired_=false,terminationRequested_=false;
};

// Worker lifetime: vendor construction, state, and teardown on its own
// JUCE message thread; actual processBlock on its own DSP thread.
// Parent may kill the whole job if any of these vendor calls never returns.
class RuntimeVst3Worker final : private juce::Timer, private juce::AudioProcessorListener {
public:
    static bool isWorker(const juce::StringArray& args) {
        return !args.isEmpty()&&args[0]==runtimeVst3WorkerFlag;
    }
    static std::unique_ptr<RuntimeVst3Worker> start(const juce::StringArray& args) {
        if(args.size()!=2||!isWorker(args)||!validRuntimeNonce(args[1]))return {};
        auto result=std::unique_ptr<RuntimeVst3Worker>(new RuntimeVst3Worker(args[1]));
        if(!result->prepare(args[1]))return {};
        return result;
    }
    ~RuntimeVst3Worker() override {
        stopTimer();
        if(shared_){
            shared_->pcm.workerRevoked.store(1,std::memory_order_release);
            shared_->stopRequested.store(1,std::memory_order_release);
        }
        if(dsp_.joinable())dsp_.join(); // child only; parent never joins vendor thread
        orbit_.stop(); // child-owned gestures end before vendor destruction
        closeOwnedEditor(); // always before plugin release/destruction
        if(plugin_&&listening_)plugin_->removeListener(this);
        if(plugin_)try{plugin_->releaseResources();}catch(...){}
    }
private:
    void audioProcessorParameterChanged(juce::AudioProcessor*,int index,float value) override {
        if(index>=0&&index<RuntimeVst3Shared::maxParameters)
            shared_->parameterValues[static_cast<std::size_t>(index)].store(value,std::memory_order_release);
        shared_->parameterRevision.fetch_add(1,std::memory_order_release);
    }
    void audioProcessorChanged(juce::AudioProcessor* processor,const juce::AudioProcessorListener::ChangeDetails& details) override {
        // JUCE updates its latency before notifying listeners. Use the
        // notification rather than reading its non-atomic latency on DSP.
        if(details.nonParameterStateChanged||details.latencyChanged)
            shared_->parameterRevision.fetch_add(1,std::memory_order_release);
        if(details.latencyChanged&&processor&&
           processor->getLatencySamples()!=preparedNativeLatency_)
            shared_->pcm.latencyChanged.store(1,std::memory_order_release);
    }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*,int index) override {
        if(!hostWrite_.load(std::memory_order_relaxed))
            shared_->lastTouched.store(index,std::memory_order_release);
    }
    bool publishParameterIdentities() {
        const auto& params=plugin_->getParameters();
        shared_->parameterCount.store(static_cast<std::uint32_t>(params.size()),std::memory_order_relaxed);
        juce::XmlElement root("PARAMETERS");
        // Match the existing hotkey budget and fail closed on ambiguous IDs.
        if(params.size()<=RuntimeVst3Shared::maxParameters){
            const auto browsed=armix::hotkey::FxParameterPolicy::browse(params);
            for(const auto& p:browsed){
                auto* node=root.createNewChildElement("P");
                node->setAttribute("id",p.id);node->setAttribute("name",p.name.substring(0,100));
                node->setAttribute("index",p.index);node->setAttribute("steps",p.steps);
                node->setAttribute("discrete",params[p.index]->isDiscrete());
                shared_->parameterValues[static_cast<std::size_t>(p.index)].store(p.normalized,std::memory_order_relaxed);
            }
        }
        const auto xml=root.toString();
        if(xml.getNumBytesAsUTF8()>256*1024||
           !directory_.getChildFile("parameters.xml").replaceWithText(xml))return false;
        plugin_->addListener(this);listening_=true;
        return true;
    }
    class EditorWindow final : public juce::DocumentWindow {
    public:
        EditorWindow(const juce::String& name,juce::AudioProcessorEditor& editor,bool optical)
            : DocumentWindow(name,juce::Colours::black,juce::DocumentWindow::closeButton),optical_(optical) {
            setUsingNativeTitleBar(!optical_);
            if(optical_)setTitleBarHeight(0);
            setContentNonOwned(&editor,true);
            setResizable(editor.isResizable(),false);
            centreWithSize(juce::jmax(1,getWidth()),juce::jmax(1,getHeight()));
        }
        ~EditorWindow() override {rappson::hostChrome::detach(static_cast<HWND>(getWindowHandle()));}
        void activateChrome(){
            if(!optical_)return;
            if(!rappson::hostChrome::attach(static_cast<HWND>(getWindowHandle()))){
                // Failed opt-in must never leave an uncloseable editor.
                optical_=false;setUsingNativeTitleBar(true);setTitleBarHeight(26);
            }
        }
        void closeButtonPressed() override {
            // Do not destroy this window from its own callback. CLOSED is
            // published only by closeOwnedEditor after vendor teardown.
            setVisible(false);
        }
    private:bool optical_=false;
    };
    bool showOwnedEditor() {
        if(!plugin_||!plugin_->hasEditor())return false;
        if(!editorWindow_){
            std::unique_ptr<juce::AudioProcessorEditor> editor(plugin_->createEditorAndMakeActive());
            if(!editor)return false;
            // Only the compatible Smart revision reserves the in-panel close
            // hit target. Other vendors and older versions retain OS chrome.
            const auto desc=plugin_->getPluginDescription();
            const bool optical=desc.name=="RappSon Smart"&&desc.manufacturerName=="ArSon"&&desc.version=="0.6.4";
            editorWindow_=std::make_unique<EditorWindow>(plugin_->getName(),*editor,optical);
            editor_=std::move(editor);
        }
        editorWindow_->setVisible(true);editorWindow_->activateChrome();editorWindow_->toFront(true);
        const auto hwnd=static_cast<HWND>(editorWindow_->getWindowHandle());
        DWORD pid=0;
        if(hwnd) (void)GetWindowThreadProcessId(hwnd,&pid);
        if(!hwnd||!IsWindow(hwnd)||pid!=GetCurrentProcessId()){
            closeOwnedEditor();return false;
        }
        if(IsIconic(hwnd))ShowWindow(hwnd,SW_RESTORE);
        if(!IsWindowVisible(hwnd)){closeOwnedEditor();return false;}
        // Focus is best-effort under Windows policy, not an editor failure.
        (void)SetForegroundWindow(hwnd);
        shared_->editorOpen.store(1,std::memory_order_release);
        return true;
    }
    void closeOwnedEditor() noexcept {
        editorWindow_.reset(); // non-owned content detached first
        editor_.reset();
        if(shared_)shared_->editorOpen.store(0,std::memory_order_release);
    }
    explicit RuntimeVst3Worker(const juce::String& nonce)
        : view_(runtimeMappingName(nonce),runtimeMappingName(nonce)+L"-pcm"),shared_(view_.get()),directory_(runtimeRequestDirectory(nonce)) {}
    bool prepare(const juce::String& nonce) {
        if(!shared_||shared_->version!=RuntimeVst3Shared::protocol||
            shared_->frames<1||shared_->frames>RuntimeVst3Shared::maxFrames||
            !RuntimeFxHost<RuntimeVst3Shared::maxFrames>::preparedLatency(shared_->frames,shared_->minimumLatency)||
            !std::isfinite(shared_->rate)||shared_->rate<8000.||shared_->rate>384000.)return false;
        struct Fail {
            RuntimeVst3Shared& shared;bool ok=false;
            ~Fail(){if(!ok)shared.status.store(RuntimeVst3Shared::failed,std::memory_order_release);}
        } fail{*shared_};
        try {
            const auto dir=runtimeRequestDirectory(nonce),file=dir.getChildFile("plugin.xml");
            if(!dir.isDirectory()||dir.isSymbolicLink()||file.isSymbolicLink()||
                !file.existsAsFile()||file.getSize()<=0||file.getSize()>ScanIsolation::maxBytes)return false;
            juce::String xml;
            if(!storage::BoundedDataInput::text(file,ScanIsolation::maxBytes,xml)||
                !ScanIsolation::receiptStructure(xml))return false;
            auto node=juce::XmlDocument::parse(xml);
            juce::PluginDescription description;
            if(!node||!node->hasTagName("PLUGIN")||node->getNumChildElements()!=0||
                !description.loadFromXml(*node)||description.isInstrument||
                !juce::File::isAbsolutePath(description.fileOrIdentifier)||
                !ScanIsolation::validDescription(description,description.fileOrIdentifier))return false;
            formats_.addFormat(std::make_unique<juce::VST3PluginFormat>());
            juce::String error;
            plugin_=formats_.createPluginInstance(description,shared_->rate,static_cast<int>(shared_->frames),error);
            if(!plugin_||prepareStereoEffectLayout(*plugin_).isNotEmpty())return false;
            if(plugin_->getTotalNumInputChannels()!=2||plugin_->getTotalNumOutputChannels()!=2)return false;
            plugin_->setRateAndBufferSizeDetails(shared_->rate,static_cast<int>(shared_->frames));
            plugin_->prepareToPlay(shared_->rate,static_cast<int>(shared_->frames));
            const auto stateFile=dir.getChildFile("state.bin");
            if(stateFile.exists()||stateFile.isSymbolicLink()){
                if(stateFile.isSymbolicLink()||!stateFile.existsAsFile()||
                    stateFile.getSize()>static_cast<juce::int64>(storage::NativePresetArchive::maxStateBytes))return false;
                juce::MemoryBlock state;
                if(!storage::BoundedDataInput::read(stateFile,
                    static_cast<juce::int64>(storage::NativePresetArchive::maxStateBytes),state,true))return false;
                if(state.getSize())plugin_->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
            }
            const int latency=plugin_->getLatencySamples();
            if(latency<0)return false;
            const auto nativeLatency=static_cast<std::uint32_t>(latency);
            const auto effectiveLatency=std::max(nativeLatency,shared_->minimumLatency);
            if(!RuntimeFxHost<RuntimeVst3Shared::maxFrames>::preparedLatency(shared_->frames,effectiveLatency)||
               !recoveryPad_.prepare(static_cast<int>(effectiveLatency-nativeLatency)))return false;
            // Prepared once, before adding listeners or starting DSP. Pad
            // only latency decreases during recovery of an accepted owner;
            // a new device/Show preparation requests no historical floor.
            preparedNativeLatency_=latency;
            shared_->nativeLatency.store(nativeLatency,std::memory_order_relaxed);
            shared_->latency.store(effectiveLatency,std::memory_order_relaxed);
            if(!publishParameterIdentities())return false;
            shared_->editorAvailable.store(plugin_->hasEditor()?1u:0u,std::memory_order_relaxed);
            midi_.ensureSize(1024);
            dsp_=std::thread([this]{process();});
            shared_->status.store(RuntimeVst3Shared::ready,std::memory_order_release);
            fail.ok=true;
            startTimer(10);
            return true;
        }catch(...){return false;}
    }
    bool latencyRevoked() const noexcept {
        return shared_->pcm.latencyChanged.load(std::memory_order_acquire)!=0;
    }
    void process() noexcept {
        // Optional OS multimedia scheduling; a missing/denied MMCSS service
        // must never prevent a valid plugin from running. Load only system DLL.
        struct Mmcss {
            using Enter=HANDLE(WINAPI*)(LPCWSTR,LPDWORD);
            using Leave=BOOL(WINAPI*)(HANDLE);
            HMODULE library=LoadLibraryExW(L"avrt.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            HANDLE task=nullptr;Leave leave=nullptr;
            Mmcss() noexcept {
                if(!library)return;
                const auto enter=reinterpret_cast<Enter>(GetProcAddress(library,"AvSetMmThreadCharacteristicsW"));
                leave=reinterpret_cast<Leave>(GetProcAddress(library,"AvRevertMmThreadCharacteristics"));
                DWORD index=0;if(enter&&leave)task=enter(L"Pro Audio",&index);
            }
            ~Mmcss(){if(task&&leave)(void)leave(task);if(library)FreeLibrary(library);}
        } mmcss;
        const auto wake=view_.wakeHandle();
        while(!shared_->stopRequested.load(std::memory_order_acquire)){
            if(!shared_->pcm.tryProcess([this](float* left,float* right,std::uint32_t frames,std::uint64_t token)->std::uint64_t{
                if(frames!=shared_->frames||latencyRevoked())throw 1;
                float* channels[]{left,right};
                juce::AudioBuffer<float> pcm(channels,2,static_cast<int>(frames));
                midi_.clear();
                const auto start=token?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
                plugin_->processBlock(pcm,midi_);
                const auto ns=token?static_cast<std::uint64_t>(std::max<std::int64_t>(0,
                    std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count())):0;
                if(latencyRevoked())throw 1; // reject this block, retain worker for state capture
                if(recoveryPad_.active())for(std::uint32_t i=0;i<frames;++i)
                    recoveryPad_.process(left[i],right[i]);
                if(latencyRevoked())throw 1;
                return ns;
            })){
                // Wait only in the child DSP thread. Auto-reset notification
                // follows release publication; timeout covers missed signals
                // and standalone raw-mailbox tools without a notifier.
                if(wake) (void)WaitForSingleObject(wake,1);
                else std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        shared_->pcm.workerRevoked.store(1,std::memory_order_release);
        finished_.store(true,std::memory_order_release);
    }
    // VST3 controller/state operations run on the worker message thread
    // per the vendor threading contract. No extra lock on either PCM thread.
    // A vendor that blocks here is contained by the same process boundary.
    bool serviceOrbit() {
        const auto request=shared_->orbitRequest;
        if(!request.valid()||!plugin_||
           !armix::core::isDearVrPro2(plugin_->getName().toStdString())||
           plugin_->getParameters().size()>RuntimeVst3Shared::maxParameters)return false;
        juce::String error;
        if(request.action==RuntimeOrbitRequest::stop)orbit_.stop();
        else if(request.action==RuntimeOrbitRequest::start){
            float nearValue=static_cast<float>(request.nearValue/100.);
            float farValue=static_cast<float>(request.farValue/100.);
            if(request.metres){
                const auto& params=plugin_->getParameters();
                if(request.distance<0||request.distance>=params.size()||
                   !metresToNormalized(params[request.distance],request.nearValue,nearValue)||
                   !metresToNormalized(params[request.distance],request.farValue,farValue))
                    error="Orbit metre setpoints do not match the vendor parameter.";
            }
            if(error.isEmpty())error=orbit_.start(plugin_.get(),request.slot,request.azimuth,
                request.seconds,request.reverse,request.shape,request.distance,request.elevation,
                nearValue,farValue);
        }
        shared_->orbitActive.store(orbit_.active()?1u:0u,std::memory_order_release);
        auto state=orbitSnapshot(orbit_,plugin_.get(),request.slot,request.shape,orbit_.active());
        state.getDynamicObject()->setProperty("error",error);
        const auto json=juce::JSON::toString(state,true);
        const auto file=directory_.getChildFile("orbit-state.json");
        return json.getNumBytesAsUTF8()<=256*1024&&!file.isSymbolicLink()&&file.replaceWithText(json);
    }
    void serviceControl() noexcept {
        auto expected=static_cast<std::uint32_t>(RuntimeVst3Shared::controlQueued);
        if(!shared_->controlStatus.compare_exchange_strong(expected,RuntimeVst3Shared::controlRunning,
                std::memory_order_acquire,std::memory_order_relaxed))return;
        bool ok=false;
        try {
            const auto kind=shared_->controlKind;
            // This mailbox is serviced on the vendor worker's message thread.
            // It serializes state capture with editor operations without taking
            // the mixer's render permit or closing an active editor.
            if(kind==RuntimeVst3Shared::captureState){
                if(shared_->orbitCaptureHold.load(std::memory_order_acquire)&&orbit_.active()){
                    orbit_.pauseForStateCapture();
                    orbitHoldAt_=std::chrono::steady_clock::now();
                    shared_->orbitHeld.store(1,std::memory_order_release);
                }
                juce::MemoryBlock state;
                const auto revision=shared_->parameterRevision.load(std::memory_order_acquire);
                plugin_->getStateInformation(state);
                if(revision==shared_->parameterRevision.load(std::memory_order_acquire)&&
                   state.getSize()<=storage::NativePresetArchive::maxStateBytes) {
                    shared_->stateRevision=revision;
                    const auto file=directory_.getChildFile("captured-state.bin");
                    ok=!file.isSymbolicLink()&&file.replaceWithData(state.getData(),state.getSize());
                }
            }else if(kind==RuntimeVst3Shared::orbitCommand){
                ok=serviceOrbit();
            }else if(kind==RuntimeVst3Shared::openEditor){
                ok=showOwnedEditor();
            }else if(kind==RuntimeVst3Shared::closeEditor){
                closeOwnedEditor();ok=true;
            }else if(kind==RuntimeVst3Shared::readParameter||kind==RuntimeVst3Shared::writeParameter){
                const auto& params=plugin_->getParameters();
                const auto index=shared_->controlIndex;
                if(index<static_cast<std::uint32_t>(params.size())) {
                    auto* parameter=params[static_cast<int>(index)];
                    if(parameter){
                        const auto value=shared_->controlValue;
                        if(kind==RuntimeVst3Shared::writeParameter&&std::isfinite(value)&&value>=0.f&&value<=1.f){
                            struct WriteGuard {
                                std::atomic<bool>& flag;
                                explicit WriteGuard(std::atomic<bool>& f):flag(f){flag.store(true,std::memory_order_relaxed);}
                                ~WriteGuard(){flag.store(false,std::memory_order_relaxed);}
                            } guard(hostWrite_);
                            // Discrete mailbox writes are complete host gestures.
                            // Keep the host-origin guard across begin/set/end so
                            // they cannot replace the operator's Last Touched.
                            parameter->beginChangeGesture();
                            try {parameter->setValueNotifyingHost(value);}
                            catch(...){parameter->endChangeGesture();throw;}
                            parameter->endChangeGesture();
                            // Some vendors do not echo a host-originated setter
                            // through AudioProcessorListener. Read back below.
                            shared_->parameterRevision.fetch_add(1,std::memory_order_release);
                        }
                        if(kind==RuntimeVst3Shared::readParameter||(std::isfinite(value)&&value>=0.f&&value<=1.f)){
                            shared_->controlReadback=parameter->getValue();
                            ok=std::isfinite(shared_->controlReadback)&&shared_->controlReadback>=0.f&&shared_->controlReadback<=1.f;
                            if(ok&&index<RuntimeVst3Shared::maxParameters)
                                shared_->parameterValues[index].store(shared_->controlReadback,std::memory_order_release);
                        }
                    }
                }
            }
        }catch(...){
            // A failed vendor gesture can leave an unknown controller state.
            // Retire this worker, not the surviving mixer or another FX.
            if(shared_->controlKind==RuntimeVst3Shared::orbitCommand)std::terminate();
            ok=false;
        }
        shared_->controlReceipt=shared_->controlSequence;
        shared_->controlStatus.store(ok?RuntimeVst3Shared::controlDone:RuntimeVst3Shared::controlRejected,
                                     std::memory_order_release);
    }
    void timerCallback() override {
        if(finished_.load(std::memory_order_acquire)){
            stopTimer();
            shared_->status.store(RuntimeVst3Shared::stopped,std::memory_order_release);
            juce::MessageManager::getInstance()->stopDispatchLoop();
            return;
        }
        if(!shared_->stopRequested.load(std::memory_order_acquire)){
            shared_->messageHeartbeat.fetch_add(1,std::memory_order_release);
            if(shared_->orbitHeld.load(std::memory_order_acquire)&&
               (!shared_->orbitCaptureHold.load(std::memory_order_acquire)||
                std::chrono::steady_clock::now()-orbitHoldAt_>=std::chrono::seconds(10))){
                shared_->orbitCaptureHold.store(0,std::memory_order_release);
                shared_->orbitHeld.store(0,std::memory_order_release);
                orbit_.resumeAfterStateCapture();
            }
            if(orbit_.active()&&shared_->pcm.latencyChanged.load(std::memory_order_acquire)){
                orbit_.stop();
                shared_->orbitCaptureHold.store(0,std::memory_order_release);
                shared_->orbitHeld.store(0,std::memory_order_release);
                shared_->orbitActive.store(0,std::memory_order_release);
            }
            // Finish native title-bar close before any queued capture or
            // reopen. Publish CLOSED only after the editor destructor returns.
            if(editorWindow_&&!editorWindow_->isVisible())closeOwnedEditor();
            serviceControl();
        }
    }
    RuntimeVst3ProcessTransport::WorkerView view_;
    RuntimeVst3Shared* shared_;
    const juce::File directory_;
    juce::AudioPluginFormatManager formats_;
    std::unique_ptr<juce::AudioPluginInstance> plugin_;
    std::unique_ptr<juce::AudioProcessorEditor> editor_;
    std::unique_ptr<EditorWindow> editorWindow_;
    juce::MidiBuffer midi_;
    armix::dsp::StereoLatencyDelay recoveryPad_; // prepared on child CONTROL, consumed on child DSP
    int preparedNativeLatency_=0;
    std::thread dsp_;
    std::atomic<bool> finished_{false},hostWrite_{false};
    VstOrbitController orbit_{&hostWrite_};
    std::chrono::steady_clock::time_point orbitHoldAt_{};
    bool listening_=false;
};
} // namespace armix::vst
#endif
