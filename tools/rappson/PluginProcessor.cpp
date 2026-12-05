// SPDX-License-Identifier: AGPL-3.0-only
#include "HostPort.h"
#include "OpticalEditor.h"
#include "dsp/Engine.h"
#include "MeterMailbox.h"
#include "SessionProfile.h"

namespace rappson {
#ifdef RAPPSON_SMART_PRODUCT
inline constexpr bool smartProduct=true;
#else
inline constexpr bool smartProduct=false;
#endif
using ProductPort=std::conditional_t<smartProduct,SmartHostPort,HostPort>;
using ProductEngine=std::conditional_t<smartProduct,dsp::M7BFocusedEngine,dsp::Engine>;
class Processor final:public juce::AudioProcessor {
public:
    Processor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::stereo(),true)
                                               .withOutput("Output",juce::AudioChannelSet::stereo(),true)),
        state_(*this,nullptr,smartProduct?"RAPPSON_SMART_HOST":"RAPPSON_HOST",ProductPort::layout()),port_(state_),
        storage_(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(smartProduct?"RappSonSmart":"RappSon").getChildFile("VST3")),
        current_(smartProduct?smartDefaults():cleanStartSnapshot()){}
    const juce::String getName()const override{return smartProduct?"RappSon Smart":"RappSon";}
    bool acceptsMidi()const override{return !smartProduct;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return smartProduct?.20:60.;} // bounded grain drain vs legacy echo tail
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    // JUCE exposes this single host program through VST3 IUnitInfo. It must
    // have a name; actual factory/user preset selection remains editor-owned.
    const juce::String getProgramName(int index)override{return index==0?juce::String("Default"):juce::String{};}
    void changeProgramName(int,const juce::String&)override{}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorParameter* getBypassParameter()const override{return port_.parameter(Param::bypass);}
    bool isBusesLayoutSupported(const BusesLayout& b)const override{
        const auto in=b.getMainInputChannelSet(),out=b.getMainOutputChannelSet();
        return in==out&&(in==juce::AudioChannelSet::mono()||in==juce::AudioChannelSet::stereo());
    }
    void prepareToPlay(double rate,int)override{
        const auto requested=profile_.requested();
        const auto config=sessionProfiles[requested];
        using Mode=dsp::Engine::LatencyMode;
        const auto mode=config.latency==12?Mode::fast12:config.latency==20?Mode::live20:
            config.latency==48?Mode::creative48:Mode::balanced32;
        prepared_=engine_.prepare(rate,mode,config.advanced?dsp::Engine::QualityMode::advanced:dsp::Engine::QualityMode::legacy);
        if(prepared_)profile_.applied(requested);else profile_.inactive();
        setLatencySamples(prepared_?static_cast<int>(engine_.latencySamples()):0);
        meterCadence_.prepare(rate);appliedValid_=false;port_.audioSnapshot(current_);
        meters_.publish({});
    }
    void releaseResources()override{prepared_=false;profile_.inactive();meters_.publish({});}
    void reset()override{
        if(prepared_)engine_.reset();
        appliedValid_=false;meterCadence_.reset();meters_.publish({});
    }
    void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi)override{process(b,midi,false);}
    void processBlockBypassed(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi)override{process(b,midi,true);}
    void getStateInformation(juce::MemoryBlock& dest)override{
        port_.withStateLock([&]{
            auto s=port_.stateSnapshot();
            const auto text=smartProduct?encodeSmartSession(s,profile_.requested()):encodeSession(s,profile_.requested());
            dest.replaceAll(text.data(),text.size());
        });
    }
    void setStateInformation(const void* data,int size)override{
        if(!data||size<=0||size>16384)return;
        Snapshot next{};unsigned profile=0;
        const std::string_view bytes(static_cast<const char*>(data),static_cast<std::size_t>(size));
        if(!(smartProduct?decodeSmartSession(bytes,next,profile):decodeSession(bytes,next,profile)))return;
        port_.withStateLock([&]{if(port_.restoreFromHost(next))profile_.request(profile);});
        // A late host recall changes requested state only. The active engine
        // and PDC remain coherent until the next host prepare cycle.
    }
    juce::AudioProcessorEditor* createEditor()override;
