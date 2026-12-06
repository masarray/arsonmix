// SPDX-License-Identifier: AGPL-3.0-only
#include "../DynamicEqProcessor.h"
#include <cstdio>
#include <cstring>
using namespace armix::builtin_fx;
using namespace armix::builtin_fx::dynamic_eq;
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    DynamicEqProcessor p;p.prepareToPlay(48000.,128);
    if(!p.isReady()||p.getLatencySamples()!=0)return 1;
    ProgramState v;v.bands[0].present=v.bands[0].enabled=true;v.bands[0].frequency=770.;v.bands[0].gain=6.;
    const auto wire=StateCodec::encode(v);if(!p.restoreUnpublishedState(wire.data(),int(wire.size())))return 2;
    p.sealForRealtime();
    juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
    double in=0.,out=0.;unsigned index=0;
    for(int block=0;block<300;++block){
        for(int j=0;j<128;++j){const float x=float(.05*std::sin(2.*pi*770.*index++/48000.));
            pcm.setSample(0,j,x);pcm.setSample(1,j,x);if(block>=250)in+=double(x)*x;}
        p.processBlock(pcm,midi);
        if(block>=250)for(int j=0;j<128;++j){const double x=pcm.getSample(0,j);out+=x*x;}
    }
    if(std::abs(10.*std::log10(out/in)-6.)>.15)return 3;
    juce::MemoryBlock state;p.getStateInformation(state);
    if(state.getSize()!=wire.size()||std::memcmp(state.getData(),wire.data(),wire.size())!=0)return 4;
    for(int i=0;i<3;++i){
        std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
        if(!editor||editor->getWidth()!=960||editor->getHeight()!=560)return 5;
        const auto* panel=dynamic_cast<Editor*>(editor->getChildComponent(0));
        if(!panel||!panel->artworkReady())return 6;
        const auto image=editor->createComponentSnapshot(editor->getLocalBounds());
        if(image.isNull()||image.getWidth()!=960||image.getHeight()!=560)return 7;
    }
    DynamicEqProcessor restored;restored.prepareToPlay(96000.,128);
    if(!restored.restoreUnpublishedState(state.getData(),int(state.getSize())))return 8;
    std::puts("Dynamic EQ native adapter: PCM, zero PDC, state, resource decode, offscreen render, reopen PASS");
}
