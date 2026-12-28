// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include "PortableWorkspace.h"
#include "PluginVault.h"
#include "FactoryFxRegistry.h"
#include "Vst3DescriptionCache.h"
#include <algorithm>
#if JUCE_WINDOWS
 #include <objbase.h>
#endif
#include <atomic>
#include <functional>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <string>
#include <utility>
#include <thread>
#include <cstdio>

// All callbacks run on JUCE's message thread. The scanner performs filesystem
// enumeration and plugin metadata discovery on a dedicated non-audio thread.
struct CatalogEntry
{
    juce::String path, name, vendor, category;
    int uid = 0;
    int variant = 0;
    bool favorite = false; // Portable user preference; never inferred from vendor scanner.
    bool hidden = false; // A user-removed listing; keep the descriptor for saved sessions.
    bool factory = false; // Verified app-managed binary, not user Vault.
    juce::String factoryProductId;
    juce::String factoryArtifactSha256; // Reviewed binary SHA; validated by Registry before reuse.

    juce::String key() const { return path + "|" + juce::String (uid) + "|" + juce::String (variant); }

    juce::var toVar() const
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("id", key());
        o->setProperty ("path", path);
        o->setProperty ("name", name);
        o->setProperty ("vendor", vendor);
        o->setProperty ("category", category);
        o->setProperty ("uid", uid);
        o->setProperty ("variant", variant);
        o->setProperty ("favorite", favorite);
        o->setProperty ("hidden", hidden);
        o->setProperty ("source", factory ? "factory" : "user");
        if (factory)
        {
            o->setProperty ("factoryProductId", factoryProductId);
            o->setProperty ("factoryArtifactSha256", factoryArtifactSha256);
        }
        return juce::var (o.release());
    }

    static CatalogEntry fromVar (const juce::var& v)
    {
        CatalogEntry e;
        e.path = v.getProperty ("path", {}).toString();
        e.name = v.getProperty ("name", {}).toString();
        e.vendor = v.getProperty ("vendor", {}).toString();
        e.category = v.getProperty ("category", {}).toString();
        e.uid = static_cast<int> (v.getProperty ("uid", 0));
        e.variant = static_cast<int> (v.getProperty ("variant", 0));
        e.favorite = static_cast<bool> (v.getProperty ("favorite", false));
        e.hidden = v.getProperty ("hidden", {}) == juce::var (true);
        e.factory = v.getProperty ("source", {}).toString() == "factory";
        e.factoryProductId = v.getProperty ("factoryProductId", {}).toString();
        e.factoryArtifactSha256 = v.getProperty ("factoryArtifactSha256", {}).toString();
        return e;
    }
};

class PluginCatalog final : private juce::Timer
{
public:
    using Callback = std::function<void()>;
    explicit PluginCatalog (juce::File dataFolder)
        : dataFolder_ (std::move (dataFolder))
    {
        dataFolder_.createDirectory();
        load();
    }

    ~PluginCatalog()
    {
        stopTimer();
        if (worker_) worker_->cancel.store(true,std::memory_order_release);
        // The detached supervisor owns its job data, not the catalog or a
        // JUCE component. No message-loop callback or join on shutdown.
    }

    static bool isWorker(const juce::StringArray& args);
    static int worker(const juce::StringArray& args);

    const std::vector<CatalogEntry>& entries() const noexcept { return entries_; }
    bool busy() const noexcept { return scanning_.load(); }
    // Metadata scans do not own any live mixer state or existing VST file.
    // Only an explicit copy/import transaction is a library mutation fence.
    bool mutating() const noexcept { return busy()&&copyMutation_; }
    bool discoveryActive() const noexcept { return busy()&&!catalogWriting_; }
    bool factoryPending() const noexcept { return busy()&&factoryMutation_; }
    void yieldDiscoveryForMixerIntent(){if(!mutating()&&!factoryPending())cancelScan();}
    bool canCancelScan() const noexcept { return busy()&&!catalogWriting_&&worker_&&!worker_->cancel.load(); }
    void cancelScan()
    {
        if (!canCancelScan()) return;
        initialScanRequested_ = false;
        worker_->cancel.store(true,std::memory_order_release);
        scanMessage_ = "Cancelling VST3 scan...";
        if(onChanged)onChanged();
    }
    juce::String scanMessage() const { return scanMessage_; }
    // Real scan counters. Enumeration has no known denominator; only report
    // a percentage after candidate discovery has finished.
    juce::var progress() const
    {
        auto result = std::make_unique<juce::DynamicObject>();
        const auto phase = phase_.load (std::memory_order_acquire);
        const auto total = total_.load (std::memory_order_relaxed);
        result->setProperty ("active", busy());
        result->setProperty ("phase", phase == 1 ? "discovering" :
                                        phase == 2 ? "inspecting" : phase == 3 ? "saving" : "done");
        result->setProperty ("done", completed_.load (std::memory_order_relaxed));
        result->setProperty ("total", total);
        result->setProperty ("found", found_.load (std::memory_order_relaxed));
        result->setProperty ("reported", scanReported_);
        result->setProperty ("issues", scanIssues_);
        {
            const juce::ScopedLock lock (progressLock_);
            result->setProperty ("current", current_);
        }
        return juce::var (result.release());
    }
    Callback onChanged;

    juce::String addDirectory (const juce::File& folder)
    {
        if (busy()) return "Wait for the current VST3 scan to finish.";
        if (folder == juce::File{} || !juce::File::isAbsolutePath(folder.getFullPathName()) ||
            folder.hasFileExtension (".vst3"))
            return "Choose a folder containing VST3 plug-ins.";
        // Never stat a user-selected/mapped/network path on CONTROL.
        // The isolated folder enumerator records the observed availability.
        const auto path = folder.getFullPathName();
        const auto ignoreCase = !juce::File::areFileNamesCaseSensitive();
        if (defaultFolders_.contains (path, ignoreCase))
        {
            const auto error = setSystemDirectoryEnabled (path, true);
            if (error.isNotEmpty()) return error;
            if (busy()) return "Wait for the current VST3 scan to finish.";
        }
        else if (! customFolders_.contains (path, ignoreCase))
        {
            customFolders_.add (path);
            if (! save())
            {
                customFolders_.remove (customFolders_.size() - 1);
                return "Could not save the scan folder settings.";
            }
        }
        scan ({ path });
        return {};
    }

    juce::String removeDirectory (const juce::String& path, bool unlistPlugins = false)
    {
        if (busy()) return "Wait for the current VST3 scan to finish.";
        if (unlistPlugins) return removeDirectoryAndUnlist (path);
        const auto index = customFolders_.indexOf (path, !juce::File::areFileNamesCaseSensitive());
        if (index < 0 || defaultFolders_.contains (path, !juce::File::areFileNamesCaseSensitive()))
            return "Only a registered custom scan folder can be removed.";
        const auto registeredPath = customFolders_[index];
        customFolders_.remove (index);
        if (! save())
        {
            customFolders_.insert (index, registeredPath);
            return "Could not save the scan folder settings.";
        }
        // Removal changes future scan scope. Existing rack, catalog and
        // favorite identities remain valid while the actual modules exist.
        scanMessage_ = "Scan folder removed. Plugin files and existing inserts kept.";
        if (onChanged) onChanged();
        return {};
    }

