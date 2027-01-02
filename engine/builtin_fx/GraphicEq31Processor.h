// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPower.h"
#include "NativeMidiScalarOwner.h"
#include "GraphicEq31Core.h"
#include "GraphicEq31Spectrum.h"
#include "FxSpsc.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#if defined(ARMIX_GEQ31_VECTOR_ASSET) && ARMIX_GEQ31_VECTOR_ASSET
#include <BinaryData.h>
#endif
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <limits>
#include <vector>
#include <utility>

namespace armix::builtin_fx {

class GraphicEq31Processor final : public juce::AudioProcessor,
                                   public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.graphic-eq31.v1";
    static constexpr int stateMagic=0x47455131; // GEQ1, independent of PEQ
    struct Completion {
        std::uint64_t requestId=0;
        bool applied=false;
    };
    GraphicEq31Processor()
        : juce::AudioProcessor(BusesProperties()
              .withInput("Input",juce::AudioChannelSet::stereo(),true)
              .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
          params_(*this,nullptr,"GEQ31",makeParameters()) {
        for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i)
            bandValues_[i]=params_.getRawParameterValue(paramId(i));
        levelValue_=params_.getRawParameterValue("levelDb");
    }

    const juce::String getName() const override {return "Graphic EQ 31";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Manual";}
    void changeProgramName(int,const juce::String&) override {}
    // Product GUI now renders ONLY in the approved /preview/ WebView2.
    // Keep the old JUCE Editor class compiled for source-state regression,
    // but prevent any native HWND route from opening a second renderer.
    bool hasEditor() const override {return true;} // Existing native GEQ31 SVG factory.
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }

    void prepareToPlay(double sampleRate,int /*maxFrames*/) override {
        ready_=core_.prepare(sampleRate);
        if(!ready_)return;
        for(std::size_t i=0;i<bandValues_.size();++i)
            core_.setGain(i,static_cast<double>(bandValues_[i]->load(std::memory_order_relaxed)));
        levelGain_.reset(sampleRate,0.015); // 15 ms, no clicks or lookahead
        lastLevelDb_=levelValue_->load(std::memory_order_acquire);
        rtLevelDb_.store(lastLevelDb_,std::memory_order_release);
        levelGain_.setCurrentAndTargetValue(
            core_.linearGainForDb(lastLevelDb_));
        peak_.store(0.f,std::memory_order_relaxed);
    }
    void releaseResources() override {ready_=false;}
    bool isReady() const noexcept {return ready_;}
    void consumeRealtimeEdits() noexcept override {
        // Regular single-band JUCE edits remain lock-free. A 31-band user
        // preset publishes one bounded even/odd generation so the audio
        // callback cannot observe a partially recalled EQ curve.
        if(!ready_||midiAudioHold_.load(std::memory_order_acquire))return;
        const auto before=presetWriteSeq_.load(std::memory_order_acquire);
        if((before&1u)!=0u)return;
        std::array<float,GraphicEq31Core::bandCount> values{};
        for(std::size_t i=0;i<values.size();++i)
            values[i]=bandValues_[i]->load(std::memory_order_relaxed);
        const float levelDb=levelValue_->load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto after=presetWriteSeq_.load(std::memory_order_acquire);
        if(before!=after||(after&1u)!=0u)return;
        for(std::size_t i=0;i<values.size();++i)
            (void)core_.setGain(i,values[i]);
        // Same accepted generation as all 31 gains; never publish a
        // partially recalled Output Level ahead of the fader curve.
        rtLevelDb_.store(levelDb,std::memory_order_release);
        // The completed callback, NOT a WebView click, ACKs a native edit.
        // All parameters were published by CONTROL before the request token;
        // audio has now consumed the same atomic snapshot without allocating.
        GeqEdit edit{};
        if(completionGeq_.canPush()&&queuedGeq_.pop(edit)){
            bool applied=true;
            if(edit.fence){
                applied=edit.fence->load(std::memory_order_acquire)==edit.generation;
                if(applied){
                    if(edit.index==GraphicEq31Core::bandCount)rtLevelDb_.store(edit.db,std::memory_order_release);
                    else applied=core_.setGain(edit.index,edit.db);
                    if(applied)midiAudioHold_.store(true,std::memory_order_release);
                }
            }
            (void)completionGeq_.push({edit.id,applied});
        }
    }
    void sealForRealtime() noexcept override {published_=true;}
    bool stateSnapshotQuiescent() const noexcept override {
        return ready_&&controlEditsSettled()&&!midiAudioHold_.load(std::memory_order_acquire)&&
               (presetWriteSeq_.load(std::memory_order_acquire)&1u)==0u &&
            queuedGeq_.empty() && completionGeq_.empty();
    }
    bool supportsExactIdle() const noexcept override {return true;}
    bool tryExactIdle(const float* left,const float* right,int frames) noexcept override {
        // Cheap rejection first: non-flat EQ, an active output ramp or
        // pending ACK always uses the ordinary DSP path, including tails.
        if(!ready_||frames<=0||!core_.flatSettled()||levelGain_.isSmoothing()||
           levelGain_.getCurrentValue()!=1.f||levelGain_.getTargetValue()!=1.f||
           lastLevelDb_!=0.f||midiAudioHold_.load(std::memory_order_acquire)||!queuedGeq_.empty()||!completionGeq_.empty())return false;
        const auto before=presetWriteSeq_.load(std::memory_order_acquire);
        if(before&1u)return false;
        for(auto* value:bandValues_)
            if(value->load(std::memory_order_relaxed)!=0.f)return false;
        if(levelValue_->load(std::memory_order_relaxed)!=0.f)return false;
        std::atomic_thread_fence(std::memory_order_acquire);
        if(presetWriteSeq_.load(std::memory_order_acquire)!=before||
           !queuedGeq_.empty())return false;
        float peak=0.f;
        if(!core_.tryUnityPeak(left,right,static_cast<std::size_t>(frames),peak))return false;
        spectrum_.push(left,right,frames,core_.sampleRate());
        // Equivalent to settled unity multiplication, with the same meter.
        // No edit ACK is consumed here; first changed block uses processBlock.
        peak_.store(peak,std::memory_order_relaxed);
        return true;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!ready_||pcm.getNumChannels()<2||pcm.getNumSamples()<=0)return;
        consumeRealtimeEdits();
        const auto count=pcm.getNumSamples();
        auto* l=pcm.getWritePointer(0);
        auto* r=pcm.getWritePointer(1);
        // One explicit OUTPUT LEVEL after the 31-band EQ, in the existing
        // render graph. 15ms gain smoothing is sample-accurate and RT-safe.
        core_.processStereo(l,r,static_cast<std::size_t>(count));
        const float acceptedLevel=rtLevelDb_.load(std::memory_order_acquire);
        if(acceptedLevel!=lastLevelDb_) {
            levelGain_.setTargetValue(core_.linearGainForDb(acceptedLevel));
            lastLevelDb_=acceptedLevel;
        }
        float peak=0.f;
        for(int n=0;n<count;++n) {
            const float gain=levelGain_.getNextValue();
            const float outL=l[n]*gain, outR=r[n]*gain;
            // Extreme finite upstream PCM can overflow float only AFTER
            // the operator's explicit Output gain. Contain the resulting
            // non-finite sample before the rack/mixer/DAC; do not clamp
            // legitimate finite >0 dBFS peaks or hide headroom errors.
            l[n]=std::isfinite(outL)?outL:0.f;
            r[n]=std::isfinite(outR)?outR:0.f;
            peak=std::max(peak,std::max(std::abs(l[n]),std::abs(r[n])));
        }
        peak_.store(peak,std::memory_order_relaxed);
        spectrum_.push(l,r,count,core_.sampleRate());
    }
    GraphicEq31SpectrumTap& spectrumTap() noexcept {return spectrum_;}
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& destination) override {
        // CONTROL thread. Only one fixed-size, versioned state per insert.
        juce::MemoryOutputStream out(destination,false);
        // GEQ1 v4: 31 bands + one EXPLICIT Output Level (136 bytes).
        // v1/v2 obsolete hidden trims remain discarded; v3 restores unity.
        out.writeInt(stateMagic);out.writeInt(4);
        for(auto* p:bandValues_)out.writeFloat(p->load(std::memory_order_acquire));
        out.writeFloat(acceptedLevelDb());
    }
    bool restoreUnpublishedState(const void* bytes,int length) {
        constexpr int bandBytes=static_cast<int>(GraphicEq31Core::bandCount)*4;
        constexpr int v1Bytes=8+bandBytes+8; // obsolete input + output
        constexpr int v2Bytes=8+bandBytes+4; // obsolete input
        constexpr int v3Bytes=8+bandBytes;   // band-only
        constexpr int v4Bytes=8+bandBytes+4; // explicit Output Level
        if(published_||!bytes||
           (length!=v1Bytes&&length!=v2Bytes&&length!=v3Bytes&&
            length!=v4Bytes))return false;
        juce::MemoryInputStream input(bytes,static_cast<std::size_t>(length),false);
        if(input.readInt()!=stateMagic)return false;
        const int version=input.readInt();
        if((version==1&&length!=v1Bytes)||
           (version==2&&length!=v2Bytes)||
           (version==3&&length!=v3Bytes)||
           (version==4&&length!=v4Bytes)||
           (version<1||version>4))return false;
        std::array<float,GraphicEq31Core::bandCount> bands{};
        for(auto& value:bands) {
            value=input.readFloat();
            if(!std::isfinite(value)||value< -12.f||value>12.f)return false;
        }
        float explicitLevel=0.f;
        if(version==4) {
            explicitLevel=input.readFloat();
            if(!std::isfinite(explicitLevel)||
               explicitLevel< -24.f||explicitLevel>6.f)return false;
        }else {
            // Old input/output trims are validated only to reject corrupted
            // sessions, then DISCARDED, never reactivated as Output Level.
            for(int i=0;i<(version==1?2:version==2?1:0);++i) {
                const float obsoleteTrim=input.readFloat();
                if(!std::isfinite(obsoleteTrim)||
                   obsoleteTrim< -12.f||obsoleteTrim>12.f)return false;
            }
        }
        if(!input.isExhausted())return false;
        // Nothing mutates until the entire binary state is validated.
        for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i)
            setParameter(paramId(i),bands[i]);
        setParameter("levelDb",explicitLevel);
        if(ready_)prepareToPlay(core_.sampleRate(),0);
        return true;
    }

    void setStateInformation(const void* bytes,int count) override {
        (void)restoreUnpublishedState(bytes,count);
    }
    // CONTROL/UI snapshot of the accepted 31 APVTS targets. Never reads
    // a transient slider pixel position and never touches realtime history.
    std::array<float,GraphicEq31Core::bandCount> acceptedBands() const noexcept {
        std::array<float,GraphicEq31Core::bandCount> bands{};
        for(std::size_t i=0;i<bands.size();++i)
            bands[i]=bandValues_[i]->load(std::memory_order_acquire);
        return bands;
    }
    bool setBandsFromPreset(
            const std::array<float,GraphicEq31Core::bandCount>& values,
            float levelDb=0.f) {
        if(midiPending())return false;
        for(const auto db:values)
            if(!std::isfinite(db)||db < -12.f||db > 12.f)return false;
        if(!std::isfinite(levelDb)||levelDb< -24.f||levelDb>6.f)return false;
        // CONTROL thread only. Two atomic increments fence one committed
        // 31-band target array; realtime skips incomplete batches.
        presetWriteSeq_.fetch_add(1u,std::memory_order_acq_rel);
        std::atomic_thread_fence(std::memory_order_acq_rel);
        for(std::size_t i=0;i<values.size();++i)
            setBandFromUi(i,values[i]);
        setLevelFromUi(levelDb);
        presetWriteSeq_.fetch_add(1u,std::memory_order_release);
        return true;
    }
    // One message-thread writer and ONE audio callback reader. This narrow
    // token queue does not carry sound data or execute JUCE parameter setters
    // on the realtime thread. Band/Output edits use the same APVTS target
    // cache as native/editor factory recall, preserving legacy .smix states.
    bool queueBandEdit(std::size_t index,float db,std::uint64_t requestId) {
        if(midiPending()||!ready_||requestId==0||index>=GraphicEq31Core::bandCount||
           !std::isfinite(db)||db<-12.f||db>12.f||!queuedGeq_.canPush())
            return false;
        setBandFromUi(index,db);
        return trackControlEdit(queuedGeq_.push({requestId}));
    }
    bool queueOutputEdit(float db,std::uint64_t requestId) {
        if(midiPending()||!ready_||requestId==0||!std::isfinite(db)||
           db<-24.f||db>6.f||!queuedGeq_.canPush())return false;
        setLevelFromUi(db);
        return trackControlEdit(queuedGeq_.push({requestId}));
    }
    bool queueCurveEdit(
            const std::array<float,GraphicEq31Core::bandCount>& bands,
            float outputDb,std::uint64_t requestId) {
        if(midiPending()||!ready_||requestId==0||!queuedGeq_.canPush()||
           !setBandsFromPreset(bands,outputDb))return false;
        return trackControlEdit(queuedGeq_.push({requestId}));
    }
    void settleDetachedStateStep() override {
        Completion completion{};
        (void)pollCompletion(completion);
        consumeRealtimeEdits();
        (void)pollCompletion(completion);
    }
    bool pollCompletion(Completion& result) noexcept {
        if(!completionGeq_.pop(result))return false;
        if(midiEdit_.id&&result.requestId==midiEdit_.id){
            if(result.applied){
                setParameter(midiEdit_.index==GraphicEq31Core::bandCount?juce::String("levelDb"):paramId(midiEdit_.index),midiEdit_.db);
                midiAudioHold_.store(false,std::memory_order_release);
            }
            midiEdit_={};(void)settleControlEdit(true);
            (void)settleMidiScalar(result.requestId,result.applied);
            return false;
        }
        return settleControlEdit(true);
    }
    size_t midiCount()const noexcept override{return GraphicEq31Core::bandCount+1;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<std::string_view,31> ids{{
"band0","band1","band2","band3","band4","band5","band6","band7","band8","band9","band10","band11","band12","band13","band14","band15","band16","band17","band18","band19","band20","band21","band22","band23","band24","band25","band26","band27","band28","band29","band30"
        }};
        if(i<ids.size())return MidiScalarSpec{ids[i],graphicEq31Labels[i],-12,12,false,241};
        if(i==ids.size())return MidiScalarSpec{"levelDb","Output Level",-24,6,false,301};
        return {};
    }
    double midiRaw(size_t i)const noexcept override{
        if(i<GraphicEq31Core::bandCount)return bandValues_[i]->load(std::memory_order_acquire);
        return i==GraphicEq31Core::bandCount?acceptedLevelDb():0.;
    }
    void serviceMidiScalar()noexcept override{if(midiPending()){Completion ignored{};(void)pollCompletion(ignored);}}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i)||!queuedGeq_.canPush())return false;
        const auto db=static_cast<float>(std::round(raw*10.)/10.);
        GeqEdit edit{request,i,db,fence,generation};
        if(!trackControlEdit(queuedGeq_.push(edit)))return false;
        midiEdit_=edit;return true;
    }
