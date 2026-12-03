// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/harmony_v2/HarmonyV2Processor.h"
#include "../../engine/builtin_fx/harmony_v2/HarmonyV2Preset.h"
#include <iostream>
#include <memory>
#include <limits>
using namespace arsonmix::harmony_v2;
#define CHECK(x) do { if(!(x)){std::cerr<<"FAIL: "<<#x<<" at "<<__LINE__<<"\n";return 1;} }while(false)
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    auto p=std::make_unique<HarmonyV2Processor>();
    p->prepareToPlay(48000.,256);
    CHECK(p->isReady());CHECK(p->getLatencySamples()>0);
    CHECK(p->getParameters().size()==11);CHECK(p->hasEditor());
    CHECK(p->applyValues(factoryPresets[2].values));
    const auto expected=p->values();
    juce::MemoryBlock state;p->getStateInformation(state);
    CHECK(state.getSize()==48);
    auto q=std::make_unique<HarmonyV2Processor>();q->prepareToPlay(48000.,256);
    CHECK(q->restoreUnpublishedState(state.getData(),int(state.getSize())));
    for(std::size_t i=0;i<expected.size();++i)CHECK(std::abs(q->values()[i]-expected[i])<.001f);
    auto invalid=expected;invalid[4]=std::numeric_limits<float>::quiet_NaN();
    CHECK(!q->applyValues(invalid));
    CHECK(!q->restoreUnpublishedState(state.getData(),47));
    ParameterValues decoded{};CHECK(PortablePreset::decode(PortablePreset::encode(expected),decoded));
    CHECK(decoded==expected);
    p->sealForRealtime();
    CHECK(!p->restoreUnpublishedState(state.getData(),int(state.getSize())));
    CHECK(p->applyValues(factoryPresets[1].values));CHECK(!p->stateSnapshotQuiescent());
    juce::AudioBuffer<float> b(2,256);juce::MidiBuffer midi;b.clear();
    p->processBlock(b,midi);CHECK(p->stateSnapshotQuiescent());
    for(int channel=0;channel<2;++channel)for(int i=0;i<256;++i)CHECK(std::isfinite(b.getSample(channel,i)));
    p->onRealtimeBypass(true,true);p->processBlock(b,midi);
    HarmonyV2Processor::VisualSnapshot visual;CHECK(p->readVisual(visual));CHECK(visual.stems==0&&visual.output[0]==0.f&&visual.output[1]==0.f);
    for(int i=0;i<2;++i){
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        CHECK(editor!=nullptr);CHECK(editor->getWidth()==1040&&editor->getHeight()==612);
        auto* h=dynamic_cast<HarmonyV2Editor*>(editor.get());CHECK(h&&h->artworkReady());
        h->bindHostAccess([]{return true;});
        CHECK(editor->getNumChildComponents()>=16);
        const auto snapshot=editor->createComponentSnapshot(editor->getLocalBounds());
        CHECK(snapshot.isValid()&&snapshot.getWidth()==1040&&snapshot.getHeight()==612);
    }
    p->releaseResources();q->releaseResources();
    std::cout<<"Harmony V2 native adapter, state, ACK and editor smoke PASS\n";
}