    // Update scan scope and listing in one persisted transaction. Keep descriptors
    // and favorite flags for saved sessions, and never delete or unload modules.
    juce::String removeDirectoryAndUnlist (const juce::String& path)
    {
        if(busy())return "Wait for the current VST3 scan to finish.";
        const auto ignoreCase = !juce::File::areFileNamesCaseSensitive();
        const auto system = defaultFolders_.indexOf (path, ignoreCase);
        const auto custom = customFolders_.indexOf (path, ignoreCase);
        if (system < 0 && custom < 0) return "Unknown VST3 scan folder.";
        const juce::File root (system >= 0 ? defaultFolders_[system] : customFolders_[custom]);
        const auto previousCustom = customFolders_;
        const auto previousDisabled = disabledSystemFolders_;
        std::vector<std::size_t> changed;
        for (std::size_t i = 0; i < entries_.size(); ++i)
        {
            const auto& entry = entries_[i];
            if (!entry.factory && !entry.hidden && juce::File::isAbsolutePath (entry.path)
                && juce::File (entry.path).isAChildOf (root))
                changed.push_back (i);
        }
        if (system >= 0) disabledSystemFolders_.addIfNotAlreadyThere (defaultFolders_[system], ignoreCase);
        else customFolders_.remove (custom);
        for (const auto i : changed) entries_[i].hidden = true;
        if (!save())
        {
            customFolders_ = previousCustom;
            disabledSystemFolders_ = previousDisabled;
            for (const auto i : changed) entries_[i].hidden = false;
            return "Could not save the scan folder and VST3 listings.";
        }
        scanMessage_ = (system >= 0 ? juce::String ("Scan folder disabled. ") : juce::String ("Scan folder removed. "))
            + juce::String (changed.size()) + " VST3 listings removed. Files and existing inserts kept.";
        if (onChanged) onChanged();
        return {};
    }

    // System paths are discovered by JUCE; only explicit exclusions are
    // persisted. Older catalogs with no exclusions retain their former scope.
    juce::String setSystemDirectoryEnabled (const juce::String& path, bool enabled)
    {
        if (busy()) return "Wait for the current VST3 scan to finish.";
        const auto ignoreCase = !juce::File::areFileNamesCaseSensitive();
        const auto systemIndex = defaultFolders_.indexOf (path, ignoreCase);
        if (systemIndex < 0) return "Unknown system scan folder.";
        const auto canonical = defaultFolders_[systemIndex];
        const auto index = disabledSystemFolders_.indexOf (canonical, ignoreCase);
        if ((index < 0) == enabled) { if (onChanged) onChanged(); return {}; }
        const auto previous = disabledSystemFolders_;
        if (enabled) disabledSystemFolders_.remove (index);
        else disabledSystemFolders_.add (canonical);
        if (! save())
        {
            disabledSystemFolders_ = previous;
            return "Could not save the scan folder settings.";
        }
        if (onChanged) onChanged();
        return {};
    }

    juce::String restoreScanDirectories()
    {
        if (busy()) return "Wait for the current VST3 scan to finish.";
        const auto previousCustom = customFolders_;
        const auto previousDisabled = disabledSystemFolders_;
        customFolders_.clear();
        disabledSystemFolders_.clear();
        if (! save())
        {
            customFolders_ = previousCustom;
            disabledSystemFolders_ = previousDisabled;
            return "Could not save the scan folder settings.";
        }
        // Only future scan scope changes. No file, descriptor, favorite,
        // active processor or rack is touched.
        if (onChanged) onChanged();
        return {};
    }

    void scanFactoryIfPresent()
    {
        // Fast existence check; all manifest hashing and VST discovery run on worker.
        if (! busy() && armix::factory::Registry::manifestAt (
                armix::factory::Registry::executableRoot()).existsAsFile())
            scan ({}, false, true);
    }

    // The first actual Plugin Manager visit is a sensible discovery point,
    // not mixer startup. A saved library or an earlier default scan (even
    // an empty inventory) avoids repeated background scans on every visit.
    void scanDefaultsOnFirstUse()
    {
        if (defaultScanAttempted_ || std::any_of(entries_.begin(), entries_.end(),
                [](const CatalogEntry& entry) { return !entry.factory; })) return;
        if (busy()) { initialScanRequested_ = true; return; }
        scanDefaultFolders(false);
    }

    void scanDefaults()
    {
        // User's explicit Scan VST3 command; retry each quarantined module
        // once in the existing isolated worker. Automatic/cache/restore
        // paths never retry quarantined native modules.
        scanDefaultFolders(true);
    }

private:
    void scanDefaultFolders(bool explicitRetry)
    {
        if (busy()) return;
        juce::StringArray paths;
        const auto ignoreCase = !juce::File::areFileNamesCaseSensitive();
        for (const auto& path : defaultFolders_)
            if (! disabledSystemFolders_.contains (path, ignoreCase)) paths.add (path);
        for (const auto& path : customFolders_)
            if (! defaultFolders_.contains (path, ignoreCase))
                paths.addIfNotAlreadyThere (path, ignoreCase);
        // A Waves Central repair can change vendor payloads without
        // changing the installed WaveShell itself. Explicit retry is allowed
        // under the same cancellation, timeout and quarantine rules.
        defaultScanInFlight_ = true;
        scan (paths, false, false, explicitRetry);
        if (!busy()) defaultScanInFlight_ = false;
    }

public:
    // Direct VST3 file/bundle import (no forced recursive system scan).
    // Native .dll is legacy VST2 and is deliberately not mislabeled as VST3.
    void importVst3 (const juce::File& file, bool copyToVault = true)
    {
        if (busy()) return;
        if (file == juce::File{} || ! file.hasFileExtension (".vst3"))
        {
            scanMessage_ = "Choose a .vst3 file or bundle. Legacy VST2 .dll is not supported.";
            if (onChanged) onChanged();
            return;
        }
        // The selected VST3 is copied on Scanner's non-audio thread.
        // Keep the original filename/bundle/resources and scan ONLY this copy.
        scan (juce::StringArray { file.getFullPathName() }, copyToVault);
    }

    bool builtInFavorite (const juce::String& id) const { return builtInFavorites_.contains (id); }
    bool builtInHidden (const juce::String& id) const { return hiddenBuiltIns_.contains (id); }

    // The host validates the built-in identity against its canonical registry.
    bool setBuiltInPreference (const juce::String& id, bool value, bool listing)
    {
        if(catalogWriting_) return false;
        auto& set = listing ? hiddenBuiltIns_ : builtInFavorites_;
        const bool enabled = listing ? !value : value;
        if (set.contains (id) == enabled) return true;
        auto previous = set;
        if (enabled) set.add (id);
        else set.removeString (id);
        if (!save()) { set = std::move (previous); return false; }
        if (onChanged) onChanged();
        return true;
    }

