// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../src/RuntimeVst3Process.h"
#include <cassert>
#include <iostream>
#include <array>
#include <cmath>
#include <objbase.h> // COM apartment API; not guaranteed by JUCE/lean Windows headers.

using namespace armix::vst;
using namespace std::chrono_literals;
using Host=RuntimeFxHost<RuntimeVst3Shared::maxFrames>;
using Box=RuntimeFxMailbox<RuntimeVst3Shared::maxFrames>;
template<class Predicate>
static void await(Predicate&& predicate,std::chrono::milliseconds budget=10s) {
    const auto deadline=std::chrono::steady_clock::now()+budget;
    while(!predicate()){
        assert(std::chrono::steady_clock::now()<deadline);
        std::this_thread::sleep_for(1ms);
    }
}
static bool slotState(const Box& box,Box::State state){
    for(const auto& slot:box.slots)
        if(slot.state.load(std::memory_order_acquire)==state)return true;
    return false;
}
static void exact(const std::array<float,64>& b,float value){
    for(float sample:b)assert(std::abs(sample-value)<1.e-6f);
}
// Preparation also happens in a separate process. The test host itself
// never instantiates the VST3 DLL. Use a real JUCE host state, not raw fixture
// bytes, and validate its restoration in a different worker process.
static int prepareFixture(const juce::String& module,const juce::File& directory){
    juce::AudioPluginFormatManager formats;
    formats.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> descriptions;
    const auto bundle=juce::File(module);
    std::cerr<<"Fixture bundle: "<<bundle.getFullPathName()<<"\n";
    assert(bundle.exists()&&bundle.hasFileExtension(".vst3"));
    formats.getFormat(0)->findAllTypesForFile(descriptions,bundle.getFullPathName());
    std::cerr<<"Discovered fixture descriptions: "<<descriptions.size()<<"\n";
    assert(descriptions.size()==1);
    const auto& desc=*descriptions[0];
    juce::String error;
    auto plugin=formats.createPluginInstance(desc,48000.,64,error);
    if(!plugin)std::cerr<<"Fixture instantiation error: "<<error<<"\n";
    assert(plugin);
    const auto layoutError=prepareStereoEffectLayout(*plugin);
    if(layoutError.isNotEmpty())std::cerr<<"Fixture layout error: "<<layoutError<<"\n";
    assert(layoutError.isEmpty());
    plugin->setRateAndBufferSizeDetails(48000.,64);
    plugin->prepareToPlay(48000.,64);
    auto& params=plugin->getParameters();
    assert(params.size()>=1);
    juce::AudioProcessorParameter* gain=nullptr;
    for(auto* param:params)if(param->getName(128)=="Gain")gain=param;
    assert(gain);
    assert(directory.getChildFile("parameter-index.txt").replaceWithText(juce::String(gain->getParameterIndex())));
    gain->setValueNotifyingHost(.75f);
    juce::MemoryBlock state;plugin->getStateInformation(state);
    assert(state.getSize()>0);
    assert(directory.getChildFile("description.xml").replaceWithText(desc.createXml()->toString()));
    assert(directory.getChildFile("state.bin").replaceWithData(state.getData(),state.getSize()));
    plugin->releaseResources();
    return 0;
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    const auto com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    struct Com {HRESULT hr;~Com(){if(SUCCEEDED(hr))CoUninitialize();}} apartment{com};
    juce::StringArray args;
    for(int i=1;i<argc;++i)args.add(juce::String::fromUTF8(argv[i]));
    if(RuntimeVst3Worker::isWorker(args)){
        auto worker=RuntimeVst3Worker::start(args);
        if(!worker)return 2;
        juce::MessageManager::getInstance()->runDispatchLoop();
        return 0;
    }
    if(args.size()==3&&args[0]=="--prepare-fixture")
        return prepareFixture(args[1],juce::File(args[2]));
    assert(args.size()==1||args.size()==2);
    const auto executable=juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto workerExecutable=args.size()==2?juce::File(args[1]):executable;
    assert(workerExecutable.existsAsFile());
    auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("arsonmix-real-vst3-test-"+juce::Uuid().toString());
    assert(dir.createDirectory().wasOk());
    struct Cleanup{juce::File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{dir};
    juce::ChildProcess prepare;
    // CTest supplies a path ending in /../.., which is not a VST3
    // identifier. Resolve it before crossing the process/format boundary.
    const auto bundle=juce::File(args[0]);
    assert(bundle.exists()&&bundle.hasFileExtension(".vst3"));
    assert(prepare.start({executable.getFullPathName(),"--prepare-fixture",
        bundle.getFullPathName(),dir.getFullPathName()},
        juce::ChildProcess::wantStdOut|juce::ChildProcess::wantStdErr));
    if(!prepare.waitForProcessToFinish(20000)){prepare.kill();assert(false&&"fixture preparation timed out");}
    std::cerr<<prepare.readAllProcessOutput()<<std::endl;
    const auto exitCode=prepare.getExitCode();
    if(exitCode!=0)std::cerr<<"Fixture preparation child exit code: "<<exitCode<<std::endl;
    assert(exitCode==0);
    auto xml=juce::XmlDocument::parse(dir.getChildFile("description.xml"));
    juce::PluginDescription desc;
    assert(xml&&desc.loadFromXml(*xml));
    juce::MemoryBlock state;
    assert(dir.getChildFile("state.bin").loadFileAsData(state)&&state.getSize()>0);

    RuntimeVst3Process first;
    assert(first.start(workerExecutable,desc,48000.,64,state));
    await([&]{return first.serviceStartup();},15s);
    assert(first.shared()->latency.load()==0);
    const auto index=static_cast<std::uint32_t>(dir.getChildFile("parameter-index.txt").loadFileAsString().getIntValue());
    assert(index<first.shared()->parameterCount.load());
    using CR=RuntimeVst3Process::ControlResult;
    const auto control=[&](RuntimeVst3Process& worker,RuntimeVst3Shared::Control command,float value=0.f){
        assert(worker.beginControl(command,index,value));
        assert(!worker.beginControl(command,index,value)); // no overwrite
        RuntimeVst3Process::ControlReceipt result;
        await([&]{result=worker.pollControl();return result.result!=CR::pending;});
        assert(result.result==CR::accepted&&result.sequence>0);
        return result;
    };
    assert(std::abs(control(first,RuntimeVst3Shared::readParameter).value-.75f)<1.e-6f);
    assert(std::abs(control(first,RuntimeVst3Shared::writeParameter,.5f).value-.5f)<1.e-6f);
    auto captured=control(first,RuntimeVst3Shared::captureState).state;
    assert(captured.getSize()>0);
    assert(std::abs(control(first,RuntimeVst3Shared::writeParameter,.75f).value-.75f)<1.e-6f);
    assert(!first.beginControl(RuntimeVst3Shared::writeParameter,index,1.5f));
    Host host(first.shared()->pcm,64,Host::Fallback::alignedDry,first.shared()->latency.load());
    assert(host.latencySamples()==64);
    std::array<float,64> l{},r{};
    l.fill(.125f);r.fill(-.125f);
    assert(host.render(l.data(),r.data(),64).result==Host::Result::priming);
    await([&]{return slotState(first.shared()->pcm,Box::ready);});
    l.fill(.9375f);r.fill(-.25f);
    assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
    exact(l,.375f);exact(r,-.375f); // restored gain=3, not default gain=2
    await([&]{return slotState(first.shared()->pcm,Box::processing);});
    float prevL=.9375f,prevR=-.25f;
    for(int i=0;i<10000;++i){
        const float next=(i&1)?.125f:.5f;l.fill(next);r.fill(-next);
        const auto receipt=host.render(l.data(),r.data(),64);
        assert(receipt.result==Host::Result::fallback&&!receipt.submitted);
        exact(l,prevL);exact(r,prevR);prevL=next;prevR=-next;
    }
    assert(host.fault()==Host::Fault::missedDeadline);
    assert(first.stopWorker()&&!first.running());
    // Replacement uses a fresh process, same logical host and dry timeline.
    RuntimeVst3Process second;
    assert(second.start(workerExecutable,desc,48000.,64,captured));
    await([&]{return second.serviceStartup();},15s);
    assert(std::abs(control(second,RuntimeVst3Shared::readParameter).value-.5f)<1.e-6f);
    assert(host.replaceFaultedMailbox(second.shared()->pcm,second.shared()->latency.load()));
    l.fill(.125f);r.fill(-.125f);
    auto recovery=host.render(l.data(),r.data(),64);
    assert(recovery.result==Host::Result::fallback&&recovery.submitted);
    exact(l,prevL);exact(r,prevR);
    await([&]{return slotState(second.shared()->pcm,Box::ready);});
    l.fill(-.9375f);r.fill(.25f);
    assert(host.render(l.data(),r.data(),64).result==Host::Result::wet);
    exact(l,.25f);exact(r,-.25f); // actual captured worker state, restored in replacement
    await([&]{return !second.running();});
    l.fill(.25f);r.fill(-.25f);
    assert(host.render(l.data(),r.data(),64).result==Host::Result::fallback);
    exact(l,-.9375f);exact(r,.25f);
    assert(host.fault()==Host::Fault::missedDeadline);
    std::cout<<"REAL_VST3_DLL_STATE_PCM_HANG_CRASH_REPLACEMENT_PASS worker="
             <<workerExecutable.getFullPathName()<<std::endl;
}
