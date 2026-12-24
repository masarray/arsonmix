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
#include <cstdio>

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
    static constexpr int sessionStateVersion=4; // v4 adds monotonic pedal identity watermark
    static constexpr size_t legacyMidiCount=11,dynamicMidiCount=4*(armix::guitarfx::maxBlocks-2);
    static constexpr size_t midiCapacity=legacyMidiCount+dynamicMidiCount;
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
          .withOutput("Output",juce::AudioChannelSet::stereo(),true)),NativeMidiScalarOwner(midiCapacity) {
        refreshMidiBindings();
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
        refreshMidiBindings();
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
        if(queued_.push(next)){for(size_t i=0;i<program.count;++i)lastPedalId_=std::max(lastPedalId_,program.blocks[i].id);return true;}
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
                if(!midiPending())refreshMidiBindings();
            }
            pending_.fetch_sub(1,std::memory_order_release);
            if(settleMidiScalar(next.requestId,next.applied)){if(next.applied)++midiProgramRevision_;}
            else lastCompletion_=next;
        }
    }
    // Stable IDs survive editor close, bank switches, removal, and session
    // restore. Never reissue a previously allocated ID in this processor.
    std::uint32_t allocatePedalId()noexcept{
        return lastPedalId_<0x7fffffffu?++lastPedalId_:0;
    }
    size_t midiCount()const noexcept override{return legacyMidiCount+4*dynamicBindingCount_;}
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
        const auto target=midiTarget(i);
        if(target.index==armix::guitarfx::maxBlocks)return {};
        if(i<specs.size())return specs[i];
        const auto slot=(i-legacyMidiCount)/4,param=(i-legacyMidiCount)%4;
        const auto& binding=dynamicBindings_[slot];
        return MidiScalarSpec{binding.keys[param].data(),binding.labels[param].data(),0.,1.,false,param==3?2:0};
    }
    double midiRaw(size_t i)const noexcept override{
        const auto target=midiTarget(i);
        if(target.index==armix::guitarfx::maxBlocks)return 0.;
        const auto& block=accepted_.blocks[target.index];
        return target.param==3?double(block.enabled):double(block.values[target.param]);
    }
    void serviceMidiScalar()noexcept override{if(midiPending())serviceCompletions();}
protected:
    uint64_t midiBindingEpoch()const noexcept override{return midiBindingEpoch_;}
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        const auto target=midiTarget(i);
        if(target.index==armix::guitarfx::maxBlocks)return false;
        auto p=accepted_;auto& block=p.blocks[target.index];
        if(target.param==3)block.enabled=raw>=.5;
        else block.values[target.param]=float(raw);
        return queueProgram(p,request,useCurrentBank,fence,generation);
    }
