// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiScalarOwner.h"
#include "ReverbSisFactoryPrograms.h"
#include "vocal_delay/MusicFollow.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <limits>

namespace armix::builtin_fx {
struct VocalReverbSettings {
    std::array<float, arverb::parameterCount> values{};
    int algorithm=1; // Plate
    int preset=0;    // -1 means edited
    int voicing=5; // legacy default; actual factory identity is explicit
    arverb::AlosisSculpt sculpt{};
    bool karaoke=false;
};
inline bool validVocalReverbSettings(const VocalReverbSettings& v) noexcept {
    if(v.voicing<0||v.voicing>static_cast<int>(arverb::maxVoicingProfile)||v.algorithm<0||v.algorithm>=static_cast<int>(arverb::algorithmCount)||
       v.preset < -1 || v.preset >= (v.voicing==static_cast<int>(arverb::alosisVoicingProfile)
           ? static_cast<int>(alosisFactoryPrograms.size()) : reverbSisPresetCount)) return false;
    for(std::size_t i=0;i<v.values.size();++i) {
        const auto& d=arverb::parameterInfo(static_cast<arverb::Parameter>(i));
        if(!std::isfinite(v.values[i]) || v.values[i]<d.minimum ||
           v.values[i]>d.maximum) return false;
    }
    return v.sculpt.valid() && (v.voicing==static_cast<int>(arverb::alosisVoicingProfile)||
        (!v.karaoke&&v.sculpt.values==arverb::AlosisSculpt{}.values));
}
inline VocalReverbSettings vocalReverbFactoryPreset(int index) {
    if(index<0||index>=reverbSisPresetCount)index=0;
    const auto& factory=reverbSisFactoryPrograms[static_cast<std::size_t>(index)];
    VocalReverbSettings result;
    result.preset=index;
    result.algorithm=factory.algorithm;
    result.values=factory.values;
    result.voicing=factory.voicing;
    return result;
}

class VocalReverbProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* alosisIdentity="armix.builtin.alosis-reverb.v2";
    static constexpr const char* catalogIdentity="armix.builtin.vocal-reverb.v1";
    static constexpr const char* wetReturnIdentity="armix.builtin.vocal-reverb-return.v1";
    static constexpr int stateBytes=16+static_cast<int>(arverb::parameterCount)*4;
    static constexpr int albumStateBytes=stateBytes+4;
    static constexpr int sculptStateBytes=albumStateBytes+int(arverb::AlosisSculpt::count)*4;
    static constexpr int karaokeStateBytes=sculptStateBytes+4;
    // v1 original, v2 historical Album, v3 Signature, v4 Vocal Anchor, v5 Studio Finish, v6 Singer Feel, v7 Angelic Silk, v8 Coherent Silk, v9 Fresh Air, v10 Post-Sum Silk.
    static bool decodeState(const void* data,int bytes,VocalReverbSettings& s) {
        if(!data||(bytes!=stateBytes&&bytes!=albumStateBytes&&bytes!=sculptStateBytes&&bytes!=karaokeStateBytes))return false;
        s={};
        juce::MemoryInputStream in(data,static_cast<std::size_t>(bytes),false);
        if(in.readInt()!=0x41565242)return false;
        const int version=in.readInt();
        if(version<1||version>13||
           bytes!=(version==1?stateBytes:version==13?karaokeStateBytes:version==12?sculptStateBytes:albumStateBytes))return false;
        s.preset=in.readInt();s.algorithm=in.readInt();
        for(auto& x:s.values)x=in.readFloat();
        const int flag=version==1?0:in.readInt();
        s.voicing=flag;
        if(version>=12)for(auto& v:s.sculpt.values)v=in.readFloat();
        if(version==13){if(in.readInt()!=1)return false;s.karaoke=true;}
        return ((version==1&&flag==0)||(version==2&&(flag==0||flag==1))||
                (version==3&&flag==2)||(version==4&&flag==3)||(version==5&&flag==4)||(version==6&&flag==5)||(version==7&&flag==6)||(version==8&&flag==7)||(version==9&&flag==8)||(version==10&&flag==9)||((version>=11&&version<=13)&&flag==static_cast<int>(arverb::alosisVoicingProfile)))&&in.isExhausted()&&validVocalReverbSettings(s);
    }
private:
    static constexpr std::size_t scopeFrames=2048;
    struct WetScopeState {
        std::array<std::array<std::atomic<float>,scopeFrames>,2> samples{};
        std::atomic<std::uint64_t> sequence{0};
        std::atomic<float> rate{0.f};
        std::atomic<bool> wanted{false},valid{false};
        std::size_t fill=0; // audio thread
    };
public:
    explicit VocalReverbProcessor(bool wetReturn=false,bool alosis=false):juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)),wetReturn_(wetReturn),alosis_(alosis&&!wetReturn),scope_(alosis_?std::make_unique<WetScopeState>():nullptr) {
        desired_=factoryPreset(0);
        if(wetReturn_)desired_.values[0]=1.f;
        storeAccepted(desired_,0);
    }
    const juce::String getName() const override {return alosis_?"Alosis Reverb":wetReturn_?"Reverb-Sis Return":"Reverb-Sis";}
    bool alosisMode() const noexcept {return alosis_;}
    int factoryPresetCount() const noexcept {return alosis_?static_cast<int>(alosisFactoryPrograms.size()):reverbSisPresetCount;}
    const char* factoryPresetName(int i) const noexcept {
        return alosis_?alosisFactoryPrograms[static_cast<std::size_t>(i)].name:vocalReverbPresetNames[static_cast<std::size_t>(i)];
    }
    VocalReverbSettings factoryPreset(int i) const {
        if(!alosis_)return vocalReverbFactoryPreset(i);
        if(i<0||i>=factoryPresetCount())i=0;
        const auto& p=alosisFactoryPrograms[static_cast<std::size_t>(i)];
        return {p.room.values,p.room.algorithm,i,p.room.voicing,p.sculpt,p.karaoke};
    }
    // CONTROL only, reusing the main mixer MUSIC estimator/lock policy.
    // Keep the last valid interval across silence. This is not saved tempo.
    void publishKaraokeMusic(const vocal_delay::MusicObservation& o,
                             std::uint64_t own,double now) noexcept {
        if(!alosis_)return;
        if(!desired_.karaoke){
            if(karaokeFollow_.enabled()){
                karaokeFollow_.enable(false);
                karaokeTempo_={};
                karaokeBpm_.store(0.f,std::memory_order_relaxed);
            }
            return;
        }
        if(!karaokeFollow_.enabled()){
            karaokeFollow_.enable(true);
            karaokeTempo_.division=2; // dotted eighth (.75 quarters)
        }
        auto next=karaokeTempo_;
        auto observation=o;
        observation.locked=o.locked&&o.confidence>=.65f;
        // Half-BPM buckets reject sub-BPM estimator flutter without tracking pitch.
        if(observation.locked&&observation.bpm>=40.f&&observation.bpm<=240.f)
            observation.bpm=std::round(observation.bpm*2.f)*.5f;
        if(karaokeFollow_.update(observation,own,now,karaokeTempo_,next)){
            if(!karaokeTempo_.bpmQuarter||
               std::abs(int(next.bpmQuarter)-int(karaokeTempo_.bpmQuarter))>=4){
                karaokeTempo_=next;
                karaokeBpm_.store(float(next.bpmQuarter)*.25f,std::memory_order_relaxed);
            }
        }
    }
    float karaokeBpm() const noexcept {return karaokeBpm_.load(std::memory_order_relaxed);}
    bool wetReturnMode() const noexcept {return wetReturn_;}
    bool bypassToSilence() const noexcept override {return wetReturn_;}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 12.3;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Custom / saved";}
    void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double rate,int maxBlock) override {
        ready_=false;
        if(!std::isfinite(rate)||rate<8000.||rate>192000.||maxBlock<16||maxBlock>8192)
            return;
        VocalReverbSettings s;
        if(!readAccepted(s)||!validVocalReverbSettings(s))return;
        // P8 upstream primes coefficient targets in prepare(). Stage the
        // RESTORED audio settings BEFORE prepare, never in the first callback.
        applyToEngine(s);
        if(wetReturn_)engine_.prepareWetReturn(rate,true);
        else engine_.prepare(rate,true); // CONTROL/host suspended; only place for allocation
        rate_=rate;
        if(scope_){scope_->rate.store(static_cast<float>(rate),std::memory_order_relaxed);
                  scope_->valid.store(false,std::memory_order_relaxed);resetScopeCapture();}
        // FxInstance uses AudioProcessor rate metadata for its 8ms bypass
        // transition. Native direct prepare must publish the real rate too.
        setRateAndBufferSizeDetails(rate,maxBlock);
        // Acoustic pre-delay belongs exclusively to wet, never host PDC.
        setLatencySamples(0);
        renderedOnAir_=false;
        fullyBypassed_=false;
        draining_=false;
        drainFrames_=0;
        drainLimitFrames_=0;
        clearMeters();
        ready_.store(true,std::memory_order_release);
    }
    void releaseResources() override {
        ready_.store(false,std::memory_order_release);
        clearMeters();
    }
    bool isReady() const noexcept{return ready_.load(std::memory_order_acquire);}
    // A time-dependent FX must never freeze an audible tail inside the
    // native rack's fully-bypassed fast path. The already existing host
    // callback remains the only DSP owner; no additional latency or worker.
    bool requiresContinuousBypassProcessing() const noexcept override {return true;}
    // Exact same predicate as the early return in processBlock, after the
    // host has already consumed the bounded edit mailbox. No new tail
    // threshold, reset or assumption about the FDN's hidden state.
    bool canSkipParkedBypass() const noexcept override {
        return isReady()&&fullyBypassed_&&!draining_;
    }
    void onRealtimeBypass(bool, bool fully) noexcept override {
        if(fully && !fullyBypassed_) {
            clearMeters();
            fullyBypassed_=true;
            draining_=renderedOnAir_;
            drainFrames_=0;
            drainLimitFrames_=drainWindowFrames_=tailDrainLimit();
        } else if(!fully && fullyBypassed_) {
            fullyBypassed_=false;
            draining_=false;
            drainFrames_=0;
            drainLimitFrames_=0;
        }
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if(!isReady()||pcm.getNumChannels()<2||pcm.getNumSamples()<=0){if(wetReturn_)pcm.clear();return;}
        // The existing FxInstance calls consumeRealtimeEdits() ONCE before
        // invoking a fully-bypassed continuous processor. Do not pop another
        // packet here: that would double RT automation work per callback.
        if(!fullyBypassed_)consumeRealtimeEdits();
        if(canSkipParkedBypass()){if(wetReturn_)pcm.clear();return;} // same proof used by host scheduler
        const auto frames=static_cast<std::size_t>(pcm.getNumSamples());
        auto* left=pcm.getWritePointer(0);
        auto* right=pcm.getWritePointer(1);
        // A closed editor must cost ZERO extra PCM peak scans. Subscribers
        // are independent of processing/state and use one relaxed load.
        const bool measure = meterSubscribers_.load(std::memory_order_relaxed)>0 &&
                             !fullyBypassed_;
        if(measure) {
            meterInputL_.store(meterPeak(left,frames),std::memory_order_relaxed);
            meterInputR_.store(meterPeak(right,frames),std::memory_order_relaxed);
        }
        if(fullyBypassed_) {
            // FxInstance already preserved the exact dry PCM in its RT
            // scratch and will overwrite our output after this call.
            // Feed silence to dissipate, not new speech into a muted tail.
            juce::FloatVectorOperations::clear(left,static_cast<int>(frames));
            juce::FloatVectorOperations::clear(right,static_cast<int>(frames));
        }
        if(alosis_) {
            const bool observe=measure&&scope_->wanted.load(std::memory_order_relaxed);
            if(!observe) resetScopeCapture();
            engine_.setAlosisWetTap(this,observe?&receiveWetSample:nullptr);
        }
        if(alosis_)engine_.setAlosisKaraoke(renderKaraoke_,karaokeBpm_.load(std::memory_order_relaxed));
        engine_.process(left,right,left,right,frames);
        if(measure) {
            meterOutputL_.store(meterPeak(left,frames),std::memory_order_relaxed);
            meterOutputR_.store(meterPeak(right,frames),std::memory_order_relaxed);
            meterGeneration_.fetch_add(1,std::memory_order_release);
        }
        processedBlocks_.fetch_add(1,std::memory_order_release);
        if(!fullyBypassed_) {renderedOnAir_=true;return;}
        // Engine::reset() clears all delay rings and is forbidden here:
        // one-shot memory clearing in ASIO would create a deadline spike.
        // Post-mix silence does NOT prove an empty wet tank (e.g. Mix=0).
        // Drain the bounded decay window even if the audible output is zero.
        // If decay is extended during bypass, extend the remaining window.
        drainFrames_+=frames;
        if(drainFrames_>=drainLimitFrames_) {
            draining_=false;
            renderedOnAir_=false;
        }
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override {}
    void consumeRealtimeEdits() noexcept override {
        if(!isReady())return;
        // Single latest-intent mailbox: a complete settings packet supersedes
        // older unrendered packets. No FIFO backlog during fast knob drags.
        const auto id=requestedId_.load(std::memory_order_seq_cst);
        if(id<=terminalId_.load(std::memory_order_acquire))return;
        VocalReverbSettings edit;
        const auto before=requestedSequence_.load(std::memory_order_seq_cst);
        if(before&1u)return;
        for(std::size_t i=0;i<edit.values.size();++i)
            edit.values[i]=requestedValues_[i].load(std::memory_order_seq_cst);
        if(alosis_)for(std::size_t i=0;i<edit.sculpt.values.size();++i)
            edit.sculpt.values[i]=requestedSculpt_[i].load(std::memory_order_seq_cst);
        edit.algorithm=requestedAlgorithm_.load(std::memory_order_seq_cst);
        edit.preset=requestedPreset_.load(std::memory_order_seq_cst);
        edit.voicing=requestedVoicing_.load(std::memory_order_seq_cst);
        if(alosis_)edit.karaoke=requestedKaraoke_.load(std::memory_order_seq_cst);
        const auto capturedId=requestedId_.load(std::memory_order_seq_cst);
        const auto* fence=requestedFence_.load(std::memory_order_seq_cst);
        const auto generation=requestedGeneration_.load(std::memory_order_seq_cst);
        if(before!=requestedSequence_.load(std::memory_order_seq_cst)||
           capturedId<=terminalId_.load(std::memory_order_acquire))return; // bounded retry next block
        if(fence&&fence->load(std::memory_order_acquire)!=generation){terminalId_.store(capturedId,std::memory_order_release);return;}
        applyToEngine(edit);
        storeAccepted(edit,capturedId); // PCM callback is the sole ACK authority
        if(fullyBypassed_&&draining_) {
            const auto limit=tailDrainLimit();
            if(limit>drainWindowFrames_) {
                drainWindowFrames_=limit;
                drainLimitFrames_=std::max(drainLimitFrames_,drainFrames_+limit);
            }
        }
    }
    // Message-thread single producer. Valid intent survives editor close and
    // audio stop; it is not an ACK until the next actual PCM callback.
    std::uint64_t queueSettings(const VocalReverbSettings& v) noexcept {
        if(midiPending())return 0;
        return publishSettings(v,nullptr,0);
    }
private:
    std::uint64_t publishSettings(const VocalReverbSettings& v,const std::atomic<uint64_t>* fence,uint64_t generation) noexcept {
        if(!validMode(v)||nextId_==std::numeric_limits<uint64_t>::max())return 0;
        const auto id=++nextId_;
        desired_=v;
        if(wetReturn_)desired_.values[0]=1.f;
        requestedSequence_.fetch_add(1,std::memory_order_seq_cst);
        for(std::size_t i=0;i<v.values.size();++i)
            requestedValues_[i].store(desired_.values[i],std::memory_order_seq_cst);
        if(alosis_)for(std::size_t i=0;i<v.sculpt.values.size();++i)
            requestedSculpt_[i].store(v.sculpt.values[i],std::memory_order_seq_cst);
        requestedAlgorithm_.store(v.algorithm,std::memory_order_seq_cst);
        requestedPreset_.store(v.preset,std::memory_order_seq_cst);
        requestedVoicing_.store(v.voicing,std::memory_order_seq_cst);
        if(alosis_)requestedKaraoke_.store(v.karaoke,std::memory_order_seq_cst);
        requestedFence_.store(fence,std::memory_order_seq_cst);
        requestedGeneration_.store(generation,std::memory_order_seq_cst);
        requestedId_.store(id,std::memory_order_seq_cst);
        requestedSequence_.fetch_add(1,std::memory_order_seq_cst);
        return id;
    }
public:
    // Message-thread only: opening a new editor must show the last intent,
    // not roll back a value while waiting for the device/callback.
    VocalReverbSettings desiredSettings() const noexcept {return desired_;}
    bool settingsPending() const noexcept {
        return (requestedSequence_.load(std::memory_order_seq_cst)&1u)||
               requestedId_.load(std::memory_order_seq_cst)!=terminalId_.load(std::memory_order_acquire);
    }
    std::uint64_t appliedRequestId() const noexcept {
        return appliedId_.load(std::memory_order_acquire);
    }
    std::uint64_t processedBlocks() const noexcept {
        return processedBlocks_.load(std::memory_order_acquire);
    }
    // Lock-free visual telemetry only. No UI control or processing decision
    // reads these; sampling from the GUI timer never blocks ASIO.
    void attachMeterView() noexcept {
        meterSubscribers_.fetch_add(1,std::memory_order_relaxed);
    }
    void detachMeterView() noexcept {
        // Balanced by editor ownership; multiple simultaneously open editors
        // cannot prematurely suppress the remaining observer's meters.
        meterSubscribers_.fetch_sub(1,std::memory_order_relaxed);
    }
    std::uint64_t meterGeneration() const noexcept {
        return meterGeneration_.load(std::memory_order_acquire);
    }
    std::array<float,4> meterPeaks() const noexcept {
        return {meterInputL_.load(std::memory_order_relaxed),
                meterInputR_.load(std::memory_order_relaxed),
                meterOutputL_.load(std::memory_order_relaxed),
                meterOutputR_.load(std::memory_order_relaxed)};
    }
    static constexpr std::size_t scopeSize=scopeFrames;
    using StereoScope=std::array<std::array<float,scopeSize>,2>;
    void requestWetScope() noexcept {if(scope_)scope_->wanted.store(true,std::memory_order_relaxed);}
    bool copyWetScope(StereoScope& out,std::uint64_t& last,float& rate) const noexcept {
        if(!scope_)return false;
        const auto& scope=*scope_;
        const auto id=scope.sequence.load(std::memory_order_acquire);
        if(!id||id==last||(id&1u)||!scope.valid.load(std::memory_order_acquire))return false;
        for(std::size_t i=0;i<scopeSize;++i){
            out[0][i]=scope.samples[0][i].load(std::memory_order_relaxed);
            out[1][i]=scope.samples[1][i].load(std::memory_order_relaxed);
        }
        // Read barrier before the end marker; discard overwritten snapshots.
        std::atomic_thread_fence(std::memory_order_acquire);
        if(id!=scope.sequence.load(std::memory_order_relaxed))return false;
        last=id;rate=scope.rate.load(std::memory_order_relaxed);return true;
    }
    uint64_t midiEditRevision()const noexcept{return midiEditRevision_;}
    size_t midiCount()const noexcept override{return arverb::parameterCount;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        if(i>=midiCount()||(wetReturn_&&i==0))return {};
        const auto& p=arverb::parameterInfo(static_cast<arverb::Parameter>(i));
        return MidiScalarSpec{p.id,p.name,p.minimum,p.maximum,false,0};
    }
    double midiRaw(size_t i)const noexcept override{return i<midiCount()?acceptedValues_[i].load(std::memory_order_acquire):0.;}
    void serviceMidiScalar()noexcept override{
        if(!midiId_||terminalId_.load(std::memory_order_acquire)!=midiId_)return;
        const bool ok=appliedRequestId()==midiId_;
        if(!ok)(void)readAccepted(desired_);
        const auto request=midiRequest_;midiId_=midiRequest_=0;
        ++midiEditRevision_;(void)settleMidiScalar(request,ok);
    }
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i)||settingsPending())return false;
        VocalReverbSettings settings{};
        if(!readAccepted(settings))return false;
        settings.values[i]=float(raw);settings.preset=-1;
        const auto id=publishSettings(settings,fence,generation);if(!id)return false;
        midiId_=id;midiRequest_=request;return true;
    }