    // Preference writes only on the JUCE message thread, never during DSP processing.
    // Stored alongside each catalog variant so the Studio backup carries favorites.
    bool setFavorite (const juce::String& id, bool favorite)
    {
        if(catalogWriting_) return false;
        for (auto& entry : entries_)
            if (entry.key() == id)
            {
                if (entry.favorite == favorite) return true;
                const auto previousFavorite = entry.favorite;
                const auto previousFactoryFavorites = factoryFavorites_;
                entry.favorite = favorite;
                if (entry.factory)
                {
                    if (favorite) factoryFavorites_.addIfNotAlreadyThere (entry.factoryProductId);
                    else factoryFavorites_.removeString (entry.factoryProductId);
                }
                if (! save())
                {
                    entry.favorite = previousFavorite;
                    factoryFavorites_ = previousFactoryFavorites;
                    if (onChanged) onChanged(); // publish authoritative rollback
                    return false;
                }
                if (onChanged) onChanged();
                return true;
            }
        return false;
    }

    // Remove from the searchable library, not from the filesystem or rack.
    // The same descriptor still resolves for session/preset recall.
    juce::String setListed (const juce::String& id, bool listed)
    {
        if (busy()) return "Wait for the current VST3 scan to finish.";
        const auto it = std::find_if (entries_.begin(), entries_.end(),
            [&] (const CatalogEntry& e) { return !e.factory && e.key() == id; });
        if (it == entries_.end()) return "The user VST3 listing is no longer available.";
        const bool before = it->hidden;
        if (before == !listed) return {};
        it->hidden = !listed;
        if (!save())
        {
            it->hidden = before;
            return "Could not save the VST3 listing.";
        }
        scanMessage_ = listed ? "VST3 restored to the list."
                              : "VST3 removed from the list. Files and existing inserts kept.";
        if (onChanged) onChanged();
        return {};
    }

    const CatalogEntry* findListed (const juce::String& id) const
    {
        const auto* entry = find (id);
        return entry && !entry->hidden ? entry : nullptr;
    }

    const CatalogEntry* find (const juce::String& id) const
    {
        for (const auto& entry : entries_)
            if (entry.key() == id)
                return &entry;
        return nullptr;
    }

    juce::var snapshot(bool includeScanFolders=true) const
    {
        auto o = std::make_unique<juce::DynamicObject>();
        juce::Array<juce::var> list;
        for (const auto& entry : entries_)
            list.add (entry.toVar());
        o->setProperty ("items", juce::var (list));
        if(includeScanFolders)
        {
            juce::Array<juce::var> folders;
            const auto addFolder = [this,&folders] (const juce::String& path, bool custom, bool enabled)
            {
                auto row = std::make_unique<juce::DynamicObject>();
                row->setProperty ("path", path);
                row->setProperty ("custom", custom);
                row->setProperty ("enabled", enabled);
                const auto key=folderKey(path);
                const auto observed=folderAvailability_.find(key);
                row->setProperty ("availabilityKnown", observed!=folderAvailability_.end());
                row->setProperty ("available", observed!=folderAvailability_.end()&&observed->second);
                folders.add (juce::var (row.release()));
            };
            for (const auto& path : defaultFolders_)
                addFolder (path, false, !disabledSystemFolders_.contains (
                    path, !juce::File::areFileNamesCaseSensitive()));
            for (const auto& path : customFolders_)
                if (! defaultFolders_.contains (path, !juce::File::areFileNamesCaseSensitive()))
                    addFolder (path, true, true);
            o->setProperty ("scanPaths", juce::var (folders));
        }
        o->setProperty ("scanning", busy());
        o->setProperty ("mutating", mutating());
        o->setProperty ("canCancel", canCancelScan());
        juce::String message=scanMessage_;
        if(busy()&&!catalogWriting_&&canCancelScan()) {
            if(total_.load()>0)
                message << " " << completed_.load() << "/" << total_.load();
            const juce::ScopedLock lock(progressLock_);
            if(current_.isNotEmpty()) message << " | " << current_;
        }
        o->setProperty ("message", message);
        o->setProperty ("count", static_cast<int> (entries_.size()));
        return juce::var (o.release());
    }

private:
    // One cancellable scan job retains only plain job data. Potentially
    // blocking filesystem and vendor operations run in the coordinator (and
    // its folder/module helpers), never inside a GUI-owned JUCE thread.
    static std::string folderKey(const juce::String& path) {
        return (juce::File::areFileNamesCaseSensitive()?path:path.toLowerCase()).toStdString();
    }
    // JUCE's replaceWithText can remove an empty target directory on POSIX.
    // Catalogue metadata must never replace directories or links, and the
    // same safe writer must service CONTROL preferences and worker receipts.
    static bool replaceCatalogFile(const juce::File& file,const juce::String& text)
    {
        if(file.isDirectory()||file.isSymbolicLink())return false;
       #if JUCE_WINDOWS
        return file.replaceWithText(text);
       #else
        juce::TemporaryFile stage(file);
        {
            auto output=stage.getFile().createOutputStream();
            if(!output||!output->openedOk()||
               !output->write(text.toRawUTF8(),text.getNumBytesAsUTF8()))return false;
            output->flush();
            if(output->getStatus().failed())return false;
        }
        // Same-directory POSIX rename atomically replaces a regular file, but
        // cannot remove a directory even if the destination changes mid-write.
        if(file.isSymbolicLink())return false;
        return std::rename(stage.getFile().getFullPathName().toRawUTF8(),
                           file.getFullPathName().toRawUTF8())==0;
       #endif
    }

    struct Scanner final
    {
        using Isolation=armix::vst::ScanIsolation;
        static constexpr auto scanFlag="--arsonmix-vst3-catalog-worker";
        static constexpr auto folderFlag="--arsonmix-vst3-folder-worker";
        static constexpr auto scanPrefix="arsonmix-vst3-catalog-";
        static constexpr auto folderPrefix="arsonmix-vst3-folders-";
        static constexpr int maxEntries=16384,maxPaths=256,maxFolderEntries=100000;
        static constexpr int maxReceiptBytes=32*1024*1024;
        static constexpr int folderBudgetMs=10000;
        juce::File dataFolder;
        juce::StringArray paths;
        bool copyToVault=false,factoryOnly=false,retryQuarantined=false,writeOnly=false;
        juce::String persistText;
        std::atomic<bool> cancel{false},done{false};
        bool success=false,cancelled=false;
        std::vector<CatalogEntry> results;
        std::unordered_map<std::string,std::optional<bool>> availability;
        juce::String errors;
        std::atomic<int> phase{1},completed{0},total{0},foundCount{0};
        juce::CriticalSection statusLock;
        juce::String current;
        int seq=0;
        struct Cleanup { juce::File path; ~Cleanup(){path.deleteRecursively();} };