private:
    void requestProfile(unsigned id){
        bool changed=false;
        if constexpr(smartProduct)if(!validSmartProfile(id))return;
        port_.withStateLock([&]{changed=profile_.request(id);});
        if(changed)updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }
    void process(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi,bool forcedBypass)noexcept{
        juce::ScopedNoDenormals noDenormals;
        const int n=b.getNumSamples(),channels=b.getNumChannels();
        if(n<=0||channels<=0){midi.clear();return;}
        for(int i=getTotalNumInputChannels();i<channels;++i)b.clear(i,0,n);
        if(!prepared_){midi.clear();return;}
        port_.audioSnapshot(current_);
        auto s=current_;if(forcedBypass)s[index(Param::bypass)]=1.f;
        if(!appliedValid_||s!=applied_){if(engine_.trySetParameters(s)){applied_=s;appliedValid_=true;}}
        double bpm=120.;
        if constexpr(!smartProduct)if(auto* ph=getPlayHead())if(auto position=ph->getPosition())if(auto tempo=position->getBpm())bpm=*tempo;
        auto* l=b.getWritePointer(0);auto* r=channels>1?b.getWritePointer(1):nullptr;
        int cursor=0;
        const bool correctionEnabled=appliedValid_&&applied_[index(Param::tune)]>.5f&&
            !forcedBypass&&applied_[index(Param::bypass)]<.5f&&applied_[index(Param::mix)]>.01f;
        // Render at actual meter/event boundaries; processPrepared is a pure
        // sample loop. Large host buffers no longer skip meter intervals.
        const auto renderUntil=[&](int end) noexcept {
            while(cursor<end){
                const int count=meterCadence_.span(end-cursor);
                engine_.processPrepared(l+cursor,r?r+cursor:nullptr,count,bpm);
                cursor+=count;
                if(meterCadence_.advance(count)){
                    const auto& t=engine_.telemetry();
                    meters_.publish({t.inputHz,t.correctionCents,t.inputPeak,t.outputPeak,t.targetNote,t.motionStep,t.voiced,t.limited,true,correctionEnabled});
                }
            }
        };
        // Avoid MidiMessage construction (SysEx can allocate). Only note-on
        // events control Motion; timestamps are retained within the block.
        if constexpr(!smartProduct)if(s[index(Param::trigger)]==1.f&&s[index(Param::play)]>.5f){
            for(const auto event:midi){
                if(event.numBytes<3||(event.data[0]&0xf0u)!=0x90u||event.data[2]==0)continue;
                if(event.samplePosition<0||event.samplePosition>=n)continue;
                const auto at=std::clamp(event.samplePosition,cursor,n);
                renderUntil(at);
                engine_.triggerMidi();
            }
        }
        renderUntil(n);
        midi.clear();
    }
    class PluginEditor final:public juce::AudioProcessorEditor {
    public:
        explicit PluginEditor(Processor& p):juce::AudioProcessorEditor(p),editor_(p.port_,&p.storage_,&p.meters_,&p.profile_,[&p](unsigned id){p.requestProfile(id);},smartProduct){
            const int height=smartProduct?430:510;
            addAndMakeVisible(editor_);setResizable(true,true);setResizeLimits(688,height*4/5,1720,height*2);
            if(auto* c=getConstrainer())c->setFixedAspectRatio(860./height);
            setSize(860,height);
        }
        void resized()override{editor_.setBounds(getLocalBounds());}
    private:Editor editor_;
    };
    juce::AudioProcessorValueTreeState state_;
    ProductPort port_;PresetFiles storage_;ProductEngine engine_;MeterMailbox meters_;
    ProfileSelection profile_{smartProduct?1u:0u};
    Snapshot current_{},applied_{};
    bool prepared_=false,appliedValid_=false;MeterCadence meterCadence_;
};
juce::AudioProcessorEditor* Processor::createEditor(){return new PluginEditor(*this);}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new rappson::Processor();}