public:
    bool acceptedSettings(VocalReverbSettings& v) const noexcept {
        return readAccepted(v);
    }
    void sealForRealtime() noexcept override {published_=true;}
    bool stateSnapshotQuiescent() const noexcept override {
        return !settingsPending() &&
               !(acceptedSequence_.load(std::memory_order_seq_cst)&1u);
    }
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
    void getStateInformation(juce::MemoryBlock& out) override {
        VocalReverbSettings accepted;
        const auto snapshotId=appliedRequestId();
        if(!stateSnapshotQuiescent()||!readAccepted(accepted)||
           !validVocalReverbSettings(accepted)||!stateSnapshotQuiescent()||
           snapshotId!=appliedRequestId()){
            out.reset();return;
        }
        juce::MemoryOutputStream writer(out,false);
        writer.writeInt(0x41565242); // AVRB, distinct from factory VST3
        const bool sculpt=alosis_&&(accepted.karaoke||accepted.sculpt.values!=arverb::AlosisSculpt{}.values);
        writer.writeInt(accepted.karaoke?13:sculpt?12:accepted.voicing+1);
        writer.writeInt(accepted.preset);
        writer.writeInt(accepted.algorithm);
        for(const auto v:accepted.values)writer.writeFloat(v);
        if(accepted.voicing)writer.writeInt(accepted.voicing);
        if(sculpt)for(const float v:accepted.sculpt.values)writer.writeFloat(v);
        if(accepted.karaoke)writer.writeInt(1);
        writer.flush();
    }
    // Detached logical editor is CONTROL-owned, never installed in PCM.
    // Consume its latest packet explicitly before durable state capture.
    // A published owner must only be acknowledged by its audio callback.
    bool captureDetachedState(juce::MemoryBlock& out) {
        out.reset();
        if(published_||!isReady())return false;
        consumeRealtimeEdits();
        if(!stateSnapshotQuiescent())return false;
        getStateInformation(out);
        if(out.getSize()!=static_cast<std::size_t>(stateBytes)&&
           out.getSize()!=static_cast<std::size_t>(albumStateBytes)&&
           out.getSize()!=static_cast<std::size_t>(sculptStateBytes)&&
           out.getSize()!=static_cast<std::size_t>(karaokeStateBytes)){
            out.reset();return false;
        }
        return true;
    }
    bool restoreUnpublishedState(const void* data,int bytes) {
        if(published_||settingsPending())return false;
        VocalReverbSettings s;
        if(!decodeState(data,bytes,s)||!validMode(s))return false;
        if(wetReturn_)s.values[0]=1.f;
        // Only unpublished, detached/restoring instances may stage state.
        desired_=s;
        storeAccepted(s,appliedRequestId());
        if(isReady())applyToEngine(s);
        return true;
    }
    void setStateInformation(const void* data,int bytes) override {
        (void)restoreUnpublishedState(data,bytes);
    }
