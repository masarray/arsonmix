// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_cryptography/juce_cryptography.h>
#include "PortableWorkspace.h"
#include <functional>
#include <mutex>
#include <thread>
#include <chrono>
#include <cstdlib>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace armix::vst {
// Process isolation for discovery only. Native FX processing stays in-process.
// This is a crash boundary, NOT an OS privilege/security sandbox.
struct ScanIsolation final {
    using Descriptions = juce::OwnedArray<juce::PluginDescription>;
    using Cancel = std::function<bool()>;
    enum class Outcome { ok, unavailable, busy, cancelled, timeout, failed, quarantined, changed };
    static constexpr int maxBytes = 1024 * 1024;
    static constexpr int maxDescriptions = 1024;
    static constexpr int timeoutMs = 30000;
    static constexpr const char* workerFlag = "--arsonmix-vst3-scan-worker";
    static constexpr const char* tempPrefix = "arsonmix-vst3-probe-";

    // A helper watches exactly its spawning process; no runtime DSP worker
    // is touched. The optional time limit bounds vendor probes as before.
    static juce::String processToken() {
       #if JUCE_WINDOWS
        return juce::String(static_cast<juce::int64>(GetCurrentProcessId()));
       #else
        return juce::String(static_cast<juce::int64>(getpid()));
       #endif
    }
    static bool validProcessToken(const juce::String& token) {
        return token.length()>0&&token.length()<=10&&token.containsOnly("0123456789")&&
            token.getLargeIntValue()>0&&token.getLargeIntValue()<=0xffffffffLL;
    }
    static void childWatchdog(int budgetMs,const juce::String& parent={}) {
        std::thread([budgetMs,parent] {
            const auto started=std::chrono::steady_clock::now();
           #if JUCE_WINDOWS
            HANDLE owner=nullptr;
            if (parent.isNotEmpty()) {
                owner=OpenProcess(SYNCHRONIZE,FALSE,static_cast<DWORD>(parent.getLargeIntValue()));
                if (!owner) std::_Exit(124);
            }
           #endif
            while (true) {
                if (budgetMs>0 && std::chrono::steady_clock::now()-started>=
                        std::chrono::milliseconds(budgetMs)) std::_Exit(124);
               #if JUCE_WINDOWS
                if (owner) {
                    if (WaitForSingleObject(owner,250)!=WAIT_TIMEOUT) std::_Exit(124);
                } else
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
               #else
                if (parent.isNotEmpty()&&static_cast<juce::int64>(getppid())!=parent.getLargeIntValue())
                    std::_Exit(124);
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
               #endif
            }
        }).detach();
    }

    static juce::String message(Outcome o) {
        switch(o) {
            case Outcome::ok: return {};
            case Outcome::unavailable: return "VST3 scanner unavailable";
            case Outcome::busy: return "VST3 scanner busy; retry after current scan";
            case Outcome::cancelled: return "VST3 scan cancelled";
            case Outcome::timeout: return "VST3 scan timed out; quarantined";
            case Outcome::failed: return "VST3 scan failed or crashed; quarantined";
            case Outcome::quarantined: return "VST3 scan previously failed. Scan VST3 again or import in place to retry.";
            case Outcome::changed: return "VST3 changed during scan; rescan required";
        }
        return "VST3 scan failed";
    }

    // Cheap metadata fingerprint, not a signature or publisher verification.
    // Include known binary directories on all supported platforms; no vendor
    // asset tree traversal or hashing in realtime code.
    static juce::String moduleStamp(const juce::File& module) {
        if (!module.hasFileExtension("vst3") || !module.exists()) return {};
        juce::StringArray parts;
        const auto add = [&](const juce::File& f) {
            parts.add(f.getFullPathName()+"|"+juce::String(f.getSize())+"|"+
                juce::String(f.getLastModificationTime().toMilliseconds())+"|"+
                juce::String(f.getCreationTime().toMilliseconds()));
        };
        add(module);
        if (module.isDirectory()) {
            auto contents=module.getChildFile("Contents");
            auto dirs=juce::StringArray{"x86_64-win","arm64-win","MacOS","x86_64-linux","aarch64-linux"};
            int count=0;
            for (const auto& name:dirs) {
                auto dir=contents.getChildFile(name);
                if (!dir.isDirectory()) continue;
                add(dir);
                for (const auto& entry:juce::RangedDirectoryIterator(dir,false,"*",juce::File::findFiles)) {
                    if (++count>64) return {};
                    add(entry.getFile());
                }
            }
            for (const auto& name : juce::StringArray{"Resources/moduleinfo.json","moduleinfo.json"}) {
                const auto manifest=contents.getChildFile(name);
                if (manifest.existsAsFile()) add(manifest);
            }
        }
        parts.sort(false);
        const auto stamp=parts.joinIntoString("\n");
        return juce::SHA256(stamp.toRawUTF8(),stamp.getNumBytesAsUTF8()).toHexString();
    }

