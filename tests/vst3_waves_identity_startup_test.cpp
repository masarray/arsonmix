// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/Vst3DescriptionCache.h"
#include "../src/StartupVst3RecoveryGuard.h"
#include <cassert>
#include <memory>
#include <chrono>
#include <string>
#include <cstdlib>

int main(int argc,char** argv) {
    using Isolation=armix::vst::ScanIsolation;
    using Outcome=Isolation::Outcome;
    if(argc==3 && std::string(argv[1])=="--fixture-device-interrupt") {
        armix::startup::StartupDeviceOpenGuard guard(juce::File(juce::String::fromUTF8(argv[2])));
        if(!guard.arm())return 2;
        std::_Exit(77);
    }
    if(argc==2 && std::string(argv[1])=="--fixture-ok")return 0;
    if(argc==2 && std::string(argv[1])=="--fixture-fail")return 7;
    if(argc==2 && std::string(argv[1])=="--fixture-hang") {
        juce::Thread::sleep(4000);
        return 0;
    }
    const auto self=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    assert(Isolation::launchAndWait({self,"--fixture-ok"},5000)==Outcome::ok);
    assert(Isolation::launchAndWait({self,"--fixture-fail"},5000)==Outcome::failed);
    const auto before=std::chrono::steady_clock::now();
    assert(Isolation::launchAndWait({self,"--fixture-hang"},150)==Outcome::timeout);
    assert(std::chrono::steady_clock::now()-before<std::chrono::seconds(3));
    const auto cancelStart=std::chrono::steady_clock::now();
    assert(Isolation::launchAndWait({self,"--fixture-hang"},5000,[&]{
        return std::chrono::steady_clock::now()-cancelStart>=std::chrono::milliseconds(150);
    })==Outcome::cancelled);
    // Real installed application entrypoint must reject malformed helper
    // arguments without opening the mixer or running the updater.
    if(argc==2) {
        assert(Isolation::launchAndWait({juce::String::fromUTF8(argv[1]),Isolation::workerFlag},5000)==Outcome::failed);
#if defined(_WIN32)
        // Production executable, not the standalone worker fixture. A
        // malformed or orphaned runtime request must exit before normal UI.
        const auto app=juce::String::fromUTF8(argv[1]);
        for (const auto& args : {juce::StringArray{app,"--arsonmix-vst3-runtime-worker"},
                                juce::StringArray{app,"--arsonmix-vst3-runtime-worker","invalid"},
                                juce::StringArray{app,"--arsonmix-vst3-runtime-worker",
                                    juce::Uuid().toString().removeCharacters("-{}")}}) {
            juce::ChildProcess child;
            assert(child.start(args,0));
            const bool exited=child.waitForProcessToFinish(5000);
            if (!exited) (void)child.kill();
            assert(exited && child.getExitCode()==2);
        }
#endif
    }
    using armix::vst::DescriptionCache;
    DescriptionCache::Descriptions shell;
    auto add=[&](const juce::String& name,int uid) {
        auto d=std::make_unique<juce::PluginDescription>();
        d->pluginFormatName="VST3";
        d->fileOrIdentifier="C:\\VST3\\WaveShell1-VST3 17.1.vst3";
        d->manufacturerName="Waves";
        d->name=name;d->uniqueId=uid;d->isInstrument=false;
        shell.add(d.release());
    };
    // Synthetic UID collision and unstable WaveShell class order. The
    // visible catalog name must NEVER resolve to another Waves product.
    add("Saphira Stereo",42);
    add("GW MixCentric Mono",42);
    assert(DescriptionCache::choose(shell,42,"Saphira Stereo")->name=="Saphira Stereo");
    assert(DescriptionCache::choose(shell,42,"GW MixCentric Mono")->name=="GW MixCentric Mono");
    assert(!DescriptionCache::choose(shell,42)); // arbitrary first forbidden
    assert(!DescriptionCache::choose(shell,42,"Unknown product"));
    assert(!DescriptionCache::choose(shell,9,"Saphira Stereo"));
    // Duplicate name + UID must not select the first arbitrary class.
    add("Saphira Stereo",42);
    assert(!DescriptionCache::choose(shell,42,"Saphira Stereo"));

    const auto temp=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("arsonmix-vst3-crash-guard-"+juce::Uuid().toString());
    assert(temp.createDirectory().wasOk());
    const auto session=temp.getChildFile("last-used.smix");
    assert(session.replaceWithText("PRESERVE_USER_SESSION"));
    {
        armix::startup::Vst3RestoreCrashGuard first(temp);
        assert(!first.interrupted());
        assert(first.arm());
        assert(first.interrupted());
        // An actual plugin fault terminates the host before any C++ catch.
    }
    armix::startup::Vst3RestoreCrashGuard nextLaunch(temp);
    assert(nextLaunch.interrupted());
    assert(!nextLaunch.arm());
    assert(session.loadFileAsString()=="PRESERVE_USER_SESSION");
    // In safe recovery, an explicit retry must keep the marker during
    // potentially crashing vendor creation and for the stability window.
    assert(nextLaunch.armExplicitRetry());
    assert(nextLaunch.interrupted());
    assert(session.loadFileAsString()=="PRESERVE_USER_SESSION");
    // Another simulated crash during manual Open still blocks auto replay.
    armix::startup::Vst3RestoreCrashGuard retryAfterCrash(temp);
    assert(retryAfterCrash.interrupted());
    assert(!retryAfterCrash.arm());
    assert(retryAfterCrash.armExplicitRetry());
    assert(retryAfterCrash.interrupted());
    // Successful manual Open plus stable timer/graceful shutdown clears it;
    // next application launch can safely resume normal automatic restores.
    assert(retryAfterCrash.complete());
    assert(!retryAfterCrash.interrupted());
    assert(retryAfterCrash.arm());
    assert(retryAfterCrash.complete());
    assert(session.loadFileAsString()=="PRESERVE_USER_SESSION");
    // Actual process termination while a physical open is outstanding.
    const auto deviceRoot=temp.getChildFile("device-journal");
    assert(deviceRoot.createDirectory().wasOk());
    const auto profile=deviceRoot.getChildFile("audio-devices.xml");
    assert(profile.replaceWithText("ORIGINAL_PROFILE"));
    juce::ChildProcess deviceChild;
    assert(deviceChild.start(juce::StringArray{self,"--fixture-device-interrupt",
        deviceRoot.getFullPathName()},0));
    assert(deviceChild.waitForProcessToFinish(10000)&&deviceChild.getExitCode()==77);
    {
        armix::startup::StartupDeviceOpenGuard blocked(deviceRoot);
        assert(blocked.interrupted()&&!blocked.arm());
        assert(profile.loadFileAsString()=="ORIGINAL_PROFILE");
        assert(session.loadFileAsString()=="PRESERVE_USER_SESSION");
    } // an ordinary recovery visit cannot erase evidence
    armix::startup::StartupDeviceOpenGuard explicitApply(deviceRoot);
    assert(explicitApply.interrupted());
    const auto pending=deviceRoot.getChildFile("startup-device-open.pending");
    const auto interruptedEvidence=pending.loadFileAsString();
    assert(explicitApply.armExplicitRetry()&&pending.loadFileAsString()==interruptedEvidence);
    assert(!explicitApply.arm()); // automatic still blocked during explicit retry
    assert(profile.replaceWithText("VERIFIED_REPLACEMENT"));
    assert(explicitApply.complete()&&!explicitApply.interrupted());
    assert(explicitApply.arm()&&explicitApply.complete()); // returned open, even failure
    assert(explicitApply.armExplicitRetry()&&explicitApply.interrupted());
    assert(!explicitApply.arm()&&explicitApply.complete());
    assert(deviceRoot.getChildFile("startup-device-open.pending").createDirectory().wasOk());
    assert(explicitApply.interrupted()&&!explicitApply.arm()&&!explicitApply.armExplicitRetry()&&!explicitApply.complete());
    // Machine-local quarantine survives a new object/process and is keyed
    // by module identity. A changed file can be scanned again.
    const auto module=temp.getChildFile("Synthetic plugin.vst3");
    assert(module.replaceWithText("fake VST3 bytes"));
    const auto modulePath=module.getFullPathName();
    const auto quarantine=temp.getChildFile("quarantine");
    const auto stamp=Isolation::moduleStamp(module);
    assert(stamp.isNotEmpty());
    assert(!Isolation::blocked(modulePath,quarantine));
    assert(Isolation::markFailure(modulePath,stamp,quarantine));
    assert(Isolation::blocked(modulePath,quarantine));
    assert(module.appendText("changed"));
    assert(!Isolation::blocked(modulePath,quarantine));
    // Strict receipt binding and schema checks, preserving WaveShell index
    // and both UID fields through the real JUCE descriptor serializer.
    const auto receipt=temp.getChildFile("result.xml");
    juce::PluginDescription d;
    d.name="Test stereo";d.pluginFormatName="VST3";d.fileOrIdentifier=modulePath;
    d.uniqueId=42;d.deprecatedUid=17;d.numInputChannels=2;d.numOutputChannels=2;
    juce::XmlElement response("ARSONMIX_VST3_SCAN_V1");
    response.setAttribute("nonce","abc");response.setAttribute("path",modulePath);
    response.addChildElement(d.createXml().release());
    assert(receipt.replaceWithText(response.toString()));
    Isolation::Descriptions parsed;
    assert(Isolation::readReceipt(receipt,"abc",modulePath,parsed));
    assert(parsed.size()==1&&parsed[0]->uniqueId==42&&parsed[0]->deprecatedUid==17);
    assert(!Isolation::readReceipt(receipt,"wrong",modulePath,parsed));
    assert(!Isolation::readReceipt(receipt,"abc",modulePath+"other",parsed));
    assert(receipt.replaceWithText("<!DOCTYPE x [<!ENTITY bad SYSTEM 'file:///no'>]><x/>"));
    assert(!Isolation::readReceipt(receipt,"abc",modulePath,parsed));
    assert(!Isolation::receiptStructure("<ROOT><PLUGIN><NESTED/></PLUGIN></ROOT>"));
    assert(!Isolation::receiptStructure("<ROOT><PLUGIN><PLUGIN></PLUGIN></PLUGIN></ROOT>"));
    assert(Isolation::receiptStructure("<ROOT><PLUGIN name=\"a>b\"/></ROOT>"));
    assert(receipt.replaceWithText("<ROOT>"+juce::String::repeatedString("<x>",100)+
        juce::String::repeatedString("</x>",100)+"</ROOT>"));
    assert(!Isolation::readReceipt(receipt,"abc",modulePath,parsed));
    assert(parsed.size()==1&&parsed[0]->uniqueId==42);
   #if JUCE_WINDOWS
    // Reproduce the actual JUCE 8.0.15 slow discovery shape: a bundle with
    // no moduleinfo reports the native inner executable for each class.
    // Preserve all classes/UIDs in the outer bundle receipt and cache.
    const auto bundle=temp.getChildFile("WaveShell Fixture.vst3");
    const auto bundlePath=bundle.getFullPathName();
    const auto native=Isolation::windowsBundleBinary(bundle);
    assert(native.getParentDirectory().createDirectory().wasOk());
    assert(native.replaceWithText("fixture, not a real native module"));
    auto classA=d,classB=d;
    classA.fileOrIdentifier=native.getFullPathName();
    classA.name="Shell Mono";classA.uniqueId=101;classA.deprecatedUid=11;
    classB.fileOrIdentifier=native.getFullPathName();
    classB.name="Shell Stereo";classB.uniqueId=102;classB.deprecatedUid=12;
    assert(!Isolation::validDescription(classA,bundlePath)); // old rejection
    assert(Isolation::normalizeScannedDescription(classA,bundlePath));
    assert(Isolation::normalizeScannedDescription(classB,bundlePath));
    assert(classA.fileOrIdentifier==bundlePath&&classB.fileOrIdentifier==bundlePath);
    auto wrong=classA;
    wrong.fileOrIdentifier=modulePath;
    assert(!Isolation::normalizeScannedDescription(wrong,bundlePath));
    wrong.fileOrIdentifier=native.getParentDirectory().getChildFile("Different.vst3").getFullPathName();
    assert(!Isolation::normalizeScannedDescription(wrong,bundlePath));
    wrong.fileOrIdentifier=native.getParentDirectory().getFullPathName()+"\\..\\"+
        native.getParentDirectory().getFileName()+"\\"+native.getFileName();
    assert(!Isolation::normalizeScannedDescription(wrong,bundlePath));
    juce::XmlElement bundleResponse("ARSONMIX_VST3_SCAN_V1");
    bundleResponse.setAttribute("nonce","bundle-nonce");
    bundleResponse.setAttribute("path",bundlePath);
    bundleResponse.addChildElement(classA.createXml().release());
    bundleResponse.addChildElement(classB.createXml().release());
    assert(receipt.replaceWithText(bundleResponse.toString()));
    Isolation::Descriptions bundleParsed;
    assert(Isolation::readReceipt(receipt,"bundle-nonce",bundlePath,bundleParsed));
    assert(bundleParsed.size()==2);
    DescriptionCache bundleCache(temp.getChildFile("bundle-cache"));
    bundleCache.remember(bundleParsed);
    const auto recoveredA=bundleCache.find(bundlePath,101,"Shell Mono");
    const auto recoveredB=bundleCache.find(bundlePath,102,"Shell Stereo");
    assert(recoveredA&&recoveredA->deprecatedUid==11&&recoveredA->fileOrIdentifier==bundlePath);
    assert(recoveredB&&recoveredB->deprecatedUid==12&&recoveredB->fileOrIdentifier==bundlePath);
    assert(!bundleCache.find(bundlePath,101,"Shell Stereo"));
   #endif
    assert(temp.deleteRecursively());
}