private:
    void resetScopeCapture() noexcept {
        auto& scope=*scope_; // only called in Alosis mode
        if(scope.fill){scope.valid.store(false,std::memory_order_relaxed);scope.sequence.fetch_add(1,std::memory_order_release);}
        scope.fill=0;
    }
    static void receiveWetSample(void* raw,float l,float r) noexcept {
        auto& self=*static_cast<VocalReverbProcessor*>(raw);
        auto& scope=*self.scope_;
        if(scope.fill==0)scope.sequence.fetch_add(1,std::memory_order_acq_rel);
        const auto i=scope.fill++;
        scope.samples[0][i].store(l,std::memory_order_relaxed);
        scope.samples[1][i].store(r,std::memory_order_relaxed);
        if(scope.fill==scopeSize){
            scope.fill=0;
            scope.valid.store(true,std::memory_order_relaxed);
            scope.wanted.store(false,std::memory_order_relaxed);
            scope.sequence.fetch_add(1,std::memory_order_release);
            self.engine_.setAlosisWetTap(nullptr,nullptr);
        }
    }
    static float meterPeak(const float* samples,std::size_t frames) noexcept {
        float peak=0.f;
        for(std::size_t i=0;i<frames;++i)
            if(std::isfinite(samples[i]))
                peak=std::max(peak,std::fabs(samples[i]));
        return std::min(peak,8.f);
    }
    void clearMeters() noexcept {
        for(auto* peak:{&meterInputL_,&meterInputR_,&meterOutputL_,&meterOutputR_})
            peak->store(0.f,std::memory_order_relaxed);
    }
    std::uint64_t tailDrainLimit() const noexcept {
        const float decay=acceptedValues_[static_cast<std::size_t>(
            arverb::Parameter::DecaySeconds)].load(std::memory_order_relaxed);
        const double window=0.7+2.5*static_cast<double>(decay);
        return static_cast<std::uint64_t>(rate_*(renderKaraoke_?std::max(window,6.0):window));
    }
    void applyToEngine(const VocalReverbSettings& settings) noexcept {
        for(std::size_t i=0;i<settings.values.size();++i)
            engine_.setParameter(static_cast<arverb::Parameter>(i),settings.values[i]);
        engine_.setAlgorithm(static_cast<arverb::Algorithm>(settings.algorithm));
        engine_.setVoicing(static_cast<unsigned>(settings.voicing));
        if(alosis_){
            engine_.setAlosisSculpt(settings.sculpt);
            renderKaraoke_=settings.karaoke;
            engine_.setAlosisKaraoke(renderKaraoke_,karaokeBpm_.load(std::memory_order_relaxed));
        }
    }
    // All fields atomic: the GUI/save thread cannot race audio callback writes.
    // An odd sequence denotes a partial packet, even means complete.
    void storeAccepted(const VocalReverbSettings& s,std::uint64_t id) noexcept {
        acceptedSequence_.fetch_add(1,std::memory_order_seq_cst);
        for(std::size_t i=0;i<s.values.size();++i)
            acceptedValues_[i].store(s.values[i],std::memory_order_seq_cst);
        if(alosis_)for(std::size_t i=0;i<s.sculpt.values.size();++i)
            acceptedSculpt_[i].store(s.sculpt.values[i],std::memory_order_seq_cst);
        acceptedAlgorithm_.store(s.algorithm,std::memory_order_seq_cst);
        acceptedPreset_.store(s.preset,std::memory_order_seq_cst);
        acceptedVoicing_.store(s.voicing,std::memory_order_seq_cst);
        if(alosis_)acceptedKaraoke_.store(s.karaoke,std::memory_order_seq_cst);
        acceptedSequence_.fetch_add(1,std::memory_order_seq_cst);
        appliedId_.store(id,std::memory_order_release);
        terminalId_.store(id,std::memory_order_release);
    }
    bool readAccepted(VocalReverbSettings& v) const noexcept {
        for(int attempt=0;attempt<8;++attempt) {
            const auto before=acceptedSequence_.load(std::memory_order_seq_cst);
            if(before&1u)continue;
            for(std::size_t i=0;i<v.values.size();++i)
                v.values[i]=acceptedValues_[i].load(std::memory_order_seq_cst);
            if(alosis_)for(std::size_t i=0;i<v.sculpt.values.size();++i)
                v.sculpt.values[i]=acceptedSculpt_[i].load(std::memory_order_seq_cst);
            v.algorithm=acceptedAlgorithm_.load(std::memory_order_seq_cst);
            v.preset=acceptedPreset_.load(std::memory_order_seq_cst);
            v.voicing=acceptedVoicing_.load(std::memory_order_seq_cst);
            if(alosis_)v.karaoke=acceptedKaraoke_.load(std::memory_order_seq_cst);
            const auto after=acceptedSequence_.load(std::memory_order_seq_cst);
            if(before==after)return true;
        }
        return false;
    }
    bool validMode(const VocalReverbSettings& s) const noexcept {
        return validVocalReverbSettings(s)&&s.preset<factoryPresetCount()&&
            (s.voicing==static_cast<int>(arverb::alosisVoicingProfile))==alosis_;
    }
    const bool wetReturn_; // catalog identity, not inferred from mutable Mix
    const bool alosis_;
    arverb::Engine engine_;
    VocalReverbSettings desired_{}; // message-thread only
    std::array<std::atomic<float>,arverb::parameterCount> requestedValues_{};
    std::array<std::atomic<float>,arverb::AlosisSculpt::count> requestedSculpt_{};
    std::array<std::atomic<float>,arverb::AlosisSculpt::count> acceptedSculpt_{};
    const std::unique_ptr<WetScopeState> scope_;
    std::atomic<int> requestedAlgorithm_{1},requestedPreset_{0};
    std::atomic<int> requestedVoicing_{5};
    std::atomic<bool> requestedKaraoke_{false},acceptedKaraoke_{false};
    vocal_delay::MusicFollow karaokeFollow_{}; // message thread
    vocal_delay::Parameters karaokeTempo_{};
    std::atomic<float> karaokeBpm_{0.f};
    bool renderKaraoke_=false; // callback, or stopped preparation only
    std::atomic<std::uint32_t> requestedSequence_{0};
    std::atomic<std::uint64_t> requestedId_{0},requestedGeneration_{0},terminalId_{0};
    std::atomic<const std::atomic<uint64_t>*> requestedFence_{nullptr};
    static_assert(std::atomic<const std::atomic<uint64_t>*>::is_always_lock_free);
    uint64_t midiId_=0,midiRequest_=0,midiEditRevision_=0;
    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::array<std::atomic<float>,arverb::parameterCount> acceptedValues_{};
    std::atomic<int> acceptedAlgorithm_{1},acceptedPreset_{0};
    std::atomic<int> acceptedVoicing_{5};
    std::atomic<std::uint32_t> acceptedSequence_{0};
    std::atomic<std::uint64_t> appliedId_{0},processedBlocks_{0};
    std::atomic<std::uint32_t> meterSubscribers_{0};
    std::atomic<std::uint64_t> meterGeneration_{0};
    std::atomic<float> meterInputL_{0.f},meterInputR_{0.f};
    std::atomic<float> meterOutputL_{0.f},meterOutputR_{0.f};
    std::uint64_t nextId_=0; // single message-thread producer
    // AUDIO-owned only: no other thread observes or resets live tail state.
    double rate_=0.;
    std::uint64_t drainFrames_=0,drainLimitFrames_=0,drainWindowFrames_=0;
    bool renderedOnAir_=false,fullyBypassed_=false,draining_=false;
    std::atomic<bool> ready_{false};
    bool published_=false;
};

} // namespace armix::builtin_fx

// The message-thread-only GUI lives in its own header; DSP, mailbox and
// session state above remain independent of any editor implementation.
#include "VocalReverbEditor.h"
