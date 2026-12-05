// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionProfile.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>
#include <cstdlib>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
using namespace rappson;
static void req(bool ok,const char* reason){if(!ok){std::cerr<<"SESSION_SMOKE_FAIL "<<reason<<std::endl;std::exit(1);}}
static juce::Component* find(juce::Component& c,const juce::String& id){
    if(c.getComponentID()==id)return &c;
    for(int i=0;i<c.getNumChildComponents();++i)if(auto* found=find(*c.getChildComponent(i),id))return found;
    return nullptr;
}
static void restore(juce::AudioProcessor& p,const Snapshot& s,unsigned id){
    const auto v=encodeSession(s,id);p.setStateInformation(v.data(),static_cast<int>(v.size()));
}
static unsigned requested(juce::AudioProcessor& p){
    juce::MemoryBlock state;p.getStateInformation(state);Snapshot s{};unsigned id=99;
    req(decodeSession(std::string_view(static_cast<const char*>(state.getData()),state.getSize()),s,id),"session readback");
    return id;
}
static void impulse(juce::AudioProcessor& p,int expected){
    constexpr int block=127;juce::AudioBuffer<float> x(2,block);juce::MidiBuffer midi;
    req(p.getLatencySamples()==expected,"published PDC");
    for(int b=0;b<(expected+block*3)/block;++b){
        x.clear();if(!b){x.setSample(0,0,.25f);x.setSample(1,0,-.125f);}
        p.processBlockBypassed(x,midi);
        for(int i=0;i<block;++i){
            const bool hit=b*block+i==expected;
            req(x.getSample(0,i)==(hit?.25f:0.f)&&x.getSample(1,i)==(hit?-.125f:0.f),"exact stereo delayed bypass");
        }
    }
}
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter()),other(createPluginFilter());
    auto s=PreviewPort().capture();s[index(Param::bypass)]=1.f;
    req(requested(*p)==0&&requested(*other)==0,"legacy default");
    juce::MemoryBlock initial;p->getStateInformation(initial);Snapshot clean{};unsigned initialId=99;
    req(decodeSession(std::string_view(static_cast<const char*>(initial.getData()),initial.getSize()),clean,initialId)&&clean==cleanStartSnapshot()&&initialId==0,"new instance clean tuning default");
    req(clean[index(Param::fxOn)]==0&&clean[index(Param::tune)]==1&&clean[index(Param::fx6)]==0,"no default creative pulsing");
    for(unsigned id=0;id<8;++id)for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        restore(*p,s,id);p->setRateAndBufferSizeDetails(rate,127);p->prepareToPlay(rate,127);
        impulse(*p,static_cast<int>(std::lround(rate*sessionProfiles[id].latency*.001)));
        req(requested(*p)==id&&requested(*other)==0,"instance isolation");p->releaseResources();
    }
    restore(*p,s,0);p->setRateAndBufferSizeDetails(48000.,127);p->prepareToPlay(48000.,127);
    restore(*p,s,5);req(requested(*p)==5&&p->getLatencySamples()==1536,"late recall stays pending");
    impulse(*p,1536);p->releaseResources();p->prepareToPlay(48000.,127);impulse(*p,576);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditorIfNeeded());
    req(editor!=nullptr,"editor");
    auto* choice=dynamic_cast<juce::ComboBox*>(find(*editor,"session.profile"));
    req(choice&&choice->getSelectedId()==6,"editor profile recall");
    choice->setSelectedId(4,juce::sendNotificationSync);
    req(requested(*p)==3&&p->getLatencySamples()==576,"GUI selection pending");
    editor.reset();p->releaseResources();p->prepareToPlay(48000.,127);impulse(*p,960);
    const char bad[]="RAPPSON_SESSION_2\nprofile=9\n";p->setStateInformation(bad,sizeof(bad)-1);
    req(requested(*p)==3&&p->getLatencySamples()==960,"invalid state rejected");
    p->releaseResources();restore(*p,s,0);p->prepareToPlay(48000.,127);impulse(*p,1536);p->releaseResources();
    // Compare actual processor PCM with advanced selected through session
    // state. No metadata-only quality selection.
    s[index(Param::bypass)]=0;s[index(Param::tune)]=1;s[index(Param::humanize)]=100;
    s[index(Param::fxOn)]=1;
    for(unsigned i=0;i<7;++i)s[index(offset(Param::fx0,i))]=i==0?1.f:0.f;
    s[index(Param::fxX0)]=7;s[index(Param::fxY0)]=75;
    restore(*p,s,0);restore(*other,s,1);
    for(auto* a:{p.get(),other.get()}){a->setRateAndBufferSizeDetails(48000.,128);a->prepareToPlay(48000.,128);}
    double difference=0;juce::AudioBuffer<float> a(2,128),b(2,128);juce::MidiBuffer midi;
    for(int block=0;block<375;++block){
        for(int i=0;i<128;++i){const auto t=(block*128+i)/48000.;const float v=static_cast<float>(.18*std::sin(2.*3.141592653589793*223.*t)+.05*std::sin(2.*3.141592653589793*446.*t));a.setSample(0,i,v);a.setSample(1,i,v);}
        b.makeCopyOf(a,true);p->processBlock(a,midi);other->processBlock(b,midi);
        for(int i=0;i<128;++i){const auto x=a.getSample(0,i),y=b.getSample(0,i);req(std::isfinite(x)&&std::isfinite(y),"finite quality PCM");difference+=(x-y)*(x-y);}
    }
    req(difference>.001,"advanced selected changes PCM");p->releaseResources();other->releaseResources();
    std::cout<<"RAPPSON_SESSION_SMOKE_PASS impulse_profiles=56 active_pending=PASS editor=PASS quality_pcm_difference="<<difference<<std::endl;
}
