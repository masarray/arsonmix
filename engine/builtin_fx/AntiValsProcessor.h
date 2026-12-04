// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Native transport only. Canonical AntiVals headers and renderer come from the
// exact opt-in source checkout; no VST3 SDK, vendor DLL or second DSP.
#include <core/engine_core.hpp>
#include <core/reference_tone.hpp>
#include <model/editor_vm.hpp>
#include <plugin/native_window.hpp>
#include "../core/RealtimeNativeFxControl.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <atomic>
#include <array>
#include <cmath>

namespace armix::builtin_fx {
class AntiValsNativeEditor;
class AntiValsProcessor final : public juce::AudioProcessor,
                                public armix::mixer::RealtimeNativeFxControl,
                                public antivals::ui::NativeEditorBackend {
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
        if(!core_.prepare(rate))return;
        rate_=rate;maxFrames_=frames;orb_.reset(rate);tone_.prepare(rate);
        telemetryFrames_=serial_=0;live_.store(0);orbPacket_.store(0);musicPacket_.store(0);audition_.store(0);
        hostBypassed_=false;fullyBypassed_=false;
        applySnapshot();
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
        telemetryFrames_+=unsigned(n);
        if(telemetryFrames_>=unsigned(rate_/20)){
            telemetryFrames_=0;const auto& o=core_.latest();int note=-1;
            if(o.voiced&&std::isfinite(o.inputHz)&&o.inputHz>0){
                const double m=69+12*std::log2(o.inputHz/core_.config().get(Id::Reference));
                if(std::isfinite(m)&&m>=0&&m<=127)note=int(std::lround(m));
            }
            ++serial_;
            orbPacket_.store(orb_.packet(serial_),std::memory_order_release);
            musicPacket_.store(antivals::ui::packMusic({0,serial_,false,false,false}),std::memory_order_release);
            live_.store(antivals::ui::packLive({{note,int(std::lround(o.commandCents)),serial_},
                int(std::lround(1200*std::log2(std::max(.01,o.renderRatio)))),
                int(std::lround(100*o.wetMix)),serial_,o.voiced?int(std::lround(o.effectiveSpeedMs)):-1}),std::memory_order_release);
        }
    }
    void processBlock(juce::AudioBuffer<double>&,juce::MidiBuffer&)override{}
    // Versioned native session state. The UI/controller owns the two A/B
    // slots, the audio owner only reads normalized parameter values.
    void getStateInformation(juce::MemoryBlock& out)override{
        out.setSize(0);if(!stateSnapshotQuiescent())return;
        const auto revision=revision_.load(std::memory_order_seq_cst);
        const auto saved=workflow_.save(config());
        if(revision!=revision_.load(std::memory_order_seq_cst)||!stateSnapshotQuiescent())return;
        juce::MemoryOutputStream s(out,false);s.writeInt(0x41564e31);s.writeInt(int(saved.active));
        for(const auto& slot:saved.slots)for(const auto& p:antivals::parameterSchema)s.writeDouble(slot.get(p.id));
    }
    bool restoreUnpublishedState(const void* data,int size){
        if(sealed_||!data||size!=int(8+2*count*sizeof(double)))return false;
        juce::MemoryInputStream s(data,std::size_t(size),false);
        if(s.readInt()!=0x41564e31)return false;
        antivals::ui::Workflow::Saved saved;const int active=s.readInt();
        if(active<0||active>1)return false;saved.active=unsigned(active);
        for(auto& slot:saved.slots)for(const auto& p:antivals::parameterSchema)
            if(!slot.set(p.id,s.readDouble()))return false;
        if(!workflow_.restore(saved))return false;
        beginGroup();
        for(const auto& p:antivals::parameterSchema)
            performEdit(unsigned(p.id),antivals::ui::normalize(p.id,saved.slots[saved.active].get(p.id)));
        finishGroup();
        if(ready_)applySnapshot(); // still unpublished, no audio owner
        return true;
    }
    void setStateInformation(const void* data,int size)override{(void)restoreUnpublishedState(data,size);}
    Config config()const noexcept{
        Config c;std::size_t i=0;
        for(const auto& p:antivals::parameterSchema)c.set(p.id,params_[i++]->get());
        return c;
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
    bool supportsLink()const noexcept override{return false;}
    bool supportsMidi()const noexcept override{return false;}
    bool supportsMusic()const noexcept override{return false;}
    bool linked()override{return false;}
    std::wstring linkCode(bool)override{return {};}
    bool joinLink(const std::wstring&)override{return false;}
    void leaveLink()override{}
    void publishLink(const Config&)override{}
    void linkDrag(bool)override{}
private:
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
    antivals::ui::OrbCapture orb_{};
    antivals::ui::Workflow workflow_{};
    std::atomic<std::uint64_t> live_{0},orbPacket_{0},musicPacket_{0};
    std::atomic<unsigned> audition_{0};
    double rate_{};int maxFrames_{};unsigned telemetryFrames_{},serial_{};
    bool ready_{},sealed_{},initialized_{},hostBypassed_{},fullyBypassed_{};
};
class AntiValsNativeEditor final:public juce::AudioProcessorEditor {
public:
    explicit AntiValsNativeEditor(AntiValsProcessor& p):AudioProcessorEditor(p),window_(antivals::ui::makeNativeWindow(p)){
        addAndMakeVisible(holder_);setSize(antivals::ui::width,antivals::ui::height);
    }
    ~AntiValsNativeEditor()override{closeWindow();}
    void resized()override{holder_.setBounds(getLocalBounds());}
    void parentHierarchyChanged()override{syncWindow();}
    void visibilityChanged()override{syncWindow();}
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colours::black);
        if(!window_->handle()){g.setColour(juce::Colours::white);g.drawFittedText("AntiVals native editor unavailable",getLocalBounds(),juce::Justification::centred,1);}
    }
private:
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
    std::unique_ptr<antivals::ui::NativeWindow> window_;
    juce::HWNDComponent holder_;
};
inline juce::AudioProcessorEditor* AntiValsProcessor::createEditor(){return new AntiValsNativeEditor(*this);}
} // namespace armix::builtin_fx