public:
    float acceptedLevelDb() const noexcept {
        return levelValue_->load(std::memory_order_acquire);
    }
    void setLevelFromUi(float db) {
        if(!midiPending()&&std::isfinite(db)&&db>=-24.f&&db<=6.f)
            setParameter("levelDb",db);
    }
    juce::AudioProcessorValueTreeState& parameters() noexcept {return params_;}
    float observedPeak() const noexcept {return peak_.load(std::memory_order_relaxed);}
    void setBandFromUi(std::size_t index,float db) {
        if(!midiPending()&&index<GraphicEq31Core::bandCount&&std::isfinite(db)&&db>=-12.f&&db<=12.f)
            setParameter(paramId(index),db);
    }
    void setFlatFromUi() {
        // Flat preserves the currently accepted Output Level, while all 31
        // bands pass through the same bounded preset generation fence.
        const std::array<float,GraphicEq31Core::bandCount> flat{};
        (void)setBandsFromPreset(flat,acceptedLevelDb());
    }
private:
    static juce::String paramId(std::size_t i) {
        return "band"+juce::String(static_cast<int>(i));
    }
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters() {
        juce::AudioProcessorValueTreeState::ParameterLayout result;
        for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i)
            result.add(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{paramId(i),1},
                juce::String(graphicEq31Labels[i])+" Hz",
                juce::NormalisableRange<float>(-12.f,12.f,.1f),0.f));
        result.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{"levelDb",1},"Output Level",
            juce::NormalisableRange<float>(-24.f,6.f,.1f),0.f));
        return result;
    }
    void setParameter(const juce::String& id,float db) {
        if(auto* p=dynamic_cast<juce::RangedAudioParameter*>(params_.getParameter(id))) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(db));
            p->endChangeGesture();
        }
    }
    juce::AudioProcessorValueTreeState params_;
    GraphicEq31Core core_;
    std::array<std::atomic<float>*,GraphicEq31Core::bandCount> bandValues_{};
    std::atomic<float>* levelValue_=nullptr;
    std::atomic<float> rtLevelDb_{0.f};
    juce::SmoothedValue<float,juce::ValueSmoothingTypes::Linear> levelGain_;
    float lastLevelDb_=0.f;
    std::atomic<float> peak_{0.f};
    GraphicEq31SpectrumTap spectrum_;
    std::atomic<std::uint32_t> presetWriteSeq_{0u};
    struct GeqEdit {uint64_t id=0;size_t index=0;float db=0;const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;};
    FxSpsc<GeqEdit,16> queuedGeq_{};
    GeqEdit midiEdit_{};
    std::atomic<bool> midiAudioHold_{false};
    FxSpsc<Completion,16> completionGeq_{};
    bool published_=false,ready_=false;
};

// Shared native zero-detent control: 31 faders plus Output Level.
// JUCE slider wheel already owns its host automation gesture and calls
// snapValue(value, notDragging); never create parallel editor param state.
class GraphicEq31DetentSlider final : public juce::Slider {
public:
    void setZeroDetent(double captureDb,double releaseDb) noexcept {
        jassert(captureDb>0.0 && releaseDb>captureDb);
        captureDb_=captureDb;
        releaseDb_=releaseDb;
    }
    void mouseDown(const juce::MouseEvent& event) override {
        detentEngaged_=std::abs(getValue())<0.001;
        wheelEscapingZero_=false;
        juce::Slider::mouseDown(event);
    }
    double snapValue(double attemptedValue,DragMode dragMode) override {
        if(dragMode==notDragging) {
            // The JUCE wheel path owns the automation gesture. A step into
            // or ACROSS 0 dB captures exactly once. Outbound steps from 0
            // must pass through the whole capture band without oscillation.
            const double current=getValue();
            if(std::abs(current)<=0.001) {
                wheelEscapingZero_=true;
                wheelEscapeDirection_=attemptedValue>0.0?1:
                                      attemptedValue<0.0?-1:0;
                return juce::Slider::snapValue(attemptedValue,dragMode);
            }
            if(wheelEscapingZero_ &&
               current*wheelEscapeDirection_>0.0 &&
               attemptedValue*wheelEscapeDirection_>0.0 &&
               std::abs(attemptedValue)>std::abs(current)) {
                if(std::abs(attemptedValue)>captureDb_)
                    wheelEscapingZero_=false;
                return juce::Slider::snapValue(attemptedValue,dragMode);
            }
            wheelEscapingZero_=false;
            if(std::abs(attemptedValue)<=captureDb_ ||
               (current<0.0&&attemptedValue>0.0) ||
               (current>0.0&&attemptedValue<0.0))
                return 0.0;
            return juce::Slider::snapValue(attemptedValue,dragMode);
        }
        wheelEscapingZero_=false;
        // Drag hysteresis is UI-only; accepted APVTS retains 0.1dB steps.
        if(std::abs(attemptedValue)<=(detentEngaged_?releaseDb_:captureDb_)) {
            detentEngaged_=true;
            return 0.0;
        }
        detentEngaged_=false;
        return juce::Slider::snapValue(attemptedValue,dragMode);
    }
private:
    double captureDb_=1.1,releaseDb_=1.8;
    bool detentEngaged_=false;
    bool wheelEscapingZero_=false;
    int wheelEscapeDirection_=0;
};