        static bool nonceValid(const juce::String& nonce) {
            return nonce.length()==32&&nonce.retainCharacters("0123456789abcdefABCDEF")==nonce;
        }
        static juce::String newNonce(){return juce::Uuid().toString().removeCharacters("-{}");}
        static juce::File workDir(const char* prefix,const juce::String& nonce){
            return juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getChildFile(juce::String(prefix)+nonce);
        }
        static bool readJson(const juce::File& file,int limit,juce::var& result) {
            juce::String text;
            if(!armix::storage::BoundedDataInput::text(file,limit,text)||
               !armix::storage::BoundedDataInput::jsonStructure(text))return false;
            result=juce::JSON::parse(text);
            return result.isObject();
        }
        static bool writeJson(const juce::File& file,juce::var value,int limit=maxReceiptBytes) {
            const auto text=juce::JSON::toString(value,true);
            return text.getNumBytesAsUTF8()<=static_cast<size_t>(limit)&&file.replaceWithText(text);
        }
        static bool validPath(const juce::String& path){
            return path.isNotEmpty()&&path.length()<=4096&&juce::File::isAbsolutePath(path);
        }
        static bool start(const std::shared_ptr<Scanner>& job) {
            try {
                std::thread([job]{
                    try { job->supervise(); }
                    catch(...) { job->success=false;job->errors="VST3 scan worker failed; previous catalog preserved."; }
                    job->done.store(true,std::memory_order_release);
                }).detach();
                return true;
            }catch(...) {return false;}
        }

        static int folderWorker(const juce::StringArray& args) {
            if(args.size()!=4||!validPath(args[1])||!nonceValid(args[2])||
               !Isolation::validProcessToken(args[3]))return 2;
            const auto dir=workDir(folderPrefix,args[2]);
            if(!dir.isDirectory()||dir.isSymbolicLink()||dir.getChildFile("result.json").exists())return 2;
            Isolation::childWatchdog(folderBudgetMs+5000,args[3]);
           #if JUCE_WINDOWS
            (void)SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
           #endif
            const juce::File root(args[1]);
            const bool available=root.isDirectory();
            juce::Array<juce::var> items;
            std::vector<juce::File> pending;
            if(available)pending.push_back(root);
            int visited=0;
            while(!pending.empty()) {
                auto folder=std::move(pending.back());pending.pop_back();
                for(const auto& item:juce::RangedDirectoryIterator(folder,false,"*",
                         juce::File::findFilesAndDirectories,juce::File::FollowSymlinks::no)) {
                    if(++visited>maxFolderEntries)return 3;
                    const auto file=item.getFile();
                    if(file.hasFileExtension("vst3")){
                        // A .vst3 bundle is one candidate; never descend into
                        // Contents or arbitrary folders behind symlinks.
                        if(items.size()>=static_cast<int>(maxEntries)||!validPath(file.getFullPathName()))return 3;
                        items.add(file.getFullPathName());
                    } else if(item.isDirectory()&&!file.isSymbolicLink()) pending.push_back(file);
                }
            }
            auto result=std::make_unique<juce::DynamicObject>();
            result->setProperty("nonce",args[2]);result->setProperty("root",args[1]);
            result->setProperty("available",available);result->setProperty("items",juce::var(items));
            return writeJson(dir.getChildFile("result.json"),juce::var(result.release()))?0:4;
        }

        static Isolation::Outcome enumerateFolder(const juce::File& root,juce::StringArray& candidates,
                                                    bool& available,const Isolation::Cancel& cancel={}) {
            const auto nonce=newNonce();const auto dir=workDir(folderPrefix,nonce);
            if(dir.exists()||dir.createDirectory().failed())return Isolation::Outcome::unavailable;
            Cleanup cleanup{dir};
            const auto exe=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
            const auto result=Isolation::launchAndWait({exe,folderFlag,root.getFullPathName(),nonce,
                                                      Isolation::processToken()},folderBudgetMs,cancel);
            if(result!=Isolation::Outcome::ok)return result;
            juce::var receipt;
            if(!readJson(dir.getChildFile("result.json"),maxReceiptBytes,receipt)||
               receipt.getProperty("nonce",{})!=juce::var(nonce)||
               receipt.getProperty("root",{})!=juce::var(root.getFullPathName())||
               !receipt.getProperty("available",{}).isBool())return Isolation::Outcome::failed;
            const auto list=receipt.getProperty("items",{});
            const auto* rows=list.getArray();
            if(!rows||rows->size()>static_cast<int>(maxEntries))return Isolation::Outcome::failed;
            juce::StringArray parsed;
            for(const auto& row:*rows) {
                if(!row.isString()||!validPath(row.toString()))return Isolation::Outcome::failed;
                const juce::File file(row.toString());
                if(!file.isAChildOf(root)||!file.hasFileExtension("vst3"))return Isolation::Outcome::failed;
                parsed.addIfNotAlreadyThere(file.getFullPathName(),!juce::File::areFileNamesCaseSensitive());
            }
            candidates=std::move(parsed);available=bool(receipt.getProperty("available",false));
            return Isolation::Outcome::ok;
        }
        void publishProgress(const juce::File& dir,const juce::String& nonce,int nextPhase,
                             int nextCompleted,int nextTotal,int nextFound,const juce::String& name) {
            auto p=std::make_unique<juce::DynamicObject>();
            p->setProperty("nonce",nonce);p->setProperty("seq",++seq);
            p->setProperty("phase",nextPhase);p->setProperty("done",nextCompleted);
            p->setProperty("total",nextTotal);p->setProperty("found",nextFound);
            p->setProperty("current",name.substring(0,512));
            if(!writeJson(dir.getChildFile("progress.json"),juce::var(p.release()),8192))std::_Exit(5);
        }
        bool readProgress(const juce::File& dir,const juce::String& nonce,int& lastSeq) {
            juce::var p;
            if(!readJson(dir.getChildFile("progress.json"),8192,p)||p.getProperty("nonce",{})!=juce::var(nonce))return false;
            const auto next=static_cast<int>(p.getProperty("seq",0));
            if(next<=lastSeq)return false;
            const auto nextPhase=static_cast<int>(p.getProperty("phase",0)),
                nextDone=static_cast<int>(p.getProperty("done",-1)),nextTotal=static_cast<int>(p.getProperty("total",-1)),
                nextFound=static_cast<int>(p.getProperty("found",-1));
            if(nextPhase<1||nextPhase>3||nextDone<0||nextTotal<nextDone||
               nextTotal>maxFolderEntries||nextFound<0||nextFound>static_cast<int>(maxEntries))return false;
            phase.store(nextPhase);completed.store(nextDone);total.store(nextTotal);foundCount.store(nextFound);
            {const juce::ScopedLock lock(statusLock);current=p.getProperty("current",{}).toString().substring(0,512);}
            lastSeq=next;return true;
        }

