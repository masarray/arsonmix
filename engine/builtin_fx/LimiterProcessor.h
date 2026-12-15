// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LimiterCore.h"
#include "NativeMidiScalarOwner.h"
#include "FxSpsc.h"
#include "../core/RealtimeNativeFxControl.h"
#include "../dsp/NativeInsertAnalysisSlot.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <chrono>
#include <memory>

namespace armix::builtin_fx {
class LimiterProcessor final : public juce::AudioProcessor,
    public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner, private juce::Timer {
public:
    static constexpr const char* catalogIdentity="armix.builtin.limiter.v1";
    using Settings=limiter::Settings;
    using Clock=std::chrono::steady_clock;
    using Analysis=armix::dsp::NativeInsertAnalysisSlot;
    struct Selection {
        Settings settings{};
        int preset=0; // stable index in canonical factory table; -1 Custom
        bool operator==(const Selection&) const=default;
    };
    struct Delivery {
        int profile=0;
        float customLufs=-16,customDbtp=-1;
        bool outputLock=false;
        bool operator==(const Delivery&) const noexcept=default;
    };
    struct Target {const char* name;float lufs,dbtp;};
    static constexpr std::array<Target,6> targets{{
        {"Balanced",-16,-1},{"Dynamic",-18,-1},{"Loud",-14,-1},
        {"Safe",-16,-2},{"Broadcast",-23,-1},{"Custom",-16,-1}}};
    enum class Submit {applied,queued,coalesced,unchanged,busy,rejected};
    struct Meter {
        float driven=0,output=0,minimumGain=1;
        std::uint64_t serial=0;
        std::uint64_t invalid=0;
        unsigned frames=0; // exact aggregated callback duration, not GUI polling time
        float inputL=0,inputR=0,outputL=0,outputR=0;
    };
    LimiterProcessor():juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)){
        setLatencySamples(limiter::Core::latencySamples);
    }
    ~LimiterProcessor() override {stopTimer();if(analysis_)analysis_->release(this);}
    const juce::String getName() const override{return "Limiter";}
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 0;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return "Current";}
    void changeProgramName(int,const juce::String&) override{}
    // Only the browser-free profile enables the JUCE presenter. The public
    // WebView profile continues to use the existing accepted editor.
#if defined(ARMIX_NATIVE_LIMITER_EDITOR)
    bool hasEditor() const override{return true;}
    juce::AudioProcessorEditor* createEditor() override;
#else
    bool hasEditor() const override{return false;}
    juce::AudioProcessorEditor* createEditor() override{return nullptr;}
