// SPDX-License-Identifier: AGPL-3.0-only
// Test-only real VST3 DLL. Never packaged or exposed in the mixer catalog.
#include <juce_audio_processors/juce_audio_processors.h>
#include <thread>
#include <chrono>
#include <cstdlib>

class RuntimeFixture final : public juce::AudioProcessor {
public:
    RuntimeFixture():AudioProcessor(BusesProperties()
        .withInput("Input",juce::AudioChannelSet::stereo(),true)
        .withOutput("Output",juce::AudioChannelSet::stereo(),true)) {
        addParameter(gain_=new juce::AudioParameterFloat(juce::ParameterID{"gain",1},"Gain",0.f,4.f,2.f));
    }
    const juce::String getName() const override{return "RuntimeVst3Fixture";}
    void prepareToPlay(double,int) override{}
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
        }
        b.applyGain(gain_->get());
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
    juce::AudioProcessorEditor* createEditor() override{return new juce::GenericAudioProcessorEditor(*this);}
    void getStateInformation(juce::MemoryBlock& out) override{
        juce::MemoryOutputStream stream(out,false);stream.writeFloat(gain_->get());
    }
    void setStateInformation(const void* data,int bytes) override{
        if(bytes!=4)return;
        juce::MemoryInputStream stream(data,static_cast<std::size_t>(bytes),false);
        gain_->setValueNotifyingHost(gain_->convertTo0to1(stream.readFloat()));
    }
private:
    juce::AudioParameterFloat* gain_=nullptr;
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new RuntimeFixture;}