class GraphicEq31Editor final : public juce::AudioProcessorEditor, private juce::Timer {
    friend struct GraphicEq31RasterProbe;
public:
    // Readback from the existing mixer-authoritative global/rack/insert gates.
    struct HostBypassState {
        bool valid=false;
        bool slotBypassed=false;
        bool rackBypassed=false;
        bool globalBypassed=false;
        bool effectiveBypassed() const noexcept {
            return valid && (slotBypassed || rackBypassed || globalBypassed);
        }
    };
    void bindHostPower(std::function<bool(bool)> request,
                       std::function<HostBypassState()> readback) {
        requestBypass_=std::move(request);
        readHostPower_=std::move(readback);
        refreshHostPower();
    }
    void synchronizeHostPower() {refreshHostPower();}
    // Size is presentation-only. The host returns the applied size when
    // a smaller mode is required to fit the current monitor work area.
    void bindHostFaceSize(int initial,std::function<int(int)> request){
        requestFaceSize_=std::move(request);
        for(auto* b:sizeButtons())b->setVisible(bool(requestFaceSize_));
        setFaceSelection(initial);resized();
    }
    static constexpr int faceHeight=280,drawerHeight=156;
    void reflectHostFaceSize(int value){setFaceSelection(value);}
    void bindHostDrawerSize(std::function<void(int)> request){
        requestDrawerSize_=std::move(request);
        drawerToggle_.setVisible(bool(requestDrawerSize_));resized();
    }
    using StereoMeterSteps=std::array<int,2>;
    void bindHostStereoMeter(std::function<StereoMeterSteps()> readback){
        readHostStereoMeter_=std::move(readback);refreshHostStereoMeter();
    }

    struct UserPresetEntry {juce::String id,name;};
    // Host owns disk IO, exact graph lease and typed .armixfx validation.
    // The editor is only a view; no parallel preset file store.
    void bindUserPresetService(
        std::function<std::vector<UserPresetEntry>()> enumerate,
        std::function<juce::String(const juce::String&)> saveNew,
        std::function<bool(const juce::String&)> recall) {
        listUserPresets_=std::move(enumerate);
        saveUserPreset_=std::move(saveNew);
        recallUserPreset_=std::move(recall);
        save_.setEnabled(static_cast<bool>(saveUserPreset_));
        refreshPresetList();
    }

public:
    // Approved Figma GEQ31 expanded and collapsed chassis.
    static constexpr int chassisCornerRadius=8;
    explicit GraphicEq31Editor(GraphicEq31Processor& processor)
        : juce::AudioProcessorEditor(processor), processor_(processor) {
        setLookAndFeel(&skin_);
#if defined(ARMIX_GEQ31_VECTOR_ASSET) && ARMIX_GEQ31_VECTOR_ASSET
        // Cache an opaque software-backed ARGB chassis, shared by editors.
        // The raw JPEG blit disappeared in the actual Windows Direct2D peer.
        // Upload the same explicit pixel format used by the verified knob PNG.
        static const auto chassis=[]{
            const auto source=juce::ImageCache::getFromMemory(
                BinaryData::geq31_brushed_metal_jpg,BinaryData::geq31_brushed_metal_jpgSize);
            if(!source.isValid())return juce::Image{};
            const auto w=source.getWidth(),h=source.getHeight();
            juce::Image result(juce::Image::ARGB,w,h,true,juce::SoftwareImageType{});
            {
                const juce::Image::BitmapData in(source,juce::Image::BitmapData::readOnly);
                juce::Image::BitmapData out(result,juce::Image::BitmapData::writeOnly);
                for(int y=0;y<h;++y){
                    const auto t=float(y)/float(juce::jmax(1,h-1));
                    const auto white=.08f*(1.f-t),black=.03f*t;
                    for(int x=0;x<w;++x){
                        const auto src=in.getPixelColour(x,y);
                        const auto light=[=](juce::uint8 v){
                            return static_cast<juce::uint8>(juce::roundToInt(v*(1.f-white-black)+255.f*white));
                        };
                        out.setPixelColour(x,y,juce::Colour::fromRGB(
                            light(src.getRed()),light(src.getGreen()),light(src.getBlue())));
                    }
                }
            } // commit upload before retaining or painting the bitmap
            return result;
        }();
        brushedMetal_=chassis;
#endif
        // The existing ArSonMix rack/ChannelId owns this JUCE editor window.
        // The owner's original grouped SVG provides EVERY track and thumb.
        for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i) {
            auto& slider=sliders_[i];
            slider.setComponentID("geq31-band-"+juce::String(static_cast<int>(i)));
            slider.setSliderStyle(juce::Slider::LinearVertical);
            slider.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            slider.setDoubleClickReturnValue(true,0.);
            slider.setScrollWheelEnabled(true);
            slider.setZeroDetent(1.1,1.8); // 31-band 0dB detent
            slider.setTooltip(juce::String(graphicEq31Labels[i])+
                " Hz  |  -12 ... +12 dB  |  Double-click: 0 dB");
            // Preset identity is reconciled from all 31 accepted parameter
            // values on the message-thread refresh, not from one async
            // SliderAttachment notification that might arrive mid-preset.
            bandSurface_.addAndMakeVisible(slider);
            attachments_.emplace_back(std::make_unique<Attachment>(
                processor_.parameters(),"band"+juce::String(static_cast<int>(i)),slider));
        }

        // New owner-selected black PNG is static. Pointer/outer arc are coded
        // in JUCE LookAndFeel, not embedded in this asset.
        level_.setComponentID("geq31.output-level");
        level_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        level_.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
        level_.setDoubleClickReturnValue(true,0.);
        level_.setScrollWheelEnabled(true);
        level_.setZeroDetent(0.65,1.2); // rotary unity detent
        level_.setTooltip("Output Level -24 ... +6 dB (double-click: 0)");
        level_.onValueChange=[this]{
            repaint(outputRailX(),232,rightRailWidth,30);
        };
        levelAttachment_=std::make_unique<Attachment>(
            processor_.parameters(),"levelDb",level_);
        addAndMakeVisible(level_);
        viewport_.setViewedComponent(&bandSurface_,false);
        viewport_.setScrollBarsShown(false,true);
        viewport_.setScrollBarThickness(7);
        addAndMakeVisible(viewport_);

        // Factory + real host-owned .armixfx user presets share one selector.
        // Save/read/recall are disabled until a valid host lease is bound.
        preset_.setComponentID("geq31.preset");
        preset_.setColour(juce::ComboBox::textColourId,juce::Colour(0xff2e414a));
        preset_.setJustificationType(juce::Justification::centredLeft);
        preset_.setTooltip("Factory and saved Graphic EQ 31 presets");
        preset_.onChange=[this]{selectPreset(preset_.getSelectedId());};
        refreshPresetList();
        addAndMakeVisible(preset_);

        save_.setComponentID("geq31.save");
        save_.setButtonText("Save");
        save_.setTooltip("Save current 31-band EQ as a new user preset");
        save_.setEnabled(false);
        save_.onClick=[this]{promptSavePreset();};
        addAndMakeVisible(save_);

        power_.setComponentID("geq31.host-bypass");
        power_.setButtonText({});
        power_.setTitle("Graphic EQ 31 Power");
        power_.setClickingTogglesState(false);
        power_.setEnabled(false); // no mixer lease: no fake power authority
        power_.setTooltip("FX state unavailable");
        power_.onClick=[this]{
            if(!readHostPower_||!requestBypass_)return;
            const auto before=readHostPower_();
            if(!before.valid||before.globalBypassed||before.rackBypassed) {
                refreshHostPower();
                return;
            }
            (void)requestBypass_(!before.slotBypassed);
            refreshHostPower(); // reflect actual accepted host state only
        };
        addAndMakeVisible(power_);

        close_.useGeq31Lens();
        close_.setComponentID("geq31.close");
        close_.setTooltip("Close Graphic EQ 31");
        close_.onClick=[this]{
            if(auto* window=dynamic_cast<juce::DocumentWindow*>(
                   getTopLevelComponent()))
                window->setVisible(false); // retain mixer FX & preset state
        };
        addAndMakeVisible(close_);

