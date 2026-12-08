// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiScalarOwner.h"
#include "guitar/GuitarRigCore.h"
#include "guitar/GuitarAuditionTransaction.h"
#include "FxSpsc.h"
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

// M1 first-sound insert: one ordinary FxInstance, *not* a new mixer renderer.
// The amp and speaker FIR are original algorithmic DSP; commercial cabinet
// captures and NeuralAmpModeler are NOT silently embedded or represented.
namespace armix::builtin_fx {
class GuitarRigProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner {
public:
    static constexpr const char* catalogIdentity="armix.builtin.guitar-rig.v1";
    static constexpr std::uint32_t stateMagic=0x47525831; // GRX1
    static constexpr int stateHeaderBytes=12;
    static constexpr int stateBlockBytes=44;
    static constexpr int sessionStateVersion=3; // v1/v2 legacy model slots migrate to original
    static constexpr std::uint8_t useCurrentBank=255;
    static constexpr int crossfadeFrames=128;
    using AuditionEdit=armix::guitarfx::AuditionEdit;
    struct Completion {
        std::uint64_t requestId=0;
        armix::guitarfx::Program program{};
        bool applied=false;
        std::uint8_t bank=0;
        AuditionEdit kind=AuditionEdit::normal;
    };

    GuitarRigProcessor()
      : juce::AudioProcessor(BusesProperties()
          .withInput("Input",juce::AudioChannelSet::stereo(),true)
          .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        setLatencySamples(armix::guitarfx::GuitarRigCore::processingLatencySamples);
    }
    const juce::String getName() const override {return "Guitar FX Rig";}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    bool isMidiEffect() const override {return false;}
    double getTailLengthSeconds() const override {return 0.;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return "Studio Guitar";}
    void changeProgramName(int,const juce::String&) override {}
    // Uses existing generic FX editor ownership from the host. Its original
    // hardware PNGs are linked only into the production application.
    bool hasEditor() const override {return true;}
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return layout.getMainInputChannelSet()==juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void prepareToPlay(double sampleRate,int maxBlock) override {
        // Host only calls prepare while detached/quiescent. Drain accepted
        // completions before retuning the program to the NEW sample rate.
        serviceCompletions();
        Edit stale{};
        while(queued_.pop(stale)) {
            pending_.fetch_sub(1,std::memory_order_release);
            lastCompletion_={stale.requestId,stale.program,false,stale.bank,stale.kind};
        }
        abandonMidiScalarStopped();
        if(audition_.active()){
            audition_.resetTransient();accepted_=bankPrograms_[activeBank_];++auditionResetSerial_;
        }
        fadeLeft_=0;
        fullyBypassed_=false;
        ready_=maxBlock>=16&&maxBlock<=8192&&
               core_.prepare(sampleRate,accepted_);
        rate_=ready_?sampleRate:0.;
        inputPeak_.store(0.f,std::memory_order_relaxed);
        outputPeak_.store(0.f,std::memory_order_relaxed);
    }
    void releaseResources() override {ready_=false;}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        juce::ScopedNoDenormals denormals;
        if(!ready_||pcm.getNumChannels()<2){pcm.clear();return;}
        const int samples=pcm.getNumSamples();
        if(samples<=0)return;
        // Exactly like EQ/Compressor/Harmonice: consume once per live block.
        // The FxInstance also drains on its fully-bypassed fast path.
        // Without this, knob/preset edits stall whenever Guitar FX is ON.
        consumeRealtimeEdits();
        auto* const left=pcm.getWritePointer(0);
        auto* const right=pcm.getWritePointer(1);
        float inPeak=0.f;
        for(int i=0;i<samples;++i)
            inPeak=std::max(inPeak,std::max(std::fabs(left[i]),std::fabs(right[i])));
        // Program switches use both prepared DSP states for at most
        // 128 samples and crossfade. No heap, lock or preparation on RT.
        int processed=0;
        while(processed<samples && fadeLeft_>0) {
            float newL=left[processed],newR=right[processed];
            float oldL=newL,oldR=newR;
            core_.processStereo(&newL,&newR,1);
            beforeSwitch_.processStereo(&oldL,&oldR,1);
            const float t=1.f-static_cast<float>(fadeLeft_-1)/
                              static_cast<float>(crossfadeFrames);
            left[processed]=oldL*(1.f-t)+newL*t;
            right[processed]=oldR*(1.f-t)+newR*t;
            --fadeLeft_;++processed;
        }
        if(processed<samples)
            core_.processStereo(left+processed,right+processed,
                               static_cast<std::size_t>(samples-processed));
        float outPeak=0.f;
        for(int i=0;i<samples;++i)
            outPeak=std::max(outPeak,std::max(std::fabs(left[i]),std::fabs(right[i])));
        inputPeak_.store(inPeak,std::memory_order_relaxed);
        outputPeak_.store(outPeak,std::memory_order_relaxed);
        processedBlocks_.fetch_add(1,std::memory_order_release);
    }
    void processBlock(juce::AudioBuffer<double>& pcm,juce::MidiBuffer&) override {
        pcm.clear(); // No silently unprocessed double-precision guitar output.
    }
    void onRealtimeBypass(bool /*requested*/,bool fully) noexcept override {
        // The host calls this from the SINGLE callback before either its wet
        // processBlock or its fully-bypassed CPU-saving fast path. A Guitar FX
        // crossfade must not wait forever for PCM that is deliberately skipped.
        if(fully&&!fullyBypassed_) {
            // With no wet PCM consumed, a 32-sample cabinet delay would
            // otherwise replay an old note on re-enable. Discard the stale
            // history only when the host has finished fading to dry.
            core_.reset();
            beforeSwitch_.reset();
        }
        fullyBypassed_=fully;
        if(fully)fadeLeft_=0;
    }
    void consumeRealtimeEdits() noexcept override {
        Edit next{};
        if(!ready_||fadeLeft_>0||!completed_.canPush()||!queued_.pop(next))return;
        if(next.fence&&next.fence->load(std::memory_order_acquire)!=next.generation){(void)completed_.push({next.requestId,next.program,false,next.bank,next.kind});return;}
        // An immutable program is prepared by CONTROL before publication.
        // Reuse compatible delay/envelope history; unmodified filters are
        // not restarted cold every time the player adjusts a small knob.
        // Once fully bypassed, processBlock is intentionally skipped by the
        // host: install the new state without a crossfade that cannot finish.
        if(!fullyBypassed_)beforeSwitch_=core_;
        (void)next.prepared.inheritCompatibleHistory(core_);
        core_=next.prepared;
        fadeLeft_=fullyBypassed_?0:crossfadeFrames;
        (void)completed_.push({next.requestId,next.program,true,next.bank,next.kind});
    }

