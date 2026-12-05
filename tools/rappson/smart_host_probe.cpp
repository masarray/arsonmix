// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionProfile.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdlib>
#include <iostream>
using namespace rappson;
static void req(bool b,const char* m){if(!b){std::cerr<<"SMART_HOST_FAIL "<<m<<'\n';std::exit(1);}}
static juce::AudioProcessorParameter* param(juce::AudioPluginInstance& p,const juce::String& name){for(auto* x:p.getParameters())if(x->getName(128)==name)return x;return nullptr;}
static juce::MemoryBlock raw(const juce::MemoryBlock& state){
    auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),static_cast<int>(state.getSize()));req(xml&&xml->hasTagName("VST3PluginState"),"state envelope");
    auto* c=xml->getChildByName("IComponent");juce::MemoryBlock b;req(c&&b.fromBase64Encoding(c->getAllSubText()),"state component");return b;
}
static juce::MemoryBlock changed(const juce::MemoryBlock& state,unsigned id){
    auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),static_cast<int>(state.getSize()));auto b=raw(state);
    auto bytes=static_cast<char*>(b.getData());const std::string prefix="RAPPSON_SMART_SESSION_1\nRAPPSON_SESSION_2\nprofile=";
    req(std::string_view(bytes,b.getSize()).starts_with(prefix),"smart state prefix");bytes[prefix.size()]=static_cast<char>('0'+id);
    auto* c=xml->getChildByName("IComponent");c->deleteAllChildElements();c->addTextElement(b.toBase64Encoding());juce::MemoryBlock out;juce::AudioProcessor::copyXmlToBinary(*xml,out);return out;
}
static void prepare(juce::AudioPluginInstance& p,double rate){
    juce::AudioProcessor::BusesLayout layout;layout.inputBuses.add(juce::AudioChannelSet::stereo());layout.outputBuses.add(juce::AudioChannelSet::stereo());
    req(p.setBusesLayout(layout),"stereo layout");p.setRateAndBufferSizeDetails(rate,127);p.prepareToPlay(rate,127);
}
static void impulse(juce::AudioPluginInstance& p,int delay){
    if(p.getLatencySamples()!=delay)std::cerr<<"expected="<<delay<<" actual="<<p.getLatencySamples()<<'\n';
    req(p.getLatencySamples()==delay,"PDC");juce::AudioBuffer<float> b(2,127);juce::MidiBuffer midi;
    for(int at=0;at<delay+254;at+=127){b.clear();if(!at){b.setSample(0,0,.25f);b.setSample(1,0,-.125f);}p.processBlock(b,midi);
        for(int i=0;i<127;++i)req(b.getSample(0,i)==(at+i==delay?.25f:0.f)&&b.getSample(1,i)==(at+i==delay?-.125f:0.f),"exact delayed bypass");}
}
int main(int argc,char** argv){
    if(argc!=3)return 2;juce::ScopedJuceInitialiser_GUI gui;
    juce::File module(juce::String::fromUTF8(argv[1]));juce::AudioPluginFormatManager manager;
    auto format=std::make_unique<juce::VST3PluginFormat>();juce::OwnedArray<juce::PluginDescription> types;
    format->findAllTypesForFile(types,module.getFullPathName());manager.addFormat(std::move(format));
    req(types.size()==1&&types[0]->name=="RappSon Smart"&&!types[0]->isInstrument,"distinct plugin discovery");
    juce::String error;auto p=manager.createPluginInstance(*types[0],48000.,127,error),other=manager.createPluginInstance(*types[0],48000.,127,error);
    req(p&&other,"two instances");req(!param(*p,"fx.enabled")&&!param(*p,"motion.play")&&param(*p,"tune.humanize"),"parameter contract");
    prepare(*p,48000);auto* bypass=param(*p,"global.bypass");req(bypass,"bypass parameter");bypass->setValueNotifyingHost(1.f);
    juce::MemoryBlock original;p->getStateInformation(original);p->releaseResources();
    for(unsigned id:{1u,3u,5u,7u})for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        auto b=changed(original,id);p->setStateInformation(b.getData(),static_cast<int>(b.getSize()));prepare(*p,rate);
        impulse(*p,static_cast<int>(std::lround(rate*sessionProfiles[id].latency*.001)));p->releaseResources();
    }
    p->setStateInformation(original.getData(),static_cast<int>(original.getSize()));prepare(*p,48000);auto fast=changed(original,5);p->setStateInformation(fast.getData(),static_cast<int>(fast.getSize()));impulse(*p,1536);p->releaseResources();prepare(*p,48000);impulse(*p,576);p->releaseResources();
    juce::MemoryBlock recall;p->getStateInformation(recall);other->setStateInformation(recall.getData(),static_cast<int>(recall.getSize()));prepare(*other,48000);impulse(*other,576);other->releaseResources();
    p->setStateInformation(original.getData(),static_cast<int>(original.getSize()));prepare(*p,48000);bypass->setValueNotifyingHost(0.f);
    auto* human=param(*p,"tune.humanize");human->setValueNotifyingHost(.8f);juce::MemoryBlock active;p->getStateInformation(active);other->setStateInformation(active.getData(),static_cast<int>(active.getSize()));
    req(std::abs(param(*other,"tune.humanize")->getValue()-.8f)<.025f,"automation recall");
    juce::AudioBuffer<float> pcm(2,127);juce::MidiBuffer midi;double energy=0,delta=0;
    std::vector<float> source(48000);for(size_t i=0;i<source.size();++i)source[i]=static_cast<float>(.18*std::sin(2.*3.141592653589793*223.*i/48000.));
    for(int at=0;at+127<48000;at+=127){for(int i=0;i<127;++i){pcm.setSample(0,i,source[at+i]);pcm.setSample(1,i,source[at+i]);}p->processBlock(pcm,midi);for(int i=0;i<127;++i){auto v=pcm.getSample(0,i);req(std::isfinite(v),"finite PCM");if(at+i>=1536){energy+=v*v;const auto e=v-source[at+i-1536];delta+=e*e;}}}
    req(energy>1.&&delta>.001,"active tuning PCM");p->releaseResources();
    juce::File receipt(juce::String::fromUTF8(argv[2]));req(receipt.replaceWithText("SMART_HOST_PASS exact_bypass=28 pending=PASS recall=PASS active_pcm=PASS\n"),"receipt");
    std::cout<<"SMART_HOST_PASS exact_bypass=28 pending=PASS recall=PASS active_pcm=PASS\n";
}
