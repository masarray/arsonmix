// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Native transport only. Canonical AntiVals headers and renderer come from the
// exact opt-in source checkout; no VST3 SDK, vendor DLL or second DSP.
#include <core/engine_core.hpp>
#include <core/reference_tone.hpp>
#include <core/music_reference.hpp>
#include <plugin/instance_link.hpp>
#include <model/editor_vm.hpp>
#include <plugin/native_window.hpp>
#include "../core/RealtimeNativeFxControl.h"
#include "../../tools/rappson/NativeMusicGuideLatch.h"
#include "AntiValsCaptionArtwork.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace armix::builtin_fx {
class AntiValsNativeEditor;
class AntiValsProcessor final : public juce::AudioProcessor,
                                public armix::mixer::RealtimeNativeFxControl,
                                public antivals::ui::NativeEditorBackend,
                                private juce::Timer {
    using Id=antivals::ParameterId;
    using Config=antivals::Config;
    static constexpr std::size_t count=antivals::parameterSchema.size();
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    class Parameter final:public juce::AudioParameterFloat {
    public:
        Parameter(const antivals::ParameterSpec& s,std::atomic<std::uint64_t>& revision)
            :juce::AudioParameterFloat(juce::ParameterID{juce::String(static_cast<int>(s.id)),1},
                juce::String(s.label.data()),juce::NormalisableRange<float>(float(s.min),float(s.max),s.discrete?1.f:0.f),
                float(s.initial),juce::AudioParameterFloatAttributes().withLabel(juce::String(s.unit.data()))),revision_(revision){}
    private:
        void valueChanged(float)override {revision_.fetch_add(1,std::memory_order_seq_cst);}
        std::atomic<std::uint64_t>& revision_;
    };
public:
    static constexpr const char* catalogIdentity="armix.builtin.antivals.v1";
    AntiValsProcessor():juce::AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)){
        std::size_t i=0;
        for(const auto& s:antivals::parameterSchema){
            auto* p=new Parameter(s,revision_);params_[i++]=p;addParameter(p);
        }
    }
    ~AntiValsProcessor()override{stopTimer();}
    const juce::String getName()const override{return "AntiVals";}
    bool acceptsMidi()const override{return false;} // native mixer MIDI routing not admitted
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return .008;}
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int)override{return "Current";}
    void changeProgramName(int,const juce::String&)override{}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    bool isBusesLayoutSupported(const BusesLayout& x)const override{
        const auto in=x.getMainInputChannelSet(),out=x.getMainOutputChannelSet();
        return in==out&&(in==juce::AudioChannelSet::stereo()||in==juce::AudioChannelSet::mono());
    }
    void prepareToPlay(double rate,int frames)override{
        // Only advertised, previously qualified device rates. Off audio.
        ready_=false;
        if((rate!=44100.&&rate!=48000.&&rate!=96000.)||frames<16||frames>8192)return;
        if(!core_.prepare(rate)||!music_.prepare(rate))return;
        rate_=rate;maxFrames_=frames;orb_.reset(rate);tone_.prepare(rate);
        sharedMusic_.prepare(rate);guideTimeout_=std::uint64_t(rate*.25);
        telemetryFrames_=serial_=0;live_.store(0);orbPacket_.store(0);musicPacket_.store(0);audition_.store(0);
        hostBypassed_=false;fullyBypassed_=false;
        seenGuide_=0;guideSeen_=guideRunning_=sharedGuide_=false;lastGuideSample_=0;initialized_=false;
        guideEpoch_=0;musicEpochSeen_=music_.epoch();musicObservation_={};
        applySnapshot();syncMusicSource();
        setRateAndBufferSizeDetails(rate,frames);setLatencySamples(int(core_.latency()));ready_=true;
    }
    void releaseResources()override{ready_=false;audition_.store(0);}
    bool isReady()const noexcept{return ready_;}
    void consumeRealtimeEdits()noexcept override{if(ready_)applySnapshot();}
    void sealForRealtime()noexcept override{sealed_=true;}
    bool requiresContinuousBypassProcessing()const noexcept override{return true;}
    void onRealtimeBypass(bool requested,bool fully)noexcept override{
        hostBypassed_=requested||fully;fullyBypassed_=fully;
    }
    bool supportsLiveStateSnapshot()const noexcept override{return true;}
    bool stateSnapshotQuiescent()const noexcept override{
        return !batch_.load(std::memory_order_seq_cst)&&
            (!sealed_||revision_.load(std::memory_order_seq_cst)==applied_.load(std::memory_order_acquire));
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&)override{
        juce::ScopedNoDenormals noDenormals;
        const auto n=pcm.getNumSamples(),ch=pcm.getNumChannels();
        if(!ready_||n<=0||n>maxFrames_||(ch!=1&&ch!=2))return;
        if(!fullyBypassed_)applySnapshot();
        syncMusicSource();
        if(guideSeen_&&core_.latest().sample-lastGuideSample_>=guideTimeout_){
            // No PCM tap for a quarter second: revoke music authority, not
            // mixer audio. FollowMusic remains listening until reacquisition.
            resetMusic();guideSeen_=false;
        }
        if(sharedGuide_&&guideSeen_)publishSharedMusic();
        const auto request=audition_.exchange(0,std::memory_order_acq_rel);
        const bool dry=hostBypassed_||core_.config().get(Id::Bypass)!=0;
        if(dry)tone_.cancel();else if(request)tone_.start(request-1,core_.config().get(Id::Reference));
        auto* l=pcm.getWritePointer(0);auto* r=ch==2?pcm.getWritePointer(1):nullptr;
        for(int i=0;i<n;++i){
            const float x=l[i],y=r?r[i]:0.f;
            const auto v=r?core_.pushStereo(x,y):std::pair<float,float>{core_.push(x),0.f};
            const float t=tone_.push();
            l[i]=v.first+t;if(r)r[i]=v.second+t;
            orb_.push(x,y,v.first,v.second,r!=nullptr);
        }
        if(sharedGuide_)sharedMusic_.advance(unsigned(n));
        telemetryFrames_+=unsigned(n);
        if(telemetryFrames_>=unsigned(rate_/20)){
            telemetryFrames_=0;const auto& o=core_.latest();int note=-1;
            if(o.voiced&&std::isfinite(o.inputHz)&&o.inputHz>0){
                const double m=69+12*std::log2(o.inputHz/core_.config().get(Id::Reference));
                if(std::isfinite(m)&&m>=0&&m<=127)note=int(std::lround(m));
            }
            ++serial_;
            orbPacket_.store(orb_.packet(serial_),std::memory_order_release);
            musicPacket_.store(antivals::ui::packMusic({musicObservation_.mask,serial_,guideSeen_,o.source==antivals::EffectiveSource::Music,true}),std::memory_order_release);
            live_.store(antivals::ui::packLive({{note,int(std::lround(o.commandCents)),serial_},
                int(std::lround(1200*std::log2(std::max(.01,o.renderRatio)))),
                int(std::lround(100*o.wetMix)),serial_,o.voiced?int(std::lround(o.effectiveSpeedMs)):-1}),std::memory_order_release);
        }
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&)override{}
    // Versioned native session state. The UI/controller owns the two A/B
    // slots, the audio owner only reads normalized parameter values.
    bool captureSessionIntentState(juce::MemoryBlock& out)override{
        out.reset();if(!ready_||batch_.load(std::memory_order_seq_cst))return false;
        const auto revision=revision_.load(std::memory_order_seq_cst);
        const auto saved=workflow_.save(config());
        if(revision!=revision_.load(std::memory_order_seq_cst)||batch_.load(std::memory_order_seq_cst))return false;
        juce::MemoryOutputStream s(out,false);s.writeInt(0x41564e32);s.writeInt(int(saved.active));s.writeInt64(static_cast<juce::int64>(guideRequested_.load(std::memory_order_acquire)));
        for(const auto& slot:saved.slots)for(const auto& p:antivals::parameterSchema)s.writeDouble(slot.get(p.id));
        return true;
    }
    void getStateInformation(juce::MemoryBlock& out)override{
        out.setSize(0);if(!stateSnapshotQuiescent())return;
        const auto revision=revision_.load(std::memory_order_seq_cst);
        const auto saved=workflow_.save(config());
        if(revision!=revision_.load(std::memory_order_seq_cst)||!stateSnapshotQuiescent())return;
        juce::MemoryOutputStream s(out,false);s.writeInt(0x41564e32);s.writeInt(int(saved.active));s.writeInt64(static_cast<juce::int64>(guideRequested_.load(std::memory_order_acquire)));
        for(const auto& slot:saved.slots)for(const auto& p:antivals::parameterSchema)s.writeDouble(slot.get(p.id));
    }
    bool restoreUnpublishedState(const void* data,int size){
        if(sealed_||!data||(size!=int(8+2*count*sizeof(double))&&size!=int(16+2*count*sizeof(double))))return false;
        juce::MemoryInputStream s(data,std::size_t(size),false);
        const int version=s.readInt();
        if((version!=0x41564e31||size!=int(8+2*count*sizeof(double)))&&
           (version!=0x41564e32||size!=int(16+2*count*sizeof(double))))return false;
        antivals::ui::Workflow::Saved saved;const int active=s.readInt();
        if(active<0||active>1)return false;saved.active=unsigned(active);
        const auto guide=version==0x41564e32?s.readInt64():0;
        if(guide<0)return false;
        for(auto& slot:saved.slots)for(const auto& p:antivals::parameterSchema)
            if(!slot.set(p.id,s.readDouble()))return false;
        if(!workflow_.restore(saved))return false;
        leaveLink();beginGroup();
        guideRequested_.store(std::uint64_t(guide),std::memory_order_release);
        for(const auto& p:antivals::parameterSchema)
            performEdit(unsigned(p.id),antivals::ui::normalize(p.id,saved.slots[saved.active].get(p.id)));
        finishGroup();
        if(ready_){applySnapshot();syncMusicSource();} // still unpublished, no audio owner
        return true;
    }
    void setStateInformation(const void* data,int size)override{(void)restoreUnpublishedState(data,size);}
    Config config()const noexcept{
        Config c;std::size_t i=0;
        for(const auto& p:antivals::parameterSchema)c.set(p.id,params_[i++]->get());
        return c;
    }
    // Caption binding is owned by the editor (CONTROL), not by the
    // processor's audio lease. The backend merely borrows it while attached.
    // A retained lease captured by a host callback cannot form a cycle.
    struct CaptionBinding {
        std::function<void()> close,drag;
        std::function<bool(bool)> setPower;
        std::function<int()> readPower;
    };
    void bindCaption(CaptionBinding* caption) noexcept {caption_=caption;}
    bool hasHostCaption() const noexcept override {return caption_&&bool(caption_->close);}
    int hostCaptionPower() override {
        if(!hasHostCaption())return -1;
        const auto rack=caption_->readPower?caption_->readPower():0;
        if(rack!=0)return rack;
        // Preserve legacy .smix states with AntiVals's private bypass bit.
        // Do not claim green while the old processor setting remains dry.
        return config().get(Id::Bypass)!=0?1:0;
    }
    bool setHostCaptionBypass(bool bypass) override {
        const auto state=hostCaptionPower();
        if(state!=0&&state!=1)return false; // inherited/unknown not interactive
        const auto rackSet=caption_->setPower; // callback can rebind the editor
        if(rackSet){
            if(!rackSet(bypass))return false;
            if(bypass)return true; // accepted rack readback owns the lamp
            // A saved internal bypass predates the unified rack button.
            // Explicit Enable clears it only after host accepts the request.
        }
        const auto before=config();
        const bool internalBypass=rackSet?false:bypass;
        if((before.get(Id::Bypass)!=0)==internalBypass)return true;
        auto after=before;after.set(Id::Bypass,internalBypass?1.:0.);
        workflow_.commit(before,after);
        const auto tag=unsigned(Id::Bypass);
        beginEdit(tag);performEdit(tag,internalBypass?1.:0.);endEdit(tag);
        if(!rackSet)publishLink(before); // no rack changes propagated across linked instances
        return true;
    }
    void requestHostClose() override {if(hasHostCaption())caption_->close();}
    void requestHostDrag() override {if(hasHostCaption()&&caption_->drag)caption_->drag();}
    const std::uint32_t* hostCaptionPixels(bool close,int state,bool hover,bool down) override {
        return hasHostCaption()?antivals_caption::pixels(close,state,hover,down):nullptr;
    }
    // UI backend: identical gestures, presets, A/B, native GDI+ editor.
    // A full preset is one bounded publish; an overlapping callback retains
    // its previous accepted config and never waits for CONTROL.
    double getParamNormalized(std::uint32_t id)override{
        if(id==antivals::ui::telemetryId)return antivals::ui::packTelemetry(antivals::ui::unpackLive(live_.load(std::memory_order_acquire)).pitch);
        if(id<1||id>count)return 0.;
        return antivals::ui::normalize(Id(id),params_[id-1]->get());
    }
    void beginEdit(std::uint32_t id)override{if(id>=1&&id<=count)params_[id-1]->beginChangeGesture();}
    void setParamNormalized(std::uint32_t,double)override{} // performEdit is the single native mutation
    void performEdit(std::uint32_t id,double v)override{
        if(id>=1&&id<=count&&std::isfinite(v))
            params_[id-1]->setValueNotifyingHost(float(std::clamp(v,0.,1.)));
    }
    void endEdit(std::uint32_t id)override{if(id>=1&&id<=count)params_[id-1]->endChangeGesture();}
    bool beginGroup()override{batch_.store(true,std::memory_order_seq_cst);revision_.fetch_add(1,std::memory_order_seq_cst);return true;}
    void finishGroup()override{revision_.fetch_add(1,std::memory_order_seq_cst);batch_.store(false,std::memory_order_seq_cst);}
    void setDirty(bool)override{} // session save reads the current A/B slots directly
    antivals::ui::Workflow& workflow()override{return workflow_;}
    antivals::ui::NativeTelemetry telemetry()override{
        // Reader can see adjacent packets; canonical UI checks their serial.
        return {live_.load(std::memory_order_acquire),orbPacket_.load(std::memory_order_acquire),musicPacket_.load(std::memory_order_acquire)};
    }
    bool audition(unsigned note)override{
        if(note>127)return false;audition_.store(note+1,std::memory_order_release);return true;
    }
    // Same explicit GUID session link model as VST3, only on CONTROL.
    // Timer remains active with editor closed; no link registry on audio.
    bool linked()override{return link_.linked();}
    std::wstring linkCode(bool create)override{
        if(create&&!link_.linked()){if(!link_.create(config()))return {};startTimer(100);}
        return link_.code();
    }
    bool joinLink(const std::wstring& code)override{
        if(!link_.join(code))return false;startTimer(100);timerCallback();return true;
    }
    void leaveLink()override{stopTimer();link_.leave();}
    void publishLink(const Config& before)override{link_.publish(before,config());}
    void linkDrag(bool active)override{linkDragging_=active;}
    bool supportsMidi()const noexcept override{return false;}
    bool supportsMusic()const noexcept override{return bool(pickMusic_);}
    bool hasMusicSourcePicker()const noexcept override{return bool(pickMusic_);}
    void chooseMusicSource()override{if(pickMusic_)pickMusic_();}
    void bindMusicPicker(std::function<void()> picker){pickMusic_=std::move(picker);}
    // CONTROL: called by host only after exact ChannelId + current graph
    // validation. Requested id persists, but no reference authority until
    // PCM is observed on that source by the current graph.
    void setMusicSourceChannel(std::uint64_t id)noexcept{
        guideRequested_.store(id,std::memory_order_release);
        revision_.fetch_add(1,std::memory_order_seq_cst);
    }
    std::uint64_t musicSourceChannel()const noexcept{return guideRequested_.load(std::memory_order_acquire);}
    // Native mixer shares one key/chord detector per actual source with
    // Harmony/RappSon. A separately tuned concert reference retains AntiVals'
    // own calibrated analyzer, rather than silently interpreting it at A440.
    bool acceptsMusicGuide(std::uint64_t source)const noexcept{
        const auto mode=static_cast<antivals::SourceMode>(static_cast<int>(core_.config().get(Id::Source)));
        return ready_&&source&&source==musicSourceChannel()&&core_.config().get(Id::Reference)==440.&&
            (mode==antivals::SourceMode::Listen||mode==antivals::SourceMode::FollowMusic);
    }
    bool freshMusicGuide(std::uint64_t source)const noexcept{
        return sharedGuide_&&seenGuide_==source&&guideSeen_&&
            core_.latest().sample-lastGuideSample_<guideTimeout_;
    }
    void observeMusicEstimate(std::uint64_t source,armix::harmony::MusicKeyEstimate key,
                              armix::harmony::MusicChordEstimate chord,
                              armix::harmony::MusicKeyEstimate scaleEvidence={})noexcept{
        syncMusicSource();
        if(!sharedGuide_||source!=seenGuide_)return;
        guideSeen_=true;lastGuideSample_=core_.latest().sample;
        sharedMusic_.observe(key,chord,scaleEvidence);publishSharedMusic();
    }
    // Native callback post-FX/pre-fader read-only tap. Same audio owner as
    // processBlock. Source before/after vocal both stamp the last processed
    // vocal sample, never invent a future timestamp or copy/mix PCM.
    void observeMusicTrack(std::uint64_t source,const float* l,const float* r,int n)noexcept{
        if(!ready_||!l||!r||n<=0||n>maxFrames_)return;
        syncMusicSource();
        if(!seenGuide_||source!=seenGuide_||sharedGuide_)return;
        guideSeen_=true;lastGuideSample_=core_.latest().sample;
        if(!guideRunning_)return;
        const auto ref=core_.config().get(Id::Reference);
        for(int i=0;i<n;++i)if(music_.push(l[i],r[i],true,lastGuideSample_,ref)){
            if(musicEpochSeen_!=music_.epoch()){
                musicEpochSeen_=music_.epoch();advanceGuideEpoch();
            }
            musicObservation_=music_.latest();musicObservation_.epoch=guideEpoch_;
            core_.setMusic(musicObservation_,guideEpoch_);
        }
    }