    static juce::File quarantineFile(const juce::String& path,
            const juce::File& root=storage::PortableWorkspace::machineDataRoot().getChildFile("Vst3ScanQuarantine")) {
        return root.getChildFile(juce::SHA256(path.toRawUTF8(),
                    path.getNumBytesAsUTF8()).toHexString()+".txt");
    }
    static bool blocked(const juce::String& path,
            const juce::File& root=storage::PortableWorkspace::machineDataRoot().getChildFile("Vst3ScanQuarantine")) {
        const auto file=quarantineFile(path,root);
        const auto stamp=moduleStamp(juce::File(path));
        return file.existsAsFile() && (file.getSize()>256 ||
            (stamp.isNotEmpty() && file.loadFileAsString().trim()==stamp));
    }
    static bool markFailure(const juce::String& path,const juce::String& stamp,
            const juce::File& root=storage::PortableWorkspace::machineDataRoot().getChildFile("Vst3ScanQuarantine")) {
        return stamp.isNotEmpty() && root.createDirectory().wasOk() &&
            quarantineFile(path,root).replaceWithText(stamp+"\n");
    }

    // The child cannot fill a captured stdout/stderr pipe and deadlock the
    // supervisor. Cancellation and timeout never terminate a JUCE thread.
    // getExitCode alone is insufficient; parent also checks response receipt.
    static Outcome launchAndWait(const juce::StringArray& args,int budgetMs,
                                 const Cancel& cancel={}) {
        if (cancel && cancel()) return Outcome::cancelled;
        juce::ChildProcess child;
        if (!child.start(args,0)) return Outcome::unavailable;
        const auto started=juce::Time::getMillisecondCounter();
        while (child.isRunning()) {
            const bool stopping=cancel && cancel();
            if (stopping || juce::Time::getMillisecondCounter()-started>=static_cast<juce::uint32>(budgetMs)) {
                // kill() is OS best-effort; no unbounded wait on a vendor.
                if (child.isRunning()) {
                    child.kill();
                    child.waitForProcessToFinish(1000);
                }
                return stopping?Outcome::cancelled:Outcome::timeout;
            }
            juce::Thread::sleep(25);
        }
        return child.getExitCode()==0?Outcome::ok:Outcome::failed;
    }

    static bool validDescription(const juce::PluginDescription& d,const juce::String& path) {
        return d.pluginFormatName=="VST3" && d.fileOrIdentifier==path &&
            d.name.isNotEmpty() && d.name.length()<=512 &&
            d.descriptiveName.length()<=512 && d.manufacturerName.length()<=512 &&
            d.category.length()<=512 && d.version.length()<=128 &&
            d.numInputChannels>=0 && d.numInputChannels<=4096 &&
            d.numOutputChannels>=0 && d.numOutputChannels<=4096;
    }

    // JUCE 8.0.15 discovers a Windows bundle without moduleinfo.json by
    // enumerating its embedded native .vst3 binary; its PluginDescription
    // then names that binary, rather than the outer bundle requested by the
    // scanner. Keep ONE catalog/cache/session identity (the requested bundle)
    // and only accept the exact VST3-standard native member. Never accept an
    // arbitrary descendant or other module returned by a discovery helper.
   #if JUCE_WINDOWS
    static juce::File windowsBundleBinary(const juce::File& bundle) {
       #if defined(_M_ARM64) || defined(__aarch64__)
        constexpr auto architecture="arm64-win";
       #elif JUCE_64BIT
        constexpr auto architecture="x86_64-win";
       #else
        constexpr auto architecture="x86-win";
       #endif
        return bundle.getChildFile("Contents").getChildFile(architecture)
            .getChildFile(bundle.getFileName());
    }
   #endif
    static bool normalizeScannedDescription(juce::PluginDescription& d,const juce::String& path) {
        if (validDescription(d,path)) return true;
       #if JUCE_WINDOWS
        const juce::File bundle(path);
        const auto binary=windowsBundleBinary(bundle);
        if (bundle.hasFileExtension("vst3") && bundle.isDirectory() &&
            binary.existsAsFile() &&
            d.fileOrIdentifier.equalsIgnoreCase(binary.getFullPathName())) {
            d.fileOrIdentifier=path;
            return validDescription(d,path);
        }
       #endif
        return false;
    }

