// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/AntiValsProcessor.h"
#include "../../engine/core/LiveChannelFxGraph.h"
#include <cmath>
#include <numbers>
#include <iostream>
#include <cstdlib>
using armix::builtin_fx::AntiValsProcessor;
using antivals::ParameterId;
void require(bool ok,const char* msg){if(!ok){std::cerr<<"FAIL "<<msg<<'\n';std::exit(1);}}
void setHard(AntiValsProcessor& p){
    p.beginGroup();p.performEdit(unsigned(ParameterId::Speed),0);p.performEdit(unsigned(ParameterId::Amount),1);
    p.performEdit(unsigned(ParameterId::Sustain),.5);p.performEdit(unsigned(ParameterId::Stabilizer),0);
    p.performEdit(unsigned(ParameterId::ManualMask),float(1<<9)/4095.f);p.finishGroup();
}
BOOL CALLBACK child(HWND h,LPARAM flag){
    wchar_t c[128]{};if(GetClassNameW(h,c,128)&&std::wcsncmp(c,L"AntiValsEditor_",15)==0){*reinterpret_cast<bool*>(flag)=true;return FALSE;}return TRUE;
}
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    for(double rate:{44100.,48000.,96000.}){
        constexpr int frames=128;
        auto p=std::make_unique<AntiValsProcessor>();
        p->prepareToPlay(rate,frames);require(p->isReady(),"prepare");
        const auto delay=int(std::lround(rate*.008));require(p->getLatencySamples()==delay,"PDC");
        setHard(*p);
        auto oracle=std::make_unique<antivals::EngineCore>();require(oracle->prepare(rate),"core oracle");
        for(auto& s:antivals::parameterSchema)oracle->set(s.id,p->config().get(s.id));
        juce::AudioBuffer<float> buf(2,frames);juce::MidiBuffer midi;
        int crossings=0,samples=0;float previous=0;
        for(int b=0;b<int(rate*2/frames);++b){
            for(int i=0;i<frames;++i){auto x=float(.35*std::sin(2*std::numbers::pi*233*(b*frames+i)/rate));buf.setSample(0,i,x);buf.setSample(1,i,.8f*x);}
            std::array<std::pair<float,float>,frames> expected{};
            for(int i=0;i<frames;++i)expected[i]=oracle->pushStereo(buf.getSample(0,i),buf.getSample(1,i));
            p->processBlock(buf,midi);
            for(int i=0;i<frames;++i){
                const auto x=buf.getSample(0,i);
                require(x==expected[i].first&&buf.getSample(1,i)==expected[i].second,"bit-exact native core PCM");
                if(b>int(rate/frames)){if(previous<=0&&x>0)++crossings;++samples;}previous=x;
            }
        }
        const double f=rate*crossings/samples;require(f>215&&f<225,"audible hard correction");
        require(p->telemetry().live!=0,"actual telemetry");
        juce::MemoryBlock state;p->getStateInformation(state);require(state.getSize()==168,"state size");
        auto restored=std::make_unique<AntiValsProcessor>();
        restored->prepareToPlay(rate,frames);
        require(restored->restoreUnpublishedState(state.getData(),int(state.getSize())),"state restore");
        require(antivals::ui::equalConfig(p->config(),restored->config()),"parameter recall");
        require(!restored->restoreUnpublishedState(state.getData(),int(state.getSize())-1),"bad state rejected");
        for(int i=0;i<3;++i){
            std::unique_ptr<juce::AudioProcessorEditor> editor(restored->createEditorIfNeeded());
            require(bool(editor),"editor create");editor->addToDesktop(0);editor->setVisible(true);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
            bool found=false;require(editor->getPeer()!=nullptr,"editor peer");
            EnumChildWindows(static_cast<HWND>(editor->getPeer()->getNativeHandle()),child,reinterpret_cast<LPARAM>(&found));
            require(found,"canonical native editor HWND");
            editor->setVisible(false);editor->removeFromDesktop();
        }
        using Fx=armix::mixer::LiveChannelFxGraph::FxInstance;
        auto fx=std::make_shared<Fx>(std::move(restored),AntiValsProcessor::catalogIdentity,"AntiVals",frames);
        require(fx->latencySamples==delay&&fx->supportsLiveStateSnapshot(),"actual lease PDC and nonblocking capture");
        std::array<float,frames> l{},r{};fx->bypassRequested.store(true);
        for(int b=0;b<100;++b)fx->render(l.data(),r.data(),frames);
        int first=-1,nonzero=0;
        for(int b=0;b<32;++b){
            l.fill(0);r.fill(0);if(!b){l[0]=.25f;r[0]=-.25f;}
            fx->render(l.data(),r.data(),frames);
            for(int i=0;i<frames;++i)if(l[i]!=0||r[i]!=0){if(first<0)first=b*frames+i;++nonzero;require(l[i]==.25f&&r[i]==-.25f,"aligned dry");}
        }
        require(first==delay&&nonzero==1&&!fx->processFaulted(),"actual lease dry PDC");
        juce::MemoryBlock captured;require(fx->captureLiveState(captured)&&captured==state,"live snapshot");
        std::cout<<"M8_NATIVE PASS rate="<<rate<<" delay="<<delay<<" corrected="<<f<<" editor_cycles=3 parity=exact state="<<captured.getSize()<<" impulse="<<first<<'\n';
    }
}