    // SINGLE message-thread producer; reject malformed programs before
    // touching the live DSP. No DSP compilation in processBlock.
    std::uint64_t nextRequestId() noexcept {
        // CONTROL only. Preserve exact monotonic identity across editor
        // close/reopen; never use zero as a potentially valid ACK.
        return requestSerial_<std::numeric_limits<std::uint64_t>::max()?
               ++requestSerial_:0;
    }
    bool queueProgram(const armix::guitarfx::Program& program,
                      std::uint64_t requestId,
                      std::uint8_t bank=useCurrentBank,const std::atomic<uint64_t>* fence=nullptr,uint64_t generation=0) noexcept {
        const auto selected=bank==useCurrentBank?activeBank_:bank;
        // Keep one bounded queue slot available for rollback on editor close.
        if(audition_.active()&&(audition_.ending()||selected!=audition_.bank()||pendingProgramChanges()>=3))return false;
        return queuePreparedProgram(program,requestId,selected,fence,generation,
            audition_.active()?AuditionEdit::preview:AuditionEdit::normal);
    }
    bool beginAudition() noexcept {
        serviceCompletions();
        return isReady()&&!midiPending()&&!pendingProgramChanges()&&audition_.begin(activeBank_,bankPrograms_[activeBank_]);
    }
    bool auditionActive() const noexcept{return audition_.active();}
    bool auditionOriginal() const noexcept{return audition_.originalSelected();}
    bool auditionEnding() const noexcept{return audition_.ending();}
    bool auditionCanUndo() const noexcept{return audition_.canUndo(activeBank_);}
    std::uint64_t auditionResetSerial() const noexcept{return auditionResetSerial_;}
    const armix::guitarfx::Program* auditionTarget(AuditionEdit edit) const noexcept{return audition_.target(edit,activeBank_);}
    bool queueAuditionCommand(AuditionEdit edit,std::uint64_t requestId) noexcept {
        // Cancel is an ordered rollback, including while preview ACK is pending.
        // Preview publication reserves capacity for this command.
        if(edit==AuditionEdit::cancel){if(pendingProgramChanges()>=4)return false;}
        else if(midiPending()||pendingProgramChanges())return false;
        return queueAuditionTarget(edit,requestId);
    }
    // Destruction may happen while a preview is queued. The reserved slot
    // keeps rollback ordered after it; PCM consumes the rollback without an editor.
    void cancelAuditionOnClose() noexcept {
        if(audition_.active()&&!audition_.ending())(void)queueAuditionTarget(AuditionEdit::cancel,nextRequestId());
    }
private:
    bool queueAuditionTarget(AuditionEdit edit,std::uint64_t requestId) noexcept {
        const auto* target=audition_.target(edit,activeBank_);
        if(!target||!queuePreparedProgram(*target,requestId,activeBank_,nullptr,0,edit,true))return false;
        audition_.queued(edit);return true;
    }
    bool queuePreparedProgram(const armix::guitarfx::Program& program,std::uint64_t requestId,
                              std::uint8_t selected,const std::atomic<uint64_t>* fence,uint64_t generation,
                              AuditionEdit kind,bool explicitAudition=false) noexcept {
        if((!explicitAudition&&!fence&&midiPending())||selected>1 ||!ready_||!requestId||!std::isfinite(rate_)||
           !armix::guitarfx::legacyRigLayout(program)||
           !armix::guitarfx::GuitarRigCore::supportsProgram(program))
            return false;
        Edit next{};
        next.requestId=requestId;
        next.program=program;
        next.bank=selected;next.fence=fence;next.generation=generation;next.kind=kind;
        if(!next.prepared.prepare(rate_,program))return false;
        // CONTROL publishes outstanding intent before AUDIO can see a packet.
        // This closes the pop->ACK gap in stateSnapshotQuiescent(); .smix
        // must never save stale accepted state while audio applies a tone.
        pending_.fetch_add(1,std::memory_order_release);
        if(queued_.push(next))return true;
        pending_.fetch_sub(1,std::memory_order_release);
        return false;
    }
public:
    // CONTROL-only. Editor timers and Show capture share one reducer.
    // A pending GUI edit is not accepted until callback completion.
    void settleDetachedStateStep() override {
        // No PCM remains to crossfade. Preserve the admitted program, not a
        // stale transition, and settle one queued program without rendering.
        fadeLeft_=0;serviceCompletions();consumeRealtimeEdits();
        fadeLeft_=0;serviceCompletions();
    }
    void serviceCompletions() noexcept {
        Completion next{};
        for(int i=0;i<4&&completed_.pop(next);++i) {
            const bool commit=audition_.reduce(next.kind,next.bank,next.program,next.applied,bankPrograms_[next.bank]);
            if(next.applied) {
                accepted_=next.program;
                if(commit)bankPrograms_[next.bank]=next.program;
                activeBank_=next.bank;
            }
            pending_.fetch_sub(1,std::memory_order_release);
            if(settleMidiScalar(next.requestId,next.applied)){if(next.applied)++midiProgramRevision_;}
            else lastCompletion_=next;
        }
    }
    size_t midiCount()const noexcept override{return 11;}
    bool midiNativeReady()const noexcept override{return isReady();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,11> specs{{
            {"gate.threshold","Gate Threshold",0,1,false,0},
            {"gate.hold","Gate Hold",0,1,false,0},
            {"gate.release","Gate Release",0,1,false,0},
            {"drive.amount","Drive Amount",0,1,false,0},
            {"amp.gain","Amp Gain",0,1,false,0},
            {"amp.tone","Amp Tone",0,1,false,0},
            {"amp.volume","Amp Volume",0,1,false,0},
            {"gate.enabled","Gate Enable",0,1,false,2},
            {"drive.enabled","Drive Enable",0,1,false,2},
            {"amp.enabled","Amp Enable",0,1,false,2},
            {"cab.enabled","Cab Enable",0,1,false,2},
        }};
        return i<specs.size()?std::optional<MidiScalarSpec>{specs[i]}:std::nullopt;
    }
    double midiRaw(size_t i)const noexcept override{
        switch(i){
            case 0:return accepted_.blocks[0].values[0];
            case 1:return accepted_.blocks[0].values[1];
            case 2:return accepted_.blocks[0].values[2];
            case 3:return accepted_.blocks[1].values[0];
            case 4:return accepted_.blocks[2].values[0];
            case 5:return accepted_.blocks[2].values[1];
            case 6:return accepted_.blocks[2].values[2];
            case 7:return accepted_.blocks[0].enabled;
            case 8:return accepted_.blocks[1].enabled;
            case 9:return accepted_.blocks[2].enabled;
            case 10:return accepted_.blocks[3].enabled;
            default:return 0;
        }
    }
    void serviceMidiScalar()noexcept override{if(midiPending())serviceCompletions();}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        auto p=accepted_;
        switch(i){
            case 0:p.blocks[0].values[0]=float(raw);break;
            case 1:p.blocks[0].values[1]=float(raw);break;
            case 2:p.blocks[0].values[2]=float(raw);break;
            case 3:p.blocks[1].values[0]=float(raw);break;
            case 4:p.blocks[2].values[0]=float(raw);break;
            case 5:p.blocks[2].values[1]=float(raw);break;
            case 6:p.blocks[2].values[2]=float(raw);break;
            case 7:p.blocks[0].enabled=raw>=.5;break;
            case 8:p.blocks[1].enabled=raw>=.5;break;
            case 9:p.blocks[2].enabled=raw>=.5;break;
            case 10:p.blocks[3].enabled=raw>=.5;break;
            default:return false;
        }
        return queueProgram(p,request,useCurrentBank,fence,generation);
    }
