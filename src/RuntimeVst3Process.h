// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "../engine/core/RuntimeFxMailbox.h"
#include "../engine/core/RuntimeFxProcessWin.h"
#include "VstBusLayout.h"
#include "Vst3ScanIsolation.h"
#include "NativePresetArchive.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <memory>
#include <cmath>

namespace armix::vst {
// Actual VST3 worker transport. No device manager, secondary mixer, updater
// or WebView in this process. This is not a privilege/security sandbox.
struct RuntimeVst3Shared final {
    static constexpr std::uint32_t protocol=0x41525833u;
    static constexpr std::size_t maxFrames=8192;
    enum Status : std::uint32_t { starting, ready, failed, stopped };
    std::uint32_t version=protocol,frames=0;
    double rate=0.;
    std::atomic<std::uint32_t> status{starting},stopRequested{0},latency{0};
    // Single CONTROL request owner and single worker message-thread consumer.
    // The DSP thread never touches these fields or waits for a receipt.
    enum Control : std::uint32_t { readParameter,writeParameter,captureState,openEditor,closeEditor };
    enum ControlStatus : std::uint32_t { controlIdle,controlQueued,controlRunning,controlDone,controlRejected };
    std::atomic<std::uint32_t> controlStatus{controlIdle},parameterCount{0};
    std::atomic<std::uint32_t> messageHeartbeat{0},editorAvailable{0},editorOpen{0};
    std::uint32_t controlKind=readParameter,controlIndex=0;
    float controlValue=0.f,controlReadback=0.f;
    std::uint64_t controlSequence=0,controlReceipt=0;
    RuntimeFxMailbox<maxFrames> pcm;
};
using RuntimeVst3ProcessTransport=RuntimeFxProcessWin<RuntimeVst3Shared>;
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
    ~RuntimeVst3Process(){ stop(); }
    bool start(const juce::File& executable,const juce::PluginDescription& description,
               double rate,int frames,const juce::MemoryBlock& state={}) {
        if(transport_.shared()||!std::isfinite(rate)||rate<8000.||rate>384000.||
            frames<1||frames>static_cast<int>(RuntimeVst3Shared::maxFrames)||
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
            !transport_.create(runtimeMappingName(nonce_))) {stop();return false;}
        auto* shared=transport_.shared();
        shared->rate=rate;shared->frames=static_cast<std::uint32_t>(frames);
        auto args=juce::String(runtimeVst3WorkerFlag)+" "+nonce_;
        if(!transport_.launch(executable.getFullPathName().toWideCharPointer(),args.toWideCharPointer())){
            stop();return false;
        }
        started_=lastHeartbeatAt_=std::chrono::steady_clock::now();
        lastHeartbeat_=0;heartbeatObserved_=false;
        return true;
    }
    RuntimeVst3Shared* shared() const noexcept {return transport_.shared();}
    bool running() const noexcept {return transport_.running();}
    bool ready() const noexcept {
        return !terminationRequested_&&!controlExpired_&&running()&&shared()&&shared()->status.load(std::memory_order_acquire)==RuntimeVst3Shared::ready;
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
        if(shared())shared()->stopRequested.store(1,std::memory_order_release);
        transport_.requestTermination();
    }
    // CONTROL poll only. A stuck editor/controller may leave DSP alive.
    // A heartbeat timeout is independent of PCM receipt/deadline failures.
    bool serviceMessageHealth() noexcept {
        if(!ready())return false;
        const auto now=std::chrono::steady_clock::now();
        const auto beat=shared()->messageHeartbeat.load(std::memory_order_acquire);
        if(!heartbeatObserved_||beat!=lastHeartbeat_){
            heartbeatObserved_=true;lastHeartbeat_=beat;lastHeartbeatAt_=now;return true;
        }
        if(now-lastHeartbeatAt_>=std::chrono::seconds(5)){
            requestTermination();return false;
        }
        return true;
    }
    enum class ControlResult { idle,pending,accepted,rejected,expired };
    struct ControlReceipt {
        ControlResult result=ControlResult::idle;
        std::uint64_t sequence=0;
        float value=0.f;
        juce::MemoryBlock state;
    };
    // CONTROL only, never wait on the worker or overwrite a pending command.
    // For a timeout, retire the generation before starting another worker.
    bool beginControl(RuntimeVst3Shared::Control kind,std::uint32_t index=0,float value=0.f) {
        if(!ready()||controlPending_||controlSequence_==std::numeric_limits<std::uint64_t>::max())return false;
        auto* s=shared();
        if(s->controlStatus.load(std::memory_order_acquire)!=RuntimeVst3Shared::controlIdle)return false;
        const bool parameter=kind==RuntimeVst3Shared::readParameter||
                             kind==RuntimeVst3Shared::writeParameter;
        if(parameter&&(index>=s->parameterCount.load(std::memory_order_acquire)||
            !std::isfinite(value)||value<0.f||value>1.f))return false;
        if(kind==RuntimeVst3Shared::openEditor&&!s->editorAvailable.load(std::memory_order_acquire))return false;
        if(!parameter&&kind!=RuntimeVst3Shared::captureState&&
           kind!=RuntimeVst3Shared::openEditor&&kind!=RuntimeVst3Shared::closeEditor)return false;
        if(kind==RuntimeVst3Shared::captureState) {
            const auto file=directory_.getChildFile("captured-state.bin");
            if(file.exists()&&!file.deleteFile())return false;
        }
        s->controlKind=kind;s->controlIndex=index;s->controlValue=value;
        s->controlSequence=++controlSequence_;
        controlKind_=kind;controlPending_=true;
        controlStarted_=std::chrono::steady_clock::now();
        s->controlStatus.store(RuntimeVst3Shared::controlQueued,std::memory_order_release);
        return true;
    }
    ControlReceipt pollControl() {
        ControlReceipt out;
        if(!controlPending_)return out;
        out.sequence=controlSequence_;
        auto* s=shared();
        if(!s||!running()||std::chrono::steady_clock::now()-controlStarted_>=std::chrono::seconds(5)){
            controlPending_=false;controlExpired_=true;out.result=ControlResult::expired;
            return out; // never reuse a slot that vendor code may still own
        }
        const auto status=s->controlStatus.load(std::memory_order_acquire);
        if(status!=RuntimeVst3Shared::controlDone&&status!=RuntimeVst3Shared::controlRejected){
            out.result=ControlResult::pending;return out;
        }
        if(s->controlReceipt!=controlSequence_){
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
                (void)file.deleteFile();
            }else if(controlKind_==RuntimeVst3Shared::readParameter||
                     controlKind_==RuntimeVst3Shared::writeParameter) {
                out.value=s->controlReadback;
                if(!std::isfinite(out.value)||out.value<0.f||out.value>1.f)
                    out.result=ControlResult::rejected;
            }
        }
        controlPending_=false;
        s->controlStatus.store(RuntimeVst3Shared::controlIdle,std::memory_order_release);
        return out;
    }
    // A stopped worker's mapping remains alive until this prepared owner
    // is retired. Never free it while the graph can still call render().
    bool stopWorker() noexcept {
        if(shared())shared()->stopRequested.store(1,std::memory_order_release);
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
    bool heartbeatObserved_=false;
    RuntimeVst3Shared::Control controlKind_=RuntimeVst3Shared::readParameter;
    std::uint64_t controlSequence_=0;
    bool controlPending_=false,controlExpired_=false,terminationRequested_=false;
};

