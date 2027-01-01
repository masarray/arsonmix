// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../NativeMidiScalarOwner.h"
#include "NativeSession.h"
#include "SingerWorkflow.h"
#include "MusicFollow.h"
#include "../../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
namespace armix::builtin_fx::vocal_delay {
// Host adapter: published graph ownership is held by FxInstance and the
// host's exact retained-editor guard. The private mailbox is scoped to
// this processor object and its stopped generation, NOT a graph identity.
// Explicit leases remain available for standalone contract tests. AVTH v1
// stays with the legacy VocalThrowProcessor and its original catalog ID.
class JuceVocalDelayProcessor final : public juce::AudioProcessor,
                                     public armix::mixer::RealtimeNativeFxControl, public NativeMidiScalarOwner,private juce::Timer {
public:
    static constexpr const char* catalogIdentity="armix.builtin.vocal-delay.v2";
    static constexpr const char* wetReturnIdentity="armix.builtin.vocal-delay-return.v1";
    explicit JuceVocalDelayProcessor(bool wetOnly=false):AudioProcessor(BusesProperties()
      .withInput("Input",juce::AudioChannelSet::stereo(),true)
      .withOutput("Output",juce::AudioChannelSet::stereo(),true)),wetOnly_(wetOnly),session_(wetOnly){setLatencySamples(0);initial_.continuous=wetOnly_?presetSettings(0):freshInsertSettings();}
    const juce::String getName() const override{return wetOnly_?"Vocal Delay Return":"Vocal Delay";}
    bool bypassToSilence() const noexcept override{return wetOnly_;}
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 264.;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return "Current";}
    void changeProgramName(int,const juce::String&) override{}
    bool hasEditor() const override{return true;}
    juce::AudioProcessorEditor* createEditor() override;
    ~JuceVocalDelayProcessor() override{stopTimer();}
    bool isBusesLayoutSupported(const BusesLayout& b) const override{
        return b.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               b.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    // CONTROL, only before publication or after the audio graph is stopped.
    bool bindLeaseStopped(Lease l) noexcept{
        if(active_||localMailbox_||!l.valid())return false;
        next_=l;return true;
    }
    // CONTROL-only factory opt-in before prepare. No graph ID is invented.
    // Local tickets are never exposed as mixer ChannelId/InsertId or accepted
    // by public submit(); only the retained native editor may use them.
    bool useHostLocalMailbox() noexcept{
        if(active_||prepared_||next_.valid())return false;
        localMailbox_=true;return true;
    }
    void prepareToPlay(double rate,int frames) override{
        if(active_||!validRate(rate)||frames<16)return;
        if(localMailbox_){if(generation_==std::numeric_limits<std::uint64_t>::max())return;
            next_={1,1,++generation_,1};} // object-local namespace only
        if(!next_.valid())return;
        setRateAndBufferSizeDetails(rate,frames);
        active_=prepared_?session_.restartStopped(rate,next_):session_.prepareStopped(rate,next_,initial_);
        if(active_){abandonMidiScalarStopped();midiRequest_=0;prepared_=true;
            if(published_&&localMailbox_){const auto p=singerDisplay();
                if(p.smartStage&&!p.bpmQuarter&&p.timeMs>=140.f)follow_.enable(true,p.timeMs);
            }
        }
        next_={};
    }
    // Host retires/stops PCM before release. Discard unconsumed UI intent;
    // restartStopped preserves audio-applied state, even if ACK was unpolled.
    void releaseResources() override{stopTimer();active_=false;singer_.reset();follow_.enable(false);editorOpen_=false;}
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override{
        juce::ScopedNoDenormals noDenormals;
        if(active_&&pcm.getNumChannels()==2&&pcm.getNumSamples()>0)
            session_.processStereo(pcm.getWritePointer(0),pcm.getWritePointer(1),
                                   static_cast<std::size_t>(pcm.getNumSamples()));
        else if(wetOnly_)pcm.clear();
    }
    void processBlock(juce::AudioBuffer<double>& pcm,juce::MidiBuffer&) override{if(wetOnly_)pcm.clear();}
    void processBlockBypassed(juce::AudioBuffer<float>& pcm,juce::MidiBuffer& midi) override{
        if(wetOnly_)pcm.clear();else juce::AudioProcessor::processBlockBypassed(pcm,midi);
    }
    void processBlockBypassed(juce::AudioBuffer<double>& pcm,juce::MidiBuffer& midi) override{
        if(wetOnly_)pcm.clear();else juce::AudioProcessor::processBlockBypassed(pcm,midi);
    }
    void consumeRealtimeEdits() noexcept override{if(active_)session_.consumeRealtimeEdits();}
    void onRealtimeBypass(bool requested,bool fully) noexcept override{
        if(active_)session_.onRealtimeBypass(requested,fully);
    }
    void sealForRealtime() noexcept override{
        const bool first=!published_;published_=true;
        // Only new/unlocked stage sounds auto-follow an already routed shared clock.
        if(first&&active_&&localMailbox_){const auto p=singerDisplay();
            if(p.smartStage&&!p.bpmQuarter&&p.timeMs>=140.f)follow_.enable(true,p.timeMs);
        }
    }
    // NativeSession::save serializes accepted CONTROL settings, not the delay line.
    bool supportsLiveStateSnapshot() const noexcept override{return true;}
    bool stateSnapshotQuiescent() const noexcept override{return active_&&session_.quiescent()&&!singer_.pending()&&!singer_.fault();}
    Submit submit(const Edit& edit) noexcept{
        if(localMailbox_)return Submit::invalid;
        if(midiPending()||editorOpen_||singer_.pending()||singer_.fault())return Submit::busy;
        return active_?session_.submit(edit):Submit::notReady;
    }
    bool poll(Receipt& receipt) noexcept{return !localMailbox_&&active_&&!singer_.pending()&&session_.poll(receipt);}
    // All editor calls and timer callbacks share the JUCE message thread.
    bool beginSingerEditor(){
        if(editorOpen_||!active_||singer_.fault()||(!session_.quiescent()&&!singer_.pending())||!singer_.attach(session_.acceptedSnapshot()))return false;
        editorOpen_=true;if(!isDetached())startTimerHz(30);return true;
    }
    void endSingerEditor() noexcept{editorOpen_=false;serviceSingerControl();}
    bool offerSinger(const Parameters& p) noexcept{
        if(midiPending()||!editorOpen_||!active_||!valid(p))return false;
        if(isDetached())return session_.applyDetached(p);
        return singer_.offer(session_.acceptedSnapshot(),p);
    }
    // Runtime opt-in. A saved Show or portable preset restores the last
    // confirmed numeric tempo, not an armed source or performance mode.
    bool setMusicFollow(bool enabled) noexcept{
        if(!active_||!published_||!localMailbox_||!editorOpen_||singer_.fault())return false;
        follow_.enable(enabled);return true;
    }
    bool armStageTempo(const Parameters& p) noexcept{
        if(!active_||!published_||!localMailbox_||!editorOpen_||singer_.fault())return false;
        const bool use=p.smartStage&&p.timeMs>=140.f&&!p.bpmQuarter;
        follow_.enable(use,use?p.timeMs:0.f);return use;
    }
    bool musicFollowing() const noexcept{return follow_.enabled();}
    MusicFollow::Status musicStatus() const noexcept{return follow_.status();}
    // Only called by the installed native graph's CONTROL traversal.
    void publishMusicObservation(const MusicObservation& o,std::uint64_t own,double now) noexcept{
        if(midiPending()||!active_||!published_||!localMailbox_||!follow_.enabled()||singer_.fault())return;
        const auto base=singerDisplay();Parameters next{};
        if(follow_.update(o,own,now,base,next)&&singer_.offer(session_.acceptedSnapshot(),next)){
            startTimerHz(30);serviceSingerControl();
        }
    }
    Parameters singerDisplay() const noexcept{return singer_.display(session_.acceptedSnapshot());}
    bool isDetached() const noexcept{return localMailbox_&&!published_;}
    bool singerPending() const noexcept{return singer_.pending()||midiPending();}
    bool singerFault() const noexcept{return singer_.fault();}
    void settleDetachedStateStep() override {
        serviceSingerControl();serviceMidiScalar();
        if(!localMailbox_){Receipt receipt{};(void)poll(receipt);}
        consumeRealtimeEdits();
        serviceSingerControl();serviceMidiScalar();
        if(!localMailbox_){Receipt receipt{};(void)poll(receipt);}
    }
    void serviceSingerControl() noexcept{
        if(!midiPending()&&active_&&(editorOpen_||singer_.pending()))singer_.service(session_);
        if(!editorOpen_&&!singer_.pending())stopTimer();
    }
    size_t midiCount()const noexcept override{return 7;}
    bool midiNativeReady()const noexcept override{return active_&&published_&&localMailbox_&&!singer_.fault();}
    bool midiNativeQuiescent()const noexcept override{return stateSnapshotQuiescent();}
    std::optional<MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        static constexpr std::array<MidiScalarSpec,7> specs{{
            {"echo","Echo",0,1,false,0},{"feedback","Feedback",0,.9,false,0},
            {"duck","Ducking",0,1,false,0},{"duck-attack","Duck Attack",2,100,true,0},
            {"duck-release","Duck Release",40,1000,true,0},{"time","Free Time",20,4000,true,0},
            {"enabled","Power",0,1,false,2}
        }};
        if(i>=specs.size()||(i==5&&(follow_.enabled()||session_.acceptedSnapshot().accepted.bpmQuarter)))return {};
        return specs[i];
    }
    double midiRaw(size_t i)const noexcept override{
        const auto p=session_.acceptedSnapshot().accepted;
        switch(i){case 0:return p.echo;case 1:return p.feedback;case 2:return p.duck;
            case 3:return p.duckAttackMs;case 4:return p.duckReleaseMs;case 5:return p.timeMs;
            case 6:return p.enabled?1.:0.;default:return 0;}
    }
    void serviceMidiScalar()noexcept override{
        if(!midiPending()||!active_)return;
        Receipt done{};
        if(session_.poll(done)){const auto request=midiRequest_;midiRequest_=0;
            (void)settleMidiScalar(request,done.applied);}
    }
protected:
    bool midiSubmit(size_t i,double raw,uint64_t request,const std::atomic<uint64_t>* fence,uint64_t generation)noexcept override{
        if(!midiSpec(i)||singer_.pending())return false;
        const auto snapshot=session_.acceptedSnapshot();auto p=snapshot.accepted;
        switch(i){case 0:p.echo=float(raw);break;case 1:p.feedback=float(raw);break;
            case 2:p.duck=float(raw);break;case 3:p.duckAttackMs=float(raw);break;
            case 4:p.duckReleaseMs=float(raw);break;case 5:freeTime(p,float(raw));break;
            case 6:p.enabled=raw>=.5;break;default:return false;}
        if(snapshot.lastSubmitted==std::numeric_limits<uint32_t>::max())return false;
        if(session_.submit({snapshot.lease,snapshot.lastSubmitted+1,p,fence,generation})!=Submit::queued)return false;
        midiRequest_=request;return true;
    }
public:
    Snapshot acceptedSnapshot() const noexcept{return session_.acceptedSnapshot();}
    bool isReady() const noexcept{return active_;}
    ContinuousDelayCore::Meter meter() const noexcept{return active_?session_.meter():ContinuousDelayCore::Meter{};}
    bool restoreUnpublishedState(const void* data,int bytes) noexcept{
        if(published_||prepared_||active_||bytes<0)return false;
        State s{};if(!StateCodec::decode(data,static_cast<std::size_t>(bytes),s)||
                      s.kind!=State::Kind::continuous)return false;
        initial_=s;return true;
    }
    void setStateInformation(const void* data,int bytes) override{(void)restoreUnpublishedState(data,bytes);}
    bool captureSessionIntentState(juce::MemoryBlock& out) override{
        // The local singer owner coalesces valid user and FollowMusic knobs.
        // A pending DSP/timer receipt does not invalidate authored settings.
        // MIDI commands can be cancelled, so those still require exact ACK.
        if(!prepared_||!active_||!localMailbox_||midiPending())return false;
        StateCodec::Bytes bytes{};
        if(!singer_.checkpoint(session_.acceptedSnapshot(),bytes))return false;
        out.replaceAll(bytes.data(),bytes.size());return true;
    }
    void getStateInformation(juce::MemoryBlock& out) override{
        StateCodec::Bytes bytes{};out.reset();
        const bool ok=prepared_?(stateSnapshotQuiescent()&&session_.save(bytes)):StateCodec::encode(initial_,bytes);
        if(ok)out.append(bytes.data(),bytes.size());
    }
private:
    void timerCallback() override{serviceSingerControl();}
    const bool wetOnly_;
    NativeSession session_;
    uint64_t midiRequest_=0;
    SingerControl singer_{};
    MusicFollow follow_{};
    bool editorOpen_=false;
    State initial_{};
    Lease next_{};
    bool active_=false,prepared_=false,published_=false,localMailbox_=false;
    std::uint64_t generation_=0;
};
} // namespace armix::builtin_fx::vocal_delay
#include "SingerEditor.h"
