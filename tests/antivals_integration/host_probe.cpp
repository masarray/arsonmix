// SPDX-License-Identifier: AGPL-3.0-only
// Opt-in host evidence. Uses the actual VST3 binary and the existing native
// Doubler, no copy of either DSP and no changes to production routing.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../../src/VstBusLayout.h"
#include "../../engine/core/DynamicChannelFxLeaseBank.h"
#include "../../engine/core/DynamicNativeSessionPublisher.h"
#include <windows.h>
#include <cwchar>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
namespace {
void require(bool ok,const char* s){if(!ok){std::cerr<<"FAIL "<<s<<'\n';std::exit(1);}}
using namespace armix::mixer;
constexpr int frames=128;
constexpr double rate=48000.;
float valueOf(juce::AudioPluginInstance& p,const char* name){
    for(auto* param:p.getParameters())if(param->getName(128).trim()==name)return param->getValue();
    require(false,name);return 0;
}
BOOL CALLBACK findNativeChild(HWND child,LPARAM context){
    wchar_t name[128]{};
    if(GetClassNameW(child,name,128)&&std::wcsncmp(name,L"AntiValsEditor_",15)==0){
        *reinterpret_cast<bool*>(context)=true;return FALSE;
    }
    return TRUE;
}
void set(juce::AudioPluginInstance& p,const char* name,float value){
    for(auto* param:p.getParameters())if(param->getName(128).trim()==name){
        param->beginChangeGesture();param->setValueNotifyingHost(value);param->endChangeGesture();
        require(std::abs(param->getValue()-value)<.002f,"parameter readback");return;
    }require(false,name);
}
std::unique_ptr<juce::AudioPluginInstance> open(juce::AudioPluginFormatManager& manager,const juce::PluginDescription& d){
    juce::String error;auto p=manager.createPluginInstance(d,rate,frames,error);
    if(!p)std::cerr<<error<<'\n';require(bool(p),"JUCE instantiate");
    const auto layout=armix::vst::prepareStereoEffectLayout(*p);
    if(layout.isNotEmpty())std::cerr<<layout<<'\n';
    require(layout.isEmpty()&&p->getTotalNumInputChannels()==2&&p->getTotalNumOutputChannels()==2,"production stereo layout");
    p->setRateAndBufferSizeDetails(rate,frames);p->prepareToPlay(rate,frames);
    require(p->getLatencySamples()==384,"8ms latency via JUCE");return p;
}
void hard(juce::AudioPluginInstance& p){
    set(p,"Speed",0);set(p,"Amount",1);set(p,"Sustain",.5f);set(p,"Note Stabilizer",0);
    set(p,"Scale Mask",float(1<<9)/4095.f);
}
}
int main(int argc,char** argv){
    require(argc==2,"absolute VST3 bundle path");
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File module(juce::String::fromUTF8(argv[1]));require(module.isDirectory()&&module.hasFileExtension("vst3"),"bundle");
    juce::AudioPluginFormatManager formats;auto format=std::make_unique<juce::VST3PluginFormat>();
    juce::OwnedArray<juce::PluginDescription> types;format->findAllTypesForFile(types,module.getFullPathName());
    formats.addFormat(std::move(format));
    require(types.size()==1&&!types[0]->isInstrument&&types[0]->name.containsIgnoreCase("AntiVals"),"real discovery");
    const auto& d=*types[0];auto p=open(formats,d);
    for(int i=0;i<2;++i){
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditorIfNeeded());
        require(bool(editor),"JUCE editor create/reopen");
        editor->addToDesktop(0);editor->setVisible(true);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(80);
        require(editor->getWidth()>0&&editor->getHeight()>0&&editor->getPeer(),"editor geometry and peer");
        bool attached=false;
        EnumChildWindows(static_cast<HWND>(editor->getPeer()->getNativeHandle()),findNativeChild,reinterpret_cast<LPARAM>(&attached));
        require(attached,"actual AntiVals HWND attached inside JUCE peer");
        editor->setVisible(false);editor->removeFromDesktop();
    }
    hard(*p);
    juce::AudioBuffer<float> pcm(2,frames);juce::MidiBuffer midi;
    int crossings=0,count=0;float prev=0;
    for(int b=0;b<750;++b){
        for(int i=0;i<frames;++i){const float x=float(.35*std::sin(2*std::numbers::pi*233*(b*frames+i)/rate));pcm.setSample(0,i,x);pcm.setSample(1,i,x);}
        p->processBlock(pcm,midi);
        for(int i=0;i<frames;++i){const auto x=pcm.getSample(0,i);require(std::isfinite(x),"corrected PCM");if(b>=375){if(prev<=0&&x>0)++crossings;++count;}prev=x;}
    }
    const double corrected=rate*crossings/count;
    require(corrected>215&&corrected<225,"audible correction");
    juce::MemoryBlock state;p->getStateInformation(state);require(state.getSize()>0,"VST3 state");
    auto restored=open(formats,d);restored->setStateInformation(state.getData(),int(state.getSize()));
    require(valueOf(*restored,"Speed")==0&&valueOf(*restored,"Amount")>.999f&&std::abs(valueOf(*restored,"Scale Mask")-float(1<<9)/4095.f)<.001f,"actual JUCE state recall");
    p->releaseResources();p=std::move(restored);
    auto doubler=std::make_unique<armix::builtin_fx::ChannelHarmonyProcessor>();
    doubler->prepareToPlay(rate,frames);require(doubler->isReady(),"native Doubler prepare");
    auto settings=doubler->acceptedSettings();settings.voiceMode=1;settings.correction=false;settings.wet=.45f;settings.guideMode=0;settings.guideChannelId=0;
    require(doubler->queueAccepted(settings,1),"Doubler settings");
    doubler->consumeRealtimeEdits();armix::builtin_fx::ChannelHarmonyProcessor::Completion done;
    require(doubler->pollCompletion(done)&&done.applied&&doubler->acceptedSettings().voiceMode==1&&!doubler->acceptedSettings().correction,"Doubler accepted");
    auto voice=std::make_shared<LiveChannelFxGraph::FxInstance>(std::move(p),"qualification-antivals",d.name,frames);
    auto doubleFx=std::make_shared<LiveChannelFxGraph::FxInstance>(std::move(doubler),armix::builtin_fx::ChannelHarmonyProcessor::catalogIdentity,"Harmonice",frames);
    using Bank=DynamicChannelFxLeaseBank;
    DynamicChannelRoster roster;std::array<ChannelEdit,3> adds{};
    for(int i=0;i<3;++i){adds[i].kind=ChannelEdit::Kind::add;adds[i].position=std::size_t(i);adds[i].role=i==2?ChannelRole::main:ChannelRole::input;adds[i].format=i==2?ProcessingFormat::stereo:ProcessingFormat::mono;adds[i].text=i==0?"Vocal":i==1?"Independent":"MAIN";}
    const auto created=roster.edit(0,adds);require(created.ok()&&created.createdIds.size()==3,"roster");
    const auto vocal=created.createdIds[0],independent=created.createdIds[1],main=created.createdIds[2];
    std::array<ChannelEdit,2> routes{};
    for(auto& route:routes){route.kind=ChannelEdit::Kind::addSendReference;route.target=main;route.primaryOutput=true;route.value=1.f;}
    routes[0].id=vocal;routes[1].id=independent;
    require(roster.edit(roster.revision(),routes).ok(),"routes");
    Bank::Assignment assignment;assignment.id=vocal;assignment.format=ProcessingFormat::mono;assignment.inserts={voice,doubleFx};
    auto bank=std::make_shared<Bank>();constexpr std::uint64_t epoch=991;
    const std::array<Bank::Assignment,1> assignments{assignment};
    require(Bank::prepare(epoch,1,assignments,*bank)==Bank::Fault::none,"production lease bank");
    const int latency=voice->latencySamples+doubleFx->latencySamples;
    require(bank->latencySamples(vocal)==latency&&bank->latencySamples(independent)==0,"independent channel latency");
    std::array<float,frames> l{},r{},in{},other{};l[0]=.25f;r[0]=-.25f;
    (*bank)(independent,l.data(),r.data(),frames);require(l[0]==.25f&&r[0]==-.25f,"unrelated strip remains dry");
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.owner=bank;plan.context=bank.get();plan.deviceEpoch=epoch;plan.graphRevision=1;
    plan.render=+[](void* p,ChannelId id,float* a,float* b,int n)noexcept{(*static_cast<Bank*>(p))(id,a,b,n);};
    plan.latency=+[](void* p,ChannelId id)noexcept{return static_cast<Bank*>(p)->latencySamples(id);};
    DynamicGraphRequest request;request.physicalInputs=2;request.maxFrames=frames;request.sources={{vocal,0,-1,false},{independent,1,-1,false}};
    DynamicNativeSessionPublisher pub;
    require(pub.commit(roster,request,0,epoch,epoch,true,plan).ok(),"production publisher");
    require(pub.latencySamples(epoch,1)==latency,"rack latency sum");
    const float* pins[]{in.data(),other.data()};int fallback=0;
    const auto render=[&](){return pub.render(epoch,pins,2,l.data(),r.data(),frames,false,[&](ChannelId,float*,float*,int)noexcept{++fallback;});};
    double energy=0,stereo=0,peak=0;const auto beforeVoice=voice->dspProcessedBlocks.load(),beforeDouble=doubleFx->dspProcessedBlocks.load();
    for(int b=0;b<750;++b){
        for(int i=0;i<frames;++i)in[i]=float(.35*std::sin(2*std::numbers::pi*233*(b*frames+i)/rate));
        require(render(),"production serial rack render");
        for(int i=0;i<frames;++i){require(std::isfinite(l[i])&&std::isfinite(r[i]),"finite rack");energy+=double(l[i])*l[i]+double(r[i])*r[i];stereo+=std::abs(l[i]-r[i]);peak=std::max({peak,std::abs(double(l[i])),std::abs(double(r[i]))});}
    }
    require(energy>1e-6&&stereo>1e-5&&peak<4&&fallback==0,"audible stereo doubler");
    require(!voice->processFaulted()&&!doubleFx->processFaulted()&&!voice->latencyChanged.load()&&!doubleFx->latencyChanged.load(),"no graph faults");
    require(voice->dspProcessedBlocks.load()-beforeVoice==750&&doubleFx->dspProcessedBlocks.load()-beforeDouble==750,"one execution per insert per block");
    // Use real host rack bypass, wait for fade and existing tails, then verify
    // a single impulse is emitted only at the advertised fan-in delay.
    voice->bypassRequested.store(true);doubleFx->bypassRequested.store(true);in.fill(0);other.fill(0);
    for(int b=0;b<200;++b)require(render(),"bypass settle");
    int first=-1;unsigned nonzero=0;
    for(int b=0;b<64;++b){in.fill(0);if(!b)in[0]=.25f;require(render(),"rack impulse");for(int i=0;i<frames;++i)if(std::abs(l[i])+std::abs(r[i])>1e-7){if(first<0)first=b*frames+i;++nonzero;}}
    require(first==latency&&nonzero==1,"actual combined PDC impulse");
    std::cout<<"JUCE native HWND attachment/reopen and restored parameters PASS\n";
    std::cout<<"ARSONMIX_ANTIVALS PASS corrected_hz="<<corrected<<" anti_samples="<<voice->latencySamples<<" doubler_samples="<<doubleFx->latencySamples<<" rack_samples="<<latency<<" independent_strip_samples=0 peak="<<peak<<" stereo_delta="<<stereo<<" impulse="<<first<<'\n';
}