        flat_.setComponentID("geq31.flat");
        flat_.setButtonText("Flat");
        flat_.setTooltip("Reset all 31 EQ bands to 0 dB");
        flat_.onClick=[this]{
            selectedUserId_.clear();
            processor_.setFlatFromUi(); // Preserve the output level
            preset_.setSelectedId(matchingFactoryPreset(),
                                  juce::dontSendNotification);
        };
        addAndMakeVisible(flat_);
        for(std::size_t i=0;i<faceModes_.size();++i){
            auto* b=sizeButtons()[i];const int percent=faceModes_[i];
            b->setComponentID("geq31.size."+juce::String(percent));
            b->setTitle("Graphic EQ size "+juce::String(percent)+"%");
            b->setToggleable(true);
            addChildComponent(b); // no native host binding, no interactive target
            b->onClick=[this,percent]{if(requestFaceSize_)setFaceSelection(requestFaceSize_(percent));};
        }
        setResizable(true,true);
        // Hardware stays 1:1 as authored SVG; only the 31-band viewport
        // renders at 80%. Header/control sizes are deliberately unchanged.
        // Descendant listener is passive on actual controls and active only
        // on owner-blank background; mixer WebView2 CSS stays untouched.
        addMouseListener(this,true);
        setResizeLimits(860,280,1760,280);
        setSize(1430,280);
        drawerToggle_.setComponentID("geq31.spectrum.toggle");
        drawerToggle_.setColour(juce::TextButton::textColourOnId,juce::Colour(0xffe2fbff));
        drawerToggle_.setColour(juce::TextButton::textColourOffId,juce::Colour(0xff253b43));
        drawerToggle_.setClickingTogglesState(false);
        drawerToggle_.setTooltip("Show or hide the live post-EQ spectrum (dBFS)");
        addChildComponent(drawerToggle_);
        drawerToggle_.onClick=[this]{toggleSpectrum();};
        spectrumDb_.fill(-72.f);spectrumPeak_.fill(-72.f);
        startTimerHz(6); // GUI-only external host readback; no audio work
    }

    ~GraphicEq31Editor() override {
        processor_.spectrumTap().setRequested(false);
        removeMouseListener(this);
        dragWindow_=nullptr;
        stopTimer();
        setLookAndFeel(nullptr);
    }
    // Move only the existing host-owned floating DocumentWindow. Clicking
    // sliders/knob/buttons/preset never arms window dragging.
    void mouseDown(const juce::MouseEvent& event) override {
        if(!event.mods.isLeftButtonDown()||!isDragSurface(event))return;
        if(auto* window=dynamic_cast<juce::DocumentWindow*>(getTopLevelComponent())) {
            dragWindow_=window;
            windowDragger_.startDraggingComponent(window,event);
        }
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        if(!dragWindow_ || !event.mods.isLeftButtonDown()
            || !isDragSurface(event))return;
        windowDragger_.dragComponent(dragWindow_.getComponent(),event,nullptr);
    }
    void mouseUp(const juce::MouseEvent&) override {dragWindow_=nullptr;}


    void paint(juce::Graphics& g) override {
        const int width=getWidth();
        const auto chassis=getLocalBounds();
        // Opening Spectrum extends this chassis; there is no second faceplate.
        paintBrushedMetal(g,chassis);
        g.setColour(juce::Colour::fromRGB(94,102,106).withAlpha(.72f));
        g.drawRoundedRectangle(chassis.toFloat().reduced(.5f),float(chassisCornerRadius)-.5f,1.f);
        g.setColour(juce::Colour::fromRGB(33,46,52));
        g.setFont(inter(19.f,true));
        g.drawText("Graphic EQ 31",20,7,186,30,juce::Justification::centredLeft);
        g.setFont(inter(11.5f));
        g.setColour(juce::Colour(0xff3f5059));
        if(width>=920)
            g.drawText(juce::String::fromUTF8("ARSONMIX / 1/3 OCTAVE / ±12 dB"),
                       148,12,244,20,juce::Justification::centredLeft);
        g.setColour(juce::Colour::fromRGB(76,90,97).withAlpha(.45f));
        g.drawHorizontalLine(44,0.f,static_cast<float>(width));
        if(requestFaceSize_){
            const auto group=small_.getBounds().getUnion(large_.getBounds()).expanded(3,3).toFloat();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xffa9b6be),0.f,group.getY(),
                juce::Colour(0xffd7e0e3),0.f,group.getBottom(),false));
            g.fillRoundedRectangle(group,4.f);
            g.setColour(juce::Colour(0xff788993));g.drawRoundedRectangle(group.reduced(.5f),3.5f,1.f);
        }
        // The approved WebView has one calibrated ruler on the left.
        const auto majorTickY=[this](float sourceY) noexcept {
            return juce::roundToInt(
                static_cast<float>(viewport_.getY())+
                sourceY*static_cast<float>(sliders_[0].getHeight())/2042.f);
        };
        g.setColour(juce::Colour(0xff344047));
        g.setFont(inter(11.f,true,true));
        for(const auto& tick:std::array<std::pair<float,const char*>,3>{{
                {208.75f,"+12"},{918.33f,"0"},{1627.92f,"-12"}}}) {
            const int labelY=majorTickY(tick.first)-9;
            g.drawText(tick.second,4,labelY,36,19,
                       juce::Justification::centredRight);
        }
        paintHostStereoMeter(g);
        // The LED lane paints 7px L/R text. Reset font and ink after that
        // paint, so the OUTPUT engraving never inherits the tiny lane font.
        g.setColour(juce::Colour(0xff344047));
        auto outputCaption=inter(12.f,true);
        outputCaption.setExtraKerningFactor(.028f);
        g.setFont(outputCaption);
        g.drawText("OUTPUT",outputRailX(),64,
                   rightRailWidth,17,juce::Justification::centred);
        g.setFont(inter(11.5f,false,true));
        g.drawText(juce::String(level_.getValue(),1)+" dB",
                   outputRailX(),238,
                   rightRailWidth,20,juce::Justification::centred);
        if(spectrum_)paintSpectrum(g);
    }
    void paintOverChildren(juce::Graphics& g) override {
        // Same ImmerSIB visual language; from host readback only.
        const bool bypassed=hostBypassed_.value_or(false);
        const bool unavailable=hostLeaseWasValid_&&!hostBypassed_.has_value();
        if(!bypassed&&!unavailable)return;
        if(bypassed){
            armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),45,armix::ui::BuiltInFxBypass::insert);
            return;
        }
        juce::Graphics::ScopedSaveState state(g);
        // Dim child SVG tracks / native sliders as well as background.
        // Keep Power/Close visible and accessible during bypass.
        g.excludeClipRegion(power_.getBounds());
        g.excludeClipRegion(close_.getBounds());
        g.setColour(juce::Colour(0xb803060a));
        g.fillRect(0,45,getWidth(),getHeight()-45);
        const auto label=juce::Rectangle<int>(
            viewport_.getX(),118,viewport_.getWidth(),115);
        auto font=juce::Font(juce::FontOptions(
            34.f,juce::Font::bold));
        font.setExtraKerningFactor(0.055f);
        g.setFont(font);
        g.setColour(juce::Colour(0xb8000307));
        g.drawText("FX UNAVAILABLE",
                   label.translated(0,3),juce::Justification::centred,false);
        g.setColour(juce::Colour(0xffd0dce1));
        g.drawText("FX UNAVAILABLE",
                   label,juce::Justification::centred,false);
    }
    void resized() override {
        // Compact 80%-scale hardware: 31 x 40 px = 1240px, 229px tall.
        // Match the WebView 44px header, 38px scale, 40px cell and
        // 32px far-right gutter, without scaling/retargeting the sliders.
        constexpr int x0=43, artY=46, artH=229;
        viewport_.setBounds(x0,artY,juce::jmax(1,outputRailX()-x0),233);
        level_.setBounds(outputRailX()+4,140,92,92);
        bandSurface_.setSize(static_cast<int>(
            GraphicEq31Core::bandCount)*bandCellWidth,artH);
        for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i)
            sliders_[i].setBounds(static_cast<int>(i)*bandCellWidth,0,
                                  bandCellWidth,artH);
        // Match the WebView 24px control row in the same 44px header.
        const int r=getWidth();
        // Native hosting uses the 1430px authored face, then transforms the
        // whole editor for S/M/L. If narrower, shift the control cluster together.
        const int presetRightLimit=requestDrawerSize_?r-553:r-368;
        const auto presetX=juce::jlimit(250,juce::jmax(250,presetRightLimit),r/2-19);
        preset_.setBounds(presetX,11,152,24);
        save_.setBounds(presetX+160,11,56,24);
        flat_.setBounds(presetX+224,11,44,24);
        if(requestFaceSize_){
            int x=presetX+279;
            for(auto* b:sizeButtons()){b->setBounds(x,14,21,18);x+=22;}
        }
        power_.setBounds(r-73,11,24,24);
        close_.setBounds(r-45,11,24,24);
        drawerToggle_.setBounds(presetX+368,10,100,24);
    }