        void supervise() {
            const auto nonce=newNonce();const auto dir=workDir(scanPrefix,nonce);
            if(dir.exists()||dir.createDirectory().failed()){errors="Could not prepare VST3 scan.";return;}
            Cleanup cleanup{dir};
            auto request=std::make_unique<juce::DynamicObject>();
            request->setProperty("nonce",nonce);
            request->setProperty("parent",Isolation::processToken());
            request->setProperty("workspace",dataFolder.getFullPathName());
            juce::Array<juce::var> folders;
            for(const auto& path:paths)folders.add(path);
            request->setProperty("paths",juce::var(folders));
            request->setProperty("copy",copyToVault);request->setProperty("factory",factoryOnly);
            request->setProperty("retry",retryQuarantined);request->setProperty("write",writeOnly);
            if(writeOnly)request->setProperty("catalog",persistText);
            if(!writeJson(dir.getChildFile("request.json"),juce::var(request.release()),maxReceiptBytes*2)){
                errors="Could not prepare VST3 scan request.";return;
            }
            if(cancel.load(std::memory_order_acquire)){cancelled=true;return;}
            const auto exe=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
            juce::ChildProcess child;
            if(!child.start(juce::StringArray{exe,scanFlag,nonce},0)){errors="Could not start isolated VST3 scanner.";return;}
            struct ChildCleanup {
                juce::ChildProcess& child;
                ~ChildCleanup(){if(child.isRunning()){child.kill();child.waitForProcessToFinish(1000);}}
            } cleanupChild{child};
            auto lastProgress=std::chrono::steady_clock::now();
            int lastSeq=0;
            std::optional<std::chrono::steady_clock::time_point> cancelSent;
            const auto cancelFile=dir.getChildFile("cancel.request");
            while(child.isRunning()) {
                if(readProgress(dir,nonce,lastSeq))lastProgress=std::chrono::steady_clock::now();
                const bool stopping=cancel.load(std::memory_order_acquire);
                const auto now=std::chrono::steady_clock::now();
                // Cooperative cancel first lets the module probe terminate,
                // release its discovery lease and remove a transient marker.
                // Force only this coordinator process as a bounded fallback
                // for genuinely stuck filesystem work (never a JUCE thread).
                bool cancelSignalFailed=false;
                if(stopping&&!cancelSent){
                    cancelSent=now;cancelSignalFailed=!cancelFile.replaceWithText(nonce);
                }
                const bool cancelOverdue=cancelSent&&now-*cancelSent>=std::chrono::milliseconds(1500);
                const auto stalled=now-lastProgress>=std::chrono::seconds(copyToVault?120:45);
                if(cancelSignalFailed||cancelOverdue||(!stopping&&stalled)) {
                    if(child.isRunning()){child.kill();child.waitForProcessToFinish(1000);}
                    cancelled=stopping;
                    if(!stopping)errors="VST3 scan stopped: no progress. Previous catalog preserved.";
                    return;
                }
                juce::Thread::sleep(100);
            }
            if(cancel.load(std::memory_order_acquire)){cancelled=true;return;}
            juce::var receipt;
            if(child.getExitCode()!=0||!readJson(dir.getChildFile("result.json"),maxReceiptBytes,receipt)||
               receipt.getProperty("nonce",{})!=juce::var(nonce)||
               receipt.getProperty("write",{})!=juce::var(writeOnly)){
                errors=writeOnly?"Could not save the VST3 catalog.":"Isolated VST3 scanner stopped; previous catalog preserved.";
                return;
            }
            if(writeOnly){success=receipt.getProperty("ok",{})==juce::var(true);return;}
            auto list=receipt.getProperty("items",{}),foldersResult=receipt.getProperty("folders",{});
            const auto* items=list.getArray();const auto* folderRows=foldersResult.getArray();
            if(!items||items->size()>static_cast<int>(maxEntries)||!folderRows||folderRows->size()>maxPaths){
                errors="Invalid VST3 scan receipt; previous catalog preserved.";return;
            }
            std::vector<CatalogEntry> parsed;
            parsed.reserve(static_cast<size_t>(items->size()));
            for(const auto& item:*items) {
                if(!item.isObject()){errors="Invalid VST3 scan entry.";return;}
                auto e=CatalogEntry::fromVar(item);
                if(!validPath(e.path)||!e.path.endsWithIgnoreCase(".vst3")||e.name.isEmpty()||
                   e.name.length()>512||e.vendor.length()>512||e.category.length()>512||
                   e.variant<0||e.variant>=Isolation::maxDescriptions||e.factory!=factoryOnly||
                   (e.factory&&(e.factoryProductId.isEmpty()||e.factoryArtifactSha256.length()!=64))){
                    errors="Invalid VST3 scan entry.";return;
                }
                parsed.push_back(std::move(e));
            }
            for(const auto& row:*folderRows) {
                const auto key=row.getProperty("path",{}).toString();
                const auto value=row.getProperty("available",{});
                if(!validPath(key)||(!value.isBool()&&!value.isVoid())){errors="Invalid VST3 folder receipt.";return;}
                availability[folderKey(key)]=value.isBool()?std::optional<bool>(bool(value)):std::nullopt;
            }
            results=std::move(parsed);
            errors=receipt.getProperty("error",{}).toString().substring(0,32768);
            (void)readProgress(dir,nonce,lastSeq);
            success=true;
        }

        static int scanWorker(const juce::StringArray& args) {
            if(args.size()!=2||!nonceValid(args[1]))return 2;
            const auto nonce=args[1];const auto dir=workDir(scanPrefix,nonce);
            if(!dir.isDirectory()||dir.isSymbolicLink()||dir.getChildFile("result.json").exists())return 2;
            juce::var r;
            if(!readJson(dir.getChildFile("request.json"),maxReceiptBytes*2,r)||
               r.getProperty("nonce",{})!=juce::var(nonce))return 2;
            const auto parent=r.getProperty("parent",{}).toString(),workspace=r.getProperty("workspace",{}).toString();
            const auto folders=r.getProperty("paths",{});
            if(!Isolation::validProcessToken(parent)||!validPath(workspace)||!folders.isArray()||
               folders.getArray()->size()>maxPaths)return 2;
            Isolation::childWatchdog(0,parent); // parent-lifetime, not total scan duration
           #if JUCE_WINDOWS
            (void)SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
            const auto hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
            struct Com { HRESULT hr;~Com(){if(SUCCEEDED(hr))CoUninitialize();} } apartment{hr};
           #endif
            Scanner job;
            job.dataFolder=juce::File(workspace);
            for(const auto& value:*folders.getArray()){
                if(!value.isString()||!validPath(value.toString()))return 2;
                job.paths.add(value.toString());
            }
            for(const auto* key:{"copy","factory","retry","write"})
                if(!r.getProperty(key,{}).isBool())return 2;
            job.copyToVault=bool(r.getProperty("copy",false));job.factoryOnly=bool(r.getProperty("factory",false));
            job.retryQuarantined=bool(r.getProperty("retry",false));job.writeOnly=bool(r.getProperty("write",false));
            if(job.copyToVault&&job.paths.size()!=1)return 2;
            if(job.factoryOnly&&(!job.paths.isEmpty()||job.copyToVault))return 2;
            auto result=std::make_unique<juce::DynamicObject>();
            result->setProperty("nonce",nonce);result->setProperty("write",job.writeOnly);
            if(job.writeOnly) {
                const auto payload=r.getProperty("catalog",{});
                if(!payload.isString()||payload.toString().getNumBytesAsUTF8()>maxReceiptBytes||
                   !armix::storage::BoundedDataInput::jsonStructure(payload.toString()))return 2;
                job.publishProgress(dir,nonce,3,0,0,0,"Saving catalog");
                result->setProperty("ok",replaceCatalogFile(job.dataFolder.getChildFile("plugin-catalog.json"),payload.toString()));
            } else {
                job.executeScan(dir,nonce);
                if(dir.getChildFile("cancel.request").existsAsFile())return 0; // parent discards the scan
                juce::Array<juce::var> items,observations;
                for(const auto& e:job.results)items.add(e.toVar());
                for(const auto& [path,available]:job.availability){
                    auto row=std::make_unique<juce::DynamicObject>();
                    row->setProperty("path",juce::String(path));row->setProperty("available",available?juce::var(*available):juce::var{});
                    observations.add(juce::var(row.release()));
                }
                result->setProperty("items",juce::var(items));result->setProperty("folders",juce::var(observations));
                result->setProperty("error",job.errors.substring(0,32768));
            }
            return writeJson(dir.getChildFile("result.json"),juce::var(result.release()))?0:5;
        }

