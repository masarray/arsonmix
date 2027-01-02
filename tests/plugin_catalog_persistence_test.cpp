// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
 #undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include "../src/PluginCatalog.h"

// Native catalog on a real filesystem and JUCE message thread. No third-party
// plugin binaries are required: scan an empty custom folder and preserve an
// existing cached descriptor. The fixture never claims actual vendor DSP.
static bool customPath(const PluginCatalog& catalog,const juce::String& path,std::optional<bool> available={}) {
    const auto snapshot=catalog.snapshot();
    const auto rows=snapshot.getProperty("scanPaths",{});
    const auto* paths=rows.getArray();
    assert(paths);
    for(const auto& row:*paths)
        if(row.getProperty("path",{}).toString()==path)
            return bool(row.getProperty("custom",false)) &&
                   (!available||(bool(row.getProperty("availabilityKnown",false))&&
                           bool(row.getProperty("available",false))==*available));
    return false;
}
static juce::String systemPath(const PluginCatalog& catalog) {
    const auto snapshot=catalog.snapshot();
    const auto rows=snapshot.getProperty("scanPaths",{});
    for(const auto& row:*rows.getArray())
        if(!bool(row.getProperty("custom",false))) return row.getProperty("path",{}).toString();
    return {};
}
static bool systemEnabled(const PluginCatalog& catalog,const juce::String& path) {
    const auto snapshot=catalog.snapshot();
    const auto rows=snapshot.getProperty("scanPaths",{});
    for(const auto& row:*rows.getArray())
        if(row.getProperty("path",{}).toString()==path)
            return bool(row.getProperty("enabled",false));
    assert(false);return false;
}
static void waitForScan(PluginCatalog& catalog,unsigned budget=20000u) {
    const auto until=juce::Time::getMillisecondCounter()+budget;
    while(catalog.busy()&&juce::Time::getMillisecondCounter()<until)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    if(catalog.busy())std::cerr<<"Scan deadline "<<budget<<"ms: "<<catalog.scanMessage()<<" | "<<juce::JSON::toString(catalog.progress())<<std::endl;
    assert(!catalog.busy());
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI juce;
    juce::StringArray args;
    for(int i=1;i<argc;++i)args.add(juce::String::fromUTF8(argv[i]));
    if(armix::vst::ScanIsolation::isWorker(args)&&args.size()==4&&
       juce::File(args[1]).getFileName()=="HungScanPlugin.vst3"){
        armix::vst::ScanIsolation::childWatchdog(30000,args[3]);
        if(!juce::File(args[1]).getSiblingFile("vendor-started.txt").replaceWithText("started"))return 2;
        juce::Thread::sleep(30000);return 3;
    }
    if(armix::vst::ScanIsolation::isWorker(args))return armix::vst::ScanIsolation::worker(args);
    // Deliberately stall a real spawned folder helper only in this fixture.
    // The production coordinator must remain cancellable and kill it.
    if(args.size()==4&&args[0]=="--arsonmix-vst3-folder-worker"&&
       juce::File(args[1]).getFileName()=="HungScanFixture"){
        armix::vst::ScanIsolation::childWatchdog(30000,args[3]);
        if(!juce::File(args[1]).getChildFile("worker-started.txt").replaceWithText(
                armix::vst::ScanIsolation::processToken()))return 2;
        juce::Thread::sleep(30000);return 3;
    }
    if(PluginCatalog::isWorker(args))return PluginCatalog::worker(args);
    const auto root=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("armix-catalog-","",false);
    const auto studio=root.getChildFile("Studio");
    const auto folder=root.getChildFile("User VST");
    const auto second=root.getChildFile("Other VST");
    assert(studio.createDirectory().wasOk());
    assert(folder.createDirectory().wasOk());
    assert(second.createDirectory().wasOk());
    const auto file=studio.getChildFile("plugin-catalog.json");
    CatalogEntry cached;
    cached.path=root.getChildFile("Existing.vst3").getFullPathName();
    cached.name="Existing";cached.vendor="Fixture";cached.uid=42;
    auto seed=std::make_unique<juce::DynamicObject>();
    juce::Array<juce::var> items;items.add(cached.toVar());
    seed->setProperty("items",juce::var(items));
    assert(file.replaceWithText(juce::JSON::toString(juce::var(seed.release()))));
    {
        PluginCatalog catalog(studio);
        const auto original=catalog.entries().front().key();
        catalog.scanDefaultsOnFirstUse(); // retained external library: no auto scan
        assert(!catalog.busy());
        assert(!customPath(catalog,folder.getFullPathName()));
        assert(!catalog.builtInFavorite("fixture-builtin")&&!catalog.builtInHidden("fixture-builtin"));
        assert(catalog.setBuiltInPreference("fixture-builtin",true,false));
        assert(catalog.setBuiltInPreference("fixture-builtin",false,true));
        assert(catalog.builtInFavorite("fixture-builtin")&&catalog.builtInHidden("fixture-builtin"));
        assert(catalog.addDirectory(folder).isEmpty());
        assert(customPath(catalog,folder.getFullPathName()));
        waitForScan(catalog);
        assert(catalog.entries().size()==1&&catalog.entries().front().key()==original);
        assert(catalog.addDirectory(folder).isEmpty()); // idempotent source registration
        waitForScan(catalog);
        const auto snapshot=catalog.snapshot();
        const auto rows=snapshot.getProperty("scanPaths",{});
        int count=0;
        for(const auto& row:*rows.getArray())
            if(row.getProperty("path",{}).toString()==folder.getFullPathName())++count;
        assert(count==1);
        // Start the next real scan directly from the previous completion.
        // A premature idle receipt can lose a scan before JUCE retires its thread.
        int completions=0;
        constexpr int cycles=32;
        constexpr unsigned perCycleMs=5000;
        auto cycleStart=juce::Time::getMillisecondCounter();
        catalog.onChanged=[&] {
            if(!catalog.busy()) {
                const auto elapsed=juce::Time::getMillisecondCounter()-cycleStart;
                if(elapsed>=perCycleMs)std::cerr<<"Scan cycle "<<completions<<" took "<<elapsed<<"ms"<<std::endl;
                assert(elapsed<perCycleMs);
                if(++completions<cycles) {
                    cycleStart=juce::Time::getMillisecondCounter();
                    assert(catalog.addDirectory(folder).isEmpty());
                }
            }
        };
        assert(catalog.addDirectory(folder).isEmpty());
        // Each scan spawns multiple native helpers; qualify every retirement
        // independently rather than imposing a Windows-shaped total on macOS.
        // Cancellation still has its independent 3s wall-clock assertion below.
        waitForScan(catalog,cycles*perCycleMs);
        assert(completions==cycles);
        catalog.onChanged=nullptr;
        assert(catalog.setFavorite(original,true));
        assert(catalog.entries().front().favorite);
        assert(catalog.setListed(original,false).isEmpty());
        assert(catalog.find(original) && catalog.find(original)->favorite);
        assert(catalog.findListed(original)==nullptr);
        assert(catalog.snapshot().getProperty("items",{})[0].getProperty("hidden",{})==juce::var(true));
        assert(catalog.addDirectory(folder).isEmpty());
        waitForScan(catalog);
        assert(!catalog.findListed(original));
        const auto system=systemPath(catalog);
        assert(system.isNotEmpty()&&systemEnabled(catalog,system));
        assert(catalog.setSystemDirectoryEnabled(system,false).isEmpty());
        assert(!systemEnabled(catalog,system));
        assert(catalog.setSystemDirectoryEnabled(folder.getFullPathName(),false).isNotEmpty());
    }
    {
        PluginCatalog catalog(studio); // restart: same native persisted folder
        assert(catalog.builtInFavorite("fixture-builtin")&&catalog.builtInHidden("fixture-builtin"));
        assert(catalog.setBuiltInPreference("fixture-builtin",true,true));
        assert(catalog.builtInFavorite("fixture-builtin")&&!catalog.builtInHidden("fixture-builtin"));
        const auto system=systemPath(catalog);
        assert(system.isNotEmpty()&&!systemEnabled(catalog,system));
        assert(customPath(catalog,folder.getFullPathName()));
        assert(catalog.entries().size()==1&&catalog.entries().front().key()==cached.key());
        assert(catalog.find(cached.key())&&!catalog.findListed(cached.key()));
        assert(catalog.removeDirectory(second.getFullPathName()).isNotEmpty());
        const auto moved=root.getChildFile("Temporarily moved VST");
        assert(folder.moveFileTo(moved));
        // A presentation refresh never stats a disconnected folder. Last
        // observed availability stays as-is until an explicit bounded scan.
        assert(customPath(catalog,folder.getFullPathName()));
        assert(catalog.addDirectory(folder).isEmpty());
        waitForScan(catalog);
        assert(customPath(catalog,folder.getFullPathName(),false));
        assert(moved.moveFileTo(folder));
        assert(customPath(catalog,folder.getFullPathName(),false));
        assert(catalog.addDirectory(folder).isEmpty());
        waitForScan(catalog);
        assert(customPath(catalog,folder.getFullPathName(),true));
        // A directory in place of the JSON file is a deterministic write
        // failure without administrator permissions or OS ACL assumptions.
        const auto backup=studio.getChildFile("catalog-backup.json");
        assert(file.moveFileTo(backup));
        assert(file.createDirectory().wasOk());
        // Favorite mutation must not ACK success or alter readback if disk fails.
        assert(catalog.entries().front().favorite);
        assert(!catalog.setFavorite(cached.key(),false));
        assert(file.isDirectory()); // Never delete a target directory on POSIX.
        const auto sentinel=file.getChildFile("must-survive.txt");
        assert(sentinel.replaceWithText("retain"));
        assert(catalog.addDirectory(folder).isEmpty()); // existing folder: async write
        waitForScan(catalog);
        assert(catalog.scanMessage().containsIgnoreCase("Could not save")&&sentinel.loadFileAsString()=="retain");
        assert(catalog.setListed(cached.key(),true).isNotEmpty());
        assert(catalog.find(cached.key())&&!catalog.findListed(cached.key()));
        assert(catalog.entries().front().favorite);
        assert(catalog.removeDirectory(folder.getFullPathName()).isNotEmpty());
        assert(customPath(catalog,folder.getFullPathName()));
        assert(catalog.addDirectory(second).isNotEmpty());
        assert(!customPath(catalog,second.getFullPathName())&&!catalog.busy());
        assert(catalog.setSystemDirectoryEnabled(system,true).isNotEmpty());
        assert(!systemEnabled(catalog,system));
        assert(catalog.restoreScanDirectories().isNotEmpty());
        assert(customPath(catalog,folder.getFullPathName())&&!systemEnabled(catalog,system));
        assert(file.deleteRecursively());
        assert(backup.moveFileTo(file));
        assert(catalog.setListed(cached.key(),true).isEmpty());
        assert(catalog.findListed(cached.key())==catalog.find(cached.key()));
        assert(catalog.setFavorite(cached.key(),false));
        assert(!catalog.entries().front().favorite);
        assert(catalog.removeDirectory(folder.getFullPathName()).isEmpty());
        assert(!customPath(catalog,folder.getFullPathName()));
        assert(catalog.entries().size()==1&&folder.isDirectory());
        assert(catalog.addDirectory(folder).isEmpty());
        waitForScan(catalog);
        assert(catalog.restoreScanDirectories().isEmpty());
        assert(!customPath(catalog,folder.getFullPathName())&&systemEnabled(catalog,system));
        assert(catalog.entries().size()==1&&catalog.entries().front().key()==cached.key());
        assert(folder.isDirectory());
    }
    {
        PluginCatalog catalog(studio);
        assert(!customPath(catalog,folder.getFullPathName()));
        assert(catalog.entries().size()==1&&catalog.entries().front().key()==cached.key());
        assert(!catalog.entries().front().favorite);
        assert(systemEnabled(catalog,systemPath(catalog)));
    }
    // Bulk removal matches path components, preserves files and descriptors,
    // and does not silently undo listing state at restart.
    {
        const auto nested = folder.getChildFile("Nested");
        const auto sibling = root.getChildFile("User VST Tools");
        assert(nested.createDirectory().wasOk() && sibling.createDirectory().wasOk());
        const auto keepFile = nested.getChildFile("Keep-on-disk.vst3");
        assert(keepFile.replaceWithText("fixture"));
        CatalogEntry inside = cached, siblingEntry = cached;
        inside.path = keepFile.getFullPathName();
        inside.favorite = true;
        siblingEntry.path = sibling.getChildFile("Unrelated.vst3").getFullPathName();
        auto seedBulk = std::make_unique<juce::DynamicObject>();
        juce::Array<juce::var> rows, folders;
        rows.add(inside.toVar()); rows.add(siblingEntry.toVar());
        folders.add(folder.getFullPathName());
        seedBulk->setProperty("items", juce::var(rows));
        seedBulk->setProperty("folders", juce::var(folders));
        assert(file.replaceWithText(juce::JSON::toString(juce::var(seedBulk.release()))));
        {
            PluginCatalog catalog(studio);
            assert(catalog.removeDirectory(sibling.getFullPathName(),true).isNotEmpty());
            assert(catalog.findListed(inside.key()));
            const auto backup = studio.getChildFile("bulk-backup.json");
            assert(file.moveFileTo(backup) && file.createDirectory().wasOk());
            assert(catalog.removeDirectory(folder.getFullPathName(),true).isNotEmpty());
            assert(catalog.findListed(inside.key()) && customPath(catalog,folder.getFullPathName()));
            assert(file.deleteRecursively() && backup.moveFileTo(file));
            assert(catalog.removeDirectory(folder.getFullPathName(),true).isEmpty());
            assert(!customPath(catalog,folder.getFullPathName()) && keepFile.existsAsFile());
            assert(catalog.find(inside.key()) && catalog.find(inside.key())->favorite);
            assert(!catalog.findListed(inside.key()) && catalog.findListed(siblingEntry.key()));
            const auto system = systemPath(catalog);
            assert(system.isNotEmpty() && catalog.removeDirectory(system,true).isEmpty());
            assert(!systemEnabled(catalog,system));
        }
        PluginCatalog catalog(studio);
        assert(catalog.find(inside.key()) && !catalog.findListed(inside.key()));
        assert(catalog.findListed(siblingEntry.key()) && keepFile.existsAsFile());
        assert(!systemEnabled(catalog,systemPath(catalog)));
    }
    // First-use discovery is bounded to one attempt for a genuinely empty
    // external inventory; never scan during ordinary construction/startup.
    // Disable system paths in this fixture so no installed vendors execute.
    const auto fresh=root.getChildFile("FreshStudio");
    {
        PluginCatalog catalog(fresh);
        assert(!catalog.busy()&&catalog.entries().empty());
        const auto rows=catalog.snapshot().getProperty("scanPaths",{});
        for(const auto& row:*rows.getArray())
            if(!bool(row.getProperty("custom",false)))
                assert(catalog.setSystemDirectoryEnabled(row.getProperty("path",{}).toString(),false).isEmpty());
        int scans=0;
        catalog.onChanged=[&] { if(catalog.busy()&&catalog.progress().getProperty("phase",{})==juce::var("discovering"))++scans; };
        catalog.scanDefaultsOnFirstUse();
        catalog.scanDefaultsOnFirstUse(); // repeated manager open during scan
        assert(catalog.busy());
        waitForScan(catalog);
        catalog.scanDefaultsOnFirstUse();
        assert(!catalog.busy()&&scans==1);
        assert(juce::JSON::parse(fresh.getChildFile("plugin-catalog.json"))
            .getProperty("defaultScanAttempted",{})==juce::var(true));
    }
    {
        PluginCatalog catalog(fresh);
        catalog.scanDefaultsOnFirstUse();
        assert(!catalog.busy()); // attempt survives restart even with no effects
        catalog.scanDefaults(); // explicit retry is never suppressed
        assert(catalog.busy());
        waitForScan(catalog);
    }
    // Real process stall: cancellation is nonblocking and preserves the
    // old catalog; a broad scan skips an unresponsive registered folder
    // and still inspects the next healthy one.
    const auto hung=root.getChildFile("HungScanFixture");
    assert(hung.createDirectory().wasOk());
    const auto started=hung.getChildFile("worker-started.txt");
    const auto cancelStudio=root.getChildFile("CancelStudio");
    assert(cancelStudio.createDirectory().wasOk());
    auto retained=std::make_unique<juce::DynamicObject>();
    juce::Array<juce::var> retainedItems,registered;
    retainedItems.add(cached.toVar());registered.add(hung.getFullPathName());registered.add(second.getFullPathName());
    retained->setProperty("items",juce::var(retainedItems));retained->setProperty("folders",juce::var(registered));
    assert(cancelStudio.getChildFile("plugin-catalog.json").replaceWithText(
        juce::JSON::toString(juce::var(retained.release()))));
    auto waitForChild=[&]{
        const auto until=juce::Time::getMillisecondCounter()+5000u;
        int messageTicks=0;
        while(!started.existsAsFile()&&juce::Time::getMillisecondCounter()<until){
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);++messageTicks;
        }
        assert(started.existsAsFile()&&messageTicks>0); // actual message loop remained responsive
    };
    auto waitOrphanExit=[&]{
       #if JUCE_WINDOWS
        const auto pid=static_cast<DWORD>(started.loadFileAsString().getLargeIntValue());
        if(auto process=OpenProcess(SYNCHRONIZE,FALSE,pid)){
            assert(WaitForSingleObject(process,2000)==WAIT_OBJECT_0);
            CloseHandle(process);
        }
       #else
        // Parent watchdog is also used by POSIX helpers; avoid a platform
        // specific process handle in this fixture.
        juce::Thread::sleep(400);
       #endif
    };
    {
        PluginCatalog catalog(cancelStudio);
        const auto rows=catalog.snapshot().getProperty("scanPaths",{});
        for(const auto& row:*rows.getArray())if(!bool(row.getProperty("custom",false)))
            assert(catalog.setSystemDirectoryEnabled(row.getProperty("path",{}).toString(),false).isEmpty());
        assert(catalog.addDirectory(hung).isEmpty());
        waitForChild();
        assert(catalog.busy()&&!catalog.mutating()&&catalog.canCancelScan()&&catalog.find(cached.key()));
        const auto cancelAt=std::chrono::steady_clock::now();
        catalog.cancelScan();
        waitForScan(catalog,3000);
        assert(std::chrono::steady_clock::now()-cancelAt<std::chrono::seconds(3));
        assert(catalog.find(cached.key())&&catalog.scanMessage().containsIgnoreCase("cancelled"));
        waitOrphanExit();
        assert(started.deleteFile());
        // Same registered folders; the first helper times out and the
        // following real empty directory is still observed.
        catalog.scanDefaults();
        waitForChild();
        waitForScan(catalog,20000);
        assert(catalog.find(cached.key())&&customPath(catalog,second.getFullPathName(),true));
        assert(catalog.scanMessage().containsIgnoreCase("Folder could not be scanned"));
        waitOrphanExit();
        assert(started.deleteFile());
    }
    {
        auto catalog=std::make_unique<PluginCatalog>(cancelStudio);
        assert(catalog->addDirectory(hung).isEmpty());waitForChild();
        const auto closeAt=std::chrono::steady_clock::now();
        catalog.reset();
        assert(std::chrono::steady_clock::now()-closeAt<std::chrono::milliseconds(250));
        waitOrphanExit();
    }
    // A cooperative cancellation of an active probe must remove its new
    // crash marker before releasing the lease. A previous real quarantine
    // remains authoritative even when the user cancels an explicit retry.
    const auto vendorFolder=root.getChildFile("VendorStall");
    assert(vendorFolder.createDirectory().wasOk());
    const auto module=vendorFolder.getChildFile("HungScanPlugin.vst3");
    assert(module.replaceWithText("stub, fixture worker deliberately stalls"));
    const auto modulePath=module.getFullPathName();
    const auto vendorStarted=vendorFolder.getChildFile("vendor-started.txt");
    auto runVendorCancel=[&](PluginCatalog& catalog,bool wasQuarantined){
        const auto until=juce::Time::getMillisecondCounter()+5000u;
        while(!vendorStarted.existsAsFile()&&juce::Time::getMillisecondCounter()<until)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        assert(vendorStarted.existsAsFile()&&armix::vst::ScanIsolation::blocked(modulePath));
        catalog.cancelScan();waitForScan(catalog,3000);
        assert(armix::vst::ScanIsolation::blocked(modulePath)==wasQuarantined);
        juce::InterProcessLock lease("ArSonMix-VST3-discovery-v1");
        assert(lease.enter(0));lease.exit();
        assert(vendorStarted.deleteFile());
    };
    {
        // Separate studio: only this explicitly chosen module, never a
        // commercial plugin or the previously registered hung folders.
        PluginCatalog catalog(root.getChildFile("VendorCancelStudio"));
        catalog.importVst3(module,false);
        runVendorCancel(catalog,false);
        const auto stamp=armix::vst::ScanIsolation::moduleStamp(module);
        assert(armix::vst::ScanIsolation::markFailure(modulePath,stamp));
        catalog.importVst3(module,false);
        runVendorCancel(catalog,true);
        assert(armix::vst::ScanIsolation::quarantineFile(modulePath).deleteFile());
    }
    assert(root.deleteRecursively());
    std::cout<<"PASS: real native chained scan retirement, scan-folder persistence, favorite rollback and restart\n";
}