private:
    struct MidiTarget {size_t index=armix::guitarfx::maxBlocks;unsigned param=0;};
    struct DynamicBinding {
        std::uint32_t id=0;armix::guitarfx::Module module=armix::guitarfx::Module::gate;
        std::array<std::array<char,40>,4> keys{};
        std::array<std::array<char,80>,4> labels{};
    };
    MidiTarget midiTarget(size_t i)const noexcept{
        using namespace armix::guitarfx;
        if(i<legacyMidiCount){
            constexpr std::uint32_t ids[]={1,1,1,2,3,3,3,1,2,3,4};
            constexpr unsigned params[]={0,1,2,0,0,1,2,3,3,3,3};
            constexpr Module types[]={Module::gate,Module::overdrive,Module::amplifier,Module::cabinet};
            const auto j=blockIndex(accepted_,ids[i]);
            if(j==maxBlocks||accepted_.blocks[j].module!=types[ids[i]-1])return {};
            return {j,params[i]};
        }
        const auto slot=(i-legacyMidiCount)/4;const auto param=unsigned((i-legacyMidiCount)%4);
        if(slot>=dynamicBindingCount_)return {};
        const auto& binding=dynamicBindings_[slot];const auto j=blockIndex(accepted_,binding.id);
        if(j==maxBlocks||accepted_.blocks[j].module!=binding.module||
           (param!=3&&param>=pedalControlCount(binding.module)))return {};
        return {j,param};
    }
    void refreshMidiBindings()noexcept{
        using namespace armix::guitarfx;
        // Sort identities independently of signal order. No slot remap on
        // reorder. On addition/removal clear only changed receipt slots.
        std::array<std::uint32_t,maxBlocks-2> ids{};size_t count=0;
        for(size_t i=0;i<accepted_.count;++i)
            if(accepted_.blocks[i].id>4&&pedalModule(accepted_.blocks[i].module))ids[count++]=accepted_.blocks[i].id;
        std::sort(ids.begin(),ids.begin()+count);
        bool changed=count!=dynamicBindingCount_;
        for(size_t i=0;i<ids.size();++i){
            auto& binding=dynamicBindings_[i];
            const auto index=ids[i]?blockIndex(accepted_,ids[i]):maxBlocks;
            if(binding.id==ids[i]&&(index==maxBlocks||binding.module==accepted_.blocks[index].module))continue;
            changed=true;binding={};binding.id=ids[i];
            for(unsigned p=0;p<4;++p)resetMidiBindingSlot(legacyMidiCount+i*4+p);
            if(index==maxBlocks)continue;
            const auto& b=accepted_.blocks[index];binding.module=b.module;
            for(unsigned p=0;p<4;++p){
                std::snprintf(binding.keys[p].data(),binding.keys[p].size(),"pedal.%u.%s",unsigned(b.id),p==3?"enabled":p==0?"p0":p==1?"p1":"p2");
                std::snprintf(binding.labels[p].data(),binding.labels[p].size(),"%s #%u %s",b.module==Module::overdrive?"Drive":blockName(b),unsigned(b.id),p==3?"Enable":pedalControlName(b.module,p));
            }
        }
        // Legacy bindings are fixed IDs. Track disappearance/reappearance
        // too so stale receipts cannot be attached to a restored target.
        unsigned mask=0;for(size_t i=0;i<legacyMidiCount;++i)if(midiTarget(i).index!=maxBlocks)mask|=1u<<i;
        if(mask!=legacyMidiMask_){for(size_t i=0;i<legacyMidiCount;++i)if((mask^legacyMidiMask_)&(1u<<i))resetMidiBindingSlot(i);legacyMidiMask_=mask;changed=true;}
        dynamicBindingCount_=count;if(changed)++midiBindingEpoch_;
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
    // Both durable banks and the accepted watermark belong to CONTROL.
    bool supportsLiveStateSnapshot() const noexcept override {return true;}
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
        serviceCompletions(); // CONTROL only; no access to live GuitarRigCore.
        // GRX1 v4: magic, storage version, active bank, ID watermark, then two bounded
        // program blocks. Stable field-by-field schema, not struct memcpy.
        // Legacy v1 single-tone snapshots are accepted below.
        juce::MemoryOutputStream writer(destination,false);
        writer.writeInt(static_cast<int>(stateMagic));
        writer.writeInt(sessionStateVersion);
        writer.writeInt(static_cast<int>(activeBank_));
        writer.writeInt(static_cast<int>(lastPedalId_));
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
        constexpr int maxBytes=stateHeaderBytes+4+2*4+
            2*static_cast<int>(armix::guitarfx::maxBlocks)*stateBlockBytes;
        if(published_||!bytes||length<stateHeaderBytes||length>maxBytes)
            return false;
        juce::MemoryInputStream reader(bytes,static_cast<std::size_t>(length),false);
        if(static_cast<std::uint32_t>(reader.readInt())!=stateMagic)
            return false;
        const int storageVersion=reader.readInt();
        if(storageVersion<1||storageVersion>sessionStateVersion)return false;
        int selected=0;
        if(storageVersion>=2) {
            selected=reader.readInt();
            if(selected<0||selected>1)return false;
        }
        std::uint32_t watermark=4,maxId=4;
        if(storageVersion>=4){if(length<stateHeaderBytes+4)return false;const int raw=reader.readInt();if(raw<4)return false;watermark=std::uint32_t(raw);}
        std::array<armix::guitarfx::Program,2> candidateBanks{};
        int byteCount=storageVersion==1?8:stateHeaderBytes+(storageVersion>=4?4:0);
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
                if(rawId<=0||rawType<int(armix::guitarfx::Module::gate)||rawType>int(armix::guitarfx::Module::tremolo)||rawEnabled<0||rawEnabled>1)return false;
                block.id=static_cast<std::uint32_t>(rawId);maxId=std::max(maxId,block.id);
                block.module=static_cast<armix::guitarfx::Module>(rawType);
                block.enabled=rawEnabled!=0;
                for(auto& value:block.values)value=reader.readFloat();
            }
            byteCount+=count*stateBlockBytes;
            if(armix::guitarfx::validate(candidate)!=armix::guitarfx::ProgramError::none)return false;
            if(storageVersion<3)armix::guitarfx::migrateLegacyGear(candidate);
            // Legacy layouts bound MIDI to four semantic roles. Canonicalize those
            // identities on migration, even for an old valid non-factory ID set.
            if(storageVersion<4){if(!armix::guitarfx::legacyRigLayout(candidate))return false;for(unsigned i=0;i<4;++i)candidate.blocks[i].id=i+1;}
            if(!armix::guitarfx::GuitarRigCore::supportsProgram(candidate))
                return false;
        }
        if(byteCount!=length||!reader.isExhausted()||(storageVersion>=4&&watermark<maxId))return false;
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
        accepted_=chosen;lastPedalId_=std::max(watermark,maxId);refreshMidiBindings();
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
    std::uint32_t lastPedalId_=4;
    std::array<DynamicBinding,armix::guitarfx::maxBlocks-2> dynamicBindings_{};
    size_t dynamicBindingCount_=0;
    unsigned legacyMidiMask_=0;
    uint64_t midiBindingEpoch_=0;
    std::atomic<float> inputPeak_{0.f},outputPeak_{0.f};
    std::atomic<std::uint64_t> processedBlocks_{0};
    double rate_=0.;
    bool ready_=false,published_=false;
};
} // namespace armix::builtin_fx