#endif
    bool isBusesLayoutSupported(const BusesLayout& b) const override{
        return b.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    // Host quiescent prepare/restart. The core, not the unpolled control
    // shadow, holds the last actually applied audio settings.
    void prepareToPlay(double rate,int frames) override {
        const auto p=limiter::Prepared::make(core_.ready()?core_.settings():accepted_.settings,rate);
        if(!p||frames<=0){ready_.store(false,std::memory_order_release);return;}
        const bool wasReady=isReady();
        const bool changedRate=rate!=acceptedSampleRate();
        if(!core_.prepare(*p)){ready_.store(false,std::memory_order_release);return;}
        if(!wasReady)core_.reset();
        rate_.store(rate,std::memory_order_release);
        ready_.store(true,std::memory_order_release);
        if(!wasReady||changedRate){interval_={};intervalFrames_=0;bypassRequested_=fullyBypassed_=false;}
    }
    void releaseResources() override {ready_.store(false,std::memory_order_release);}
    bool isReady() const noexcept{return ready_.load(std::memory_order_acquire);}
    double acceptedSampleRate() const noexcept{return rate_.load(std::memory_order_acquire);}
    void sealForRealtime() noexcept override{published_=true;}
    bool supportsLiveStateSnapshot() const noexcept override{return true;}
    bool stateSnapshotQuiescent() const noexcept override{
        return inFlight_==0&&!pending_&&edits_.empty()&&receipts_.empty();
    }
    // Audio hook is also invoked by host while fully bypassed. One packet,
    // reserved completion capacity, no wait; stale rate/cancel is terminal.
    void consumeRealtimeEdits() noexcept override {
        Edit e;
        if(!isReady()||!receipts_.canPush()||!edits_.pop(e))return;
        const bool ok=e.id>cancelledThrough_.load(std::memory_order_acquire)&&(!e.fence||e.fence->load(std::memory_order_acquire)==e.generation)&&core_.apply(e.prepared);
        (void)receipts_.push({e.id,ok,e.selection});
    }
    void onRealtimeBypass(bool requested,bool fully) noexcept override{
        if((requested&&!bypassRequested_)||(fully&&!fullyBypassed_)){
            armix::dsp::NativeInsertAnalysisScope::discontinuity(this);
            interval_={};intervalFrames_=0;
        }
        if(fully!=fullyBypassed_)core_.reset();
        bypassRequested_=requested;fullyBypassed_=fully;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override{
        if(!isReady()||pcm.getNumChannels()!=2||pcm.getNumSamples()<=0)return;
        // Active render owns consumption; host consumes only when fully bypassed.
        if(!fullyBypassed_)consumeRealtimeEdits();
        auto* l=pcm.getWritePointer(0);auto* r=pcm.getWritePointer(1);
        const auto n=static_cast<unsigned>(pcm.getNumSamples());
        const bool meterActive=!bypassRequested_&&!fullyBypassed_&&meterEnabled_.load(std::memory_order_acquire);
        const auto meterGeneration=meterGeneration_.load(std::memory_order_acquire);
        limiter::Summary block;
        if(meterActive)block=core_.process(l,r,n,true);
        else core_.processUnmetered(l,r,n);
        if(bypassRequested_||fullyBypassed_)return;
        armix::dsp::NativeInsertAnalysisScope::publish(this,l,r,static_cast<int>(n));
        if(!meterActive||!meterEnabled_.load(std::memory_order_acquire)||meterGeneration!=meterGeneration_.load(std::memory_order_acquire)){interval_={};intervalFrames_=0;return;}
        const auto generation=meterGeneration;
        if(generation!=meterAudioGeneration_){meterAudioGeneration_=generation;interval_={};intervalFrames_=0;}
        // One bounded publication per >=20ms; keep extrema until consumed.
        interval_.drivenPeak=std::max(interval_.drivenPeak,block.drivenPeak);
        interval_.outputPeak=std::max(interval_.outputPeak,block.outputPeak);
        interval_.minimumGain=std::min(interval_.minimumGain,block.minimumGain);
        interval_.inputL=std::max(interval_.inputL,block.inputL);interval_.inputR=std::max(interval_.inputR,block.inputR);
        interval_.outputL=std::max(interval_.outputL,block.outputL);interval_.outputR=std::max(interval_.outputR,block.outputR);
        interval_.invalidSamples+=block.invalidSamples;
        intervalFrames_=std::min<std::uint64_t>(intervalFrames_+n,std::numeric_limits<unsigned>::max());
        if(intervalFrames_>=static_cast<unsigned>(acceptedSampleRate()/50)){
            Meter m{static_cast<float>(std::min(interval_.drivenPeak,double(std::numeric_limits<float>::max()))),
                    static_cast<float>(interval_.outputPeak),static_cast<float>(interval_.minimumGain),
                    generation,interval_.invalidSamples,static_cast<unsigned>(intervalFrames_),
                    static_cast<float>(interval_.inputL),static_cast<float>(interval_.inputR),
                    static_cast<float>(interval_.outputL),static_cast<float>(interval_.outputR)};
            if(!meters_.push(m))return; // keep interval extrema until capacity returns
            interval_={};intervalFrames_=0;
        }
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&) override{}
    // CONTROL only. Continuous gesture latest-value coalescing, never across
    // preset/discrete barriers. Exactly one pending packet plus one in-flight.
    Submit submit(Selection next,bool continuous){
        if(!valid(next)||!isReady())return Submit::rejected;
        if(midiPending())return Submit::busy;
        if(!published_){
            const auto p=limiter::Prepared::make(next.settings,acceptedSampleRate());
            if(!p||!core_.apply(*p))return Submit::rejected;
            core_.reset();accepted_=next;return Submit::applied;
        }
        if(next==desired())return Submit::unchanged;
        if(inFlight_){
            if(!continuous||!inFlightContinuous_||timedOut_)return Submit::busy;
            pending_=next;return Submit::coalesced;
        }
        return enqueue(next,continuous)?Submit::queued:Submit::rejected;
    }
    Selection desired() const noexcept{return pending_?*pending_:inFlight_?inFlightSelection_:accepted_;}
    Selection accepted() const noexcept{return accepted_;}
    bool pending() const noexcept{return !stateSnapshotQuiescent();}
    bool timedOut() const noexcept{return timedOut_;}
    bool rejected() const noexcept{return rejected_;}
    bool published() const noexcept{return published_;}
    void settleDetachedStateStep() override {
        serviceControl();consumeRealtimeEdits();serviceControl();
    }
    void serviceControl(){
        Receipt r;
        if(receipts_.pop(r)&&r.id==inFlight_){
            if(r.applied)accepted_=r.selection;
            rejected_=!r.applied;inFlight_=0;timedOut_=false;
            const auto midiRequest=midiRequest_;midiRequest_=0;
            if(midiRequest)(void)settleMidiScalar(midiRequest,r.applied);
            if(pending_){
                const auto next=*pending_;pending_.reset();
                if(next!=accepted_&&!enqueue(next,true))rejected_=true;
            }
        }
        if(inFlight_&&!timedOut_&&Clock::now()-submittedAt_>=std::chrono::milliseconds(1500)){
            // Never falsely reject a packet already consumed by audio. Mark
            // cancellation, discard only unsent desired edit, await terminal ACK.
            cancelledThrough_.store(inFlight_,std::memory_order_release);
            pending_.reset();timedOut_=true;
        }
        if(!inFlight_)stopTimer();
    }
    size_t midiCount()const noexcept override{return 5;}
    bool midiNativeReady()const noexcept override{return isReady()&&published_;}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,5> specs{{
            {"gain","Input Gain",-12,18,false,0},{"ceiling","Ceiling",-24,0,false,0},
            {"release","Release",20,1000,true,0},{"style","Style",0,2,false,3},
            {"auto-release","Auto Release",0,1,false,2}
        }};
        if(i>=specs.size()||(delivery_.outputLock&&i<2))return {};
        return specs[i];
    }
    double midiRaw(size_t i)const noexcept override{
        const auto& s=accepted_.settings;
        switch(i){case 0:return s.gainDb;case 1:return s.ceilingDb;case 2:return s.releaseMs;
            case 3:return static_cast<unsigned>(s.style);case 4:return s.autoRelease?1.:0.;default:return 0;}
    }
    void serviceMidiScalar()noexcept override{if(midiPending())serviceControl();}
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i)||inFlight_||pending_)return false;
        auto next=accepted_;next.preset=-1;
        auto& s=next.settings;
        switch(i){case 0:s.gainDb=float(raw);break;case 1:s.ceilingDb=float(raw);break;
            case 2:s.releaseMs=float(raw);break;case 3:s.style=static_cast<limiter::Style>(std::lround(raw));break;
            case 4:s.autoRelease=raw>=.5;break;default:return false;}
        if(!enqueue(next,true,fence,generation))return false;
        midiRequest_=request;return true;
    }