public:
    Completion lastCompletion() const noexcept {return lastCompletion_;}
    uint64_t midiProgramRevision()const noexcept{return midiProgramRevision_;}
    std::uint8_t activeBank() const noexcept {return activeBank_;}
    const armix::guitarfx::Program& acceptedBankProgram(
            std::uint8_t bank) const noexcept {
        // CONTROL only; callers must pass 0 or 1.
        return bankPrograms_[bank<2?bank:0];
    }
    std::uint32_t pendingProgramChanges() const noexcept {
        return pending_.load(std::memory_order_acquire);
    }

    bool isReady() const noexcept {return ready_&&core_.isReady();}
    void sealForRealtime() noexcept override {published_=true;}
    bool stateSnapshotQuiescent() const noexcept override {
        // CONTROL only: closed editors cannot strand accepted completions.
        const_cast<GuitarRigProcessor*>(this)->serviceCompletions();
        return pending_.load(std::memory_order_acquire)==0 &&
               queued_.empty()&&completed_.empty();
    }
    double acceptedSampleRate() const noexcept {return rate_;}
    const armix::guitarfx::Program& acceptedProgram() const noexcept {
        return accepted_; // CONTROL only, after quiescent state capture.
    }
    float observedInputPeak() const noexcept {
        return inputPeak_.load(std::memory_order_relaxed);
    }
    float observedOutputPeak() const noexcept {
        return outputPeak_.load(std::memory_order_relaxed);
    }
    std::uint64_t observedBlockSerial() const noexcept {
        return processedBlocks_.load(std::memory_order_acquire);
    }

    void getStateInformation(juce::MemoryBlock& destination) override {
        serviceCompletions(); // CONTROL only; host holds FX snapshot gate.
        // GRX1 v3: magic, storage version, active bank, then two bounded
        // program blocks. Stable field-by-field schema, not struct memcpy.
        // Legacy v1 single-tone snapshots are accepted below.
        juce::MemoryOutputStream writer(destination,false);
        writer.writeInt(static_cast<int>(stateMagic));
        writer.writeInt(sessionStateVersion);
        writer.writeInt(static_cast<int>(activeBank_));
        for(const auto& bank:bankPrograms_){
            writer.writeInt(static_cast<int>(bank.count));
            for(std::size_t i=0;i<bank.count;++i) {
                const auto& block=bank.blocks[i];
                writer.writeInt(static_cast<int>(block.id));
                writer.writeInt(static_cast<int>(block.module));
                writer.writeInt(block.enabled?1:0);
                for(float value:block.values)writer.writeFloat(value);
            }
        }
    }
    bool restoreUnpublishedState(const void* bytes,int length) {
        constexpr int maxBytes=stateHeaderBytes+2*4+
            2*static_cast<int>(armix::guitarfx::maxBlocks)*stateBlockBytes;
        if(published_||!bytes||length<stateHeaderBytes||length>maxBytes)
            return false;
        juce::MemoryInputStream reader(bytes,static_cast<std::size_t>(length),false);
        if(static_cast<std::uint32_t>(reader.readInt())!=stateMagic)
            return false;
        const int storageVersion=reader.readInt();
        if(storageVersion!=1 && storageVersion!=2 && storageVersion!=sessionStateVersion)return false;
        int selected=0;
        if(storageVersion>=2) {
            selected=reader.readInt();
            if(selected<0||selected>1)return false;
        }
        std::array<armix::guitarfx::Program,2> candidateBanks{};
        int byteCount=storageVersion==1?8:stateHeaderBytes;
        const int entries=storageVersion==1?1:2;
        for(int bank=0;bank<entries;++bank){
            const int count=reader.readInt();
            byteCount+=4;
            if(count<2||count>static_cast<int>(armix::guitarfx::maxBlocks))
                return false;
            // Reject corrupt sizes before reading any DSP fields.
            if(length<byteCount+count*stateBlockBytes)return false;
            auto& candidate=candidateBanks[static_cast<std::size_t>(bank)];
            candidate.count=static_cast<std::uint8_t>(count);
            for(int i=0;i<count;++i){
                auto& block=candidate.blocks[static_cast<std::size_t>(i)];
                const int rawId=reader.readInt();
                const int rawType=reader.readInt();
                const int rawEnabled=reader.readInt();
                if(rawId<=0||rawType<int(armix::guitarfx::Module::gate)||rawType>int(armix::guitarfx::Module::reverb)||rawEnabled<0||rawEnabled>1)return false;
                block.id=static_cast<std::uint32_t>(rawId);
                block.module=static_cast<armix::guitarfx::Module>(rawType);
                block.enabled=rawEnabled!=0;
                for(auto& value:block.values)value=reader.readFloat();
            }
            byteCount+=count*stateBlockBytes;
            if(armix::guitarfx::validate(candidate)!=armix::guitarfx::ProgramError::none)return false;
            if(storageVersion<3)armix::guitarfx::migrateLegacyGear(candidate);
            if(!armix::guitarfx::legacyRigLayout(candidate)||!armix::guitarfx::GuitarRigCore::supportsProgram(candidate))
                return false;
        }
        if(byteCount!=length||!reader.isExhausted())return false;
        if(storageVersion==1)candidateBanks[1]=candidateBanks[0];
        const auto& chosen=candidateBanks[static_cast<std::size_t>(selected)];
        if(ready_){
            // CONTROL and unpublished only. No partial commit on bad state.
            armix::guitarfx::GuitarRigCore replacement{};
            if(!replacement.prepare(rate_,chosen))return false;
            core_=replacement;
        }
        bankPrograms_=candidateBanks;
        activeBank_=static_cast<std::uint8_t>(selected);
        accepted_=chosen;
        audition_=armix::guitarfx::AuditionTransaction{};++auditionResetSerial_;
        return true;
    }
    void setStateInformation(const void* data,int size) override {
        (void)restoreUnpublishedState(data,size);
    }