private:
    void timerCallback()override{
        if(linkDragging_)return;
        auto c=config();if(!link_.receive(c))return;
        beginGroup();for(const auto& p:antivals::parameterSchema)
            if(c.get(p.id)!=config().get(p.id))performEdit(unsigned(p.id),antivals::ui::normalize(p.id,c.get(p.id)));
        finishGroup();
    }
    void publishSharedMusic()noexcept{
        const auto mask=static_cast<std::uint16_t>(sharedMusic_.mask());
        musicObservation_={guideEpoch_,lastGuideSample_,mask,mask ? .8 : 0.};
        core_.setMusic(musicObservation_,guideEpoch_);
    }
    void advanceGuideEpoch()noexcept{if(++guideEpoch_==0)++guideEpoch_;}
    void resetMusic()noexcept{
        music_.reset();musicEpochSeen_=music_.epoch();sharedMusic_.reset();
        musicObservation_={};core_.setMusic({},0);advanceGuideEpoch();
    }
    void syncMusicSource()noexcept{
        const auto source=guideRequested_.load(std::memory_order_acquire);
        const auto mode=static_cast<antivals::SourceMode>(static_cast<int>(core_.config().get(Id::Source)));
        const bool run=source&&(mode==antivals::SourceMode::Listen||mode==antivals::SourceMode::FollowMusic);
        const bool shared=run&&core_.config().get(Id::Reference)==440.;
        if(source!=seenGuide_||run!=guideRunning_||shared!=sharedGuide_){
            resetMusic();guideSeen_=false;
            seenGuide_=source;guideRunning_=run;sharedGuide_=shared;
        }
    }
    void applySnapshot()noexcept{
        const auto before=revision_.load(std::memory_order_seq_cst);
        if(before==applied_.load(std::memory_order_relaxed)&&initialized_)return;
        if(batch_.load(std::memory_order_seq_cst))return;
        const auto c=config();
        if(batch_.load(std::memory_order_seq_cst)||before!=revision_.load(std::memory_order_seq_cst))return;
        for(const auto& p:antivals::parameterSchema)core_.set(p.id,c.get(p.id));
        initialized_=true;applied_.store(before,std::memory_order_release);
    }
    std::atomic<std::uint64_t> revision_{1},applied_{0};
    std::atomic<bool> batch_{false};
    std::array<Parameter*,count> params_{};
    antivals::EngineCore core_{};
    antivals::ReferenceTone tone_{};
    antivals::MusicReference music_{};
    rappson::MusicGuideLatch sharedMusic_{};
    antivals::MusicObservation musicObservation_{};
    antivals::host::InstanceLink link_{};
    std::function<void()> pickMusic_;
    CaptionBinding* caption_{}; // message thread only; editor owns binding
    std::atomic<std::uint64_t> guideRequested_{0};
    std::uint64_t seenGuide_{},lastGuideSample_{},guideTimeout_{},guideEpoch_{},musicEpochSeen_{};
    bool guideSeen_{},guideRunning_{},sharedGuide_{},linkDragging_{};
    antivals::ui::OrbCapture orb_{};
    antivals::ui::Workflow workflow_{};
    std::atomic<std::uint64_t> live_{0},orbPacket_{0},musicPacket_{0};
    std::atomic<unsigned> audition_{0};
    double rate_{};int maxFrames_{};unsigned telemetryFrames_{},serial_{};
    bool ready_{},sealed_{},initialized_{},hostBypassed_{},fullyBypassed_{};
};
class AntiValsNativeEditor final:public juce::AudioProcessorEditor {
public:
    explicit AntiValsNativeEditor(AntiValsProcessor& p):AudioProcessorEditor(p),processor_(p),window_(antivals::ui::makeNativeWindow(p)){
        addAndMakeVisible(holder_);
        // Keep the canonical atlas/hit-test geometry; use a compact 75%
        // physical face and fit smaller displays without stretching.
        const auto area=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto available=area?area->userArea:juce::Rectangle<int>(0,0,1080,710);
        const double scale=std::min({.75,double(std::max(1,available.getWidth()-24))/antivals::ui::width,
                                    double(std::max(1,available.getHeight()-64))/antivals::ui::height});
        setSize(int(std::lround(antivals::ui::width*scale)),
                int(std::lround(antivals::ui::height*scale)));
    }
    ~AntiValsNativeEditor()override{processor_.bindMusicPicker({});closeWindow();processor_.bindCaption(nullptr);}
    void bindHostCaption(std::function<void()> close,std::function<void()> drag){
        caption_.close=std::move(close);caption_.drag=std::move(drag);
        processor_.bindCaption(&caption_);
    }
    void bindHostPower(std::function<bool(bool)> set,std::function<int()> read){
        caption_.setPower=std::move(set);caption_.readPower=std::move(read);
    }
    void resized()override{holder_.setBounds(getLocalBounds());}
    void parentHierarchyChanged()override{syncWindow();}
    void visibilityChanged()override{syncWindow();}
    struct MusicSource {std::uint64_t id{},epoch{},revision{};juce::String name;};
    using ListSources=std::function<std::vector<MusicSource>()>;
    using ChooseSource=std::function<bool(const MusicSource&)>;
    void bindMusicSources(ListSources list,ChooseSource choose){
        listSources_=std::move(list);chooseSource_=std::move(choose);
        processor_.bindMusicPicker([this]{showMusicSources();});
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colours::black);
        if(!window_->handle()){g.setColour(juce::Colours::white);g.drawFittedText("AntiVals native editor unavailable",getLocalBounds(),juce::Justification::centred,1);}
    }