public:
    Delivery delivery() const noexcept{return delivery_;}
    bool setDelivery(Delivery d) noexcept{
        if(!validDelivery(d)||midiPending())return false;delivery_=d;return true;
    }
    Target target() const noexcept {
        auto t=targets[static_cast<unsigned>(delivery_.profile)];
        if(delivery_.profile==5){t.lufs=delivery_.customLufs;t.dbtp=delivery_.customDbtp;}return t;
    }
    Submit selectPreset(unsigned i){
        if(i>=limiter::presets.size())return Submit::rejected;
        Selection next{limiter::presets[i].settings,static_cast<int>(i)};
        if(delivery_.outputLock){next.settings.gainDb=desired().settings.gainDb;next.settings.ceilingDb=desired().settings.ceilingDb;}
        return submit(next,false);
    }
    // CONTROL analysis binding. A closed editor releases its slot unless
    // explicitly pinned; one engine-owned slot, no per-instance PCM queue.
    void bindAnalysis(std::shared_ptr<Analysis> slot){
        if(analysis_==slot)return;
        if(analysis_)analysis_->release(this);
        analysis_=std::move(slot);pinned_=false;
    }
    bool openAnalysis(){return analysis_&&analysis_->claim(this);}
    void closeAnalysis(){if(!pinned_&&analysis_)analysis_->release(this);}
    bool pinAnalysis(bool pin){
        if(pin&&!openAnalysis())return false;
        pinned_=pin;return true;
    }
    bool pinned() const noexcept{return pinned_;}
    bool resetAnalysis(){return analysis_&&analysis_->reset(this);}
    Analysis::Reading analysisReading() const{return analysis_?analysis_->read(this):Analysis::Reading{};}
    void beginMeterHistory() noexcept{
        Meter unused;for(unsigned i=0;i<8&&meters_.pop(unused);++i){}
        meterGeneration_.fetch_add(1,std::memory_order_release);meterEnabled_.store(true,std::memory_order_release);
    }
    void endMeterHistory() noexcept{meterEnabled_.store(false,std::memory_order_release);}
    bool popMeter(Meter& m) noexcept{
        for(unsigned i=0;i<8&&meters_.pop(m);++i){if(m.serial==meterGeneration_.load(std::memory_order_acquire))return true;}
        return false;
    }
    void getStateInformation(juce::MemoryBlock& out) override{
        out.reset();if(!stateSnapshotQuiescent())return;
        juce::MemoryOutputStream w(out,false);w.writeInt(0x414c494d);w.writeInt(1);
        const auto& s=accepted_.settings;
        w.writeFloat(s.gainDb);w.writeFloat(s.ceilingDb);w.writeFloat(s.releaseMs);
        w.writeInt(static_cast<int>(s.style));w.writeInt(s.autoRelease?1:0);w.writeInt(accepted_.preset);
        w.writeInt(delivery_.profile);w.writeFloat(delivery_.customLufs);w.writeFloat(delivery_.customDbtp);w.writeInt(delivery_.outputLock?1:0);
    }
    bool restoreUnpublishedState(const void* data,int bytes){
        if(published_||!data||bytes!=48||!stateSnapshotQuiescent())return false;
        juce::MemoryInputStream in(data,static_cast<std::size_t>(bytes),false);
        if(in.readInt()!=0x414c494d||in.readInt()!=1)return false;
        Selection next;auto& s=next.settings;
        s.gainDb=in.readFloat();s.ceilingDb=in.readFloat();s.releaseMs=in.readFloat();
        const auto style=in.readInt(),automatic=in.readInt();
        next.preset=in.readInt();Delivery d;d.profile=in.readInt();d.customLufs=in.readFloat();d.customDbtp=in.readFloat();
        const auto locked=in.readInt();
        if(style<0||style>2||automatic<0||automatic>1||locked<0||locked>1)return false;
        s.style=static_cast<limiter::Style>(style);s.autoRelease=automatic!=0;d.outputLock=locked!=0;
        return in.isExhausted()&&applyUnpublishedState(next,d);
    }
    bool applyUnpublishedState(const Selection& next,const Delivery& d){
        if(published_||!stateSnapshotQuiescent()||!valid(next)||!validDelivery(d))return false;
        const auto& s=next.settings;
        if(core_.ready()){
            const auto p=limiter::Prepared::make(s,acceptedSampleRate());
            if(!p||!core_.apply(*p))return false;
            core_.reset();
        }
        accepted_=next;delivery_=d;return true;
    }
    void setStateInformation(const void* data,int bytes) override{(void)restoreUnpublishedState(data,bytes);}
