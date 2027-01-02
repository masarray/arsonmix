// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../src/RuntimeVst3GraphProcessor.h"
#include "../../engine/core/DynamicChannelFxLeaseBank.h"
#include "../../engine/core/DynamicNativeSessionPublisher.h"
#include "../../engine/core/UnifiedLegacyProductionAdmission.h"
#include "../../engine/core/NativeFxRackTransaction.h"
#include "../../src/RuntimeVst3SessionRestoreBatch.h"
#include "../../src/NativeMixerSessionStore.h"
#include "../../src/SessionCheckpointCadence.h"
#include "../../src/NativeDryShowChannelMigration.h"
#include <cassert>
#include <iostream>
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdio>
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
    if(ScanIsolation::isWorker(args))return ScanIsolation::worker(args);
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
    // Exercise the production scan worker on an actual VST3 binary through
    // JUCE's no-manifest Windows bundle discovery path. Never modify the
    // build artifact or request an installed commercial plugin/license.
    {
        const auto copy=dir.getChildFile(bundle.getFileName());
        assert(bundle.copyDirectoryTo(copy));
        for(const auto& relative:juce::StringArray{"Contents/Resources/moduleinfo.json","Contents/moduleinfo.json"}) {
            const auto manifest=copy.getChildFile(relative);
            if(manifest.exists())assert(manifest.deleteFile());
        }
        assert(ScanIsolation::windowsBundleBinary(copy).existsAsFile());
        const auto nonce=juce::Uuid().toString().removeCharacters("-{}");
        const auto scanDir=juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile(juce::String(ScanIsolation::tempPrefix)+nonce);
        assert(scanDir.createDirectory().wasOk());
        Cleanup receiptCleanup{scanDir};
        assert(ScanIsolation::launchAndWait({workerExecutable.getFullPathName(),
            ScanIsolation::workerFlag,copy.getFullPathName(),nonce},ScanIsolation::timeoutMs)==
            ScanIsolation::Outcome::ok);
        ScanIsolation::Descriptions found;
        assert(ScanIsolation::readReceipt(scanDir.getChildFile("result.xml"),nonce,copy.getFullPathName(),found));
        assert(found.size()==1&&found[0]->fileOrIdentifier==copy.getFullPathName());
        DescriptionCache cache(dir.getChildFile("scanned-bundle-cache"));
        cache.remember(found);
        assert(cache.find(copy.getFullPathName(),found[0]->uniqueId,found[0]->name).has_value());
        std::cout<<"ISOLATED_MANIFESTLESS_BUNDLE_DISCOVERY_PASS\n";
    }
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
    assert(first.shared()->editorAvailable.load()==1);
    {
        juce::MemoryBlock initial;
        assert(RuntimeVst3Process::captureInitialStateOnIo(workerExecutable,desc,48000.,64,initial).isEmpty());
        assert(!initial.isEmpty());
        RuntimeVst3Process offline;
        assert(offline.start(workerExecutable,desc,48000.,64,initial));
        await([&]{return offline.serviceStartup();},15s);
        assert(offline.beginControl(RuntimeVst3Shared::openEditor));
        RuntimeVst3Process::ControlReceipt opened;
        await([&]{opened=offline.pollControl();return opened.result!=RuntimeVst3Process::ControlResult::pending;});
        assert(opened.result==RuntimeVst3Process::ControlResult::accepted&&offline.shared()->editorOpen.load());
        assert(offline.beginControl(RuntimeVst3Shared::closeEditor));
        RuntimeVst3Process::ControlReceipt closed;
        await([&]{closed=offline.pollControl();return closed.result!=RuntimeVst3Process::ControlResult::pending;});
        assert(closed.result==RuntimeVst3Process::ControlResult::accepted&&!offline.shared()->editorOpen.load());
        assert(offline.beginControl(RuntimeVst3Shared::captureState));
        RuntimeVst3Process::ControlReceipt captured;
        await([&]{captured=offline.pollControl();return captured.result!=RuntimeVst3Process::ControlResult::pending;});
        assert(captured.result==RuntimeVst3Process::ControlResult::accepted&&!captured.state.isEmpty());
        assert(offline.initialStateReceiptCurrent(captured));
        auto stale=captured;
        ++stale.stateRevision;
        assert(!offline.initialStateReceiptCurrent(stale));
        stale=captured;++stale.sequence;
        assert(!offline.initialStateReceiptCurrent(stale));
        stale=captured;stale.state.reset();
        assert(!offline.initialStateReceiptCurrent(stale));
        // A newer control request invalidates the old receipt even when
        // it does not change a parameter. Never seed a new owner from it.
        assert(offline.beginControl(RuntimeVst3Shared::captureState));
        assert(!offline.initialStateReceiptCurrent(captured));
        RuntimeVst3Process::ControlReceipt fresh;
        await([&]{fresh=offline.pollControl();return fresh.result!=RuntimeVst3Process::ControlResult::pending;});
        assert(offline.initialStateReceiptCurrent(fresh));
        std::cout<<"ISOLATED_INITIAL_STATE_RECEIPT_FENCE_PASS\n";
        std::cout<<"ISOLATED_OFFLINE_DEFAULT_EDITOR_STATE_PASS\n";
    }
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
    assert(control(first,RuntimeVst3Shared::openEditor).result==CR::accepted);
    assert(first.shared()->editorOpen.load()==1);
    assert(control(first,RuntimeVst3Shared::openEditor).result==CR::accepted); // focus/reuse
    {
        // Actual VST3 state capture runs on the worker's UI thread even
        // with the editor open. It must neither close it nor defer to PCM.
        const auto fromOpenEditor=control(first,RuntimeVst3Shared::captureState);
        assert(!fromOpenEditor.state.isEmpty());
        assert(first.shared()->editorOpen.load()==1);
        struct EditorLookup {DWORD pid;HWND window=nullptr;} lookup{first.workerPid()};
        assert(lookup.pid!=0);
        EnumWindows([](HWND window,LPARAM context)->BOOL{
            auto& target=*reinterpret_cast<EditorLookup*>(context);
            DWORD pid=0;GetWindowThreadProcessId(window,&pid);
            if(pid==target.pid&&IsWindowVisible(window)&&GetWindowTextLengthW(window)>0){
                target.window=window;return FALSE;
            }
            return TRUE;
        },reinterpret_cast<LPARAM>(&lookup));
        assert(lookup.window&&PostMessageW(lookup.window,WM_CLOSE,0,0));
        await([&]{return first.shared()->editorOpen.load()==0;});
        assert(!IsWindow(lookup.window)); // CLOSED is a teardown receipt
        assert(!control(first,RuntimeVst3Shared::captureState).state.isEmpty());
        assert(control(first,RuntimeVst3Shared::openEditor).result==CR::accepted);
        std::cout<<"ISOLATED_NATIVE_TITLE_CLOSE_STATE_REOPEN_PASS\n";
    }
    assert(control(first,RuntimeVst3Shared::closeEditor).result==CR::accepted);
    assert(first.shared()->editorOpen.load()==0);
    assert(control(first,RuntimeVst3Shared::closeEditor).result==CR::accepted); // idempotent
    assert(first.serviceMessageHealth());
    assert(std::abs(control(first,RuntimeVst3Shared::readParameter).value-.75f)<1.e-6f);
    assert(std::abs(control(first,RuntimeVst3Shared::writeParameter,.5f).value-.5f)<1.e-6f);
    auto captured=control(first,RuntimeVst3Shared::captureState).state;
    assert(captured.getSize()>0);
    assert(std::abs(control(first,RuntimeVst3Shared::writeParameter,.75f).value-.75f)<1.e-6f);
    assert(!first.beginControl(RuntimeVst3Shared::writeParameter,index,1.5f));
    {
        std::vector<RuntimeParameterIdentity> ids;
        assert(first.readParameterIdentities(ids));
        const auto find=[&](const juce::String& name){
            const auto it=std::find_if(ids.begin(),ids.end(),[&](const auto& p){return p.name==name;});
            assert(it!=ids.end());return it->index;
        };
        RuntimeOrbitRequest request;request.slot=0;request.shape=0;
        const auto orbitControl=[&](){
            assert(first.beginOrbit(request));
            assert(!first.beginOrbit(request));
            RuntimeVst3Process::ControlReceipt receipt;
            await([&]{receipt=first.pollControl();return receipt.result!=CR::pending;});
            assert(receipt.result==CR::accepted&&receipt.orbitState.isObject());
            assert(receipt.orbitState.getProperty("error",{}).toString().isEmpty());
            return receipt.orbitState;
        };
        const auto inspected=orbitControl();
        assert(!static_cast<bool>(inspected.getProperty("active",true)));
        assert(inspected.getProperty("distanceUnit",{}).toString()=="m");
        request.action=RuntimeOrbitRequest::start;request.shape=3;request.seconds=2.;
        request.azimuth=find("Azimuth");request.distance=find("Distance");request.elevation=find("Elevation");
        request.metres=true;request.nearValue=1.;request.farValue=3.;
        const int lastTouched=first.shared()->lastTouched.load();
        const auto started=orbitControl();
        assert(static_cast<bool>(started.getProperty("active",false)));
        assert(started.getProperty("polarMode",{}).toString()=="AUTO_SWITCHED");
        assert(std::abs(static_cast<double>(started.getProperty("nearSetpoint",0.))-1.)<.011);
        assert(std::abs(static_cast<double>(started.getProperty("farSetpoint",0.))-3.)<.011);
        const auto az=first.shared()->parameterValues[static_cast<std::size_t>(request.azimuth)].load();
        await([&]{return std::abs(first.shared()->parameterValues[static_cast<std::size_t>(request.azimuth)].load()-az)>.02f;});
        assert(first.shared()->lastTouched.load()==lastTouched);
        assert(first.beginFreshStateCapture());
        RuntimeVst3Process::ControlReceipt orbitSave;
        await([&]{orbitSave=first.pollControl();return orbitSave.result!=CR::pending;});
        assert(orbitSave.result==CR::accepted&&!orbitSave.state.isEmpty());
        assert(first.shared()->orbitHeld.load()&&first.shared()->orbitActive.load());
        const auto frozenRevision=orbitSave.stateRevision;
        std::this_thread::sleep_for(80ms);
        assert(first.shared()->parameterRevision.load()==frozenRevision);
        first.releaseOrbitCaptureHold();
        await([&]{return !first.shared()->orbitHeld.load()&&first.shared()->parameterRevision.load()>frozenRevision;});
        request.action=RuntimeOrbitRequest::stop;request.shape=-1;
        const auto stopped=orbitControl();
        assert(!static_cast<bool>(stopped.getProperty("active",true))&&!first.shared()->orbitActive.load());
        const auto frozen=first.shared()->parameterValues[static_cast<std::size_t>(request.azimuth)].load();
        std::this_thread::sleep_for(100ms);
        assert(first.shared()->parameterValues[static_cast<std::size_t>(request.azimuth)].load()==frozen);
        assert(control(first,RuntimeVst3Shared::captureState).state.getSize()>0);
    }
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
    // Restore through the actual session staging factory using a fixture
    // scan cache, with no vendor DLL admitted in the parent process.
    {
        using Restore=armix::vst::RuntimeVst3SessionRestoreBatch;
        armix::vst::DescriptionCache cache(dir.getChildFile("cache"));
        juce::OwnedArray<juce::PluginDescription> descriptions;
        descriptions.add(new juce::PluginDescription(desc));cache.remember(descriptions);
        armix::session::MixerSessionDocument doc;
        armix::shows::BinaryState binary;
        binary.bytes=captured;binary.sha256=juce::SHA256(binary.bytes).toHexString();
        armix::session::StoredInsert insert;
        insert.channel=armix::mixer::ChannelId{11};insert.slot=0;insert.catalogId="fixture.runtime";
        insert.path=desc.fileOrIdentifier;insert.uid=desc.uniqueId;insert.name=desc.name;
        insert.instanceId="g5c-11";insert.sha256=binary.sha256;
        doc.inserts.push_back(insert);
        auto clone=insert;clone.slot=1;clone.instanceId="g5c-12";
        doc.inserts.push_back(clone); // identical blob, separate worker/owner
        // Actual legacy ShowV2 -> migrated ChannelId document -> real
        // isolated vendor workers, including sparse physical pins and AUX.
        {
            using namespace armix::shows;
            SnapshotV2 old;
            old.id="11111111-2222-4333-8444-555555555555";
            old.name="Legacy runtime fixture";
            old.createdMs=old.modifiedMs=1762520000000LL;
            old.masterGain=.55;old.masterMono=true;
            old.strips[0].source=2;old.strips[0].inputA=3;old.strips[0].inputB=6;
            old.strips[0].channelFormat=2;old.strips[0].toMaster=true;
            old.strips[0].fx.push_back({insert.catalogId,insert.uid,binary.sha256,false});
            old.aux[0].enabled=true;old.aux[0].toMaster=true;
            old.aux[0].fx.push_back({insert.catalogId,insert.uid,binary.sha256,true});
            const auto object=[] {return juce::var(new juce::DynamicObject());};
            const auto put=[](juce::var& x,const char* key,juce::var val){
                x.getDynamicObject()->setProperty(key,std::move(val));
            };
            auto status=object(),lab=object();
            put(status,"monitor",false);put(status,"adaptiveClockActive",false);
            put(status,"diagnosticRoute","NORMAL");put(status,"chainCount",0);
            put(lab,"ready",true);put(lab,"active",true);put(lab,"fxCount",0);
            put(lab,"epoch",9);put(lab,"revision",5);
            const std::array<int,3> inputs{3,6,8};
            const std::array<int,4> outputs{1,3,5,7};
            juce::Array<juce::var> ports;
            for(int pin:inputs){auto item=object();put(item,"port",pin);ports.add(item);}
            put(lab,"ports",juce::var(ports));
            put(lab,"mainOutputs",juce::var(juce::Array<juce::var>{5,7}));
            put(lab,"outputPorts",juce::var(juce::Array<juce::var>{1,3,5,7}));
            put(status,"dryRoutingLab",lab);
            juce::var command;
            assert(NativeDryShowRecall::prepare(old,status,command,true).isEmpty());
            armix::session::HardwareBinding binding{"ASIO","Fixture ASIO","Fixture ASIO",
                "148","aa",48000.,64};
            armix::session::MixerSessionDocument migrated;
            const auto resolver=[&](const FxRef& ref,armix::session::StoredInsert& out)->juce::String{
                if(ref.uid!=insert.uid||ref.catalogId!=insert.catalogId)return "wrong vendor";
                out.path=insert.path;out.name=insert.name;return {};
            };
            auto migration=NativeDryShowChannelMigration::prepareChannelDocument(old,command,binding,
                inputs,outputs,old.id,resolver,migrated);
            if(migration.isNotEmpty())std::cerr<<"Legacy Show migration: "<<migration<<std::endl;
            assert(migration.isEmpty());
            assert(migrated.outputs.mainL==2&&migrated.outputs.mainR==3);
            assert(migrated.request.physicalInputs==3&&migrated.request.maxFrames==64);
            assert(migrated.inserts.size()==2&&migrated.inserts[0].channel==migrated.legacyIds.inputs[0]);
            assert(migrated.inserts[1].channel==migrated.legacyIds.aux[0]&&migrated.inserts[1].bypass);
            assert(migrated.inserts[0].instanceId!=migrated.inserts[1].instanceId);
            assert(migrated.resumeMain.has_value()&&!*migrated.resumeMain);
            assert(migrated.masterMono&&migrated.masterGain==static_cast<float>(old.masterGain));
            const auto before=armix::session::Codec::encode(migrated);
            const std::array<int,4> wrongOutputs{0,1,2,3};
            assert(NativeDryShowChannelMigration::prepareChannelDocument(old,command,binding,
                inputs,wrongOutputs,old.id,resolver,migrated).isNotEmpty());
            assert(armix::session::Codec::encode(migrated)==before);
            // A portable legacy Show may arrive before its machine-local
            // VST3 description cache exists. Scan in a real child process.
            armix::vst::DescriptionCache cold(dir.getChildFile("cold-cache"));
            assert(!cold.find(insert.path,insert.uid,insert.name));
            Restore legacyShowBatch;
            juce::String legacyError;
            std::thread legacyIo([&]{legacyError=legacyShowBatch.stage(migrated,{binary},workerExecutable,
                48000.,64,[](const juce::String&){return false;},cold);});
            legacyIo.join();
            if(legacyError.isNotEmpty())std::cerr<<"Legacy Show staging: "<<legacyError<<std::endl;
            assert(legacyError.isEmpty());
            assert(cold.find(insert.path,insert.uid,insert.name));
            assert(!cold.findOrScanOnIo(insert.path,insert.uid,"No such fixture class",1000));
            std::unique_ptr<juce::AudioProcessor> owner,auxOwner;
            assert(legacyShowBatch.take(migrated.inserts[0],binary,owner).isEmpty()&&owner);
            assert(legacyShowBatch.take(migrated.inserts[1],binary,auxOwner).isEmpty()&&auxOwner);
            auto* legacyProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(owner.get());
            auto* auxProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(auxOwner.get());
            assert(legacyProxy&&auxProxy&&legacyProxy->activeSharedForControl()!=auxProxy->activeSharedForControl());
            juce::AudioBuffer<float> legacyPcm(2,64);juce::MidiBuffer legacyMidi;
            for(int block=0;block<4;++block){
                for(int i=0;i<64;++i){legacyPcm.setSample(0,i,.125f);legacyPcm.setSample(1,i,-.125f);}
                legacyProxy->processBlock(legacyPcm,legacyMidi);
                await([&]{return slotState(legacyProxy->activeSharedForControl()->pcm,Box::ready);});
            }
            assert(std::abs(legacyPcm.getSample(0,63)-.25f)<1.e-6f);
            assert(std::abs(legacyPcm.getSample(1,63)+.25f)<1.e-6f);
            std::cout<<"LEGACY_SHOW_CHANNELID_ISOLATED_REAL_DLL_RESTORE_PASS\n";
            {
                using namespace armix::mixer;
                NativeDryRouteCommand decoded;juce::String routeError;
                assert(NativeDryRouteCommand::decode(command,decoded,routeError));
                decoded.channels.stripsAndMaster.strips[0].faderLinear=1.f;
                decoded.channels.stripsAndMaster.strips[0].pan=0.f;
                PreparedRenderGraph plan;RenderError routeFault;
                assert(PreparedRenderGraph::compile(decoded.channels,inputs,decoded.sends,plan,routeFault,decoded.aux));
                LiveChannelFxGraph m4(plan,64,64);
                assert(m4.setMainOutputPair(2,3,4));
                auto lease=std::make_shared<LiveChannelFxGraph::FxInstance>(
                    std::move(auxOwner),insert.catalogId,insert.name,64);
                DynamicNativeSessionPublisher publisher;
                UnifiedLegacyAccepted accepted;
                const std::array<float,stripCount+auxBusCount> monitorGains{};
                using Admission=UnifiedLegacyProductionAdmission;
                Admission::PreparedAppend append{0,1,lease};
                int gates=0;
                const auto commit=[&]{return Admission::compileAndCommit(
                    decoded.channels,inputs,decoded.sends,decoded.aux,monitorGains,
                    m4,false,migrated.outputs,64,32u*1024u*1024u,0,9,9,true,
                    publisher,accepted,{},nullptr,&append,[&]{++gates;return true;});};
                assert(!commit().ok()&&gates==0&&publisher.acceptedRevision()==0);
                append.slot=0;
                assert(commit().ok()&&gates==1&&publisher.acceptedRevision()==1);
                const auto target=accepted.graph.ids.inputs[0];
                const auto* owner=accepted.fxOwners->ownerForControl(target,0);
                assert(owner&&*owner==lease);
                assert(lease->latencySamples>0&&publisher.latencySamples(9,1)==lease->latencySamples);
                const auto* row=accepted.graph.roster.find(target);
                assert(row&&row->insertCatalogIds.size()==1&&row->insertCatalogIds[0]==insert.catalogId.toStdString());
                std::array<float,64> inL{},inR{},spare{},outL{},outR{};
                inL.fill(.125f);inR.fill(-.125f);
                const float* physical[]{inL.data(),inR.data(),spare.data()};
                for(int block=0;block<6;++block){
                    assert(publisher.render(9,physical,3,outL.data(),outR.data(),64,false,
                        [](ChannelId,float*,float*,int) noexcept{}));
                    await([&]{return slotState(auxProxy->activeSharedForControl()->pcm,Box::ready);});
                }
                assert(std::abs(outL[63])>.01f&&std::abs(outL[63]+outR[63])<1.e-5f);
                std::cout<<"M4_ISOLATED_APPEND_CANONICAL_PDC_OWNER_REAL_DLL_PASS\n";
            }
            {
                using namespace armix::mixer;
                NativeDryRouteCommand decoded;juce::String routeError;
                assert(NativeDryRouteCommand::decode(command,decoded,routeError));
                decoded.channels.stripsAndMaster.strips[0].faderLinear=1.f;
                decoded.channels.stripsAndMaster.strips[0].pan=0.f;
                PreparedRenderGraph plan;RenderError routeFault;
                assert(PreparedRenderGraph::compile(decoded.channels,inputs,decoded.sends,plan,routeFault,decoded.aux));
                LiveChannelFxGraph staging(plan,64,64);
                assert(staging.setMainOutputPair(2,3,4));
                Restore routingBatch;
                auto request=insert;request.channel={1};request.slot=0;request.sha256.clear();
                juce::String stageError;
                std::thread io([&]{stageError=routingBatch.stageRoutingDefaults({request},workerExecutable,48000.,64,cold);});
                io.join();assert(stageError.isEmpty());
                std::unique_ptr<juce::AudioPluginInstance> prepared;
                auto wrong=request;wrong.uid++;
                assert(routingBatch.takeRoutingDefault(wrong,prepared).isNotEmpty()&&!prepared);
                assert(routingBatch.takeRoutingDefault(request,prepared).isEmpty()&&prepared);
                auto* proxy=dynamic_cast<RuntimeVst3GraphProcessor*>(prepared.get());assert(proxy);
                std::unique_ptr<juce::AudioPluginInstance> duplicate;
                assert(routingBatch.takeRoutingDefault(request,duplicate).isNotEmpty());
                assert(staging.installAt(0,0,std::move(prepared),insert.name,insert.catalogId));
                DynamicNativeSessionPublisher publisher;
                UnifiedLegacyAccepted accepted;
                const std::array<float,stripCount+auxBusCount> monitorGains{};
                using Admission=UnifiedLegacyProductionAdmission;
                assert(Admission::compileAndCommit(decoded.channels,inputs,decoded.sends,decoded.aux,
                    monitorGains,staging,false,migrated.outputs,64,32u*1024u*1024u,0,9,9,true,
                    publisher,accepted,{},nullptr,nullptr,{},true).ok());
                const auto target=accepted.graph.ids.inputs[0];
                const auto* row=accepted.graph.roster.find(target);
                assert(row&&row->insertCatalogIds.size()==1&&row->insertCatalogIds[0]==insert.catalogId.toStdString());
                assert(publisher.latencySamples(9,1)>0);
                std::array<float,64> inL{},inR{},spare{},outL{},outR{};
                inL.fill(.125f);inR.fill(-.125f);
                const float* physical[]{inL.data(),inR.data(),spare.data()};
                for(int block=0;block<6;++block){
                    assert(publisher.render(9,physical,3,outL.data(),outR.data(),64,false,
                        [](ChannelId,float*,float*,int) noexcept{}));
                    await([&]{return slotState(proxy->activeSharedForControl()->pcm,Box::ready);});
                }
                assert(std::abs(outL[63])>.01f&&std::abs(outL[63]+outR[63])<1.e-5f);
                std::cout<<"ROUTING_APPLY_ISOLATED_DEFAULT_CANONICAL_PDC_REAL_DLL_PASS\n";
            }
        }
        // Exact Show container round-trip with a real VST3 state, a dynamic
        // group, and stable EdgeIds, before staging the actual worker owners.
        using namespace armix::mixer;
        doc.id="11111111-2222-4333-8444-555555555555";
        doc.savedMs=1762520000000LL;doc.acceptedRevision=52;doc.resumeMain=false;
        doc.binding={"ASIO","Fixture ASIO","Fixture ASIO","3","3",48000.,64};
        doc.outputs={2,0,1,-1,-1,false};
        doc.request.physicalInputs=2;doc.request.maxFrames=64;
        doc.request.sources.push_back({{11},0,1,true});
        ChannelStripDefinition input,group,main;
        input.id={11};input.role=ChannelRole::input;input.name="Vocal";
        input.format=ProcessingFormat::stereo;
        input.insertCatalogIds={"fixture.runtime","fixture.runtime"};
        input.sends.push_back({{12},1.f,false,0.f,true,100});
        group.id={12};group.role=ChannelRole::group;group.name="Vocal Group";
        group.format=ProcessingFormat::stereo;
        group.sends.push_back({{15},1.f,false,0.f,true,101});
        main.id={15};main.role=ChannelRole::main;main.name="MAIN";
        main.format=ProcessingFormat::stereo;
        doc.legacyIds.inputs[0]=input.id;doc.legacyIds.main=main.id;
        const std::vector<ChannelStripDefinition> rows{input,group,main};
        assert(doc.roster.restoreExact(doc.acceptedRevision,rows));
        const auto showFolder=dir.getChildFile("Shows").getChildFile("aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee");
        armix::session::NativeMixerSessionStore showStore(showFolder);
        juce::String originalGeneration,versionGeneration,readGeneration;
        const auto showCommitError=showStore.commit(doc,{binary},&originalGeneration);
        if(showCommitError.isNotEmpty())
            std::cerr<<"Canonical Show commit: "<<showCommitError<<" | root="
                     <<showFolder.getFullPathName()<<" | uid="<<insert.uid
                     <<" | JSON="<<armix::session::Codec::encode(doc)<<std::endl;
        assert(showCommitError.isEmpty());
        const auto original=armix::session::Codec::encode(doc);
        auto versionDocument=doc;versionDocument.masterGain=.4f;versionDocument.savedMs+=1000;
        assert(showStore.commit(versionDocument,{binary},&versionGeneration).isEmpty());
        assert(versionGeneration!=originalGeneration);
        armix::session::MixerSessionDocument inspected,restoredDocument;
        std::vector<armix::shows::BinaryState> binaries;
        assert(showStore.inspectGeneration(false,inspected).isEmpty()&&inspected.masterGain==.4f);
        assert(showStore.load(restoredDocument,binaries,&readGeneration).isEmpty());
        assert(readGeneration==versionGeneration&&restoredDocument.masterGain==.4f);
        assert(showStore.recoverPrevious().isNotEmpty()); // valid HEAD wins
        const auto generation=showFolder.getChildFile("MixerSession").getChildFile("versions")
            .getChildFile(versionGeneration);
        const auto blobRoot=generation.getChildFile("blobs");
        const auto marker=generation.getChildFile("blob-layout");
        const bool compact=blobRoot.getFullPathName().getNumBytesAsUTF8()+1u+68u+32u>=260u;
        assert(marker.existsAsFile()==compact);
        if(compact)assert(marker.loadFileAsString().trim()=="ordinal-v1");
        const auto versionBlob=blobRoot.getChildFile(compact?juce::String("0.bin"):binary.sha256+".bin");
        assert(versionBlob.existsAsFile()&&versionBlob.appendText("CORRUPTED"));
        assert(showStore.load(restoredDocument,binaries).isNotEmpty());
        assert(restoredDocument.masterGain==.4f&&binaries.size()==1&&binaries[0].bytes==binary.bytes);
        assert(showFolder.getChildFile("MixerSession").getChildFile("HEAD").replaceWithText("damaged"));
        assert(showStore.recoverPrevious(restoredDocument,binaries).isEmpty());
        assert(armix::session::Codec::encode(restoredDocument)==original);
        assert(binaries.size()==1&&binaries.front().bytes==binary.bytes);
        doc=std::move(restoredDocument); // actual recalled canonical state
        std::cout<<"CANONICAL_CHANNELID_SHOW_GENERATION_RECOVERY_PASS\n";
        Restore batch;
        juce::String error;
        std::thread io([&]{error=batch.stage(doc,binaries,workerExecutable,48000.,64,
            [](const juce::String&){return false;},cache);});
        io.join();assert(error.isEmpty());
        std::unique_ptr<juce::AudioProcessor> restored,restoredClone;
        auto staleInstance=insert;staleInstance.instanceId="g5c-999";
        assert(batch.take(staleInstance,binary,restored).isNotEmpty()&&!restored);
        auto wrong=insert;wrong.slot=1;
        assert(batch.take(wrong,binary,restored).isNotEmpty()&&!restored);
        assert(batch.take(insert,binary,restored).isEmpty()&&restored);
        assert(batch.take(insert,binary,restored).isNotEmpty()); // one-use lease
        assert(batch.take(clone,binary,restoredClone).isEmpty()&&restoredClone);
        auto* cloneProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(restoredClone.get());
        assert(cloneProxy&&cloneProxy->activeSharedForControl()!=
            dynamic_cast<RuntimeVst3GraphProcessor*>(restored.get())->activeSharedForControl());
        {
            auto legacy=doc;legacy.inserts[0].instanceId.clear();legacy.inserts[1].instanceId.clear();
            Restore legacyBatch;
            std::thread legacyIo([&]{error=legacyBatch.stage(legacy,binaries,workerExecutable,48000.,64,
                [](const juce::String&){return false;},cache);});
            legacyIo.join();assert(error.isEmpty());
            std::unique_ptr<juce::AudioProcessor> legacyFirst,legacySecond;
            auto wrongLegacy=legacy.inserts[0];wrongLegacy.instanceId="g5c-999";
            assert(legacyBatch.take(wrongLegacy,binary,legacyFirst).isNotEmpty()&&!legacyFirst);
            assert(legacyBatch.take(legacy.inserts[0],binary,legacyFirst).isEmpty()&&legacyFirst);
            assert(legacyBatch.take(legacy.inserts[1],binary,legacySecond).isEmpty()&&legacySecond);
            assert(legacyBatch.take(legacy.inserts[0],binary,legacyFirst).isNotEmpty());
            auto logical=legacy;logical.logicalOnly=true;logical.inserts.pop_back();
            logical.plannedSlotBypassed.push_back({insert.channel,1});
            auto missing=legacy.inserts[1];missing.sha256.clear();
            auto logicalStates=binaries;
            Restore defaultsBatch;
            std::thread defaultsIo([&]{error=defaultsBatch.stage(logical,logicalStates,workerExecutable,48000.,64,
                [](const juce::String&){return false;},std::vector<armix::session::StoredInsert>{missing},cache);});
            defaultsIo.join();assert(error.isEmpty());
            assert(logical.inserts.size()==2&&logical.inserts[1].bypass&&logical.plannedSlotBypassed.empty());
            assert(logical.inserts[1].instanceId.isEmpty()&&!logical.inserts[1].sha256.isEmpty());
            auto defaultState=std::find_if(logicalStates.begin(),logicalStates.end(),[&](const auto& b){return b.sha256==logical.inserts[1].sha256;});
            assert(defaultState!=logicalStates.end()&&!defaultState->bytes.isEmpty());
            std::unique_ptr<juce::AudioProcessor> defaultOwner;
            assert(defaultsBatch.take(logical.inserts[1],*defaultState,defaultOwner).isEmpty()&&defaultOwner);
            auto* defaultProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(defaultOwner.get());
            assert(defaultProxy&&defaultProxy->getLatencySamples()==128);
            std::cout<<"LEGACY_SLOT_IDENTITY_AND_SAME_WORKER_DEFAULT_STATE_PASS\n";
        }
        Restore bad;
        auto invalid=doc;invalid.inserts[1].instanceId=insert.instanceId;
        assert(bad.stage(invalid,binaries,workerExecutable,48000.,64,
            [](const juce::String&){return false;},cache).isNotEmpty());
        std::unique_ptr<juce::AudioProcessor> absent;
        assert(bad.take(insert,binary,absent).isNotEmpty()&&!absent);
        auto* proxy=dynamic_cast<RuntimeVst3GraphProcessor*>(restored.get());
        assert(proxy&&proxy->getLatencySamples()==128);
        juce::AudioBuffer<float> pcm(2,64);juce::MidiBuffer midi;
        for(int block=0;block<4;++block){
            for(int i=0;i<64;++i){pcm.setSample(0,i,.125f);pcm.setSample(1,i,-.125f);}
            proxy->processBlock(pcm,midi);
            await([&]{return slotState(proxy->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(pcm.getSample(0,63)-.25f)<1.e-6f);
        assert(std::abs(pcm.getSample(1,63)+.25f)<1.e-6f);
        std::cout<<"ISOLATED_SESSION_PREPARED_IDENTITY_AND_RESTORED_PCM_PASS\n";
        {
            // Ordinary running-session checkpoint: a newly inserted vendor
            // owner must survive launch without an explicit Save command.
            // Use fresh receipts from both actual isolated DLLs; change the
            // first gain, retain the second owner's independent state and bypass.
            using Fresh=RuntimeVst3GraphProcessor::FreshState;
            const auto params=proxy->browseParameters();
            const auto gain=std::find_if(params.begin(),params.end(),[](const auto& p){return p.name=="Gain";});
            assert(gain!=params.end());
            const auto baselineWrites=proxy->acceptedParameterWrites();
            (void)proxy->consumeSessionCheckpointChange();
            assert(!proxy->consumeSessionCheckpointChange());
            assert(proxy->queueParameterValue(gain->id,.75f));
            await([&]{proxy->serviceRecovery();return proxy->acceptedParameterWrites()==baselineWrites+1;});
            assert(proxy->consumeSessionCheckpointChange());
            assert(!proxy->consumeSessionCheckpointChange());
            armix::session::SessionCheckpointCadence cadence;
            armix::session::CheckpointStamp stamp;stamp.epoch=1;stamp.graph=2;
            stamp.opaqueFxRevision=1; // notification-driven debounce hint
            assert(!cadence.observe(0,true,true,stamp));
            assert(cadence.observe(2000,true,true,stamp));
            assert(proxy->requestFreshState()==Fresh::pending);
            assert(cloneProxy->requestFreshState()==Fresh::pending);
            cadence.pending(2000);
            assert(!cadence.observe(2249,true,true,stamp));
            assert(cadence.observe(2250,true,true,stamp));
            await([&]{
                proxy->serviceRecovery();cloneProxy->serviceRecovery();
                const auto a=proxy->requestFreshState(),b=cloneProxy->requestFreshState();
                return a==Fresh::ready&&b==Fresh::ready;
            });
            juce::MemoryBlock firstBytes,cloneBytes;
            assert(proxy->captureQualifiedSessionState(firstBytes)&&!firstBytes.isEmpty());
            assert(cloneProxy->captureQualifiedSessionState(cloneBytes)&&!cloneBytes.isEmpty());
            juce::MemoryBlock consumed;
            assert(!proxy->captureQualifiedSessionState(consumed)&&consumed.isEmpty());
            assert(firstBytes!=binary.bytes&&cloneBytes==binary.bytes);
            auto checkpoint=doc;
            checkpoint.inserts[0].sha256=juce::SHA256(firstBytes).toHexString();
            checkpoint.inserts[1].sha256=juce::SHA256(cloneBytes).toHexString();
            checkpoint.inserts[1].bypass=true;
            const auto folder=dir.getChildFile("AutoCheckpoint");
            armix::session::NativeMixerSessionStore checkpoints(folder);
            // Persist the previous zero-FX generation, as a fresh user has.
            auto before=checkpoint;before.inserts.clear();
            auto rows=before.roster.channels();
            for(auto& row:rows)row.insertCatalogIds.clear();
            assert(before.roster.restoreExact(before.acceptedRevision,rows));
            assert(checkpoints.commit(before,{}).isEmpty());
            assert(checkpoints.commit(checkpoint,{{checkpoint.inserts[0].sha256,firstBytes},
                {checkpoint.inserts[1].sha256,cloneBytes}}).isEmpty());
            armix::session::MixerSessionDocument reopened;
            std::vector<armix::shows::BinaryState> savedStates;
            assert(armix::session::NativeMixerSessionStore(folder).load(reopened,savedStates).isEmpty());
            assert(armix::session::Codec::encode(reopened)==armix::session::Codec::encode(checkpoint));
            assert(reopened.inserts.size()==2&&reopened.inserts[1].bypass);
            Restore restart;
            std::thread restartIo([&]{error=restart.stage(reopened,savedStates,workerExecutable,
                48000.,64,[](const juce::String&){return false;},cache);});
            restartIo.join();assert(error.isEmpty());
            const auto state=std::find_if(savedStates.begin(),savedStates.end(),[&](const auto& b){
                return b.sha256==reopened.inserts[0].sha256;});
            assert(state!=savedStates.end());
            std::unique_ptr<juce::AudioProcessor> restarted;
            assert(restart.take(reopened.inserts[0],*state,restarted).isEmpty());
            auto* freshProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(restarted.get());
            assert(freshProxy&&freshProxy->activeSharedForControl()!=proxy->activeSharedForControl());
            for(int block=0;block<4;++block){
                for(int i=0;i<64;++i){pcm.setSample(0,i,.125f);pcm.setSample(1,i,-.125f);}
                freshProxy->processBlock(pcm,midi);
                await([&]{return slotState(freshProxy->activeSharedForControl()->pcm,Box::ready);});
            }
            assert(std::abs(pcm.getSample(0,63)-.375f)<1.e-6f);
            // Restore the original fixture value for subsequent existing tests.
            assert(proxy->queueParameterValue(gain->id,.5f));
            await([&]{proxy->serviceRecovery();return proxy->acceptedParameterWrites()==baselineWrites+2;});
            assert(proxy->consumeSessionCheckpointChange());
            ++stamp.opaqueFxRevision;
            // A subsequent vendor edit dirties the full checkpoint even if
            // graph, roster, routing and output settings remain unchanged.
            assert(!cadence.observe(2500,true,true,stamp));
            assert(cadence.observe(4500,true,true,stamp));
            std::cout<<"AUTOMATIC_FRESH_VENDOR_CHECKPOINT_AND_COLD_DLL_REOPEN_PASS\n";
        }
        {
            Restore changed;
            std::thread changeIo([&]{error=changed.stage(doc,binaries,workerExecutable,44100.,128,
                [](const juce::String&){return false;},cache);});
            changeIo.join();assert(error.isEmpty());
            std::unique_ptr<juce::AudioProcessor> rebound,reboundClone;
            assert(changed.take(insert,binary,rebound).isEmpty()&&rebound);
            assert(changed.take(clone,binary,reboundClone).isEmpty()&&reboundClone);
            auto* next=dynamic_cast<RuntimeVst3GraphProcessor*>(rebound.get());
            assert(next&&next->getSampleRate()==44100.&&next->preparedQuantumMatches(128));
            assert(next->getLatencySamples()==256&&!next->preparedQuantumMatches(64));
            assert(proxy->getSampleRate()==48000.&&proxy->preparedQuantumMatches(64));
            assert(next->activeSharedForControl()!=proxy->activeSharedForControl());
            juce::AudioBuffer<float> newPcm(2,128);
            for(int block=0;block<4;++block){
                for(int i=0;i<128;++i){newPcm.setSample(0,i,.125f);newPcm.setSample(1,i,-.125f);}
                next->processBlock(newPcm,midi);
                await([&]{return slotState(next->activeSharedForControl()->pcm,Box::ready);});
            }
            assert(std::abs(newPcm.getSample(0,127)-.25f)<1.e-6f);
            assert(std::abs(newPcm.getSample(1,127)+.25f)<1.e-6f);
            std::cout<<"RETAINED_FORMAT_REBIND_STATE_AND_NEW_QUANTUM_PCM_PASS\n";
        }
        // Portable rack import must use the same isolated owner path, with
        // distinct workers even when two slots contain the same state blob.
        armix::storage::FxRackFile rack;
        armix::storage::FxState fx;
        fx.catalogId=insert.catalogId;fx.path=insert.path;fx.uid=insert.uid;
        fx.name=insert.name;fx.binary=binary.bytes;
        rack.effects.push_back(fx);rack.effects.push_back(fx);
        Restore rackBatch;
        std::thread rackIo([&]{error=rackBatch.stageRack(rack,insert.channel,
            workerExecutable,48000.,64,[](const juce::String&){return false;},cache);});
        rackIo.join();assert(error.isEmpty());
        std::unique_ptr<juce::AudioProcessor> rackFirst,rackSecond;
        auto rackInsert=insert; rackInsert.instanceId.clear();
        auto wrongRack=rackInsert;wrongRack.bypass=true;
        assert(rackBatch.takeRack(wrongRack,binary,rackFirst).isNotEmpty()&&!rackFirst);
        assert(rackBatch.takeRack(rackInsert,binary,rackFirst).isEmpty()&&rackFirst);
        assert(rackBatch.takeRack(rackInsert,binary,rackSecond).isNotEmpty()&&!rackSecond);
        rackInsert.slot=1;
        assert(rackBatch.takeRack(rackInsert,binary,rackSecond).isEmpty()&&rackSecond);
        auto* firstRack=dynamic_cast<RuntimeVst3GraphProcessor*>(rackFirst.get());
        auto* secondRack=dynamic_cast<RuntimeVst3GraphProcessor*>(rackSecond.get());
        assert(firstRack&&secondRack&&firstRack->activeSharedForControl()!=secondRack->activeSharedForControl());
        for(int block=0;block<4;++block){
            for(int i=0;i<64;++i){pcm.setSample(0,i,.125f);pcm.setSample(1,i,-.125f);}
            firstRack->processBlock(pcm,midi);
            await([&]{return slotState(firstRack->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(pcm.getSample(0,63)-.25f)<1.e-6f);
        assert(std::abs(pcm.getSample(1,63)+.25f)<1.e-6f);
        assert(firstRack->preparedQuantumMatches(64)&&!firstRack->preparedQuantumMatches(128));
        {
            using namespace armix::mixer;
            auto legacyRack=rack;legacyRack.effects[1].binary.reset();
            Restore legacyBatch;
            std::thread io([&]{error=legacyBatch.stageRack(legacyRack,insert.channel,
                workerExecutable,48000.,64,[](const juce::String&){return false;},cache,true);});
            io.join();assert(error.isEmpty());
            auto saved=insert;saved.slot=0;
            std::unique_ptr<juce::AudioProcessor> wet,defaults;
            assert(legacyBatch.takeRack(saved,binary,wet).isEmpty());
            saved.slot=1;saved.sha256=juce::SHA256(legacyRack.effects[1].binary).toHexString();
            armix::shows::BinaryState empty{saved.sha256,{}};
            assert(legacyBatch.takeRack(saved,binary,defaults).isNotEmpty()&&!defaults);
            assert(legacyBatch.takeRack(saved,empty,defaults).isEmpty()&&defaults);
            auto* defaultProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(defaults.get());
            assert(defaultProxy&&defaultProxy->preparedQuantumMatches(64));
            std::vector<DynamicChannelFxLeaseBank::Lease> owners;
            owners.push_back(std::make_shared<LiveChannelFxGraph::FxInstance>(
                std::move(wet),insert.catalogId,insert.name,64));
            owners.push_back(std::make_shared<LiveChannelFxGraph::FxInstance>(
                std::move(defaults),insert.catalogId,insert.name,64));
            DynamicChannelRoster roster=doc.roster;
            const auto* row=roster.find(insert.channel);assert(row);
            std::vector<ChannelEdit> edits;
            for(std::size_t i=row->insertCatalogIds.size();i>0;--i){
                ChannelEdit remove;remove.kind=ChannelEdit::Kind::removeInsertReference;
                remove.id=insert.channel;remove.position=i-1;edits.push_back(remove);
            }
            if(!edits.empty())assert(roster.edit(roster.revision(),edits).ok());
            row=roster.find(insert.channel);
            const auto oldGain=row->faderLinear;const bool oldSolo=row->solo;
            DynamicChannelFxLeaseBank bank,nextBank;
            const std::vector<DynamicChannelFxLeaseBank::Assignment> assignments{
                {insert.channel,row->format,{}}};
            assert(DynamicChannelFxLeaseBank::prepare(9,1,assignments,bank)==DynamicChannelFxLeaseBank::Fault::none);
            DynamicChannelRoster next;
            const LegacyPresetMix invalid{1.f,2.f,true};
            assert(!prepareNativeFxRackReplacement(9,1,roster.revision(),roster,bank,
                insert.channel,owners,false,next,nextBank,&invalid));
            assert(roster.find(insert.channel)->faderLinear==oldGain&&bank.insertCount(insert.channel)==0);
            const LegacyPresetMix mix{.5f,-.25f,true};
            assert(prepareNativeFxRackReplacement(9,1,roster.revision(),roster,bank,
                insert.channel,owners,false,next,nextBank,&mix));
            const auto* accepted=next.find(insert.channel);
            assert(accepted&&accepted->faderLinear==.5f&&accepted->pan==-.25f&&accepted->mute&&accepted->solo==oldSolo);
            assert(nextBank.insertCount(insert.channel)==2&&bank.insertCount(insert.channel)==0);
            const auto* groupBefore=roster.find({12});const auto* groupAfter=next.find({12});
            assert(groupBefore&&groupAfter&&groupBefore->faderLinear==groupAfter->faderLinear);
            auto* wetProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(owners[0]->processor.get());
            assert(wetProxy);
            DynamicNativeSessionPublisher publisher;
            const auto plan=[](DynamicChannelFxLeaseBank&& bank){
                auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
                DynamicNativeSessionPublisher::FxPlan fx;
                fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=owner->epoch();fx.graphRevision=owner->revision();
                fx.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept{
                    (*static_cast<DynamicChannelFxLeaseBank*>(p))(id,l,r,n);
                };
                fx.latency=+[](void* p,ChannelId id) noexcept{
                    return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
                };
                return fx;
            };
            assert(publisher.commit(roster,doc.request,0,9,9,true,plan(std::move(bank))).ok());
            assert(publisher.commit(next,doc.request,1,9,9,true,plan(std::move(nextBank))).ok());
            assert(publisher.acceptedRevision()==2&&publisher.latencySamples(9,2)>0);
            std::array<float,64> inL{},inR{},outL{},outR{};
            inL.fill(.125f);inR.fill(-.125f);const float* physical[]{inL.data(),inR.data()};
            const auto render=[&]{
                assert(publisher.render(9,physical,2,outL.data(),outR.data(),64,false,
                    [](ChannelId,float*,float*,int) noexcept{}));
                await([&]{return slotState(wetProxy->activeSharedForControl()->pcm,Box::ready);});
                await([&]{return slotState(defaultProxy->activeSharedForControl()->pcm,Box::ready);});
            };
            for(int i=0;i<8;++i)render();
            exact(outL,0.f);exact(outR,0.f);
            assert(publisher.setChannelMuteSolo(9,2,insert.channel,false,false));
            for(int i=0;i<12;++i)render();
            assert(std::abs(outL[63])>.01f&&std::abs(outR[63])>.01f);
            std::cout<<"LEGACY_ARMIX_DEFAULT_WORKER_AND_CANONICAL_MIX_TRANSACTION_PASS\n";
            // Controlled actual accepted graph: two isolated JUCE VST3 inserts,
            // same route, same PCM, same device-rate quantum. The test-only
            // wait for worker readiness is outside the measured host interval.
            using Perf=armix::rt::PerformanceObservation;
            using Clock=std::chrono::steady_clock;
            constexpr std::size_t count=256;
            constexpr double budget=64./48000.;
            const auto referenceL=outL,referenceR=outR;
            Perf callback;
            auto pairRun=[&](bool enabled){
                const auto token=enabled?Perf::begin():0;
                if(enabled)assert(token);
                std::array<double,count> timings{};
                double total=0.;unsigned over=0;
                for(std::size_t i=0;i<count;++i){
                    const auto start=Clock::now();
                    {
                        Perf::CallbackScope scope(true,64);
                        assert(publisher.render(9,physical,2,outL.data(),outR.data(),64,false,
                            [](ChannelId,float*,float*,int) noexcept{}));
                        if(token){
                            const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
                            callback.observe(token,static_cast<std::uint64_t>(ns),static_cast<std::uint64_t>(budget*1e9),64);
                        }
                        scope.complete();
                    }
                    const auto elapsed=std::chrono::duration<double>(Clock::now()-start).count();
                    timings[i]=100.*elapsed/budget;total+=elapsed;if(elapsed>budget)++over;
                    assert(outL==referenceL&&outR==referenceR);
                    await([&]{return slotState(wetProxy->activeSharedForControl()->pcm,Box::ready);});
                    await([&]{return slotState(defaultProxy->activeSharedForControl()->pcm,Box::ready);});
                }
                if(token){
                    Perf::stop(token);
                    const auto c=callback.snapshot(token),w=wetProxy->workerPerformance(token),d=defaultProxy->workerPerformance(token);
                    assert(c.coherent&&c.calls==count&&c.frames==count*64&&!Perf::incomplete(token));
                    // First ready receipt predates the epoch; last submission
                    // completes in the worker but is not yet a host receipt.
                    assert(w.coherent&&d.coherent&&w.calls==count-1&&d.calls==count-1);
                    assert(w.frames==(count-1)*64&&d.frames==(count-1)*64);
                    std::printf("PERF_REAL_VST3_WORKER_RECEIPT_PASS calls=%llu/%llu avg_us=%.4f/%.4f\n",
                        static_cast<unsigned long long>(w.calls),static_cast<unsigned long long>(d.calls),
                        w.totalNs/(1000.*w.calls),d.totalNs/(1000.*d.calls));
                }
                std::sort(timings.begin(),timings.end());
                std::printf("PERF_ACCEPTED_GRAPH_48K64 %s avg_budget_pct=%.6f p99_budget_pct=%.6f peak_budget_pct=%.6f over=%u calls=%zu\n",
                    enabled?"ON":"OFF",100.*total/(budget*count),timings[253],timings.back(),over,count);
            };
            pairRun(false);pairRun(true);pairRun(true);pairRun(false);
        }
        // A retained detached worker can capture current state with zero
        // additional audio callbacks; use it to prepare a different quantum.
        using Fresh=RuntimeVst3GraphProcessor::FreshState;
        await([&]{return firstRack->prepareDetachedStateCapture()==Fresh::ready;});
        juce::MemoryBlock detached;
        firstRack->getStateInformation(detached);
        assert(!detached.isEmpty());
        armix::shows::BinaryState changed{juce::SHA256(detached).toHexString(),detached};
        auto changedDoc=doc;
        changedDoc.inserts.resize(1);changedDoc.inserts[0].sha256=changed.sha256;
        Restore changedBatch;
        const std::vector<armix::shows::BinaryState> changedStates{changed};
        std::thread changedIo([&]{error=changedBatch.stage(changedDoc,changedStates,workerExecutable,
            44100.,128,[](const juce::String&){return false;},cache);});
        changedIo.join();assert(error.isEmpty());
        std::unique_ptr<juce::AudioProcessor> changedOwner;
        assert(changedBatch.take(changedDoc.inserts[0],changed,changedOwner).isEmpty());
        auto* changedProxy=dynamic_cast<RuntimeVst3GraphProcessor*>(changedOwner.get());
        assert(changedProxy&&changedProxy->preparedQuantumMatches(128)&&
            changedProxy->getSampleRate()==44100.&&changedProxy->getLatencySamples()==256);
        juce::AudioBuffer<float> changedPcm(2,128);
        for(int block=0;block<4;++block){
            for(int i=0;i<128;++i){changedPcm.setSample(0,i,.125f);changedPcm.setSample(1,i,-.125f);}
            changedProxy->processBlock(changedPcm,midi);
            await([&]{return slotState(changedProxy->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(changedPcm.getSample(0,127)-.25f)<1.e-6f);
        assert(std::abs(changedPcm.getSample(1,127)+.25f)<1.e-6f);
        std::cout<<"ISOLATED_RACK_RESTORE_PCM_PASS\n";
        std::cout<<"ISOLATED_DETACHED_CAPTURE_CHANGED_FORMAT_PCM_PASS\n";
        // 16-frame verified device: graph capacity remains >=32 while
        // isolated transport and PDC must use the exact physical period.
        Restore smallBatch;
        std::thread smallIo([&]{error=smallBatch.stage(changedDoc,changedStates,workerExecutable,
            48000.,16,[](const juce::String&){return false;},cache);});
        smallIo.join();assert(error.isEmpty());
        std::unique_ptr<juce::AudioProcessor> smallOwner;
        assert(smallBatch.take(changedDoc.inserts[0],changed,smallOwner).isEmpty());
        auto* smallQuantumProcessor=dynamic_cast<RuntimeVst3GraphProcessor*>(smallOwner.get());
        assert(smallQuantumProcessor&&smallQuantumProcessor->preparedQuantumMatches(16)&&!smallQuantumProcessor->preparedQuantumMatches(32));
        assert(smallQuantumProcessor->getLatencySamples()==32&&smallQuantumProcessor->getSampleRate()==48000.);
        juce::AudioBuffer<float> smallPcm(2,16);
        for(int block=0;block<10;++block){
            for(int i=0;i<16;++i){smallPcm.setSample(0,i,.125f);smallPcm.setSample(1,i,-.125f);}
            smallQuantumProcessor->processBlock(smallPcm,midi);
            await([&]{return slotState(smallQuantumProcessor->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(smallPcm.getSample(0,15)-.25f)<1.e-6f);
        assert(std::abs(smallPcm.getSample(1,15)+.25f)<1.e-6f);
        std::cout<<"ISOLATED_EXACT_16_FRAME_RESTORE_PCM_PASS\n";
        // The admitted variable callback path must keep the same worker
        // and constant PDC through sub-blocks and quantum straddles.
        const auto* unchangedWorker=smallQuantumProcessor->activeSharedForControl();
        const std::array<int,7> periods{5,11,7,9,3,16,13};
        int phase=0;
        for(int cycle=0;cycle<6;++cycle)for(const auto frames:periods){
            juce::AudioBuffer<float> part(2,frames);
            for(int i=0;i<frames;++i){part.setSample(0,i,.125f);part.setSample(1,i,-.125f);}
            smallQuantumProcessor->processBlock(part,midi);
            if(phase+frames>=16)
                await([&]{return slotState(smallQuantumProcessor->activeSharedForControl()->pcm,Box::ready);});
            phase=(phase+frames)%16;
            assert(smallQuantumProcessor->fault()==Host::Fault::none);
            assert(smallQuantumProcessor->activeSharedForControl()==unchangedWorker);
            for(int i=0;i<frames;++i){
                assert(std::abs(part.getSample(0,i)-.25f)<1.e-6f);
                assert(std::abs(part.getSample(1,i)+.25f)<1.e-6f);
            }
        }
        assert(smallQuantumProcessor->getLatencySamples()==32);
        // An actual oversized callback still revokes queued old wet PCM.
        juce::AudioBuffer<float> oversizedPcm(2,17);
        oversizedPcm.clear();smallQuantumProcessor->processBlock(oversizedPcm,midi);
        assert(smallQuantumProcessor->fault()==Host::Fault::interruptedQuantum&&!smallQuantumProcessor->needsReprepare());
        assert(oversizedPcm.getMagnitude(0,17)==0.f);
        for(int i=0;i<10;++i){
            smallQuantumProcessor->serviceRecovery();
            assert(!smallQuantumProcessor->replacementOfferedForControl());
        }
        // Matching period returns; same existing owner replaces the worker
        // generation with the last verified state and original PDC.
        smallPcm.clear();smallQuantumProcessor->processBlock(smallPcm,midi);
        await([&]{smallQuantumProcessor->serviceRecovery();return smallQuantumProcessor->replacementOfferedForControl();},20s);
        smallPcm.clear();smallQuantumProcessor->processBlock(smallPcm,midi);
        smallQuantumProcessor->serviceRecovery();
        await([&]{return slotState(smallQuantumProcessor->activeSharedForControl()->pcm,Box::ready);});
        for(int block=0;block<10;++block){
            for(int i=0;i<16;++i){smallPcm.setSample(0,i,.125f);smallPcm.setSample(1,i,-.125f);}
            smallQuantumProcessor->processBlock(smallPcm,midi);
            await([&]{return slotState(smallQuantumProcessor->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(smallQuantumProcessor->fault()==Host::Fault::none&&smallQuantumProcessor->getLatencySamples()==32);
        assert(std::abs(smallPcm.getSample(0,15)-.25f)<1.e-6f);
        assert(std::abs(smallPcm.getSample(1,15)+.25f)<1.e-6f);
        std::cout<<"ISOLATED_VARIABLE_QUANTUM_AND_OVERSIZE_RECOVERY_PASS\n";
    }
    // Exercise the SAME ChannelId lease bank and FxInstance::render used
    // by the production mixer, not a second fixture renderer.
    {
        using Bank=armix::mixer::DynamicChannelFxLeaseBank;
        using armix::mixer::ChannelId;
        auto process=std::make_unique<RuntimeVst3Process>();
        assert(process->start(workerExecutable,desc,48000.,64,captured));
        await([&]{return process->serviceStartup();},15s);
        auto proxy=RuntimeVst3GraphProcessor::create(workerExecutable,desc,48000.,64,
                                                      captured,std::move(process),Host::Fallback::silence,RuntimeVst3GraphProcessor::QuantumMode::fixed);
        assert(proxy&&proxy->getLatencySamples()==64);
        proxy->prepareSerialFaultFallback();
        auto* controlOwner=proxy.get();
        auto lease=std::make_shared<Bank::FxGraph::FxInstance>(
            std::move(proxy),"fixture.runtime","Runtime fixture",64);
        using namespace armix::mixer;
        DynamicChannelRoster roster;
        ChannelEdit source;source.kind=ChannelEdit::Kind::add;source.role=ChannelRole::input;
        source.format=ProcessingFormat::stereo;source.connectMainOnCreate=true;
        source.position=0;source.text="Worker";
        auto dry=source;dry.position=1;dry.text="Healthy";
        auto main=source;main.position=2;main.text="MAIN";main.role=ChannelRole::main;main.connectMainOnCreate=false;
        const std::array create{source,dry,main};
        const auto made=roster.edit(0,create);assert(made.ok());
        auto bankOwner=std::make_shared<Bank>();auto& bank=*bankOwner;
        Bank::Assignment affected;affected.id=made.createdIds[0];affected.inserts.push_back(lease);
        Bank::Assignment healthy;healthy.id=made.createdIds[1];
        ChannelEdit insert;insert.kind=ChannelEdit::Kind::addInsertReference;
        insert.id=affected.id;insert.text="fixture.runtime";
        assert(roster.edit(roster.revision(),std::span<const ChannelEdit>(&insert,1)).ok());
        const std::array assignments{affected,healthy};
        assert(Bank::prepare(1,1,assignments,bank)==Bank::Fault::none);
        assert(bank.latencySamples(affected.id)==64&&bank.latencySamples(healthy.id)==0);
        const auto tick=[&](float input){
            l.fill(input);r.fill(-input);
            bank(affected.id,l.data(),r.data(),64);
            std::array<float,64> healthyL{},healthyR{};
            healthyL.fill(.25f);healthyR.fill(-.5f);
            bank(healthy.id,healthyL.data(),healthyR.data(),64);
            exact(healthyL,.25f);exact(healthyR,-.5f);
            for(std::size_t i=0;i<l.size();++i)
                assert(std::isfinite(l[i])&&std::isfinite(r[i]));
        };
        const auto ready=[&]{
            await([&]{return slotState(controlOwner->activeSharedForControl()->pcm,Box::ready);});
        };
        tick(.125f);ready();
        tick(.125f);ready();
        tick(.125f);ready();
        // A real slow DSP call must NOT destroy the healthy vendor GUI.
        using EditorResult=RuntimeVst3GraphProcessor::EditorResult;
        const auto* sameWorker=controlOwner->activeSharedForControl();
        assert(controlOwner->beginEditorOpen());
        await([&]{controlOwner->serviceRecovery();return controlOwner->pollEditorOpen()==EditorResult::accepted;});
        tick(.8125f);
        await([&]{return slotState(sameWorker->pcm,Box::processing);});
        tick(.125f);tick(.125f);
        assert(controlOwner->fault()==Host::Fault::missedDeadline);
        await([&]{controlOwner->serviceRecovery();return sameWorker->pcm.resyncPhase()==Box::parked;});
        tick(.125f);ready();
        for(int i=0;i<8;++i){controlOwner->serviceRecovery();tick(.125f);ready();}
        assert(controlOwner->fault()==Host::Fault::none&&controlOwner->activeSharedForControl()==sameWorker);
        assert(sameWorker->editorOpen.load()&&!controlOwner->pendingSharedForControl());
        exact(l,.25f);exact(r,-.25f);
        controlOwner->requestEditorClose();
        await([&]{controlOwner->serviceRecovery();return !sameWorker->editorOpen.load();});
        std::cout<<"SAME_INSTANCE_TRANSPORT_RESYNC_PRESERVES_EDITOR_AND_HEALTHY_CHANNEL_PASS\n";
        // One real vendor GUI open stalls longer than the 15s command
        // budget. Its late success must be closed after NACK, while the
        // same worker keeps returning wet PCM and the other strip is exact.
        tick(.78125f);ready(); // arm the next editor call only
        for(int i=0;i<4;++i){tick(.125f);ready();}
        assert(controlOwner->beginEditorOpen());
        await([&]{
            controlOwner->serviceRecovery();
            tick(.125f);ready();
            exact(l,.25f);exact(r,-.25f);
            assert(controlOwner->activeSharedForControl()==sameWorker&&
                   controlOwner->fault()==Host::Fault::none&&!controlOwner->pendingSharedForControl());
            const auto result=controlOwner->pollEditorOpen();
            if(result==EditorResult::pending)return false;
            assert(result==EditorResult::rejected&&controlOwner->editorFaultedForControl());
            return true;
        },20s);
        assert(!controlOwner->beginEditorOpen()); // cannot coalesce onto the rejected request
        // Observe the vendor's late success before giving CONTROL the
        // opportunity to clean it up; this is not a synthetic shared write.
        await([&]{
            tick(.125f);ready();exact(l,.25f);exact(r,-.25f);
            return sameWorker->editorOpen.load(std::memory_order_acquire)!=0;
        });
        await([&]{
            controlOwner->serviceRecovery();
            tick(.125f);ready();exact(l,.25f);exact(r,-.25f);
            return sameWorker->editorOpen.load(std::memory_order_acquire)==0&&
                   !controlOwner->editorFaultedForControl();
        });
        assert(controlOwner->activeSharedForControl()==sameWorker&&
               controlOwner->fault()==Host::Fault::none&&!controlOwner->pendingSharedForControl());
        std::cout<<"LATE_VENDOR_EDITOR_NACK_CLEANUP_KEEPS_WET_AND_HEALTHY_CHANNEL_PASS\n";
        // Independently paced PCM: no READY wait in this callback loop.
        // Windows CI scheduler is not an ASIO device; report the actual
        // coverage and require that GUI and healthy channel survive jitter.
        {
            std::atomic<unsigned> callbacks{0},wetCallbacks{0};
            std::jthread audio([&](std::stop_token stop){
                using Clock=std::chrono::steady_clock;
                const auto period=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(64./48000.));
                auto next=Clock::now();
                std::array<float,64> al{},ar{},hl{},hr{};
                while(!stop.stop_requested()){
                    al.fill(.125f);ar.fill(-.125f);hl.fill(.25f);hr.fill(-.5f);
                    bank(affected.id,al.data(),ar.data(),64);
                    bank(healthy.id,hl.data(),hr.data(),64);
                    exact(hl,.25f);exact(hr,-.5f);
                    for(std::size_t i=0;i<al.size();++i)assert(std::isfinite(al[i])&&std::isfinite(ar[i]));
                    if(al.back()==.25f&&ar.back()==-.25f)wetCallbacks.fetch_add(1,std::memory_order_relaxed);
                    callbacks.fetch_add(1,std::memory_order_release);
                    next+=period;
                    // Never manufacture a burst of callbacks to catch up a
                    // scheduler delay. Actual elapsed cadence is independent.
                    const auto now=Clock::now();if(next<now)next=now+period;
                    std::this_thread::sleep_until(next);
                }
            });
            assert(controlOwner->beginEditorOpen());
            await([&]{controlOwner->serviceRecovery();return controlOwner->pollEditorOpen()==EditorResult::accepted;});
            assert(sameWorker->editorOpen.load());
            await([&]{controlOwner->serviceRecovery();return callbacks.load(std::memory_order_acquire)>=256;},10s);
            controlOwner->requestEditorClose();
            await([&]{controlOwner->serviceRecovery();return !sameWorker->editorOpen.load();});
            audio.request_stop();audio.join();
            assert(controlOwner->activeSharedForControl()==sameWorker&&wetCallbacks.load()>0);
            std::cout<<"INDEPENDENT_PACED_VST3_EDITOR_PASS callbacks="<<callbacks.load()<<" wet="<<wetCallbacks.load()<<"\n";
            // Settle the last real mailbox input before subsequent exact
            // fixture assertions. No production cadence guarantee is inferred.
            for(int i=0;i<8;++i){
                controlOwner->serviceRecovery();
                await([&]{const auto& box=sameWorker->pcm;
                    return controlOwner->fault()==Host::Fault::missedDeadline?box.resyncPhase()==Box::parked:slotState(box,Box::ready);});
                tick(.125f);
            }
            ready();
        }
        // A detached caller holds both render permits and receives actual
        // fresh state from the SAME worker without any synthetic callback.
        tick(.8125f);
        await([&]{return slotState(sameWorker->pcm,Box::processing);});
        tick(.125f);tick(.125f);
        assert(controlOwner->fault()==Host::Fault::missedDeadline);
        juce::MemoryBlock detachedResync;
        using DetachedFresh=RuntimeVst3GraphProcessor::FreshState;
        await([&]{const auto result=controlOwner->captureDetachedState(detachedResync);
            assert(result!=DetachedFresh::rejected);return result==DetachedFresh::ready;},10s);
        assert(!detachedResync.isEmpty()&&controlOwner->fault()==Host::Fault::none&&controlOwner->activeSharedForControl()==sameWorker);
        for(int i=0;i<8;++i){tick(.125f);ready();}
        std::cout<<"DETACHED_SAME_INSTANCE_RESYNC_FRESH_STATE_PASS\n";
        tick(.9375f); // actual vendor hard-hang input
        exact(l,.25f);exact(r,-.25f);
        await([&]{return slotState(controlOwner->activeSharedForControl()->pcm,Box::processing);});
        tick(.125f);
        assert(controlOwner->fault()==Host::Fault::none&&!lease->processFaulted());
        assert(std::abs(l.front()-.25f)<.02f);
        tick(.125f);
        assert(controlOwner->fault()==Host::Fault::missedDeadline&&!lease->processFaulted()); // bounded transition, no step to .9375
        for(int i=0;i<10000;++i)tick(.125f);
        exact(l,.125f);exact(r,-.125f);
        // State save must reject, not accidentally serialize stale checkpoint.
        juce::MemoryBlock invalidState;
        assert(!lease->tryCaptureState(invalidState)&&invalidState.isEmpty());
        await([&]{controlOwner->serviceRecovery();return controlOwner->replacementOfferedForControl();},20s);
        tick(.125f); // AUDIO accepts fresh mapping
        controlOwner->serviceRecovery(); // retire old process/mapping after receipt
        ready();
        tick(.125f);ready();
        tick(.125f);ready();
        tick(.125f);ready();
        exact(l,.25f);exact(r,-.25f);
        assert(controlOwner->fault()==Host::Fault::none&&bank.latencySamples(affected.id)==64);
        assert(bank.ownerForControl(affected.id,0)->get()==lease.get());
        // Explicit fresh receipt through the actual FxInstance state capture.
        using Fresh=RuntimeVst3GraphProcessor::FreshState;
        assert(!lease->tryCaptureState(invalidState)); // no implicit stale snapshot
        assert(controlOwner->requestFreshState()==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->requestFreshState()==Fresh::ready;});
        juce::MemoryBlock fresh;
        assert(lease->tryCaptureState(fresh)&&fresh==captured);
        assert(!lease->tryCaptureState(invalidState)); // receipt is consumed
        assert(controlOwner->requestFreshState()==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->requestFreshState()==Fresh::ready;});
        // Fresh receipt cannot survive a genuine later worker parameter
        // revision (simulate its listener's lock-free notification).
        auto* shared=const_cast<RuntimeVst3Shared*>(controlOwner->activeSharedForControl());
        shared->parameterRevision.fetch_add(1,std::memory_order_release);
        assert(!lease->tryCaptureState(invalidState));
        assert(controlOwner->requestFreshState()==Fresh::pending);
        // Editor click while actual state capture owns the mailbox must
        // queue, not return unavailable. No duplicate vendor instance.
        assert(controlOwner->beginEditorOpen());
        assert(!lease->tryCaptureState(invalidState)); // editor invalidates receipt
        using Editor=RuntimeVst3GraphProcessor::EditorResult;
        await([&]{controlOwner->serviceRecovery();return controlOwner->pollEditorOpen()==Editor::accepted;});
        assert(controlOwner->activeSharedForControl()->editorOpen.load());
        assert(controlOwner->requestFreshState()==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->requestFreshState()==Fresh::ready;});
        juce::MemoryBlock copiedWithEditorOpen;
        controlOwner->getStateInformation(copiedWithEditorOpen); // no FxInstance processing permit
        assert(copiedWithEditorOpen==captured&&controlOwner->activeSharedForControl()->editorOpen.load());
        assert(!controlOwner->stateSnapshotQuiescent()); // single-use receipt
        tick(.125f);ready();
        assert(controlOwner->fault()==Host::Fault::none);
        controlOwner->requestEditorClose();
        assert(controlOwner->requestFreshState()==Fresh::pending);
        // Normal quit uses the healthy existing worker only, with no
        // callback-timeline replacement and no nested host message loop.
        await([&]{return controlOwner->serviceShutdownStateCapture()==Fresh::ready;});
        assert(!controlOwner->activeSharedForControl()->editorOpen.load());
        juce::MemoryBlock quitState;
        assert(controlOwner->captureQualifiedSessionState(quitState)&&quitState==captured);
        std::cout<<"SHUTDOWN_EDITOR_CLOSE_DRAIN_FRESH_STATE_PASS\n";
        std::cout<<"FRESH_STATE_RECEIPT_SINGLE_USE_EDITOR_FENCE_PASS\n";
        std::cout<<"OPEN_EDITOR_FRESH_STATE_CONTINUITY_PASS\n";
        // Project Save is a coherent point-in-time receipt, not a perpetual
        // lock on the current vendor revision. The actual worker completed
        // getStateInformation before this later listener notification.
        juce::MemoryBlock projectState;
        assert(controlOwner->captureProjectSnapshot(101,projectState)==Fresh::pending);
        await([&]{return shared->controlStatus.load(std::memory_order_acquire)==RuntimeVst3Shared::controlDone;});
        shared->parameterRevision.fetch_add(1,std::memory_order_release);
        controlOwner->serviceRecovery();
        assert(controlOwner->captureProjectSnapshot(101,projectState)==Fresh::ready&&projectState==captured);
        assert(controlOwner->captureProjectSnapshot(102,projectState)==Fresh::pending);
        // A canceled job's late receipt cannot be used by a new ticket.
        assert(controlOwner->captureProjectSnapshot(103,projectState)==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->captureProjectSnapshot(103,projectState)==Fresh::ready;});
        assert(projectState==captured);
        std::cout<<"PROJECT_SNAPSHOT_LATER_EDIT_AND_TICKET_FENCE_PASS\n";
        {
            const auto params=controlOwner->browseParameters();
            const auto find=[&](const juce::String& name){
                const auto it=std::find_if(params.begin(),params.end(),[&](const auto& p){return p.name==name;});
                assert(it!=params.end());return it->index;
            };
            RuntimeOrbitRequest request;request.slot=0;request.shape=3;request.action=RuntimeOrbitRequest::start;
            request.azimuth=find("Azimuth");request.distance=find("Distance");request.elevation=find("Elevation");
            request.metres=true;request.nearValue=1.;request.farValue=3.;request.seconds=2.;
            assert(controlOwner->beginOrbit(request));
            juce::var state;
            using Orbit=RuntimeVst3GraphProcessor::OrbitResult;
            Orbit result=Orbit::pending;
            await([&]{controlOwner->serviceRecovery();result=controlOwner->pollOrbit(state);return result!=Orbit::pending;});
            assert(result==Orbit::accepted&&state.getProperty("error",{}).toString().isEmpty()&&controlOwner->orbitActive());
            assert(controlOwner->requestFreshState()==Fresh::pending);
            await([&]{controlOwner->serviceRecovery();return controlOwner->requestFreshState()==Fresh::ready;});
            assert(controlOwner->activeSharedForControl()->orbitHeld.load());
            juce::MemoryBlock saved;
            controlOwner->getStateInformation(saved);
            assert(!saved.isEmpty());
            await([&]{controlOwner->serviceRecovery();return !controlOwner->activeSharedForControl()->orbitHeld.load();});
            assert(controlOwner->orbitActive());
            controlOwner->requestOrbitStop();
            await([&]{controlOwner->serviceRecovery();return !controlOwner->orbitBusyOrActive();});
            assert(!controlOwner->orbitActive());
            std::cout<<"ISOLATED_ORBIT_VENDOR_TEXT_GESTURES_FRESH_SAVE_STOP_PASS\n";
        }
        // Real vendor stable ID, not a fabricated host-side array index.
        const auto params=controlOwner->browseParameters();
        const auto gain=std::find_if(params.begin(),params.end(),[](const auto& p){return p.name=="Gain";});
        assert(gain!=params.end()&&gain->id.isNotEmpty()&&gain->index==static_cast<int>(index));
        assert(!controlOwner->queueParameterOperation("wrong-id","SET_FX_PARAM_UP"));
        assert(!controlOwner->queueParameterOperation(gain->id,"SET_FX_PARAM_TOGGLE"));
        // Absolute automation is bounded by the same per-ID queue as
        // relative hotkeys; real worker readback and PCM are authoritative.
        const auto beforeAbsolute=controlOwner->acceptedParameterWrites();
        const auto touchedBefore=controlOwner->lastTouchedParameter();
        assert(!controlOwner->queueParameterValue("wrong-id",.625f));
        assert(!controlOwner->queueParameterValue(gain->id,-.1f));
        assert(!controlOwner->queueParameterValue(gain->id,1.1f));
        assert(!controlOwner->queueParameterValue(gain->id,std::numeric_limits<float>::quiet_NaN()));
        assert(controlOwner->queueParameterValue(gain->id,.55f));
        assert(controlOwner->queueParameterValue(gain->id,.60f));
        assert(controlOwner->queueParameterValue(gain->id,.625f));
        assert(controlOwner->requestFreshState()==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==beforeAbsolute+1;});
        const auto absoluteRead=controlOwner->browseParameters();
        const auto absoluteGain=std::find_if(absoluteRead.begin(),absoluteRead.end(),
            [&](const auto& p){return p.id==gain->id;});
        assert(absoluteGain!=absoluteRead.end()&&std::abs(absoluteGain->normalized-.625f)<1.e-5f);
        tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();
        exact(l,.3125f);exact(r,-.3125f);
        assert(controlOwner->lastTouchedParameter()==touchedBefore);
        assert(controlOwner->queueParameterValue(gain->id,.5f));
        await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==beforeAbsolute+2;});
        tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();
        exact(l,.25f);exact(r,-.25f);
        assert(controlOwner->lastTouchedParameter()==touchedBefore);
        std::cout<<"ISOLATED_ABSOLUTE_AUTOMATION_COALESCED_REAL_PCM_PASS\n";
        // Actual isolated child receipt (not a fake MIDI port). Pending
        // intent cannot masquerade as accepted readback or survive fencing.
        {
            auto fence=std::make_shared<std::atomic<uint64_t>>(1);
            const auto before=controlOwner->midiParameterReadback(gain->id,false);
            assert(before&&std::abs(before->value-.5f)<1.e-5f&&!before->pendingTicket);
            const auto count=controlOwner->acceptedParameterWrites();
            assert(controlOwner->rejectedParameterWrites()==0);
            assert(!controlOwner->queueMidiParameterValue(gain->id,true,.625f,fence,1));
            assert(controlOwner->queueMidiParameterValue(gain->id,false,.55f,fence,1));
            assert(controlOwner->queueMidiParameterValue(gain->id,false,.625f,fence,1));
            const auto queued=controlOwner->midiParameterReadback(gain->id,false);
            assert(queued&&queued->pendingTicket&&std::abs(queued->value-.5f)<1.e-5f&&std::abs(queued->pendingValue-.625f)<1.e-5f);
            await([&]{controlOwner->serviceRecovery();const auto state=controlOwner->midiParameterReadback(gain->id,false);
                return state&&!state->pendingTicket&&state->settledTicket==queued->pendingTicket&&state->settledOk;});
            assert(controlOwner->acceptedParameterWrites()==count+1);
            const auto accepted=controlOwner->midiParameterReadback(gain->id,false);
            assert(accepted&&std::abs(accepted->value-.625f)<1.e-5f&&std::abs(accepted->settledValue-.625f)<1.e-5f);
            tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();exact(l,.3125f);exact(r,-.3125f);
            assert(controlOwner->queueMidiParameterValue(gain->id,false,.9f,fence,1));
            const auto cancelled=controlOwner->midiParameterReadback(gain->id,false);
            assert(cancelled&&cancelled->pendingTicket);fence->fetch_add(1);
            await([&]{controlOwner->serviceRecovery();const auto state=controlOwner->midiParameterReadback(gain->id,false);
                return state&&!state->pendingTicket&&state->settledTicket==cancelled->pendingTicket&&!state->settledOk;});
            assert(controlOwner->acceptedParameterWrites()==count+1);
            assert(controlOwner->queueMidiParameterValue(gain->id,false,.5f,fence,2));
            await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==count+2;});
            tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();exact(l,.25f);exact(r,-.25f);
            assert(controlOwner->lastTouchedParameter()==touchedBefore);
            // A hotkey must not compose against a fenced MIDI intent.
            assert(controlOwner->queueMidiParameterValue(gain->id,false,.9f,fence,2));
            fence->fetch_add(1);
            assert(controlOwner->queueParameterOperation(gain->id,"SET_FX_PARAM_UP"));
            await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==count+3;});
            assert(std::abs(controlOwner->midiParameterReadback(gain->id,false)->value-.55f)<1.e-5f);
            assert(controlOwner->queueParameterValue(gain->id,.5f));
            await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==count+4;});
            std::cout<<"MIDI_ISOLATED_PARAMETER_RECEIPT_FENCE_REAL_PCM_PASS\n";
        }
        const auto baseWrites=controlOwner->acceptedParameterWrites();
        for(int i=0;i<5;++i)assert(controlOwner->queueParameterOperation(gain->id,"SET_FX_PARAM_UP"));
        assert(controlOwner->requestFreshState()==Fresh::pending);
        await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()>baseWrites;});
        assert(controlOwner->acceptedParameterWrites()==baseWrites+1); // coalesced five presses
        const auto read=controlOwner->browseParameters();
        const auto gainRead=std::find_if(read.begin(),read.end(),[&](const auto& p){return p.id==gain->id;});
        assert(gainRead!=read.end()&&std::abs(gainRead->normalized-.75f)<1.e-5f);
        tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();
        exact(l,.375f);exact(r,-.375f);
        // Reject one real automatic checkpoint receipt at the transport
        // boundary, after the worker has finished writing it. The next
        // capture must be automatic (no explicit Save) and recover the
        // edited gain rather than the earlier accepted checkpoint.
        const auto editSequence=shared->controlSequence;
        await([&]{
            controlOwner->serviceRecovery();
            return shared->controlSequence>editSequence&&
                shared->controlKind==RuntimeVst3Shared::captureState;
        });
        await([&]{return shared->controlStatus.load(std::memory_order_acquire)==RuntimeVst3Shared::controlDone;});
        const auto rejectedSequence=shared->controlSequence;
        shared->controlStatus.store(RuntimeVst3Shared::controlRejected,std::memory_order_release);
        controlOwner->serviceRecovery();
        await([&]{
            controlOwner->serviceRecovery();
            return shared->controlSequence>rejectedSequence&&
                shared->controlKind==RuntimeVst3Shared::captureState;
        });
        await([&]{return shared->controlStatus.load(std::memory_order_acquire)==RuntimeVst3Shared::controlDone;});
        controlOwner->serviceRecovery();
        tick(.9375f);
        await([&]{return slotState(controlOwner->activeSharedForControl()->pcm,Box::processing);});
        tick(.125f);
        assert(controlOwner->fault()==Host::Fault::none);
        tick(.125f);
        assert(controlOwner->fault()==Host::Fault::missedDeadline);
        await([&]{controlOwner->serviceRecovery();return controlOwner->replacementOfferedForControl();},20s);
        tick(.125f);controlOwner->serviceRecovery();ready();
        for(int i=0;i<8;++i){tick(.125f);ready();}
        exact(l,.375f);exact(r,-.375f);
        assert(controlOwner->fault()==Host::Fault::none&&bank.latencySamples(affected.id)==64);
        std::cout<<"ISOLATED_REJECTED_CHECKPOINT_RETRY_AND_EDITED_STATE_RECOVERY_PASS\n";
        await([&]{controlOwner->serviceRecovery();return controlOwner->requestFreshState()==Fresh::ready;});
        juce::MemoryBlock edited;
        assert(lease->tryCaptureState(edited)&&edited!=captured);
        for(int i=0;i<5;++i)assert(controlOwner->queueParameterOperation(gain->id,"SET_FX_PARAM_DOWN"));
        await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==baseWrites+2;});
        tick(.125f);ready();tick(.125f);ready();tick(.125f);ready();
        exact(l,.25f);exact(r,-.25f);
        // Exactly two intentional MIDI fence cancellations, never a rejected hotkey write.
        assert(controlOwner->rejectedParameterWrites()==2);
        std::cout<<"ISOLATED_STABLE_ID_HOTKEY_COALESCED_READBACK_PCM_STATE_PASS\n";
        // Bypass stays continuous; re-enable does not revive stale PCM.
        assert(bank.setInsertBypass(1,1,affected.id,0,lease->instanceId,true));
        for(int i=0;i<16;++i){tick(.125f);ready();}
        exact(l,.125f);exact(r,-.125f);
        assert(bank.setInsertBypass(1,1,affected.id,0,lease->instanceId,false));
        for(int i=0;i<16;++i){tick(.125f);ready();}
        exact(l,.25f);exact(r,-.25f);
        std::cout<<"PRODUCTION_CHANNELID_LEASE_WORKER_HANG_AUTORECOVERY_BYPASS_PASS\n";
        // A sticky notification can return to its original prepared PDC
        // before the replacement starts. The old lease and parent history
        // must survive; no graph transaction or fresh processor is needed.
        const auto* samePdcWorker=controlOwner->activeSharedForControl();
        const_cast<RuntimeVst3Shared*>(samePdcWorker)->pcm.latencyChanged.store(1,std::memory_order_release);
        tick(.125f);controlOwner->serviceRecovery();
        assert(controlOwner->fault()==Host::Fault::latencyChanged);
        await([&]{
            controlOwner->serviceRecovery();
            assert(!controlOwner->latencyReplacementRequired());
            return controlOwner->replacementOfferedForControl();
        },20s);
        for(int i=0;i<3;++i){ // no control adoption until exact AUDIO receipt
            assert(controlOwner->activeSharedForControl()==samePdcWorker);
            controlOwner->serviceRecovery();
        }
        tick(.125f);controlOwner->serviceRecovery();ready();
        for(int i=0;i<8;++i){tick(.125f);ready();}
        assert(controlOwner->activeSharedForControl()!=samePdcWorker&&
            !controlOwner->needsReprepare()&&controlOwner->fault()==Host::Fault::none);
        assert(bank.ownerForControl(affected.id,0)->get()==lease.get()&&bank.latencySamples(affected.id)==64);
        exact(l,.25f);exact(r,-.25f);
        std::cout<<"SAME_PDC_NOTIFICATION_MAILBOX_ONLY_RECOVERY_PASS\n";
        // Real VST3 latency changes when the persisted gain crosses 3.5.
        // Drive vendor PCM until JUCE forwards kLatencyChanged. The worker
        // must retain its current state instead of restoring the old gain.
        for(int i=0;i<10;++i)assert(controlOwner->queueParameterOperation(gain->id,"SET_FX_PARAM_UP"));
        await([&]{controlOwner->serviceRecovery();return controlOwner->acceptedParameterWrites()==baseWrites+3;});
        const auto* latencyShared=controlOwner->activeSharedForControl();
        await([&]{
            if(latencyShared->pcm.latencyChanged.load(std::memory_order_acquire))return true;
            tick(.125f);
            await([&]{return latencyShared->pcm.latencyChanged.load(std::memory_order_acquire)||
                slotState(latencyShared->pcm,Box::ready)||slotState(latencyShared->pcm,Box::failed);});
            return latencyShared->pcm.latencyChanged.load(std::memory_order_acquire)!=0;
        });
        // The real notification can race the final acquire within the
        // submitting AUDIO callback. Both legal linearizations must permit
        // fresh detached capture without further callbacks or a replacement.
        const auto observedLatencyFault=controlOwner->fault();
        std::cout<<"DETACHED_LATENCY_NOTIFICATION_OBSERVED fault="<<static_cast<int>(observedLatencyFault)<<"\n";
        assert(observedLatencyFault==Host::Fault::none||observedLatencyFault==Host::Fault::latencyChanged);
        assert(latencyShared->pcm.latencyChanged.load(std::memory_order_acquire));
        juce::MemoryBlock detachedLatency;
        await([&]{return controlOwner->captureDetachedState(detachedLatency)==Fresh::ready;},20s);
        assert(controlOwner->activeSharedForControl()==latencyShared&&!controlOwner->pendingSharedForControl());
        assert(!detachedLatency.isEmpty()&&!controlOwner->stateSnapshotQuiescent());
        assert(controlOwner->requestFreshState()==Fresh::rejected);
        juce::MemoryBlock liveRejected;
        assert(!lease->tryCaptureState(liveRejected)&&liveRejected.isEmpty());
        // Resume the old callback only for the existing live recovery test.
        tick(.125f);
        controlOwner->serviceRecovery();
        assert(controlOwner->needsReprepare()&&controlOwner->fault()==Host::Fault::latencyChanged);
        assert(bank.latencySamples(affected.id)==64);
        auto detachedWorker=std::make_unique<RuntimeVst3Process>();
        assert(detachedWorker->start(workerExecutable,desc,44100.,128,detachedLatency));
        await([&]{return detachedWorker->serviceStartup();},15s);
        auto detachedProxy=RuntimeVst3GraphProcessor::create(workerExecutable,desc,44100.,128,
            detachedLatency,std::move(detachedWorker),Host::Fallback::alignedDry);
        assert(detachedProxy&&detachedProxy->getLatencySamples()==272);
        juce::AudioBuffer<float> detachedPcm(2,128);juce::MidiBuffer detachedMidi;
        for(int block=0;block<8;++block){
            for(int i=0;i<128;++i){detachedPcm.setSample(0,i,.125f);detachedPcm.setSample(1,i,-.125f);}
            detachedProxy->processBlock(detachedPcm,detachedMidi);
            await([&]{return slotState(detachedProxy->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(detachedPcm.getSample(0,127)-.5f)<1.e-6f);
        assert(std::abs(detachedPcm.getSample(1,127)+.5f)<1.e-6f);
        detachedProxy.reset();
        std::cout<<"DETACHED_CHANGED_VENDOR_LATENCY_FRESH_STATE_AND_FORMAT_PASS\n";
        // Publish the still-live OLD bank before taking its real new worker.
        // This is the canonical mixer publisher, not a synthetic delay sum.
        DynamicNativeSessionPublisher publisher;
        DynamicGraphRequest request;request.physicalInputs=4;request.maxFrames=64;
        request.sources={{affected.id,0,1,true},{healthy.id,2,3,true}};
        auto planFor=[](const std::shared_ptr<Bank>& owner,std::uint64_t revision){
            DynamicNativeSessionPublisher::FxPlan plan;
            plan.owner=owner;plan.context=owner.get();plan.deviceEpoch=1;plan.graphRevision=revision;
            plan.render=+[](void* q,ChannelId id,float* l,float* r,int n) noexcept{
                (*static_cast<Bank*>(q))(id,l,r,n);
            };
            plan.latency=+[](void* q,ChannelId id) noexcept{return static_cast<Bank*>(q)->latencySamples(id);};
            return plan;
        };
        assert(publisher.commit(roster,request,0,1,1,true,planFor(bankOwner,1)).ok());
        std::array<float,64> workerL{},workerR{},healthyL{},healthyR{};
        healthyL.fill(.25f);healthyR.fill(-.25f);
        const float* pins[]{workerL.data(),workerR.data(),healthyL.data(),healthyR.data()};
        const auto renderLive=[&]{
            assert(publisher.render(1,pins,4,l.data(),r.data(),64,false,
                [](ChannelId,float*,float*,int) noexcept{}));
        };
        for(int i=0;i<5;++i)renderLive();
        exact(l,.25f);exact(r,-.25f);
        std::unique_ptr<RuntimeVst3GraphProcessor> replacement;
        await([&]{
            controlOwner->serviceRecovery();
            renderLive();exact(l,.25f);exact(r,-.25f);
            replacement=controlOwner->takeLatencyReplacement();return !!replacement;
        },20s);
        assert(replacement->getLatencySamples()==80); // 64 transport + actual 16 vendor
        auto* newProxy=replacement.get();
        auto newLease=std::make_shared<Bank::FxGraph::FxInstance>(std::move(replacement),
            lease->catalogId,lease->name,64,lease->instanceId);
        auto nextOwner=std::make_shared<Bank>();auto& next=*nextOwner;
        assert(Bank::replacePreparedOwner(1,2,bank,affected.id,0,lease,newLease,next)==Bank::Fault::none);
        assert(next.ownerForControl(affected.id,0)->get()==newLease.get()&&newLease->instanceId==lease->instanceId);
        assert(next.latencySamples(affected.id)==80&&next.latencySamples(healthy.id)==0);
        // Actual above-floor 64 -> 80 recovery without STOP. Keep healthy
        // PCM nonzero throughout worker replacement and history migration.
        assert(publisher.commit(roster,request,1,1,1,false,planFor(nextOwner,2),
            false,true,nullptr,nullptr,true,{},0,{},false,false,false,
            RetirementCommitMode::synchronous,{},0,
            [newProxy](int frames){assert(frames==80+64+80);newProxy->prepareRecoveryRetimeHold(frames);}).ok());
        for(int i=0;i<12;++i){
            renderLive();exact(l,.25f);exact(r,-.25f);
            await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(!publisher.latencyPlanSummary(1,2).retiming&&publisher.latencySamples(1,2)==80);
        healthyL.fill(0.f);healthyR.fill(0.f);
        for(int i=0;i<3;++i){renderLive();await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});}
        for(int block=0;block<3;++block){
            workerL.fill(0.f);workerR.fill(0.f);healthyL.fill(0.f);healthyR.fill(0.f);
            if(block==0){workerL[0]=healthyL[0]=.125f;workerR[0]=healthyR[0]=-.125f;}
            renderLive();await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});
            for(int i=0;i<64;++i){
                const auto expected=block==1&&i==16?.625f:0.f;
                assert(std::abs(l[static_cast<std::size_t>(i)]-expected)<1.e-6f);
                assert(std::abs(r[static_cast<std::size_t>(i)]+expected)<1.e-6f);
            }
        }
        publisher.pollRetirement();
        std::cout<<"REAL_VENDOR_ABOVE_FLOOR_LIVE_CANONICAL_GRAPH_80_SAMPLE_IMPULSE_PASS\n";
        for(int i=0;i<12;++i){
            l.fill(.125f);r.fill(-.125f);next(affected.id,l.data(),r.data(),64);
            await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});
        }
        exact(l,.5f);exact(r,-.5f);
        // Measure the actual impulse position through the replacement PCM.
        for(int i=0;i<3;++i){
            l.fill(0.f);r.fill(0.f);next(affected.id,l.data(),r.data(),64);
            await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});
        }
        for(int block=0;block<3;++block){
            l.fill(0.f);r.fill(0.f);if(block==0){l[0]=.125f;r[0]=-.125f;}
            next(affected.id,l.data(),r.data(),64);
            await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});
            for(int i=0;i<64;++i){
                const auto expected=block==1&&i==16?.5f:0.f;
                assert(std::abs(l[static_cast<std::size_t>(i)]-expected)<1.e-6f);
                assert(std::abs(r[static_cast<std::size_t>(i)]+expected)<1.e-6f);
            }
        }
        std::cout<<"REAL_VENDOR_LATENCY_CHANGE_STATE_AND_80_SAMPLE_PDC_PASS\n";
        // Lower native latency must not force a global graph rebuild or
        // change the accepted 80-sample timeline. Child pads only the
        // recovered worker; the old graph, lease and parent history survive.
        const auto* beforeDecrease=newProxy->activeSharedForControl();
        const auto writes=newProxy->acceptedParameterWrites();
        for(int i=0;i<5;++i)assert(newProxy->queueParameterOperation(gain->id,"SET_FX_PARAM_DOWN"));
        await([&]{newProxy->serviceRecovery();return newProxy->acceptedParameterWrites()==writes+1;});
        auto tickNew=[&](float v){
            l.fill(v);r.fill(-v);next(affected.id,l.data(),r.data(),64);
        };
        auto readyNew=[&]{await([&]{return slotState(newProxy->activeSharedForControl()->pcm,Box::ready);});};
        await([&]{
            if(beforeDecrease->pcm.latencyChanged.load(std::memory_order_acquire))return true;
            tickNew(.125f);
            await([&]{return beforeDecrease->pcm.latencyChanged.load(std::memory_order_acquire)||
                slotState(beforeDecrease->pcm,Box::ready)||slotState(beforeDecrease->pcm,Box::failed);});
            return beforeDecrease->pcm.latencyChanged.load(std::memory_order_acquire)!=0;
        });
        assert(newProxy->requestFreshState()==Fresh::rejected);
        tickNew(.125f);newProxy->serviceRecovery();
        await([&]{
            newProxy->serviceRecovery();
            assert(!newProxy->latencyReplacementRequired());
            return newProxy->replacementOfferedForControl();
        },20s);
        tickNew(.125f);newProxy->serviceRecovery();readyNew();
        for(int i=0;i<12;++i){tickNew(.125f);readyNew();}
        assert(newProxy->activeSharedForControl()!=beforeDecrease);
        assert(newProxy->activeSharedForControl()->nativeLatency.load()==0);
        assert(newProxy->activeSharedForControl()->latency.load()==16);
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        assert(next.ownerForControl(affected.id,0)->get()==newLease.get()&&next.latencySamples(affected.id)==80);
        exact(l,.375f);exact(r,-.375f);
        for(int i=0;i<3;++i){tickNew(0.f);readyNew();}
        for(int block=0;block<3;++block){
            l.fill(0.f);r.fill(0.f);if(block==0){l[0]=.125f;r[0]=-.125f;}
            next(affected.id,l.data(),r.data(),64);readyNew();
            for(int i=0;i<64;++i){
                const float expected=block==1&&i==16?.375f:0.f;
                assert(std::abs(l[static_cast<std::size_t>(i)]-expected)<1.e-6f);
                assert(std::abs(r[static_cast<std::size_t>(i)]+expected)<1.e-6f);
            }
        }
        std::cout<<"REAL_VENDOR_LATENCY_DECREASE_IN_PLACE_ALIGNED_80_SAMPLES_PASS\n";
        // A subsequent increase back to 16 is a genuine native notification
        // even though the effective prepared latency remained 16 throughout.
        const auto* padded=newProxy->activeSharedForControl();
        for(int i=0;i<5;++i)assert(newProxy->queueParameterOperation(gain->id,"SET_FX_PARAM_UP"));
        await([&]{newProxy->serviceRecovery();return newProxy->acceptedParameterWrites()==writes+2;});
        await([&]{
            if(padded->pcm.latencyChanged.load(std::memory_order_acquire))return true;
            tickNew(.125f);
            await([&]{return padded->pcm.latencyChanged.load(std::memory_order_acquire)||
                slotState(padded->pcm,Box::ready)||slotState(padded->pcm,Box::failed);});
            return padded->pcm.latencyChanged.load(std::memory_order_acquire)!=0;
        });
        tickNew(.125f);newProxy->serviceRecovery();
        await([&]{
            newProxy->serviceRecovery();
            assert(!newProxy->latencyReplacementRequired());
            return newProxy->replacementOfferedForControl();
        },20s);
        tickNew(.125f);newProxy->serviceRecovery();readyNew();
        for(int i=0;i<12;++i){tickNew(.125f);readyNew();}
        assert(newProxy->activeSharedForControl()->nativeLatency.load()==16);
        assert(newProxy->activeSharedForControl()->latency.load()==16);
        assert(next.ownerForControl(affected.id,0)->get()==newLease.get()&&next.latencySamples(affected.id)==80);
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        exact(l,.5f);exact(r,-.5f);
        std::cout<<"REAL_VENDOR_LATENCY_RETURN_WITHIN_ACCEPTED_PDC_PASS\n";
        // A latency-revoked worker can independently die before dispatching
        // a queued parameter intent. The replacement uses the last verified
        // checkpoint, NOT a delayed setter from the dead control generation.
        // Real DLL shutdown, with a deterministic sticky notification at the
        // transport boundary (same notification path as the tests above).
        auto* lost=const_cast<RuntimeVst3Shared*>(newProxy->activeSharedForControl());
        const auto acceptedBeforeLoss=newProxy->acceptedParameterWrites();
        const auto rejectedBeforeLoss=newProxy->rejectedParameterWrites();
        assert(newProxy->queueParameterOperation(gain->id,"SET_FX_PARAM_DOWN"));
        lost->pcm.latencyChanged.store(1,std::memory_order_release);
        lost->stopRequested.store(1,std::memory_order_release);
        await([&]{return lost->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        tickNew(.125f);newProxy->serviceRecovery();
        assert(newProxy->rejectedParameterWrites()==rejectedBeforeLoss+1);
        await([&]{
            newProxy->serviceRecovery();
            assert(!newProxy->latencyReplacementRequired());
            return newProxy->replacementOfferedForControl();
        },20s);
        tickNew(.125f);newProxy->serviceRecovery();readyNew();
        for(int i=0;i<12;++i){
            newProxy->serviceRecovery();tickNew(.125f);readyNew();
        }
        assert(newProxy->activeSharedForControl()!=lost);
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        assert(newProxy->acceptedParameterWrites()==acceptedBeforeLoss);
        assert(newProxy->rejectedParameterWrites()==rejectedBeforeLoss+1);
        assert(newProxy->activeSharedForControl()->controlSequence==0);
        assert(bank.latencySamples(healthy.id)==0&&next.latencySamples(affected.id)==80);
        exact(l,.5f);exact(r,-.5f);
        std::cout<<"LATENCY_WORKER_LOSS_ABANDONS_UNACKNOWLEDGED_CONTROL_GENERATION_PASS\n";
        auto* crashed=const_cast<RuntimeVst3Shared*>(newProxy->activeSharedForControl());
        crashed->stopRequested.store(1,std::memory_order_release);
        await([&]{return crashed->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        // No AUDIO callback during the entire restart. The dead worker
        // must not require a callback to launch its replacement.
        assert(newProxy->fault()==Host::Fault::none);
        await([&]{newProxy->serviceRecovery();return newProxy->pendingSharedForControl()!=nullptr;},20s);
        assert(newProxy->activeSharedForControl()==crashed);
        assert(crashed->pcm.workerRevoked.load(std::memory_order_acquire));
        assert(newProxy->runtimeUnavailableForControl()); // even before callback
        auto* candidate=const_cast<RuntimeVst3Shared*>(newProxy->pendingSharedForControl());
        await([&]{return candidate->status.load(std::memory_order_acquire)==RuntimeVst3Shared::ready;},15s);
        candidate->pcm.latencyChanged.store(1,std::memory_order_release);
        newProxy->serviceRecovery();
        assert(!newProxy->needsReprepare()&&!newProxy->replacementOfferedForControl()&&
            !newProxy->pendingSharedForControl());
        await([&]{newProxy->serviceRecovery();return newProxy->replacementOfferedForControl();},20s);
        assert(newProxy->activeSharedForControl()==crashed);
        assert(newProxy->fault()==Host::Fault::none); // no synthetic AUDIO tick
        // An offered worker must remain supervised even before AUDIO adopts it.
        auto* offeredDead=const_cast<RuntimeVst3Shared*>(newProxy->pendingSharedForControl());
        assert(offeredDead);
        offeredDead->stopRequested.store(1,std::memory_order_release);
        newProxy->serviceRecovery();
        assert(newProxy->replacementOfferedForControl());
        assert(newProxy->pendingSharedForControl()==offeredDead);
        assert(offeredDead->pcm.workerRevoked.load(std::memory_order_acquire));
        tickNew(.125f);newProxy->serviceRecovery();
        assert(newProxy->activeSharedForControl()==crashed);
        assert(!newProxy->replacementOfferedForControl()&&!newProxy->pendingSharedForControl());
        await([&]{newProxy->serviceRecovery();return newProxy->replacementOfferedForControl();},20s);
        tickNew(.125f);newProxy->serviceRecovery();readyNew();
        assert(newProxy->activeSharedForControl()!=crashed);
        for(int i=0;i<12;++i){tickNew(.125f);readyNew();}
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        exact(l,.5f);exact(r,-.5f);
        newProxy->serviceRecovery(); // consume exact wet proof, not startup
        assert(!newProxy->runtimeUnavailableForControl()&&!newProxy->recoveryExhaustedForControl());
        std::cout<<"REVOKED_STARTUP_REPLACEMENT_RETRIES_WITHOUT_PERMANENT_REPREPARE_PASS\n";
        std::cout<<"REAL_WORKER_PREWARMS_DURING_CALLBACK_ABSENCE_FIRST_RETURN_ADOPTION_PASS\n";
        std::cout<<"OFFERED_WORKER_SUPERVISION_PINS_MAPPING_UNTIL_AUDIO_REJECTION_PASS\n";
        // Device is detached: no AUDIO invocation until the format Apply
        // transaction can obtain a fresh binary receipt. Both permits are
        // uncontended in this single-threaded host fixture.
        auto* detachedDead=const_cast<RuntimeVst3Shared*>(newProxy->activeSharedForControl());
        detachedDead->stopRequested.store(1,std::memory_order_release);
        await([&]{return detachedDead->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        juce::MemoryBlock recoveredDetached;
        assert(newProxy->requestFreshState()==Fresh::rejected);
        assert(newProxy->captureDetachedState(recoveredDetached)==Fresh::pending);
        assert(recoveredDetached.isEmpty());
        await([&]{return newProxy->replacementOfferedForControl()||
            (newProxy->serviceRecovery(),newProxy->replacementOfferedForControl());},20s);
        assert(newProxy->activeSharedForControl()==detachedDead);
        await([&]{return newProxy->captureDetachedState(recoveredDetached)==Fresh::ready;},20s);
        assert(!recoveredDetached.isEmpty()&&!newProxy->stateSnapshotQuiescent());
        assert(newProxy->activeSharedForControl()!=detachedDead);
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        assert(next.latencySamples(affected.id)==80);
        for(int i=0;i<12;++i){tickNew(.125f);readyNew();}
        exact(l,.5f);exact(r,-.5f);
        std::cout<<"DETACHED_RECOVERY_ADOPTION_FRESH_STATE_WITHOUT_PCM_CALLBACK_PASS\n";
        // A vendor latency notification followed by process death must
        // also recover under detached permits, without synthetic PCM.
        // The restored fixture retains its accepted 16-sample vendor PDC.
        auto* latencyDead=const_cast<RuntimeVst3Shared*>(newProxy->activeSharedForControl());
        latencyDead->pcm.latencyChanged.store(1,std::memory_order_release);
        latencyDead->stopRequested.store(1,std::memory_order_release);
        await([&]{return latencyDead->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        juce::MemoryBlock recoveredLatency;
        assert(newProxy->requestFreshState()==Fresh::rejected);
        assert(newProxy->captureDetachedState(recoveredLatency)==Fresh::pending&&recoveredLatency.isEmpty());
        await([&]{const auto result=newProxy->captureDetachedState(recoveredLatency);
            assert(result!=Fresh::rejected);return result==Fresh::ready;},20s);
        assert(newProxy->activeSharedForControl()!=latencyDead);
        assert(!recoveredLatency.isEmpty()&&!newProxy->stateSnapshotQuiescent());
        assert(newProxy->fault()==Host::Fault::none&&!newProxy->needsReprepare());
        assert(next.latencySamples(affected.id)==80&&bank.latencySamples(healthy.id)==0);
        for(int i=0;i<12;++i){tickNew(.125f);readyNew();}
        exact(l,.5f);exact(r,-.5f);
        std::cout<<"DETACHED_LATENCY_AND_WORKER_LOSS_FRESH_RECEIPT_RECOVERY_PASS\n";
        // A DLL that starts successfully but repeatedly dies before its
        // first wet receipt must not create an infinite recovery storm.
        // Kill real child generations immediately after mailbox adoption,
        // with no second callback that could consume their first receipt.
        newProxy->serviceRecovery(); // previous generation has proven wet
        // A saved edit with the editor still open must survive worker death,
        // without relying on an editor-close or a background idle checkpoint.
        assert(newProxy->beginEditorOpen());
        await([&]{newProxy->serviceRecovery();return newProxy->pollEditorOpen()==Editor::accepted;});
        const auto snapshotWrites=newProxy->acceptedParameterWrites();
        assert(newProxy->queueParameterValue(gain->id,.75f));
        await([&]{newProxy->serviceRecovery();return newProxy->acceptedParameterWrites()==snapshotWrites+1;});
        juce::MemoryBlock savedBeforeFailure;
        await([&]{newProxy->serviceRecovery();
            return newProxy->captureProjectSnapshot(201,savedBeforeFailure)==Fresh::ready;});
        assert(!savedBeforeFailure.isEmpty()&&savedBeforeFailure!=recoveredLatency);
        assert(newProxy->activeSharedForControl()->editorOpen.load());
        const auto stopUnproven=[&]{
            auto* child=const_cast<RuntimeVst3Shared*>(newProxy->activeSharedForControl());
            child->stopRequested.store(1,std::memory_order_release);
            await([&]{return child->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        };
        stopUnproven();
        for(unsigned attempt=0;attempt<RuntimeFxRecoveryBudget::maxAttempts;++attempt){
            const auto* old=newProxy->activeSharedForControl();
            await([&]{newProxy->serviceRecovery();return newProxy->replacementOfferedForControl();},20s);
            assert(newProxy->activeSharedForControl()==old);
            tickNew(.125f);newProxy->serviceRecovery();
            assert(newProxy->activeSharedForControl()!=old);
            assert(!newProxy->replacementOfferedForControl());
            stopUnproven();
        }
        await([&]{newProxy->serviceRecovery();return newProxy->recoveryExhaustedForControl();});
        for(int i=0;i<1000;++i){
            newProxy->serviceRecovery();
            assert(!newProxy->pendingSharedForControl()&&!newProxy->replacementOfferedForControl());
            l.fill(.25f);r.fill(-.25f);next(healthy.id,l.data(),r.data(),64);
            exact(l,.25f);exact(r,-.25f);
        }
        assert(newProxy->runtimeUnavailableForControl());
        juce::MemoryBlock recoveryBytes;
        assert(newProxy->captureDetachedState(recoveryBytes)==Fresh::rejected&&recoveryBytes.isEmpty());
        assert(newProxy->copyDetachedRecoveryCheckpoint(recoveryBytes)&&!recoveryBytes.isEmpty());
        assert(recoveryBytes==savedBeforeFailure);
        std::cout<<"PROJECT_SNAPSHOT_RECOVERY_CHECKPOINT_SURVIVES_WORKER_LOSS_PASS\n";
        assert(newProxy->requestFreshState()==Fresh::rejected&&!newProxy->stateSnapshotQuiescent());
        std::cout<<"DETACHED_TERMINAL_RECOVERY_CHECKPOINT_NOT_FRESH_STATE_PASS\n";
        std::cout<<"REAL_WORKER_FIRST_WET_FAILURE_CIRCUIT_AND_HEALTHY_CHANNEL_PASS\n";
        // Changed-PDC candidate: the last verified binary was captured from
        // a real latency change, then the original worker dies. The old
        // 64-sample lease cannot adopt the new 80-sample mailbox. Detached
        // Apply must still obtain fresh state from the verified replacement.
        auto pdcWorker=std::make_unique<RuntimeVst3Process>();
        assert(pdcWorker->start(workerExecutable,desc,48000.,64,state));
        await([&]{return pdcWorker->serviceStartup();},15s);
        auto pdcProxy=RuntimeVst3GraphProcessor::create(workerExecutable,desc,48000.,64,state,
            std::move(pdcWorker),Host::Fallback::silence,RuntimeVst3GraphProcessor::QuantumMode::fixed);
        assert(pdcProxy&&pdcProxy->getLatencySamples()==64);
        assert(pdcProxy->queueParameterValue(gain->id,1.f));
        await([&]{pdcProxy->serviceRecovery();return pdcProxy->acceptedParameterWrites()==1;});
        juce::AudioBuffer<float> pdcPcm(2,64);juce::MidiBuffer pdcMidi;
        auto* pdcOld=const_cast<RuntimeVst3Shared*>(pdcProxy->activeSharedForControl());
        await([&]{
            if(pdcOld->pcm.latencyChanged.load(std::memory_order_acquire))return true;
            pdcPcm.clear();pdcProxy->processBlock(pdcPcm,pdcMidi);
            await([&]{return pdcOld->pcm.latencyChanged.load(std::memory_order_acquire)||
                slotState(pdcOld->pcm,Box::ready)||slotState(pdcOld->pcm,Box::failed);});
            return pdcOld->pcm.latencyChanged.load(std::memory_order_acquire)!=0;
        });
        juce::MemoryBlock beforePdcLoss;
        await([&]{return pdcProxy->captureDetachedState(beforePdcLoss)==Fresh::ready;},20s);
        pdcOld->stopRequested.store(1,std::memory_order_release);
        await([&]{return pdcOld->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        juce::MemoryBlock afterPdcLoss;
        assert(pdcProxy->captureDetachedState(afterPdcLoss)==Fresh::pending&&afterPdcLoss.isEmpty());
        // Kill the first changed-PDC candidate with a command in flight.
        // Its receipt must never be accepted by a later candidate.
        await([&]{
            const auto result=pdcProxy->captureDetachedState(afterPdcLoss);
            assert(result==Fresh::pending&&afterPdcLoss.isEmpty());
            const auto* p=pdcProxy->pendingSharedForControl();
            return pdcProxy->latencyReplacementRequired()&&p&&p->controlSequence>0;
        },20s);
        auto* failedPdcCandidate=const_cast<RuntimeVst3Shared*>(pdcProxy->pendingSharedForControl());
        assert(!pdcProxy->takeLatencyReplacement()); // pending state command owns candidate
        failedPdcCandidate->stopRequested.store(1,std::memory_order_release);
        await([&]{return failedPdcCandidate->status.load(std::memory_order_acquire)==RuntimeVst3Shared::stopped;});
        await([&]{
            const auto result=pdcProxy->captureDetachedState(afterPdcLoss);
            assert(result!=Fresh::rejected);
            return result==Fresh::ready;
        },25s);
        assert(!afterPdcLoss.isEmpty()&&afterPdcLoss==beforePdcLoss);
        assert(pdcProxy->activeSharedForControl()==pdcOld&&pdcProxy->getLatencySamples()==64);
        assert(pdcProxy->latencyReplacementRequired()&&!pdcProxy->replacementOfferedForControl());
        assert(pdcProxy->requestFreshState()==Fresh::rejected&&!pdcProxy->stateSnapshotQuiescent());
        // A fresh candidate state is single-use; an explicit second
        // request must perform another actual worker CONTROL receipt.
        assert(pdcProxy->captureDetachedState(afterPdcLoss)==Fresh::pending&&afterPdcLoss.isEmpty());
        assert(!pdcProxy->takeLatencyReplacement());
        await([&]{return pdcProxy->captureDetachedState(afterPdcLoss)==Fresh::ready;},20s);
        assert(pdcProxy->pendingSharedForControl()->controlSequence>=2);
        auto pdcNew=pdcProxy->takeLatencyReplacement();
        assert(pdcNew&&pdcNew->getLatencySamples()==80);
        for(int block=0;block<12;++block){
            for(int i=0;i<64;++i){pdcPcm.setSample(0,i,.125f);pdcPcm.setSample(1,i,-.125f);}
            pdcNew->processBlock(pdcPcm,pdcMidi);
            await([&]{return slotState(pdcNew->activeSharedForControl()->pcm,Box::ready);});
        }
        assert(std::abs(pdcPcm.getSample(0,63)-.5f)<1.e-6f&&
               std::abs(pdcPcm.getSample(1,63)+.5f)<1.e-6f);
        std::cout<<"DETACHED_CHANGED_PDC_DEAD_SOURCE_FRESH_CANDIDATE_RECEIPT_AND_RESTORE_PASS\n";
    }
    std::cout<<"REAL_VST3_DLL_STATE_PCM_HANG_CRASH_REPLACEMENT_PASS worker="
             <<workerExecutable.getFullPathName()<<std::endl;
}