private:
    struct Edit {
        std::uint64_t requestId=0;
        armix::guitarfx::Program program{};
        armix::guitarfx::GuitarRigCore prepared{};
        std::uint8_t bank=0;const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;
        AuditionEdit kind=AuditionEdit::normal;
    };
    armix::guitarfx::GuitarRigCore core_{};
    armix::guitarfx::GuitarRigCore beforeSwitch_{};
    FxSpsc<Edit,4> queued_{};
    FxSpsc<Completion,4> completed_{};
    Completion lastCompletion_{};
    // CONTROL increments before publish and retires only on ACK/cancel.
    // Tracks the in-flight gap between queue pop and completed_.push.
    std::atomic<std::uint32_t> pending_{0};
    uint64_t midiProgramRevision_=0;
    std::uint64_t requestSerial_=0; // CONTROL only
    int fadeLeft_=0; // audio-owned
    bool fullyBypassed_=false; // AUDIO callback only, host bypass hint
    armix::guitarfx::Program accepted_=
        armix::guitarfx::GuitarRigCore::startingProgram();
    std::array<armix::guitarfx::Program,2> bankPrograms_{{
        armix::guitarfx::GuitarRigCore::startingProgram(),
        armix::guitarfx::GuitarRigCore::startingProgram()
    }};
    std::uint8_t activeBank_=0; // CONTROL only, after ACK
    armix::guitarfx::AuditionTransaction audition_{};
    std::uint64_t auditionResetSerial_=0;
    std::atomic<float> inputPeak_{0.f},outputPeak_{0.f};
    std::atomic<std::uint64_t> processedBlocks_{0};
    double rate_=0.;
    bool ready_=false,published_=false;
};
} // namespace armix::builtin_fx