private:
    static bool valid(const Selection& s) noexcept{return limiter::validSettings(s.settings)&&s.preset>=-1&&s.preset<static_cast<int>(limiter::presets.size());}
    static bool validDelivery(const Delivery& d) noexcept{
        return d.profile>=0&&d.profile<static_cast<int>(targets.size())&&
            std::isfinite(d.customLufs)&&d.customLufs>=-36&&d.customLufs<=-6&&
            std::isfinite(d.customDbtp)&&d.customDbtp>=-6&&d.customDbtp<=0;
    }
    struct Edit {std::uint64_t id=0;limiter::Prepared prepared{};Selection selection{};const std::atomic<uint64_t>* fence=nullptr;uint64_t generation=0;};
    struct Receipt {std::uint64_t id=0;bool applied=false;Selection selection{};};
    bool enqueue(Selection s,bool continuous,const std::atomic<uint64_t>* fence=nullptr,uint64_t generation=0){
        const auto p=limiter::Prepared::make(s.settings,acceptedSampleRate());
        if(!p||nextId_==std::numeric_limits<std::uint64_t>::max())return false;
        const auto id=++nextId_;
        if(!edits_.push({id,*p,s,fence,generation}))return false;
        inFlight_=id;inFlightSelection_=s;inFlightContinuous_=continuous;
        submittedAt_=Clock::now();timedOut_=rejected_=false;
        startTimer(20);return true;
    }
    void timerCallback() override{serviceControl();}
    limiter::Core core_{};
    FxSpsc<Edit,2> edits_{};
    FxSpsc<Receipt,2> receipts_{};
    FxSpsc<Meter,8> meters_{};
    // Only a newly inserted processor starts from the factory settings.
    // Serialized sessions restore explicit parameters, even legacy preset 0.
    Selection accepted_{limiter::presets.front().settings,0},inFlightSelection_{};
    std::optional<Selection> pending_{};
    Delivery delivery_{};
    std::shared_ptr<Analysis> analysis_{};
    std::uint64_t nextId_=0,inFlight_=0,midiRequest_=0;
    Clock::time_point submittedAt_{};
    bool published_=false,inFlightContinuous_=false,timedOut_=false,rejected_=false,pinned_=false;
    bool bypassRequested_=false,fullyBypassed_=false; // AUDIO/quiescent only
    limiter::Summary interval_{};
    std::uint64_t intervalFrames_=0;
    std::uint64_t meterAudioGeneration_=0;
    std::atomic<std::uint64_t> cancelledThrough_{0},meterGeneration_{0};
    std::atomic<double> rate_{0};
    std::atomic<bool> ready_{false},meterEnabled_{false};
    static_assert(std::atomic<double>::is_always_lock_free&&std::atomic<std::uint64_t>::is_always_lock_free&&std::atomic<bool>::is_always_lock_free);
};
} // namespace armix::builtin_fx

#if defined(ARMIX_NATIVE_LIMITER_EDITOR)
#include "LimiterNativeEditor.h"
#endif
