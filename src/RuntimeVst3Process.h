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
    static constexpr std::uint32_t protocol=0x41525831u;
    static constexpr std::size_t maxFrames=8192;
    enum Status : std::uint32_t { starting, ready, failed, stopped };
    std::uint32_t version=protocol,frames=0;
    double rate=0.;
    std::atomic<std::uint32_t> status{starting},stopRequested{0},latency{0};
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
        started_=std::chrono::steady_clock::now();
        return true;
    }
    RuntimeVst3Shared* shared() const noexcept {return transport_.shared();}
    bool running() const noexcept {return transport_.running();}
    bool ready() const noexcept {
        return running()&&shared()&&shared()->status.load(std::memory_order_acquire)==RuntimeVst3Shared::ready;
    }
    // CONTROL polling only. A non-returning constructor/state restore is
    // bounded even before an audio owner exists.
    bool serviceStartup() noexcept {
        if(ready())return true;
        if(shared()&&(!running()||
            shared()->status.load(std::memory_order_acquire)==RuntimeVst3Shared::failed||
            std::chrono::steady_clock::now()-started_>=std::chrono::seconds(15))){
            (void)stopWorker();
        }
        return false;
    }
    // A stopped worker's mapping remains alive until this prepared owner
    // is retired. Never free it while the graph can still call render().
    bool stopWorker() noexcept {
        if(shared())shared()->stopRequested.store(1,std::memory_order_release);
        (void)transport_.waitForExit(200); // graceful vendor release or bounded job kill
        return transport_.stop();
    }
    void stop() noexcept {
        (void)stopWorker();
        transport_.close();
        if(ownsDirectory_){directory_.deleteRecursively();ownsDirectory_=false;}
    }
private:
    RuntimeVst3ProcessTransport transport_;
    juce::String nonce_;
    juce::File directory_;
    bool ownsDirectory_=false;
    std::chrono::steady_clock::time_point started_{};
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
        if(plugin_)try{plugin_->releaseResources();}catch(...){}
    }
private:
    explicit RuntimeVst3Worker(const juce::String& nonce)
        : view_(runtimeMappingName(nonce)),shared_(view_.get()) {}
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
            if(latency<0||latency>262144)return false;
            shared_->latency.store(static_cast<std::uint32_t>(latency),std::memory_order_relaxed);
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
    void timerCallback() override {
        if(finished_.load(std::memory_order_acquire)){
            stopTimer();
            shared_->status.store(RuntimeVst3Shared::stopped,std::memory_order_release);
            juce::MessageManager::getInstance()->stopDispatchLoop();
        }
    }
    RuntimeVst3ProcessTransport::WorkerView view_;
    RuntimeVst3Shared* shared_;
    juce::AudioPluginFormatManager formats_;
    std::unique_ptr<juce::AudioPluginInstance> plugin_;
    juce::MidiBuffer midi_;
    std::thread dsp_;
    std::atomic<bool> finished_{false};
};
} // namespace armix::vst
#endif