private:
    void showMusicSources(){
        if(!listSources_||!chooseSource_)return;
        auto sources=listSources_();
        if(sources.empty())return;
        juce::PopupMenu menu;
        for(std::size_t i=0;i<sources.size();++i)
            menu.addItem(int(i+1),sources[i].name,true,sources[i].id==processor_.musicSourceChannel());
        juce::Component::SafePointer<AntiValsNativeEditor> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
            [safe,sources=std::move(sources)](int result){
                if(safe&&result>0&&std::size_t(result)<=sources.size()&&safe->chooseSource_)
                    (void)safe->chooseSource_(sources[std::size_t(result-1)]);
            });
    }
    void closeWindow(){
        // JUCE owns/destroys the attached HWND; WM_NCDESTROY clears handle.
        holder_.setHWND(nullptr);window_->detach();
    }
    void syncWindow(){
        if(!getPeer()){if(holder_.getHWND())closeWindow();return;}
        if(!isShowing()||window_->handle())return;
        if(window_->attach(static_cast<HWND>(getPeer()->getNativeHandle()))){
            holder_.setHWND(window_->handle());holder_.updateHWNDBounds();
        }
        repaint();
    }
    AntiValsProcessor& processor_;
    AntiValsProcessor::CaptionBinding caption_;
    ListSources listSources_;ChooseSource chooseSource_;
    std::unique_ptr<antivals::ui::NativeWindow> window_;
    juce::HWNDComponent holder_;
};
inline juce::AudioProcessorEditor* AntiValsProcessor::createEditor(){return new AntiValsNativeEditor(*this);}
} // namespace armix::builtin_fx