        void executeScan(const juce::File& dir,const juce::String& nonce) {
            const auto cancelPath=dir.getChildFile("cancel.request");
            const auto shouldCancel=[cancelPath]{return cancelPath.existsAsFile();};
            auto& found=results;
            juce::VST3PluginFormat format;
            juce::StringArray allCandidates;
            std::unordered_set<std::string> candidateKeys;
            bool candidateLimit=false;
            auto appendCandidate=[&](const juce::String& path){
                if(allCandidates.size()>=static_cast<int>(maxEntries)){candidateLimit=true;return;}
                if(candidateKeys.insert(folderKey(path)).second)allCandidates.add(path);
            };
            auto& importErrors=errors;
            const auto factory = factoryOnly
                ? armix::factory::Registry::discover (armix::factory::Registry::executableRoot(), true)
                : armix::factory::Discovery{};
            if (factoryOnly)
            {
                if (! factory.ok()) importErrors = factory.error;
                else importErrors = factory.warnings.joinIntoString (" | ");
            }
            // The cache is metadata ONLY. Verified binaries/resources are rehashed
            // first by Registry on this worker; a cache file cannot authorise FX.
            juce::var cachedFactory;
            if (factoryOnly && factory.ok())
            {
                const auto file = dataFolder.getChildFile ("plugin-catalog.json");
                if (file.existsAsFile() && file.getSize() <= 128 * 1024)
                    cachedFactory = juce::JSON::parse (file);
            }
            const auto cachedItems = cachedFactory.getProperty ("verifiedFactory", {});
            const auto* verifiedCache = cachedItems.getArray();
            // 1. Enumerate candidates. Total cannot be estimated here.
            publishProgress(dir,nonce,1,0,0,0,"Discovering folders");
            if (factoryOnly && factory.ok())
                for (const auto& item : factory.candidates)
                    appendCandidate(item.path);
            for (const auto& requested : paths)
            {
                if(shouldCancel())return;
                juce::File file (requested);
                publishProgress(dir,nonce,1,0,0,0,file.getFileName());
                if (copyToVault)
                {
                    const auto imported = armix::storage::PluginVault::importSelected (
                        file, dataFolder);
                    if (!imported.ok())
                    {
                        importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                     << file.getFileName() << ": " << imported.error;
                        continue;
                    }
                    file = imported.plugin;
                }
                juce::StringArray candidates;
                if (file.hasFileExtension (".vst3"))
                    candidates.add (file.getFullPathName());
                else {
                    bool available=false;
                    const auto outcome=enumerateFolder(file,candidates,available,shouldCancel);
                    if(outcome==Isolation::Outcome::cancelled)return;
                    if(outcome==armix::vst::ScanIsolation::Outcome::ok)
                        availability[folderKey(requested)]=available;
                    else {
                        availability[folderKey(requested)]=std::nullopt;
                        importErrors << (importErrors.isNotEmpty() ? " | " : "")
                            << file.getFileName() << ": Folder could not be scanned (skipped).";
                    }
                }
                for (const auto& path : candidates)
                    appendCandidate(path);
            }

            if(candidateLimit)importErrors<<" | Scan folder inventory too broad; narrow the registered folders.";
            // 2. Inspect actual plugins; progress denominator is now real.
            publishProgress(dir,nonce,2,0,allCandidates.size(),static_cast<int>(found.size()),{});
            bool inventoryLimit=false;
            for (int n = 0; n < allCandidates.size()&&!inventoryLimit; ++n)
            {
                if(shouldCancel())return;
                const auto path = allCandidates[n];
                publishProgress(dir,nonce,2,n,allCandidates.size(),static_cast<int>(found.size()),juce::File(path).getFileName());
                const bool explicitRetry = !factoryOnly && (retryQuarantined ||
                    (paths.size()==1 && juce::File(paths[0]).hasFileExtension("vst3")));
                if (!explicitRetry && armix::vst::ScanIsolation::blocked(path)) {
                    importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                 << juce::File(path).getFileName() << ": "
                                 << armix::vst::ScanIsolation::message(armix::vst::ScanIsolation::Outcome::quarantined);
                    publishProgress(dir,nonce,2,n+1,allCandidates.size(),static_cast<int>(found.size()),{});
                    continue;
                }
                bool usedVerifiedCache = false;
                if (factoryOnly && verifiedCache != nullptr && verifiedCache->size() <= 64)
                {
                    const auto approved = std::find_if (factory.candidates.begin(), factory.candidates.end(),
                        [&path] (const armix::factory::Candidate& c) { return c.path == path; });
                    if (approved != factory.candidates.end())
                        for (const auto& item : *verifiedCache)
                        {
                            if (! item.isObject()) continue;
                            auto entry = CatalogEntry::fromVar (item);
                            if (! entry.factory || entry.factoryProductId != approved->productId ||
                                entry.path != path || entry.uid != approved->hostUniqueId ||
                                ! entry.factoryArtifactSha256.equalsIgnoreCase (approved->artifactSha256) ||
                                entry.name.isEmpty() || entry.name.length() > 120 ||
                                entry.variant < 0 || entry.variant >= 16)
                                continue;
                            if (std::none_of (found.begin(), found.end(), [&entry] (const CatalogEntry& e)
                                { return e.key() == entry.key(); }))
                            {
                                found.push_back (std::move (entry));
                                usedVerifiedCache = true;
                            }
                        }
                }
                // Cold run after a new FactoryFX release still inspects the
                // real VST3 class; subsequent starts reuse its verified identity.
                if (! usedVerifiedCache && format.fileMightContainThisPluginType (path))
                {
                    armix::vst::DescriptionCache cache;
                    auto descriptions=factoryOnly?cache.read(path):
                        armix::vst::DescriptionCache::Descriptions{};
                    const bool missingFactoryType=factoryOnly&&std::any_of(
                        factory.candidates.begin(),factory.candidates.end(),[&](const auto& approved){
                            return approved.path==path&&std::none_of(descriptions.begin(),
                                descriptions.end(),[&](const auto* entry){
                                    return entry->uniqueId==approved.hostUniqueId&&!entry->isInstrument;
                                });
                        });
                    if(descriptions.isEmpty()||missingFactoryType) {
                        descriptions.clear();
                        auto outcome=armix::vst::ScanIsolation::inspect(path,descriptions,explicitRetry,shouldCancel);
                        // A simultaneous session/FX cache miss gets the same
                        // lease. Briefly retry BUSY on this background process,
                        // not on the mixer or audio callback.
                        for(int retry=0;retry<50&&!shouldCancel()&&outcome==armix::vst::ScanIsolation::Outcome::busy;++retry){
                            juce::Thread::sleep(100);
                            outcome=armix::vst::ScanIsolation::inspect(path,descriptions,explicitRetry,shouldCancel);
                        }
                        if(shouldCancel()||outcome==Isolation::Outcome::cancelled)return;
                        if(outcome!=armix::vst::ScanIsolation::Outcome::ok) {
                            importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                         << juce::File(path).getFileName() << ": "
                                         << armix::vst::ScanIsolation::message(outcome);
                            publishProgress(dir,nonce,2,n+1,allCandidates.size(),static_cast<int>(found.size()),{});
                            continue;
                        }
                        cache.remember(descriptions);
                        if (descriptions.isEmpty()) {
                            // A library can exist yet expose no classes (for
                            // example, missing vendor payload or wrong bitness).
                            // Do not advertise a successful scan merely
                            // because other VST3 modules were discovered.
                            importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                << juce::File(path).getFileName()
                                << ": No VST3 classes found; check vendor installation and 64-bit compatibility.";
                        }
                    }
                    for (int i = 0; i < descriptions.size(); ++i)
                    {
                        const auto* desc = descriptions[i];
                        if (desc == nullptr || desc->isInstrument) continue;
                        CatalogEntry entry { desc->fileOrIdentifier, desc->name,
                                             desc->manufacturerName, desc->category,
                                             desc->uniqueId, i };
                        if (factoryOnly)
                        {
                            const auto it = std::find_if (factory.candidates.begin(), factory.candidates.end(),
                                [path, desc] (const armix::factory::Candidate& approved)
                                { return approved.path == path && approved.hostUniqueId == desc->uniqueId; });
                            if (it == factory.candidates.end()) continue;
                            entry.factory = true;
                            entry.factoryProductId = it->productId;
                            entry.factoryArtifactSha256 = it->artifactSha256;
                        }
                        if(found.size()>=static_cast<size_t>(maxEntries)) {
                            if(!inventoryLimit) importErrors << " | Catalog limit reached; narrow the scan folders.";
                            inventoryLimit=true;
                            break;
                        }
                        found.push_back (std::move (entry));
                    }
                }
                publishProgress(dir,nonce,2,n+1,allCandidates.size(),static_cast<int>(found.size()),{});
            }
            if (factoryOnly && factory.ok())
            {
                for (const auto& approved : factory.candidates)
                    if (std::none_of (found.begin(), found.end(),
                        [&approved] (const CatalogEntry& e)
                        { return e.factory && e.factoryProductId == approved.productId; }))
                    {
                        importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                     << approved.productId << ": VST3 host UID not found";
                    }
            }
        }
    };