    static bool receiptStructure(const juce::String& data) {
        const auto* p=data.toRawUTF8();
        const auto n=data.getNumBytesAsUTF8();
        int depth=0;
        for(std::size_t i=0;i<n;++i){
            if(p[i]!='<')continue;
            if(i+1>=n||p[i+1]=='!')return false;
            const bool closing=p[i+1]=='/', declaration=p[i+1]=='?';
            if(declaration&&i!=0)return false;
            char quote=0;
            std::size_t j=i+1;
            for(;j<n;++j) {
                const char c=p[j];
                if(quote){if(c==quote)quote=0;continue;}
                if(c=='"'||c=='\''){quote=c;continue;}
                if(c=='<')return false;
                if(c=='>')break;
            }
            if(j==n||quote)return false;
            if(!declaration){
                const bool empty=j>i&&p[j-1]=='/';
                if(closing){if(depth==0||empty)return false;--depth;}
                else if(!empty){if(++depth>2)return false;}
                else if(depth>=2)return false;
            }
            i=j;
        }
        return depth==0;
    }

    static bool readReceipt(const juce::File& file,const juce::String& nonce,
                            const juce::String& path,Descriptions& out) {
        if (!file.existsAsFile() || file.isSymbolicLink() || file.getSize()<=0 ||
            file.getSize()>maxBytes) return false;
        juce::String data;
        if(!storage::BoundedDataInput::text(file,maxBytes,data))return false;
        // No DTD/entity declarations or arbitrarily nested markup.
        if (data.contains("<!") || data.getNumBytesAsUTF8()>maxBytes ||
            data.retainCharacters("<").length()>maxDescriptions*2+4) return false;
        // Receipt grammar permits exactly root + flat PLUGIN children.
        // Reject pathological XML depth BEFORE entering JUCE recursive parser.
        if(!receiptStructure(data))return false;
        const auto xml=juce::XmlDocument::parse(data);
        if (!xml || !xml->hasTagName("ARSONMIX_VST3_SCAN_V1") ||
            xml->getStringAttribute("nonce")!=nonce ||
            xml->getStringAttribute("path")!=path ||
            xml->getNumChildElements()>maxDescriptions) return false;
        Descriptions parsed;
        for (auto* node:xml->getChildIterator()) {
            if (!node->hasTagName("PLUGIN") || node->getNumChildElements()!=0) return false;
            auto d=std::make_unique<juce::PluginDescription>();
            if (!d->loadFromXml(*node) || !validDescription(*d,path)) return false;
            parsed.add(d.release());
        }
        out=std::move(parsed);
        return true;
    }

