// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
#include "ApvtsParameterPort.h"
#include <iostream>

namespace {
using namespace juce;
using namespace rappson;
// Test-only processor: no DSP or production plugin registration.
class Fixture final : public AudioProcessor {
public:
    Fixture():AudioProcessor(BusesProperties()),state(*this,nullptr,"RAPPSON_TEST",layout()){}
    const String getName() const override{return "RappSon parameter fixture";}
    void prepareToPlay(double,int) override{}
    void releaseResources() override{}
    void processBlock(AudioBuffer<float>&,MidiBuffer&) override{}
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    double getTailLengthSeconds() const override{return 0;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const String getProgramName(int) override{return {};}
    void changeProgramName(int,const String&) override{}
    bool hasEditor() const override{return false;}
    AudioProcessorEditor* createEditor() override{return nullptr;}
    void getStateInformation(MemoryBlock&) override{}
    void setStateInformation(const void*,int) override{}
    AudioProcessorValueTreeState state;
private:
    static AudioProcessorValueTreeState::ParameterLayout layout(){
        AudioProcessorValueTreeState::ParameterLayout result;
        const auto ids=ApvtsParameterPort::canonicalIds();
        for(std::size_t i=0;i<ids.size();++i){
            const auto r=range(static_cast<Param>(i));
            result.add(std::make_unique<AudioParameterFloat>(ParameterID{ids[i],1},ids[i],NormalisableRange<float>{r.lo,r.hi,r.step},r.initial));
        }
        return result;
    }
};
}
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    rappson::PreviewPort model;
    for(int i=0;i<100;++i){
        rappson::Editor editor(model);
        auto* knob=dynamic_cast<juce::Slider*>(editor.findChildWithID("tune.humanize"));
        if(!knob)return 1;
        knob->onDragStart();
        knob->setValue(100,juce::sendNotificationSync);
        if(model.read(rappson::Param::humanize)!=100)return 2;
        model.write(rappson::Param::humanize,17);
        editor.synchronizeFromModel();
        if(knob->getValue()!=100)return 3;
        knob->onDragEnd();
        if(knob->getValue()!=17)return 4;
        knob->onDragStart();knob->setValue(24,juce::sendNotificationSync);
        auto image=editor.createComponentSnapshot(editor.getLocalBounds());
        if(!image.isValid()||image.getWidth()!=860||image.getHeight()!=510)return 5;
    }
    Fixture fixture;
    rappson::ApvtsParameterPort port(fixture.state);
    {
        rappson::Editor editor(port);
        auto* knob=dynamic_cast<juce::Slider*>(editor.findChildWithID("tune.humanize"));
        if(!knob)return 6;
        knob->setValue(100,juce::sendNotificationSync);
        if(port.read(rappson::Param::humanize)!=100)return 7;
        auto* param=fixture.state.getParameter("tune.humanize");
        param->setValueNotifyingHost(param->convertTo0to1(42.f));
        editor.synchronizeFromModel();
        if(knob->getValue()!=42)return 8;
        const auto saved=fixture.state.copyState();
        port.write(rappson::Param::humanize,11);
        fixture.state.replaceState(saved);
        editor.synchronizeFromModel();
        if(knob->getValue()!=42)return 9;
    }
    std::cout<<"RappSon native editor and APVTS fixture smoke PASS\n";
    return 0;
}