    void finishScanOnControl(bool preserveInitialRequest=true) {
        catalogWriting_=false;copyMutation_=false;factoryMutation_=false;
        phase_.store(0);scanning_.store(false);
        {const juce::ScopedLock lock(progressLock_);current_.clear();}
        stopTimer();
        const bool deferred=std::exchange(initialScanRequested_,false)&&preserveInitialRequest;
        if(onChanged)onChanged();
        if(deferred)scanDefaultsOnFirstUse();
    }

    void completeScanOnControl (Scanner& job)
    {
        // Only the currently owned supervisor's terminal receipt can
        // publish results. Cancellation/crash never erases the old catalog.
        if(!job.success) {
            scanMessage_=job.cancelled?"VST3 scan cancelled; previous catalog kept.":
                job.errors.isNotEmpty()?job.errors:"VST3 scan failed; previous catalog kept.";
            scanReported_=!job.factoryOnly;scanIssues_=!job.cancelled;
            if(defaultScanInFlight_)defaultScanAttempted_=true;
            defaultScanInFlight_=false;
            finishScanOnControl(!job.cancelled);
            return;
        }
        const bool wasFactoryScan=job.factoryOnly;
        for(const auto& [path,value]:job.availability) {
            if(value)folderAvailability_[path]=*value;
            else folderAvailability_.erase(path);
        }
        if(wasFactoryScan)
            entries_.erase(std::remove_if(entries_.begin(),entries_.end(),
                [](const CatalogEntry& e){return e.factory;}),entries_.end());
        // Linear keyed merge; a large WaveShell inventory must not produce
        // quadratic catalog work on the message thread.
        std::unordered_map<std::string,size_t> index;
        index.reserve(entries_.size()+job.results.size());
        for(size_t i=0;i<entries_.size();++i)index.emplace(entries_[i].key().toStdString(),i);
        for(auto& e:job.results) {
            const auto key=e.key().toStdString();
            if(e.factory)e.favorite=factoryFavorites_.contains(e.factoryProductId);
            const auto [it,inserted]=index.emplace(key,entries_.size());
            if(inserted)entries_.push_back(std::move(e));
            else {
                auto* iter=&entries_[it->second];
                const bool favorite=iter->favorite,hidden=iter->hidden;
                *iter=std::move(e);
                iter->favorite = favorite;
                iter->hidden = hidden;
            }
        }
        std::sort(entries_.begin(),entries_.end(),[](const CatalogEntry& a,const CatalogEntry& b){
            return a.name.compareIgnoreCase(b.name)<0;
        });
        terminalMessage_=job.errors.isNotEmpty()
            ? (wasFactoryScan?job.errors:"Scan incomplete: "+job.errors)
            : (job.results.empty()?"No compatible VST3 effects found; check plugin architecture and vendor dependencies.":
                "Ready: "+juce::String(job.results.size())+" VST3 variants inspected");
        scanReported_=!wasFactoryScan;scanIssues_=job.errors.isNotEmpty();
        if(defaultScanInFlight_)defaultScanAttempted_=true;
        defaultScanInFlight_=false;
        // Keep the final catalog write out of CONTROL, including a slow
        // portable/network workspace. Serialize accepted metadata once, then
        // use the same supervised process boundary for atomic disk replace.
        auto writer=std::make_shared<Scanner>();
        writer->dataFolder=dataFolder_;writer->writeOnly=true;writer->persistText=catalogText();
        catalogWriting_=true;phase_.store(3);scanMessage_="Saving VST3 catalog...";
        {const juce::ScopedLock lock(progressLock_);current_.clear();}
        worker_=writer;
        if(!Scanner::start(writer)) {
            worker_.reset();scanIssues_=true;scanMessage_=terminalMessage_+" | Could not save the VST3 catalog.";
            finishScanOnControl();
        } else if(onChanged)onChanged();
    }

    void timerCallback()override {
        auto job=worker_;
        if(!job){stopTimer();return;}
        if(!job->writeOnly){
            phase_.store(job->phase.load());completed_.store(job->completed.load());
            total_.store(job->total.load());found_.store(job->foundCount.load());
            const juce::ScopedLock lock(job->statusLock);
            const juce::ScopedLock local(progressLock_);current_=job->current;
        }
        if(!job->done.load(std::memory_order_acquire))return;
        worker_.reset();
        if(job->writeOnly) {
            scanMessage_=terminalMessage_;
            if(!job->success){scanIssues_=true;scanMessage_<<" | Could not save the VST3 catalog.";}
            finishScanOnControl();
        }else completeScanOnControl(*job);
    }

