// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionProfile.h"
#include "HostChrome.h"
#include "dsp/Engine.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>
#include <cstdlib>
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
using namespace rappson;
static void req(bool b,const char* msg){if(!b){std::cerr<<"SMART_SMOKE_FAIL "<<msg<<'\n';std::exit(1);}}
static juce::Component* find(juce::Component& c,const juce::String& id){
    if(c.getComponentID()==id)return &c;
    for(int i=0;i<c.getNumChildComponents();++i)if(auto* p=find(*c.getChildComponent(i),id))return p;
    return nullptr;
}
static void restore(juce::AudioProcessor& p,const Snapshot& s,unsigned id){const auto v=encodeSmartSession(s,id);req(!v.empty(),"encode");p.setStateInformation(v.data(),static_cast<int>(v.size()));}
static Snapshot state(juce::AudioProcessor& p,unsigned expected){
    juce::MemoryBlock b;p.getStateInformation(b);Snapshot s{};unsigned id=0;
    req(decodeSmartSession(std::string_view(static_cast<const char*>(b.getData()),b.getSize()),s,id)&&id==expected,"state readback");return s;
}
static void impulse(juce::AudioProcessor& p,int delay){
    req(p.getLatencySamples()==delay,"PDC");juce::AudioBuffer<float> b(2,127);juce::MidiBuffer midi;
    for(int at=0;at<delay+254;at+=127){b.clear();if(!at){b.setSample(0,0,.25f);b.setSample(1,0,-.125f);}p.processBlockBypassed(b,midi);
        for(int i=0;i<127;++i)req(b.getSample(0,i)==(at+i==delay?.25f:0.f)&&b.getSample(1,i)==(at+i==delay?-.125f:0.f),"exact bypass");}
}
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter()),other(createPluginFilter());
    req(p->getName()=="RappSon Smart"&&!p->acceptsMidi()&&p->getParameters().size()==22&&p->getTailLengthSeconds()<=.2,"product identity");
    req(state(*p,1)==smartDefaults(),"defaults");auto s=smartDefaults();s[index(Param::bypass)]=1;
    for(unsigned id:{1u,3u,5u,7u})for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        restore(*p,s,id);p->setRateAndBufferSizeDetails(rate,127);p->prepareToPlay(rate,127);impulse(*p,static_cast<int>(std::lround(rate*sessionProfiles[id].latency*.001)));req(state(*other,1)==smartDefaults(),"isolation");p->releaseResources();
    }
    restore(*p,s,1);p->prepareToPlay(48000,127);restore(*p,s,5);impulse(*p,1536);
    auto legacy=encodeSession(cleanStartSnapshot(),3);p->setStateInformation(legacy.data(),static_cast<int>(legacy.size()));req(state(*p,5)==s,"legacy session rejected");
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditorIfNeeded());req(editor&&editor->getWidth()==860&&editor->getHeight()==430,"compact editor");
    req(!find(*editor,"workspace.efx")&&!find(*editor,"workspace.motion")&&!find(*editor,"fx.enabled"),"no creative controls");
    req(find(*editor,"smart.style.0")&&find(*editor,"register.lower.scale.c"),"focused controls");
    auto* close=dynamic_cast<juce::Button*>(find(*editor,"smart.window.close"));
    req(close&&!close->isVisible(),"unopted host retains its own close");
#if JUCE_WINDOWS
    {
        // Exercise the real same-process native ancestor and the asynchronous
        // host-owned close path without touching the audio processor lifetime.
        struct TestWindow final:juce::DocumentWindow{
            TestWindow():DocumentWindow("Smart chrome probe",juce::Colours::black,juce::DocumentWindow::closeButton){
                setUsingNativeTitleBar(false);setTitleBarHeight(0);
            }
            void closeButtonPressed()override{++closed;setVisible(false);}
            int closed=0;
        } window;
        window.setContentNonOwned(editor.get(),true);window.setVisible(true);
        auto hwnd=static_cast<HWND>(window.getWindowHandle());
        req(hwnd&&hostChrome::sameProcess(hwnd)&&!hostChrome::owner(*close),"unmarked native owner");
        close->onClick();MSG message{};
        req(!PeekMessageW(&message,hwnd,WM_CLOSE,WM_CLOSE,PM_REMOVE),"no close without opt in");
        req(hostChrome::attach(hwnd)&&hostChrome::owner(*close)==hwnd,"marked native ancestor");
        close->onClick();
        req(PeekMessageW(&message,hwnd,WM_CLOSE,WM_CLOSE,PM_REMOVE)!=0,"asynchronous close request");
        DispatchMessageW(&message);
        req(window.closed==1&&!window.isVisible()&&p->getActiveEditor()==editor.get(),"host close preserves processor/editor lease");
        hostChrome::detach(hwnd);window.clearContentComponent();
    }
#endif
    const auto checkLabelFace=[&](const char* id,const char* family){
        auto* component=find(*editor,id);req(component!=nullptr,"font control exists");
        bool found=false;
        for(int i=0;i<component->getNumChildComponents();++i)
            if(auto* label=dynamic_cast<juce::Label*>(component->getChildComponent(i))){
                req(label->getFont().getTypefaceName().containsIgnoreCase(family),"embedded control font");found=true;
            }
        req(found,"embedded label exists");
    };
    checkLabelFace("tune.retune","Doto");checkLabelFace("tune.humanize","Doto");
    checkLabelFace("session.profile","Inter");
    auto* choice=dynamic_cast<juce::ComboBox*>(find(*editor,"session.profile"));req(choice&&choice->getNumItems()==4&&choice->getSelectedId()==6,"advanced profiles only");
    choice->setSelectedId(4,juce::sendNotificationSync);req(state(*p,3)==s&&p->getLatencySamples()==1536,"pending selection");
    editor.reset();p->releaseResources();p->prepareToPlay(48000,127);impulse(*p,960);p->releaseResources();
    // Compare the actual processor output to the qualified specialized DSP on the same snapshot.
    s=smartDefaults();s[index(Param::scale)]=2;for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=1;
    restore(*p,s,1);p->prepareToPlay(48000,128);
    auto engine=std::make_unique<dsp::M7BFocusedEngine>();req(engine->prepare(48000,dsp::LatencyMode::balanced32,dsp::QualityMode::advanced)&&engine->trySetParameters(s),"reference prepare");
    juce::AudioBuffer<float> b(2,128);juce::MidiBuffer midi;std::array<float,128> l{},r{};double delta=0,energy=0;
    for(int k=0;k<375;++k){for(int i=0;i<128;++i){const double t=(k*128+i)/48000.;l[i]=r[i]=static_cast<float>(.18*std::sin(2.*dsp::pi*223.*t)+.05*std::sin(2.*dsp::pi*446.*t));b.setSample(0,i,l[i]);b.setSample(1,i,r[i]);}
        p->processBlock(b,midi);engine->processPrepared(l.data(),r.data(),128);
        for(int i=0;i<128;++i){delta=std::max(delta,static_cast<double>(std::abs(l[i]-b.getSample(0,i))));energy+=l[i]*l[i];}
    }
    req(delta<=1.e-6&&energy>1.,"qualified DSP wired to processor");p->releaseResources();
    std::cout<<"SMART_SMOKE_PASS exact_bypass=28 dsp_peak_delta="<<delta<<"\n";
}