// Worker lifetime: vendor construction, state, and teardown on its own
// JUCE message thread; actual processBlock on its own DSP thread.
// Parent may kill the whole job if any of these vendor calls never returns.
class RuntimeVst3Worker final : private juce::Timer {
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
        if(shared_)shared_->stopRequested.store(1,std::memory_order_release);
        if(dsp_.joinable())dsp_.join(); // child only; parent never joins vendor thread
        closeOwnedEditor(); // always before plugin release/destruction
        if(plugin_)try{plugin_->releaseResources();}catch(...){}
    }
private:
    class EditorWindow final : public juce::DocumentWindow {
    public:
        EditorWindow(const juce::String& name,juce::AudioProcessorEditor& editor,
                     std::atomic<std::uint32_t>& open)
            : DocumentWindow(name,juce::Colours::black,juce::DocumentWindow::closeButton),
              open_(open) {
            setUsingNativeTitleBar(true);
            setContentNonOwned(&editor,true);
            setResizable(editor.isResizable(),false);
            centreWithSize(juce::jmax(1,getWidth()),juce::jmax(1,getHeight()));
        }
        void closeButtonPressed() override {
            setVisible(false);
            open_.store(0,std::memory_order_release);
        }
    private:
        std::atomic<std::uint32_t>& open_;
    };
    bool showOwnedEditor() {
        if(!plugin_||!plugin_->hasEditor())return false;
        if(!editorWindow_){
            editor_.reset(plugin_->createEditorAndMakeActive());
            if(!editor_)return false;
            editorWindow_=std::make_unique<EditorWindow>(plugin_->getName(),*editor_,shared_->editorOpen);
        }
        editorWindow_->setVisible(true);editorWindow_->toFront(true);
        shared_->editorOpen.store(1,std::memory_order_release);
        return true;
    }
    void closeOwnedEditor() noexcept {
        editorWindow_.reset(); // non-owned content detached first
        editor_.reset();
        if(shared_)shared_->editorOpen.store(0,std::memory_order_release);
    }
    explicit RuntimeVst3Worker(const juce::String& nonce)
        : view_(runtimeMappingName(nonce)),shared_(view_.get()),directory_(runtimeRequestDirectory(nonce)) {}
    bool prepare(const juce::String& nonce) {
        if(!shared_||shared_->version!=RuntimeVst3Shared::protocol||
            shared_->frames<1||shared_->frames>RuntimeVst3Shared::maxFrames||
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
            if(latency<0||!RuntimeFxHost<RuntimeVst3Shared::maxFrames>::preparedLatency(
                    shared_->frames,static_cast<std::uint32_t>(latency)))return false;
            shared_->latency.store(static_cast<std::uint32_t>(latency),std::memory_order_relaxed);
            shared_->parameterCount.store(static_cast<std::uint32_t>(plugin_->getParameters().size()),std::memory_order_relaxed);
            shared_->editorAvailable.store(plugin_->hasEditor()?1u:0u,std::memory_order_relaxed);
            midi_.ensureSize(1024);
            dsp_=std::thread([this]{process();});
            shared_->status.store(RuntimeVst3Shared::ready,std::memory_order_release);
            fail.ok=true;
            startTimer(10);
            return true;
        }catch(...){return false;}
    }
    void process() noexcept {
        while(!shared_->stopRequested.load(std::memory_order_acquire)){
            if(!shared_->pcm.tryProcess([this](float* left,float* right,std::uint32_t frames){
                if(frames!=shared_->frames)throw 1;
                float* channels[]{left,right};
                juce::AudioBuffer<float> pcm(channels,2,static_cast<int>(frames));
                midi_.clear();
                plugin_->processBlock(pcm,midi_);
                if(plugin_->getLatencySamples()!=static_cast<int>(shared_->latency.load(std::memory_order_relaxed)))
                    throw 1; // new latency requires a new prepared/PDC owner
            }))std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        finished_.store(true,std::memory_order_release);
    }
    // VST3 controller/state operations run on the worker message thread
    // per the vendor threading contract. No extra lock on either PCM thread.
    // A vendor that blocks here is contained by the same process boundary.
    void serviceControl() noexcept {
        auto expected=static_cast<std::uint32_t>(RuntimeVst3Shared::controlQueued);
        if(!shared_->controlStatus.compare_exchange_strong(expected,RuntimeVst3Shared::controlRunning,
                std::memory_order_acquire,std::memory_order_relaxed))return;
        bool ok=false;
        try {
            const auto kind=shared_->controlKind;
            if(kind==RuntimeVst3Shared::captureState){
                juce::MemoryBlock state;
                plugin_->getStateInformation(state);
                if(state.getSize()<=storage::NativePresetArchive::maxStateBytes) {
                    const auto file=directory_.getChildFile("captured-state.bin");
                    ok=!file.isSymbolicLink()&&file.replaceWithData(state.getData(),state.getSize());
                }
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
                        if(kind==RuntimeVst3Shared::writeParameter&&std::isfinite(value)&&value>=0.f&&value<=1.f)
                            parameter->setValueNotifyingHost(value);
                        if(kind==RuntimeVst3Shared::readParameter||(std::isfinite(value)&&value>=0.f&&value<=1.f)){
                            shared_->controlReadback=parameter->getValue();
                            ok=std::isfinite(shared_->controlReadback)&&shared_->controlReadback>=0.f&&shared_->controlReadback<=1.f;
                        }
                    }
                }
            }
        }catch(...){ok=false;}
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
            serviceControl();
            // Native title-bar close is acknowledged without a parent command.
            if(editorWindow_&&!editorWindow_->isVisible())closeOwnedEditor();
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
    std::thread dsp_;
    std::atomic<bool> finished_{false};
};
} // namespace armix::vst
#endif