    void scan (const juce::StringArray& paths, bool copyToVault = false, bool factoryOnly = false,
               bool retryQuarantined = false)
    {
        if(busy())return;
        completed_.store(0);total_.store(0);found_.store(0);phase_.store(1);
        {const juce::ScopedLock lock(progressLock_);current_.clear();}
        scanning_.store(true);copyMutation_=copyToVault;factoryMutation_=factoryOnly;
        scanReported_=!factoryOnly;scanIssues_=false;
        scanMessage_=factoryOnly?"Verifying bundled Factory VST3...":
            (copyToVault?"Importing selected VST3 into Studio...":"Scanning installed VST3...");
        auto job=std::make_shared<Scanner>();
        job->dataFolder=dataFolder_;job->paths=paths;job->copyToVault=copyToVault;
        job->factoryOnly=factoryOnly;job->retryQuarantined=retryQuarantined;
        worker_=job;
        if(!Scanner::start(job)) {
            worker_.reset();scanMessage_="Could not start isolated VST3 scanner. Retry.";
            scanIssues_=true;scanReported_=true;
            finishScanOnControl();
            return;
        }
        startTimer(100);
        if(onChanged)onChanged();
    }

    void load()
    {
        juce::VST3PluginFormat format;
        const auto defaults = format.getDefaultLocationsToSearch();
        for (int i = 0; i < defaults.getNumPaths(); ++i)
            defaultFolders_.addIfNotAlreadyThere (defaults[i].getFullPathName());
        auto json = juce::JSON::parse (dataFolder_.getChildFile ("plugin-catalog.json"));
        defaultScanAttempted_ = json.getProperty ("defaultScanAttempted", {}) == juce::var(true);
        const auto storedItems = json.getProperty ("items", {});
        if (auto* items = storedItems.getArray())
            for (const auto& item : *items)
            {
                auto entry = CatalogEntry::fromVar (item);
                if (entry.path.startsWith (armix::storage::PortableWorkspace::scheme))
                {
                    const auto resolved = armix::storage::PortableWorkspace::decode (dataFolder_, entry.path);
                    if (resolved == juce::File()) continue;
                    entry.path = resolved.getFullPathName();
                }
                if (! entry.factory && entry.path.isNotEmpty())
                    entries_.push_back (std::move (entry));
            }
        const auto storedFolders = json.getProperty ("folders", {});
        if (auto* folders = storedFolders.getArray())
            for (const auto& folder : *folders)
            {
                const auto path = folder.toString();
                if (juce::File::isAbsolutePath (path))
                    customFolders_.addIfNotAlreadyThere (path, !juce::File::areFileNamesCaseSensitive());
            }
        const auto storedDisabled = json.getProperty ("disabledSystemFolders", {});
        if (auto* disabled = storedDisabled.getArray())
            for (const auto& item : *disabled)
            {
                const auto ignoreCase = !juce::File::areFileNamesCaseSensitive();
                const auto index = defaultFolders_.indexOf (item.toString(), ignoreCase);
                if (index >= 0)
                    disabledSystemFolders_.addIfNotAlreadyThere (defaultFolders_[index], ignoreCase);
            }
        const auto storedFactoryFavorites = json.getProperty ("factoryFavorites", {});
        if (auto* favorites = storedFactoryFavorites.getArray())
            for (const auto& id : *favorites)
                factoryFavorites_.addIfNotAlreadyThere (id.toString());
        const auto loadBuiltIns = [&json](const char* key, juce::StringArray& target)
        {
            const auto persisted = json.getProperty (key, {});
            if (const auto* values = persisted.getArray())
                for (const auto& id : *values)
                    if (id.isString() && id.toString().isNotEmpty() && id.toString().length() <= 256 && target.size() < 256)
                        target.addIfNotAlreadyThere (id.toString());
        };
        loadBuiltIns ("builtInFavorites", builtInFavorites_);
        loadBuiltIns ("hiddenBuiltIns", hiddenBuiltIns_);
        scanMessage_ = entries_.empty()
            ? juce::String ("No external VST3 effects listed. Select Scan VST3 to find installed plugins.")
            : "Ready - " + juce::String (entries_.size()) + " cached VST3 effects";
    }

    juce::String catalogText() const
    {
        auto o = std::make_unique<juce::DynamicObject>();
        juce::Array<juce::var> list, verifiedFactory, folders;
        for (const auto& entry : entries_)
        {
            // Factory descriptors are a cold-scan accelerator, never an
            // authority: load() must NOT expose them until Registry rehashes.
            if (entry.factory)
            {
                verifiedFactory.add (entry.toVar());
                continue;
            }
            auto item = entry.toVar();
            item.getDynamicObject()->setProperty ("path",
                armix::storage::PortableWorkspace::encode (dataFolder_, juce::File (entry.path)));
            list.add (std::move (item));
        }
        for (const auto& folder : customFolders_) folders.add (folder);
        o->setProperty ("schemaVersion", 1);
        o->setProperty ("defaultScanAttempted", defaultScanAttempted_);
        o->setProperty ("items", juce::var (list));
        o->setProperty ("folders", juce::var (folders));
        juce::Array<juce::var> disabled;
        for (const auto& path : disabledSystemFolders_) disabled.add (path);
        o->setProperty ("disabledSystemFolders", juce::var (disabled));
        juce::Array<juce::var> factoryFav;
        for (const auto& id : factoryFavorites_) factoryFav.add (id);
        o->setProperty ("factoryFavorites", juce::var (factoryFav));
        juce::Array<juce::var> builtInFav, builtInHidden;
        for (const auto& id : builtInFavorites_) builtInFav.add (id);
        for (const auto& id : hiddenBuiltIns_) builtInHidden.add (id);
        o->setProperty ("builtInFavorites", juce::var (builtInFav));
        o->setProperty ("hiddenBuiltIns", juce::var (builtInHidden));
        return juce::JSON::toString(juce::var(o.release()),true);
    }

    bool save() {
        return replaceCatalogFile(dataFolder_.getChildFile("plugin-catalog.json"),catalogText());
    }

    juce::File dataFolder_;
    std::vector<CatalogEntry> entries_;
    juce::StringArray defaultFolders_, customFolders_, disabledSystemFolders_, factoryFavorites_, builtInFavorites_, hiddenBuiltIns_;
    std::atomic<bool> scanning_ { false };
    mutable juce::CriticalSection progressLock_;
    juce::String current_;
    std::atomic<int> phase_ { 0 }, total_ { 0 }, completed_ { 0 }, found_ { 0 };
    juce::String scanMessage_ = "Ready";
    bool scanReported_ = false, scanIssues_ = false;
    bool defaultScanAttempted_ = false, defaultScanInFlight_ = false, initialScanRequested_ = false;
    bool copyMutation_=false,catalogWriting_=false,factoryMutation_=false;
    juce::String terminalMessage_;
    std::unordered_map<std::string,bool> folderAvailability_;
    std::shared_ptr<Scanner> worker_;
};

inline bool PluginCatalog::isWorker(const juce::StringArray& args) {
    return !args.isEmpty()&&(args[0]==Scanner::scanFlag||args[0]==Scanner::folderFlag);
}
inline int PluginCatalog::worker(const juce::StringArray& args) {
    if(!isWorker(args))return 2;
    return args[0]==Scanner::folderFlag?Scanner::folderWorker(args):Scanner::scanWorker(args);
}
