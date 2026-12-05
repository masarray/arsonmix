// SPDX-License-Identifier: AGPL-3.0-only
// Test-only real VST3 DLL. Never packaged or exposed in the mixer catalog.
#include <juce_audio_processors/juce_audio_processors.h>
#include <thread>
#include <chrono>
#include <cstdlib>
#include <array>
#include <atomic>

class RuntimeFixture final : public juce::AudioProcessor {
public:
    RuntimeFixture():AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        addParameter(gain_=new juce::AudioParameterFloat(juce::ParameterID{"gain",1},"Gain",0.f,4.f,2.f));
        addParameter(azimuth_=new juce::AudioParameterFloat(juce::ParameterID{"azimuth",1},"Azimuth",0.f,1.f,.25f));
        addParameter(distance_=new juce::AudioParameterFloat(juce::ParameterID{"distance",1},"Distance",
            juce::NormalisableRange<float>{0.f,10.f,.01f,2.f},1.f,
            juce::AudioParameterFloatAttributes{}.withLabel("m").withStringFromValueFunction(
                [](float value,int){return juce::String(value,2)+" m";})));
        addParameter(elevation_=new juce::AudioParameterFloat(juce::ParameterID{"elevation",1},"Elevation",0.f,1.f,.5f));
        addParameter(mode_=new juce::AudioParameterChoice(juce::ParameterID{"coordinate",1},"Coordinate Mode",
            juce::StringArray{"Cartesian","Polar"},0));
    }
    const juce::String getName() const override{return "RuntimeVst3Fixture dearVR PRO 2";}
    void prepareToPlay(double,int) override{updateLatency();}
    void releaseResources() override{}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        return l.getMainInputChannelSet()==juce::AudioChannelSet::stereo()&&
               l.getMainOutputChannelSet()==juce::AudioChannelSet::stereo();
    }
    void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer&) override{
        if(b.getNumSamples()>0){
            // Deliberately nonreturning/crashing vendor code inside real DLL.
            if(b.getSample(0,0)==.9375f)for(;;)std::this_thread::sleep_for(std::chrono::seconds(1));
            if(b.getSample(0,0)==-.9375f)std::_Exit(79);
            if(b.getSample(0,0)==.8125f)std::this_thread::sleep_for(std::chrono::milliseconds(80));
            if(b.getSample(0,0)==.78125f)delayNextEditor_.store(true,std::memory_order_release);
        }
        const auto gain=gain_->get();
        // Test-only mode switch using the existing persisted gain parameter.
        // All earlier fixture gains <=3 retain exactly the original DSP.
        updateLatency();
        b.applyGain(gain);
        if(getLatencySamples()!=0)
            for(int i=0;i<b.getNumSamples();++i){
                for(int c=0;c<2;++c){
                    const auto x=b.getSample(c,i);b.setSample(c,i,delay_[static_cast<std::size_t>(c)][cursor_]);
                    delay_[static_cast<std::size_t>(c)][cursor_]=x;
                }
                if(++cursor_==delayFrames)cursor_=0;
            }
    }
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    bool isMidiEffect() const override{return false;}
    double getTailLengthSeconds() const override{return 0.;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return {};}
    void changeProgramName(int,const juce::String&) override{}
    bool hasEditor() const override{return true;}
    juce::AudioProcessorEditor* createEditor() override{
        // Fail only the editor-open deadline; the vendor DSP keeps returning.
        if(delayNextEditor_.exchange(false,std::memory_order_acq_rel))
            std::this_thread::sleep_for(std::chrono::seconds(17));
        return new juce::GenericAudioProcessorEditor(*this);
    }
    void getStateInformation(juce::MemoryBlock& out) override{
        juce::MemoryOutputStream stream(out,false);stream.writeFloat(gain_->get());
        stream.writeFloat(azimuth_->get());stream.writeFloat(distance_->get());stream.writeFloat(elevation_->get());stream.writeInt(mode_->getIndex());
    }
    void setStateInformation(const void* data,int bytes) override{
        if(bytes!=4&&bytes!=20)return;
        juce::MemoryInputStream stream(data,static_cast<std::size_t>(bytes),false);
        gain_->setValueNotifyingHost(gain_->convertTo0to1(stream.readFloat()));
        if(bytes==20){
            azimuth_->setValueNotifyingHost(azimuth_->convertTo0to1(stream.readFloat()));
            distance_->setValueNotifyingHost(distance_->convertTo0to1(stream.readFloat()));
            elevation_->setValueNotifyingHost(elevation_->convertTo0to1(stream.readFloat()));
            mode_->setValueNotifyingHost(mode_->convertTo0to1(static_cast<float>(stream.readInt())));
        }
        updateLatency();
    }
private:
    void updateLatency(){
        const int desired=gain_->get()>3.5f?static_cast<int>(delayFrames):0;
        if(getLatencySamples()==desired)return;
        for(auto& line:delay_)line.fill(0.f);
        cursor_=0;
        setLatencySamples(desired); // genuine JUCE/VST3 latency notification
    }
    static constexpr std::size_t delayFrames=16;
    std::array<std::array<float,delayFrames>,2> delay_{};
    std::size_t cursor_=0;
    std::atomic<bool> delayNextEditor_{false};
    juce::AudioParameterFloat *gain_=nullptr,*azimuth_=nullptr,*distance_=nullptr,*elevation_=nullptr;
    juce::AudioParameterChoice* mode_=nullptr;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new RuntimeFixture;}