    static Outcome inspect(const juce::String& path,Descriptions& out,
                           bool explicitRetry=false,const Cancel& cancel={},int budgetMs=timeoutMs) {
        out.clear();
        if(budgetMs<=0)return Outcome::cancelled;
        if (!juce::File::isAbsolutePath(path) || path.length()>4096) return Outcome::unavailable;
        const auto stamp=moduleStamp(juce::File(path));
        if (stamp.isEmpty()) return Outcome::unavailable;
        // Avoid competing helpers (including simultaneous control-path
        // cache miss and catalog scan). Never block waiting for this lock.
        static std::mutex serial;
        const std::unique_lock<std::mutex> lock(serial,std::try_to_lock);
        if (!lock.owns_lock()) return Outcome::busy;
        // The catalog coordinator now lives in another process. Preserve
        // the original single discovery owner across that boundary without
        // making cache-miss or CONTROL callers wait on a scan.
        juce::InterProcessLock processLease("ArSonMix-VST3-discovery-v1");
        if (!processLease.enter(0)) return Outcome::busy;
        struct Release { juce::InterProcessLock& lock; ~Release(){lock.exit();} } release{processLease};
        const bool previouslyBlocked=blocked(path);
        if (!explicitRetry && previouslyBlocked) return Outcome::quarantined;
        if (cancel && cancel()) return Outcome::cancelled;
        const auto nonce=juce::Uuid().toString().removeCharacters("-{}");
        const auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile(juce::String(tempPrefix)+nonce);
        if (dir.exists() || dir.createDirectory().failed()) return Outcome::unavailable;
        struct Cleanup { juce::File dir; ~Cleanup(){dir.deleteRecursively();} } cleanup{dir};
        const auto receipt=dir.getChildFile("result.xml");
        // Arm persistent evidence before loading any third-party code in
        // the child. A killed parent must not endlessly replay this module.
        if (!markFailure(path,stamp)) return Outcome::unavailable;
        const auto executable=juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        auto result=launchAndWait(juce::StringArray{executable.getFullPathName(),
                       workerFlag,path,nonce,processToken()},juce::jmin(timeoutMs,budgetMs),cancel);
        // A caller's shorter transaction deadline is not evidence of a
        // vendor hang. Only the full scanner timeout may quarantine it.
        if(result==Outcome::timeout&&budgetMs<timeoutMs)result=Outcome::cancelled;
        if (result==Outcome::ok && !readReceipt(receipt,nonce,path,out)) result=Outcome::failed;
        if (stamp!=moduleStamp(juce::File(path))) {
            out.clear();
            return Outcome::changed;
        }
        if (result==Outcome::ok) {
            if (!quarantineFile(path).deleteFile()) { out.clear(); return Outcome::unavailable; }
        } else {
            out.clear();
            // No plugin fault implied by a failed launch or user cancellation.
            // Keep earlier quarantine on a cancelled explicit retry.
            if ((result==Outcome::unavailable || result==Outcome::cancelled) && !previouslyBlocked)
                quarantineFile(path).deleteFile();
        }
        return result;
    }

    // The same installed executable enters this mode before the mixer mutex,
    // splash, device/session initialization, or updater. No IPC command shell.
    static bool isWorker(const juce::StringArray& args) {
        return !args.isEmpty() && args[0]==workerFlag;
    }
   #if JUCE_PLUGINHOST_VST3
    static int worker(const juce::StringArray& args) {
        if ((args.size()!=3&&args.size()!=4) || !isWorker(args) || !juce::File::isAbsolutePath(args[1]) ||
            args[1].length()>4096 || args[2].length()!=32 ||
            args[2].retainCharacters("0123456789abcdefABCDEF")!=args[2] ||
            (args.size()==4&&!validProcessToken(args[3]))) return 2;
        // Parent disappearance kills the discovery probe even if a vendor
        // hangs. Direct test invocation without a parent still has a deadline.
        childWatchdog(timeoutMs+5000,args.size()==4?args[3]:juce::String{});
       #if JUCE_WINDOWS
        (void)SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
       #endif
        const auto path=args[1], nonce=args[2];
        const auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile(juce::String(tempPrefix)+nonce);
        if (!dir.isDirectory() || dir.isSymbolicLink() || dir.getChildFile("result.xml").exists() ||
            moduleStamp(juce::File(path)).isEmpty()) return 2;
        juce::VST3PluginFormat format;
        if (!format.fileMightContainThisPluginType(path)) return 3;
        Descriptions descriptions;
        format.findAllTypesForFile(descriptions,path);
        if (descriptions.size()>maxDescriptions) return 4;
        juce::XmlElement xml("ARSONMIX_VST3_SCAN_V1");
        xml.setAttribute("nonce",nonce);
        xml.setAttribute("path",path);
        for (auto* item:descriptions) {
            if (!item || !normalizeScannedDescription(*item,path)) return 4;
            xml.addChildElement(item->createXml().release());
        }
        const auto data=xml.toString();
        if (data.getNumBytesAsUTF8()>maxBytes) return 4;
        return dir.getChildFile("result.xml").replaceWithText(data)?0:5;
    }
   #endif
};
} // namespace armix::vst