private:
    void toggleSpectrum(){
        if(!requestDrawerSize_)return;
        if(spectrum_){
            processor_.spectrumTap().setRequested(false);spectrum_.reset();
        }else spectrum_=std::make_unique<GraphicEq31Spectrum>();
        spectrumDb_.fill(-72.f);spectrumPeak_.fill(-72.f);hold_.fill(0);
        suspect_=-1;candidate_=-1;candidateTicks_=0;quietTicks_=0;
        drawerToggle_.setToggleState(bool(spectrum_),juce::dontSendNotification);
        drawerToggle_.setButtonText(juce::String::fromUTF8(spectrum_?"SPECTRUM  ▴":"SPECTRUM  ▾"));
        requestDrawerSize_(faceHeight+(spectrum_?drawerHeight:0));
        processor_.spectrumTap().setRequested(bool(spectrum_)&&isShowing());
        startTimerHz(spectrum_?24:6);
        repaint();
    }
    void refreshSpectrum(){
        const auto area=juce::Rectangle<int>(0,faceHeight,getWidth(),drawerHeight);
        GraphicEq31Spectrum::Bands db{};
        if(spectrum_->poll(processor_.spectrumTap(),db)){
            quietTicks_=0;
            int candidate=-1;float prominence=12.f;
            for(std::size_t i=1;i+1<db.size();++i){
                const auto margin=db[i]-std::max(db[i-1],db[i+1]);
                if(db[i]>-33.f&&margin>prominence){candidate=static_cast<int>(i);prominence=margin;}
            }
            if(candidate<0||candidate!=candidate_){candidate_=candidate;candidateTicks_=0;}
            else if(candidateTicks_<12)++candidateTicks_;
            suspect_=candidateTicks_>=12?candidate_:-1;
            for(std::size_t i=0;i<db.size();++i){
                spectrumDb_[i]=std::max(db[i],spectrumDb_[i]-2.f);
                if(spectrumDb_[i]>=spectrumPeak_[i]){
                    spectrumPeak_[i]=spectrumDb_[i];hold_[i]=18;
                }else if(hold_[i]>0)--hold_[i];
                else spectrumPeak_[i]=std::max(spectrumDb_[i],spectrumPeak_[i]-1.4f);
            }
            repaint(area);
        }else if(quietTicks_<13&&++quietTicks_==13){
            spectrumDb_.fill(-72.f);spectrumPeak_.fill(-72.f);hold_.fill(0);
            suspect_=-1;candidate_=-1;candidateTicks_=0;repaint(area);
        }
    }
    void paintBrushedMetal(juce::Graphics& g,juce::Rectangle<int> area) const {
        // Keep an opaque silver base on either renderer. One cached texture
        // covers the complete chassis; there's no per-frame gradient overlay.
        juce::Graphics::ScopedSaveState state(g);
        g.setColour(juce::Colour(0xffa0a1a1));
        g.fillRect(area);
        if(brushedMetal_.isValid()){
            g.setOpacity(1.f);
            g.drawImage(brushedMetal_,area.getX(),area.getY(),area.getWidth(),area.getHeight(),
                        0,0,brushedMetal_.getWidth(),brushedMetal_.getHeight());
        }
    }
    void paintSpectrum(juce::Graphics& g){
        const auto width=getWidth(),top=faceHeight+6;
        const auto first=viewport_.getX();
        const auto cell=float(bandCellWidth);
        const auto chart=juce::Rectangle<int>(23,top,width-46,140);
        if(!g.getClipBounds().intersects(chart))return;
        const auto inset=chart.toFloat();
        constexpr float y0=294.f,base=402.f;
        constexpr int segmentCount=12;
        constexpr float pitch=(base-y0)/float(segmentCount),separator=2.f;
        // Recessed metal bevel is two fixed strokes, not a live image blur.
        juce::ColourGradient bevel(juce::Colour(0xff222b2c),0.f,inset.getY(),
                                   juce::Colour(0xffeff4ef),0.f,inset.getBottom(),false);
        bevel.addColour(.84,juce::Colour(0xff7b8584));
        g.setGradientFill(bevel);
        g.fillRoundedRectangle(inset,7.f);
        g.setColour(juce::Colour(0xff142020));
        g.fillRoundedRectangle(inset.reduced(3.f),5.f);
        g.setColour(juce::Colour(0xff020303));
        g.fillRoundedRectangle(inset.reduced(6.f,5.f),5.f);
        g.setColour(juce::Colour(0xff7e9ba8));g.setFont(inter(10.f));
        const auto status=suspect_>=0?juce::String("Persistent peak: ")+
            juce::String(graphicEq31Hz[static_cast<std::size_t>(suspect_)],
                         graphicEq31Hz[static_cast<std::size_t>(suspect_)]==31.5?1:0)+" Hz":
            juce::String(quietTicks_>=13?"Waiting for signal":"");
        g.setFont(inter(9.f));g.setColour(juce::Colour(0xffa0adb3));
        const auto plotRight=first+viewport_.getWidth();
        const int axisRight=chart.getRight()-54;
        g.drawText("dBFS",axisRight+8,288,32,12,juce::Justification::centredLeft);
        g.setColour(suspect_>=0?juce::Colour(0xffffb25a):juce::Colour(0xffa0adb3));
        g.drawText(status,chart.getRight()-119,411,110,12,juce::Justification::centredRight);
        g.setFont(inter(10.f,false,true));
        g.setColour(juce::Colour(0xffa4b0b7));
        static const std::array<juce::String,4> ruler{
            "0",juce::String::fromUTF8("−24"),juce::String::fromUTF8("−48"),juce::String::fromUTF8("−72")};
        for(std::size_t i=0;i<ruler.size();++i){
            const auto y=juce::roundToInt(y0+(base-y0)*float(i)/3.f);
            g.drawText(ruler[i],axisRight-40,y-6,40,12,juce::Justification::centredRight);
        }
        g.setFont(inter(10.f));
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(first,top,viewport_.getWidth(),chart.getHeight());
        const auto steps=[=](float db) noexcept{
            return juce::jlimit(0,segmentCount,juce::roundToInt((db+72.f)/6.f));
        };
        // Pass 1: one gradient plane per lit column; snap height to a whole cell.
        const auto bandX=[&](std::size_t i){
            return float(first-viewport_.getViewPositionX())+(float(i)+.5f)*cell;
        };
        // Cache the six spectral anchors as a per-band gradient palette.
        static const auto palette=[]{
            constexpr std::array<std::size_t,6> at{0,7,12,19,25,30};
            const std::array<juce::Colour,6> colour{
                juce::Colour(0xffff791f),juce::Colour(0xffffe14c),juce::Colour(0xff38ffad),
                juce::Colour(0xff36dcff),juce::Colour(0xff9d86ff),juce::Colour(0xffff65ec)};
            std::array<juce::Colour,GraphicEq31Core::bandCount> result{};
            for(std::size_t j=1;j<at.size();++j)
                for(auto i=at[j-1];i<=at[j];++i)
                    result[i]=colour[j-1].interpolatedWith(colour[j],
                        float(i-at[j-1])/float(at[j]-at[j-1]));
            return result;
        }();
        constexpr float w=18.f;
        for(std::size_t i=0;i<spectrumDb_.size();++i){
            const auto left=bandX(i)-w*.5f;
            const auto active=palette[i];
            g.setColour(juce::Colour(0xff101618));
            g.fillRect(left,y0,w,base-y0);
            if(const int lit=steps(spectrumDb_[i]);lit>0){
                const auto leading=base-float(lit)*pitch;
                // One translucent draw leaves a 1px shoulder on each side.
                // The existing opaque lattice masks it along with the lamp.
                g.setColour(active.withAlpha(.22f));
                g.fillRect(left-1.f,leading,w+2.f,float(lit)*pitch);
                juce::ColourGradient ramp(active.interpolatedWith(juce::Colours::white,.16f),
                                          0.f,leading,active.darker(.14f),0.f,base,false);
                ramp.addColour(.55,active);
                g.setGradientFill(ramp);
                g.fillRect(left,leading,w,float(lit)*pitch);
            }
        }
        // Pass 2: the opaque black rectangular LED frame over the gradient.
        // One shared separator strip per row rather than 31 x 12 gap draws.
        g.setColour(juce::Colours::black);
        for(int i=0;i<segmentCount;++i){
            const auto y=y0+float(i)*pitch;
            g.fillRect(float(first),y,float(viewport_.getWidth()),separator);
        }
        // Continue the ruler through column gaps only. References remain
        // visible at the four exact step boundaries without tinting the
        // black cell frame above any of the live or held LED pieces.
        g.setColour(juce::Colour(0xff1a2126));
        constexpr float rulerGap=w*.5f+1.f; // includes light shoulder
        for(int i=0;i<4;++i){
            const int y=juce::roundToInt(y0+(base-y0)*float(i)/3.f);
            float left=static_cast<float>(first);
            for(std::size_t band=0;band<spectrumDb_.size();++band){
                const float x=bandX(band);
                if(x+rulerGap<=float(first))continue;
                if(x-rulerGap>=float(plotRight))break;
                if(x-rulerGap>left)g.drawHorizontalLine(y,left,x-rulerGap);
                left=std::max(left,x+rulerGap);
            }
            if(left<float(plotRight))g.drawHorizontalLine(y,left,float(plotRight));
        }
        // A held peak is one full LED piece above the live bar. Do not
        // repaint the current top cell when peak and live quantize together.
        for(std::size_t i=0;i<spectrumDb_.size();++i){
            const auto x=bandX(i);
            const bool marked=static_cast<int>(i)==suspect_;
            if(const int peak=steps(spectrumPeak_[i]);peak>steps(spectrumDb_[i])){
                g.setColour(marked?juce::Colour(0xffffb25a):palette[i].interpolatedWith(juce::Colours::white,.22f));
                g.fillRect(x-w*.5f,base-float(peak)*pitch+separator,w,pitch-separator);
            }
            g.setColour(marked?juce::Colour(0xffffb25a):juce::Colour(0xffb1bcc2));
            g.drawText(graphicEq31Labels[i],juce::roundToInt(x-cell*.5f),403,
                       juce::roundToInt(cell),13,juce::Justification::centred);
        }
    }
    bool isDragSurface(const juce::MouseEvent& event) const noexcept {
        // Original target identity avoids stealing mouse events from sliders
        // even on transparent/blank pixels within their SVG bounds.
        const auto* origin=event.originalComponent;
        return origin==this || origin==&viewport_ || origin==&bandSurface_;
    }
    void refreshHostPower() {
        const auto state=readHostPower_?readHostPower_():HostBypassState{};
        const bool bypassed=state.effectiveBypassed();
        // Unbound is not bypass; expired host lease is unavailable.
        const bool changed=(state.valid!=hostBypassed_.has_value())||
                           (state.valid&&*hostBypassed_!=bypassed);
        if(state.valid){hostLeaseWasValid_=true;hostBypassed_=bypassed;}
        else hostBypassed_.reset();
        const bool active=state.valid&&!bypassed;
        power_.setEnabled(state.valid&&requestBypass_&&
                          !state.globalBypassed&&!state.rackBypassed);
        power_.setToggleState(active,juce::dontSendNotification);
        power_.setTooltip(!state.valid?"FX instance unavailable":
            state.globalBypassed?"Global FX bypassed in mixer":
            state.rackBypassed?"FX Rack bypassed in mixer":
            state.slotBypassed?"Enable Graphic EQ 31":"Bypass Graphic EQ 31");
        using Power=armix::ui::FxCaptionPower;
        const auto visual=!state.valid?Power::unavailable:
            state.globalBypassed||state.rackBypassed?Power::inheritedBypass:
            state.slotBypassed?Power::bypassed:Power::active;
        if(int(power_.getProperties().getWithDefault("fxCaptionPower",0))!=int(visual)) {
            power_.getProperties().set("fxCaptionPower",int(visual));
            power_.repaint();
        }
        if(changed)repaint();
    }
    static constexpr int bassAirPresetId=6;
    // Transcribed from the approved fader positions; not from the live spectrum.
    static constexpr auto bassAirBands=std::array{
        -12.0f, -7.0f, -2.5f, 0.0f, 2.0f, 3.0f, 2.0f, 1.0f,
        -0.5f, -2.0f, -3.0f, -3.0f, -2.5f, -4.0f, -2.5f, -1.5f,
        0.0f, 0.0f, 0.0f, 0.0f, -0.5f, -1.5f, -1.5f, 1.0f,
        0.0f, -2.0f, 1.5f, 3.0f, 3.0f, 2.5f, 0.0f
    };
    static_assert(bassAirBands.size()==GraphicEq31Core::bandCount);
    static float presetGain(int choice,std::size_t band) noexcept {
        if(choice==bassAirPresetId)return bassAirBands[band];
        const auto hz=graphicEq31Hz[band];
        if(choice==3) // Voice presence, subtract mud without hype.
            return hz<100.f?-2.5f:hz<270.f?-1.5f:
                   hz>=1800.f&&hz<5600.f?2.f:0.f;
        if(choice==4)
            return hz<=160.f?2.f:hz>=5000.f?-1.f:0.f;
        if(choice==5)
            return hz<=125.f?-3.f:hz>=200.f&&hz<=500.f?-1.f:
                   hz>=1600.f&&hz<=4000.f?2.5f:0.f;
        return 0.f;
    }
    int matchingFactoryPreset() const {
        if(std::abs(processor_.acceptedLevelDb())>.06f)return 1;
        for(int preset=2;preset<=bassAirPresetId;++preset) {
            bool match=true;
            for(std::size_t i=0;i<GraphicEq31Core::bandCount;++i) {
                const auto* value=processor_.parameters().getRawParameterValue(
                    "band"+juce::String(static_cast<int>(i)));
                if(!value||std::abs(value->load(std::memory_order_relaxed)-
                           presetGain(preset,i))>.06f) {
                    match=false;break;
                }
            }
            if(match)return preset;
        }
        return 1;
    }
    int outputRailX()const noexcept {return getWidth()-rightRailWidth-33;}
    juce::Rectangle<int> hostStereoMeterBounds()const {
        return {outputRailX(),87,rightRailWidth,31};
    }
    void refreshHostStereoMeter(){
        const auto next=readHostStereoMeter_?readHostStereoMeter_():StereoMeterSteps{};
        if(next!=meterSteps_){meterSteps_=next;repaint(hostStereoMeterBounds());}
    }
    void paintHostStereoMeter(juce::Graphics& g){
        const auto box=hostStereoMeterBounds();
        juce::ColourGradient glass(juce::Colour(0xff172a33),0.f,float(box.getY()),
                                   juce::Colour(0xff030a0f),0.f,float(box.getBottom()),false);
        glass.addColour(.45,juce::Colour(0xff08151c));
        g.setGradientFill(glass);g.fillRoundedRectangle(box.toFloat(),3.f);
        g.setColour(juce::Colour(0xff415762));g.drawRoundedRectangle(box.toFloat().reduced(.5f),2.5f,1.f);
        const auto left=box.getX()+13,right=left+82;
        for(int side=0;side<2;++side){
            const int y=box.getY()+7+side*10;
            const int lit=juce::jlimit(0,6,meterSteps_[std::size_t(side)]);
            g.setColour(juce::Colour(0xff8baeba));g.setFont(inter(7.f));
            g.drawText(side==0?"L":"R",box.getX()+3,y-1,8,8,juce::Justification::centred);
            if(lit>0){
                juce::ColourGradient ramp(juce::Colour(0xff139b3d),float(left),0.f,
                    juce::Colour(0xffe83e2e),float(right),0.f,false);
                ramp.addColour(.24,juce::Colour(0xff37d443));ramp.addColour(.43,juce::Colour(0xff68ed35));
                ramp.addColour(.62,juce::Colour(0xffcce732));ramp.addColour(.74,juce::Colour(0xfff1d82d));
                ramp.addColour(.85,juce::Colour(0xffffab22));ramp.addColour(.94,juce::Colour(0xfff87824));
                g.setGradientFill(ramp);g.fillRect(left,y,14*lit-2,6);
            }
            for(int i=0;i<6;++i){
                const auto cell=juce::Rectangle<int>(left+14*i,y,12,6);
                if(i>=lit){g.setColour(juce::Colour(0xff253238));g.fillRect(cell);}
                g.setColour(juce::Colour(0x7012181b));g.drawRect(cell,1);
                if(i<5){g.setColour(juce::Colour(0xff10191d));g.fillRect(cell.getRight(),y,2,6);}
            }
        }
    }
    void timerCallback() override {
        processor_.spectrumTap().setRequested(bool(spectrum_)&&isShowing()&&
            !hostBypassed_.value_or(false)&&(!hostLeaseWasValid_||hostBypassed_.has_value()));
        if(!isShowing())return;
        if(spectrum_)refreshSpectrum();
        if(spectrum_&&(++statusTick_%4u)!=0)return;
        refreshHostPower();refreshHostStereoMeter();
        int accepted=matchingFactoryPreset();
        if(selectedUserId_.isNotEmpty()) {
            const auto current=processor_.acceptedBands();
            bool matches=true;
            for(std::size_t i=0;i<current.size();++i)
                if(std::abs(current[i]-savedUserBands_[i])>.06f) {
                    matches=false;break;
                }
            matches=matches&&std::abs(
                processor_.acceptedLevelDb()-savedUserLevelDb_)<=.06f;
            if(matches) {
                for(std::size_t i=0;i<userPresets_.size();++i)
                    if(userPresets_[i].id==selectedUserId_)
                        accepted=static_cast<int>(100+i);
            }else selectedUserId_.clear();
        }
        if(preset_.getSelectedId()!=accepted)
            preset_.setSelectedId(accepted,juce::dontSendNotification);
    }
    void refreshPresetList() {
        userPresets_=listUserPresets_?listUserPresets_():
            std::vector<UserPresetEntry>{};
        preset_.clear(juce::dontSendNotification);
        preset_.addItem("Custom",1);
        preset_.addItem("Flat",2);
        preset_.addItem("Vocal Presence",3);
        preset_.addItem("Warm",4);
        preset_.addItem("Speech Clarity",5);
        preset_.addItem("Bass & Air",bassAirPresetId);
        if(!userPresets_.empty())preset_.addSeparator();
        for(std::size_t i=0;i<userPresets_.size();++i)
            preset_.addItem(userPresets_[i].name,static_cast<int>(100+i));
        int selected=matchingFactoryPreset();
        for(std::size_t i=0;i<userPresets_.size();++i)
            if(userPresets_[i].id==selectedUserId_)
                selected=static_cast<int>(100+i);
        preset_.setSelectedId(selected,juce::dontSendNotification);
    }
    void selectPreset(int choice) {
        if(choice>=100) {
            const auto index=static_cast<std::size_t>(choice-100);
            if(index>=userPresets_.size()||!recallUserPreset_||
               !recallUserPreset_(userPresets_[index].id)) {
                preset_.setSelectedId(matchingFactoryPreset(),
                                      juce::dontSendNotification);
                return;
            }
            selectedUserId_=userPresets_[index].id;
            savedUserBands_=processor_.acceptedBands();
            savedUserLevelDb_=processor_.acceptedLevelDb();
            return;
        }
        if(choice>=2&&choice<=bassAirPresetId) {
            selectedUserId_.clear();
            applyFactoryPreset(choice);
        }
    }
    void promptSavePreset() {
        if(!saveUserPreset_)return;
        auto* dialog=new juce::AlertWindow("Save Graphic EQ 31 preset",
            "Name this EQ setting",juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("presetName","","Preset name:");
        dialog->addButton("Save",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<GraphicEq31Editor> weak(this);
        dialog->enterModalState(true,
            juce::ModalCallbackFunction::create([weak,dialog](int result) {
                if(result==1&&weak!=nullptr)
                    weak->saveNamedPreset(dialog->getTextEditorContents("presetName"));
            }),true);
    }
    void saveNamedPreset(const juce::String& rawName) {
        if(!saveUserPreset_)return;
        const auto name=rawName.trim();
        const auto id=saveUserPreset_(name);
        if(id.isEmpty())return; // Host displays the validation error.
        selectedUserId_=id;
        savedUserBands_=processor_.acceptedBands();
        savedUserLevelDb_=processor_.acceptedLevelDb();
        refreshPresetList();
    }
    void applyFactoryPreset(int choice) {
        if(choice<2||choice>bassAirPresetId)return;
        std::array<float,GraphicEq31Core::bandCount> gains{};
        for(std::size_t i=0;i<gains.size();++i)
            gains[i]=presetGain(choice,i);
        // Factory recall and user recall must be equally atomic at the
        // callback boundary, including the post-EQ Output Level.
        (void)processor_.setBandsFromPreset(gains,0.f);
    }
    static juce::Font inter(float size,bool semibold=false,bool tabular=false) {
        // The console's EmbeddedInterLookAndFeel resolves this explicit name
        // to packaged Regular/SemiBold bytes. Never fake bold with a glow.
        auto options=juce::FontOptions("Inter",semibold?"SemiBold":"Regular",size);
        if(tabular)options=options.withFeatureEnabled(juce::FontFeatureTag("tnum"));
        return juce::Font(options);
    }
    class EqSkin final : public juce::LookAndFeel_V4 {
    public:
        EqSkin() {
#if defined(ARMIX_GEQ31_VECTOR_ASSET) && ARMIX_GEQ31_VECTOR_ASSET
            originalSvg_=juce::String::fromUTF8(BinaryData::slider_eq_grp_svg,
                static_cast<int>(BinaryData::slider_eq_grp_svgSize));
#endif
            lastGain_.fill(std::numeric_limits<float>::quiet_NaN());
            thumbGroups_.fill(nullptr);
#if defined(ARMIX_GEQ31_VECTOR_ASSET) && ARMIX_GEQ31_VECTOR_ASSET
            knobImage_=juce::ImageCache::getFromMemory(
                BinaryData::geq31_knob_black_png,
                BinaryData::geq31_knob_black_pngSize);
#endif
            setColour(juce::TextButton::buttonColourId,juce::Colour::fromRGB(231,237,237));
            setColour(juce::TextButton::textColourOffId,juce::Colour::fromRGB(65,77,79));
        }
        juce::Font getTextButtonFont(juce::TextButton&,int) override {
            return GraphicEq31Editor::inter(11.f);
        }
        juce::Font getLabelFont(juce::Label&) override {
            return GraphicEq31Editor::inter(11.f);
        }
        juce::Font getComboBoxFont(juce::ComboBox&) override {
            return GraphicEq31Editor::inter(11.f);
        }
        void drawComboBox(juce::Graphics& g,int w,int h,bool down,int,int,int,int,juce::ComboBox& box) override {
            const auto r=juce::Rectangle<float>(0.f,0.f,float(w),float(h)).reduced(.5f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(down?0xffcbd8dc:0xffe4e9ea),0.f,r.getY(),
                juce::Colour(0xffbfcbd0),0.f,r.getBottom(),false));
            g.fillRoundedRectangle(r,4.f);
            g.setColour(juce::Colour(box.hasKeyboardFocus(false)?0xff1595d3:0xff7e8b91));
            g.drawRoundedRectangle(r,3.5f,1.f);
            juce::Path arrow;const auto cx=r.getRight()-8.f,cy=r.getCentreY();
            arrow.startNewSubPath(cx-4.f,cy-1.5f);arrow.lineTo(cx,cy+2.5f);arrow.lineTo(cx+4.f,cy-1.5f);
            g.setColour(juce::Colour(0xff2e414a));
            g.strokePath(arrow,juce::PathStrokeType(1.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
        void drawButtonBackground(juce::Graphics& g,juce::Button& button,
                                  const juce::Colour&,bool highlighted,bool down) override {
            auto r=button.getLocalBounds().toFloat().reduced(.6f);
            if(button.getComponentID()=="geq31.host-bypass") {
                const auto state=static_cast<armix::ui::FxCaptionPower>(
                    int(button.getProperties().getWithDefault("fxCaptionPower",0)));
                armix::ui::paintFxCaptionPower(g,button.getLocalBounds().toFloat(),state,
                    highlighted&&button.isEnabled(),down&&button.isEnabled(),button.hasKeyboardFocus(false),
                    armix::ui::FxCaptionPowerFace::geq31Figma);
                return;
            }
            const bool size=button.getComponentID().startsWith("geq31.size.");
            const bool spectrumToggle=button.getComponentID()=="geq31.spectrum.toggle";
            const bool active=button.getToggleState();
            if(spectrumToggle){
                const auto top=juce::Colour(active?0xff355764:0xffdce6e8);
                const auto bottom=juce::Colour(active?0xff122c39:0xffb4c4cb);
                g.setGradientFill(juce::ColourGradient(down?bottom:top,0.f,r.getY(),
                    down?top:bottom,0.f,r.getBottom(),false));
                g.fillRoundedRectangle(r,4.f);
                g.setColour(juce::Colour(button.hasKeyboardFocus(false)?0xff2299bb:
                            highlighted?0xff467787:active?0xff284654:0xff80959b));
                g.drawRoundedRectangle(r,3.5f,1.f);
                return;
            }
            if(size){
                if(active||highlighted){
                    g.setColour(juce::Colour(active?0xff234456:0xffe8eff1));
                    g.fillRoundedRectangle(r,2.f);
                }
                return;
            }
            const auto top=juce::Colour::fromRGB(226,232,233);
            const auto bottom=juce::Colour::fromRGB(184,197,201);
            g.setGradientFill(juce::ColourGradient(
                down?bottom:top,0.f,r.getY(),
                down?top:bottom,0.f,r.getBottom(),false));
            g.fillRoundedRectangle(r,3.5f);
            g.setColour(highlighted?juce::Colour::fromRGB(65,84,91):
                       juce::Colour::fromRGB(115,132,138));
            g.drawRoundedRectangle(r,3.5f,1.f);
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int width,
                              int height,float /*position*/,float,float,
                              juce::Slider& slider) override {
            if(slider.getComponentID()!="geq31.output-level")return;
            const float side=static_cast<float>(juce::jmin(width,height));
            const float bx=static_cast<float>(x)+(width-side)*.5f;
            const float by=static_cast<float>(y)+(height-side)*.5f;
            if(!knobImage_.isValid()) {
                g.setColour(juce::Colour(0xffa33434));
                g.drawFittedText("KNOB PNG MISSING",x,y,width,height,
                                 juce::Justification::centred,2);
                return;
            }
            // Optical centre of PNG alpha, source is 192px square.
            const float cx=bx+side*(96.7f/192.f);
            const float cy=by+side*(97.97f/192.f);
            // Static contact shadow directly under the cap. Two low-alpha
            // ellipses keep the raised edge without any blur or temporary image.
            const auto capShadow=[&](float radius,float offset,juce::Colour ink){
                g.setColour(ink);
                g.fillEllipse(cx-radius,cy-radius+offset,2.f*radius,2.f*radius);
            };
            capShadow(side*.423f,side*.029f,juce::Colour(0x21030b11));
            capShadow(side*.400f,side*.037f,juce::Colour(0x43020a10));
            {
                juce::Graphics::ScopedSaveState imageState(g);
                g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
                // The last shadow ink must not attenuate the cap bitmap.
                g.setOpacity(1.f);
                g.drawImage(knobImage_,bx,by,side,side,
                            0,0,knobImage_.getWidth(),knobImage_.getHeight());
            }
            const auto polar=[cx,cy](float radius,float angle) noexcept {
                return juce::Point<float>(cx+radius*std::sin(angle),
                                          cy-radius*std::cos(angle));
            };
            const float db=static_cast<float>(slider.getValue());
            const float travel=db<=0.f?
                juce::jmap(db,-24.f,0.f,0.f,.5f):
                juce::jmap(db,0.f,6.f,.5f,1.f);
            const float t=juce::jlimit(0.f,1.f,travel);
            constexpr float pi=juce::MathConstants<float>::pi;
            const float start=-.75f*pi,end=start+1.5f*pi*t;
            // Arc radius = 70.08 source pixels, INSIDE 69..75 black groove.
            // Bezier arc is smoother than v11 segmented polygon on high-DPI.
            if(t>0.f) {
                juce::Path arc;
                arc.addCentredArc(cx,cy,side*.365f,side*.365f,
                                  0.f,start,end,true);
                const auto stroke=[&](juce::Colour ink,float pixels){
                    g.setColour(ink);
                    g.strokePath(arc,juce::PathStrokeType(side*pixels/92.f,
                        juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                };
                stroke(juce::Colour(0x48157dff),6.4f);
                stroke(juce::Colour(0x9226b8ff),4.6f);
                stroke(juce::Colour(0xff41deff),3.2f);
                stroke(juce::Colour(0xff9dedff),1.1f);
            }
            // Dot halo remains inside machined face (source r ~62 < 65).
            const auto dot=polar(side*.292f,end);
            const auto dotLayer=[&](juce::Colour ink,float diameter){
                const auto d=side*diameter/92.f;
                g.setColour(ink);
                g.fillEllipse(dot.x-d*.5f,dot.y-d*.5f,d,d);
            };
            dotLayer(juce::Colour(0x60279aff),6.8f);
            dotLayer(juce::Colour(0xff27c8ff),4.8f);
            dotLayer(juce::Colour(0xffbdf6ff),2.0f);
        }
        void drawLinearSlider(juce::Graphics& g,int x,int y,int width,int height,
                              float,float,float,juce::Slider::SliderStyle,
                              juce::Slider& slider) override {
            const auto id=slider.getComponentID();
            if(!id.startsWith("geq31-band-"))return;
            const int index=id.fromFirstOccurrenceOf("geq31-band-",false,false).getIntValue();
            if(index<0||index>=static_cast<int>(GraphicEq31Core::bandCount))return;
            const auto band=static_cast<std::size_t>(index);
            // JUCE's slider text/track layout insets are not SVG geometry.
            // Paint all layers on the authored cell's one shared transform.
            x=0;y=0;width=slider.getWidth();height=slider.getHeight();
            if(!drawables_[band])createBandArtwork(band);
            if(auto* art=drawables_[band].get()) {
                const auto gain=static_cast<float>(slider.getValue());
                if(lastGain_[band]!=gain&&thumbGroups_[band]!=nullptr) {
                    const float shift=thumbShift(gain);
                    thumbGroups_[band]->setTransform(juce::AffineTransform::translation(0.f, shift));
                    lastGain_[band]=gain;
                }
                const float shift=thumbShift(gain);
                art->draw(g,1.f,juce::AffineTransform::translation(-60.f,0.f)
                    .scaled(float(width)/352.f,float(height)/2042.f).translated(float(x),float(y)));
                // 7 SVG units used to collapse to ~0.98 physical px and
                // rasterised inconsistently. This screen-space index is
                // snapped to whole pixels, so all 31 faders get the same
                // legible, optically centred 2px WHITE ridge. The original
                // s11 path remains in the genuine SVG artwork.
                const int indexY=juce::roundToInt(y+
                    (indexCenterY+shift)*static_cast<float>(height)/2042.f);
                const int indexX=juce::roundToInt(x+
                    (160.3f-60.f)*static_cast<float>(width)/352.f);
                const int indexWidth=juce::jmax(2,juce::roundToInt(
                    154.5f*static_cast<float>(width)/352.f));
                g.setColour(juce::Colour(0xff0a0f12));
                g.fillRect(indexX,indexY-1,indexWidth,4);
                g.setColour(juce::Colours::white);
                g.fillRect(indexX,indexY,indexWidth,2);
                drawFrequency(g,band,width,height);
            }else {
                g.setColour(juce::Colours::red);
                g.drawFittedText("SVG ERROR",x,y,width,height,
                    juce::Justification::centred,2);
            }
        }
    private:
        // Exact ends measured from the owner's original vector SVG paths:
        // slot outer Y=147.08..1696.67, THUMB Y=776.33..1055.50.
        // The WHITE index line (not the body's upper/lower edge) must meet
        // the actual ±12 tick path. White ridge s11: y=913..920,
        // centre=916.5; SVG major ticks: y=208.75 / 918.33 / 1627.92.
        static constexpr float indexCenterY=916.5f;
        static float thumbShift(float gain) noexcept {
            const float t=juce::jlimit(-12.f,12.f,gain)/12.f;
            return t>=0.f ? -(indexCenterY-208.75f)*t :
                             -(1627.92f-indexCenterY)*t;
        }
        static void drawFrequency(juce::Graphics& g,std::size_t band,int width,int height) {
            const auto nominal=juce::String(graphicEq31Labels[band]);
            const bool khz=nominal.endsWithChar('k');
            const auto name=khz?nominal.dropLastCharacters(1):nominal;
            // Same centroid and baselines as the approved SVG projection.
            const auto centre=juce::roundToInt((237.76f-60.f)*float(width)/352.f);
            g.setColour(juce::Colour(0xff344047));
            g.setFont(GraphicEq31Editor::inter(15.5f,true,true));
            g.drawSingleLineText(name,centre,juce::roundToInt(1850.466f*float(height)/2042.f),
                                 juce::Justification::horizontallyCentred);
            g.setColour(juce::Colour(0xff5b6a72));
            g.setFont(GraphicEq31Editor::inter(10.f));
            g.drawSingleLineText(khz?"kHz":"Hz",centre,juce::roundToInt(1933.799f*float(height)/2042.f),
                                 juce::Justification::horizontallyCentred);
        }
        void createBandArtwork(std::size_t band) {
            if(originalSvg_.isEmpty())return;
            auto document=juce::XmlDocument::parse(originalSvg_);
            if(!document)return;
            auto* fader=document->getChildByAttribute("id","Slider_EQ");
            if(!fader)return;
            // Crop only empty source margins for readable track geometry.
            document->setAttribute("viewBox","60 0 352 2042");
            auto* labelGroup=fader->getChildByAttribute("id","Text");
            auto* thumbGroup=fader->getChildByAttribute("id","THUMB");
            if(!labelGroup||!thumbGroup)return;
            // Owner label paths stay intact in the embedded asset. JUCE
            // paints the two original baselines with the packaged UI face.
            fader->removeChildElement(labelGroup,true);

            auto* trackGroup=fader->getChildByAttribute("id","Track");
            if(!trackGroup)return;
            // Original small coloured endpoint dots add no signal meaning.
            for(int j=trackGroup->getNumChildElements()-1;j>=0;--j) {
                auto* node=trackGroup->getChildElement(j);
                if(node->getChildByAttribute("class","s5")||
                   node->getChildByAttribute("class","s6"))
                    trackGroup->removeChildElement(node,true);
            }
            // SVG Track path geometry is preserved. Use prominent black ticks
            // on BOTH sides; change only this UI XML clone, not owner source.
            for(int row=0;row<2;++row) {
                if(auto* tickGroup=trackGroup->getChildElement(row)) {
                    for(int p=0;p<tickGroup->getNumChildElements();++p) {
                        auto* tick=tickGroup->getChildElement(p);
                        if(tick->hasTagName("path")&&
                           tick->getStringAttribute("class")=="s0")
                            tick->setAttribute("style",
                              "fill:none;stroke:#131a1d;stroke-width:7.9;"
                              "stroke-linecap:butt;stroke-miterlimit:10");
                    }
                }
            }
            // Recessed outer lip: the original SVG g1 gradient is visually
            // lighter than the aluminium surface, flattening the channel.
            // Tint the UI clone only, to a darker chamfer around the hole.
            if(auto* defs=document->getChildByName("defs")) {
                if(auto* lip=defs->getChildByAttribute("id","g1")) {
                    const char* shades[]={"#929b9f","#a6afb3",
                                          "#969ea3","#858d92"};
                    for(int j=0;j<lip->getNumChildElements();++j)
                        lip->getChildElement(j)->setAttribute(
                            "stop-color",shades[juce::jmin(j,3)]);
                }
            }
            // Deep recessed black hardware slot (existing SVG g2 gradient).
            if(auto* defs=document->getChildByName("defs")) {
                if(auto* gradient=defs->getChildByAttribute("id","g2")) {
                    const char* shades[]={"#080b0d","#13181c",
                                          "#1b2125","#20272b","#242a2d"};
                    for(int j=0;j<gradient->getNumChildElements();++j)
                        gradient->getChildElement(j)->setAttribute(
                            "stop-color",shades[juce::jmin(j,4)]);
                }
            }
            // Anodized-black finish: recolour only the four authored
            // THUMB gradients, never the Track or original image shadow.
            if(auto* defs=document->getChildByName("defs")) {
                const char* ids[]={"g3","g4","g5","g6"};
                const char* outer[]={"#090b0e","#13181c","#262d32",
                                     "#323a40","#262d32","#13181c","#090b0e"};
                const char* top[]={"#30383e","#252d32","#141a1e",
                                   "#252d32","#30383e"};
                const char* bottom[]={"#252e33","#171e22","#0d1216",
                                      "#171e22","#252e33"};
                const char* ridge[]={"#646e74","#88969e","#b4bdc1",
                                     "#88969e","#5b656b"};
                const char* const* palettes[]={outer,top,bottom,ridge};
                const int maxima[]={6,4,4,4};
                for(int group=0;group<4;++group)
                    if(auto* gradient=defs->getChildByAttribute("id",ids[group]))
                        for(int i=0;i<gradient->getNumChildElements();++i)
                            gradient->getChildElement(i)->setAttribute(
                                "stop-color",
                                palettes[group][juce::jmin(i,maxima[group])]);
            }
            // Restore the OWNERS' AUTHORED raster _Image3 shadow,
            // inside THUMB. No synthetic shadow graphic or flattened image.
            // Only its opacity is slightly moderated to fit the tight pitch.
            if(auto* defs=document->getChildByName("defs"))
                if(auto* image=defs->getChildByAttribute("id","img1"))
                    image->setAttribute("xlink:href",image->getStringAttribute("href"));
            if(auto* rasterShadow=thumbGroup->getFirstChildElement()) {
                if(auto* use=rasterShadow->getChildByAttribute("id","_Image3")) {
                    // JUCE 8 resolves xlink:href and group transforms, not the
                    // WebView's href or transforms on an SVG use element.
                    use->setAttribute("xlink:href",use->getStringAttribute("href"));
                    rasterShadow->setAttribute("transform",use->getStringAttribute("transform"));
                    use->removeAttribute("transform");
                }
            }
            auto drawable=juce::Drawable::createFromSVG(*document);
            if(!drawable)return;
            auto* authoredFader=drawable->findChildWithID("Slider_EQ");
            auto* authoredThumb=authoredFader?authoredFader->findChildWithID("THUMB"):nullptr;
            if(!authoredThumb)return;
            if(auto* wrapper=authoredThumb->getChildComponent(0))
                if(auto* shadow=dynamic_cast<juce::DrawableImage*>(wrapper->getChildComponent(0)))
                    shadow->setOpacity(.87f);
            thumbGroups_[band]=authoredThumb;
            drawables_[band]=std::move(drawable);
        }
        juce::String originalSvg_;
        juce::Image knobImage_;
        std::array<std::unique_ptr<juce::Drawable>,GraphicEq31Core::bandCount> drawables_{};
        std::array<juce::Component*,GraphicEq31Core::bandCount> thumbGroups_{};
        std::array<float,GraphicEq31Core::bandCount> lastGain_{};
    };

    using Attachment=juce::AudioProcessorValueTreeState::SliderAttachment;
    static constexpr int bandCellWidth=40; // 80% of authored 50px pitch
    static constexpr int rightRailWidth=100; // v7 fader bank is unchanged
    GraphicEq31Processor& processor_;
    EqSkin skin_;
    juce::Image brushedMetal_;
    juce::Component bandSurface_;
    juce::Viewport viewport_;
    std::array<GraphicEq31DetentSlider,GraphicEq31Core::bandCount> sliders_;
    GraphicEq31DetentSlider level_;
    std::unique_ptr<Attachment> levelAttachment_;
    std::vector<std::unique_ptr<Attachment>> attachments_;
    juce::ComboBox preset_;
    juce::TextButton flat_,save_,power_;
    juce::TextButton small_{"S"},medium_{"M"},large_{"L"};
    static constexpr std::array<int,3> faceModes_{50,75,100};
    juce::TextButton drawerToggle_{juce::String::fromUTF8("SPECTRUM  ▾")};
    std::function<void(int)> requestDrawerSize_;
    std::unique_ptr<GraphicEq31Spectrum> spectrum_;
    GraphicEq31Spectrum::Bands spectrumDb_{},spectrumPeak_{};
    std::array<int,GraphicEq31Core::bandCount> hold_{};
    int suspect_=-1,candidate_=-1,candidateTicks_=0,quietTicks_=0;
    unsigned statusTick_=0;
    std::function<int(int)> requestFaceSize_;
    std::array<juce::TextButton*,3> sizeButtons(){return {&small_,&medium_,&large_};}
    void setFaceSelection(int selected){
        for(std::size_t i=0;i<faceModes_.size();++i)
            sizeButtons()[i]->setToggleState(faceModes_[i]==selected,juce::dontSendNotification);
    }
    armix::ui::FloatingCloseButton close_{"Close Graphic EQ 31"};
    std::vector<UserPresetEntry> userPresets_;
    juce::String selectedUserId_;
    std::array<float,GraphicEq31Core::bandCount> savedUserBands_{};
    float savedUserLevelDb_=0.f;
    std::optional<bool> hostBypassed_;
    bool hostLeaseWasValid_=false;
    std::function<std::vector<UserPresetEntry>()> listUserPresets_;
    std::function<juce::String(const juce::String&)> saveUserPreset_;
    std::function<bool(const juce::String&)> recallUserPreset_;
    std::function<bool(bool)> requestBypass_;
    std::function<HostBypassState()> readHostPower_;
    std::function<StereoMeterSteps()> readHostStereoMeter_;
    StereoMeterSteps meterSteps_{};
    juce::ComponentDragger windowDragger_;
    juce::Component::SafePointer<juce::DocumentWindow> dragWindow_;
};
inline juce::AudioProcessorEditor* GraphicEq31Processor::createEditor() {
    return new GraphicEq31Editor(*this);
}
} // namespace armix::builtin_fx
