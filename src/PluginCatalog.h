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

class PluginCatalog final
{
public:
    using Callback = std::function<void()>;
    explicit PluginCatalog (juce::File dataFolder)
        : dataFolder_ (std::move (dataFolder)), worker_ (*this)
    {
        dataFolder_.createDirectory();
        load();
    }

    ~PluginCatalog()
    {
        alive_.store (false);
        lifetime_->store (false);
        worker_.signalThreadShouldExit();
        // Child discovery has a bounded cancellation path. Never detach a
        // worker that still references this object (filesystem I/O may block).
        worker_.stopThread (-1);
    }

    const std::vector<CatalogEntry>& entries() const noexcept { return entries_; }
    bool busy() const noexcept { return scanning_.load(); }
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
                                        phase == 2 ? "inspecting" : "done");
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
        if (! folder.isDirectory() || folder.hasFileExtension (".vst3"))
            return "Choose a folder containing VST3 plug-ins.";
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
        if (! file.exists() || ! file.hasFileExtension (".vst3"))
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
            const auto addFolder = [&folders] (const juce::String& path, bool custom, bool enabled)
            {
                auto row = std::make_unique<juce::DynamicObject>();
                row->setProperty ("path", path);
                row->setProperty ("custom", custom);
                row->setProperty ("enabled", enabled);
                row->setProperty ("available", juce::File (path).isDirectory());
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
        o->setProperty ("message", scanMessage_);
        o->setProperty ("count", static_cast<int> (entries_.size()));
        return juce::var (o.release());
    }

private:
    struct Scanner final : juce::Thread
    {
        explicit Scanner (PluginCatalog& owner) : juce::Thread ("AR MIX VST3 Scanner"), owner_ (owner) {}
        PluginCatalog& owner_;
        juce::StringArray requested_;
        bool copyToVault_ = false;
        bool factoryOnly_ = false;
        bool retryQuarantined_ = false;

        void run() override
        {
           #if JUCE_WINDOWS
            const auto hr = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
           #endif
            std::vector<CatalogEntry> found;
            juce::VST3PluginFormat format;
            juce::StringArray allCandidates;
            juce::String importErrors;
            const auto factory = factoryOnly_
                ? armix::factory::Registry::discover (armix::factory::Registry::executableRoot(), true)
                : armix::factory::Discovery{};
            if (factoryOnly_)
            {
                if (! factory.ok()) importErrors = factory.error;
                else importErrors = factory.warnings.joinIntoString (" | ");
            }
            // The cache is metadata ONLY. Verified binaries/resources are rehashed
            // first by Registry on this worker; a cache file cannot authorise FX.
            juce::var cachedFactory;
            if (factoryOnly_ && factory.ok())
            {
                const auto file = owner_.dataFolder_.getChildFile ("plugin-catalog.json");
                if (file.existsAsFile() && file.getSize() <= 128 * 1024)
                    cachedFactory = juce::JSON::parse (file);
            }
            const auto cachedItems = cachedFactory.getProperty ("verifiedFactory", {});
            const auto* verifiedCache = cachedItems.getArray();
            // 1. Enumerate candidates. Total cannot be estimated here.
            owner_.phase_.store (1, std::memory_order_release);
            if (factoryOnly_ && factory.ok())
                for (const auto& item : factory.candidates)
                    allCandidates.addIfNotAlreadyThere (item.path);
            for (const auto& requested : requested_)
            {
                if (threadShouldExit()) break;
                juce::File file (requested);
                if (copyToVault_)
                {
                    const auto imported = armix::storage::PluginVault::importSelected (
                        file, owner_.dataFolder_);
                    if (!imported.ok())
                    {
                        importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                     << file.getFileName() << ": " << imported.error;
                        continue;
                    }
                    file = imported.plugin;
                }
                juce::StringArray candidates;
                if (file.isDirectory() && ! file.hasFileExtension (".vst3"))
                {
                    juce::FileSearchPath search;
                    search.add (file);
                    candidates = format.searchPathsForPlugins (search, true, false);
                }
                else if (file.hasFileExtension (".vst3"))
                    candidates.add (file.getFullPathName());
                for (const auto& path : candidates)
                    allCandidates.addIfNotAlreadyThere (path, !juce::File::areFileNamesCaseSensitive());
            }

            // 2. Inspect actual plugins; progress denominator is now real.
            owner_.total_.store (allCandidates.size(), std::memory_order_relaxed);
            owner_.phase_.store (2, std::memory_order_release);
            for (int n = 0; n < allCandidates.size(); ++n)
            {
                if (threadShouldExit()) break;
                const auto path = allCandidates[n];
                {
                    const juce::ScopedLock lock (owner_.progressLock_);
                    owner_.current_ = juce::File (path).getFileName();
                }
                const bool explicitRetry = !factoryOnly_ && (retryQuarantined_ ||
                    (requested_.size()==1 && juce::File(requested_[0]).hasFileExtension("vst3")));
                if (!explicitRetry && armix::vst::ScanIsolation::blocked(path)) {
                    importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                 << juce::File(path).getFileName() << ": "
                                 << armix::vst::ScanIsolation::message(armix::vst::ScanIsolation::Outcome::quarantined);
                    owner_.completed_.store(n+1,std::memory_order_release);
                    continue;
                }
                bool usedVerifiedCache = false;
                if (factoryOnly_ && verifiedCache != nullptr && verifiedCache->size() <= 64)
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
                    auto descriptions=factoryOnly_?cache.read(path):
                        armix::vst::DescriptionCache::Descriptions{};
                    const bool missingFactoryType=factoryOnly_&&std::any_of(
                        factory.candidates.begin(),factory.candidates.end(),[&](const auto& approved){
                            return approved.path==path&&std::none_of(descriptions.begin(),
                                descriptions.end(),[&](const auto* entry){
                                    return entry->uniqueId==approved.hostUniqueId&&!entry->isInstrument;
                                });
                        });
                    if(descriptions.isEmpty()||missingFactoryType) {
                        descriptions.clear();
                        const auto outcome=armix::vst::ScanIsolation::inspect(path,descriptions,
                            explicitRetry,[this]{return threadShouldExit();});
                        if(outcome!=armix::vst::ScanIsolation::Outcome::ok) {
                            importErrors << (importErrors.isNotEmpty() ? " | " : "")
                                         << juce::File(path).getFileName() << ": "
                                         << armix::vst::ScanIsolation::message(outcome);
                            owner_.completed_.store(n+1,std::memory_order_release);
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
                        if (factoryOnly_)
                        {
                            const auto it = std::find_if (factory.candidates.begin(), factory.candidates.end(),
                                [path, desc] (const armix::factory::Candidate& approved)
                                { return approved.path == path && approved.hostUniqueId == desc->uniqueId; });
                            if (it == factory.candidates.end()) continue;
                            entry.factory = true;
                            entry.factoryProductId = it->productId;
                            entry.factoryArtifactSha256 = it->artifactSha256;
                        }
                        found.push_back (std::move (entry));
                    }
                }
                owner_.found_.store (static_cast<int> (found.size()), std::memory_order_relaxed);
                owner_.completed_.store (n + 1, std::memory_order_release);
            }
            if (factoryOnly_ && factory.ok())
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
            {
                const juce::ScopedLock lock (owner_.progressLock_);
                owner_.current_.clear();
            }
           #if JUCE_WINDOWS
            if (SUCCEEDED (hr)) CoUninitialize();
           #endif
            // The message can arrive before JUCE retires the thread handle.
            // Keep the scan busy until the worker is actually finished.
            auto lifetime = owner_.lifetime_;
            const bool wasFactoryScan = factoryOnly_;
            juce::MessageManager::callAsync ([&owner = owner_, lifetime, results = std::move (found),
                                              importErrors, wasFactoryScan]() mutable
            {
                if (lifetime->load()) owner.completeScanOnControl (std::move (results), importErrors, wasFactoryScan);
            });
        }
    };

    void completeScanOnControl (std::vector<CatalogEntry> results, juce::String importErrors,
                                bool wasFactoryScan)
    {
        // Same nonblocking CONTROL retirement rule as NativeMixerSessionSaveWorker.
        // No wait/join on the message thread, no reuse of requested_ while run()
        // is still active, no idle notification until a rescan can really start.
        if (worker_.isThreadRunning())
        {
            juce::Timer::callAfterDelay (1, [this, lifetime = lifetime_, results = std::move (results),
                                            importErrors, wasFactoryScan]() mutable
            {
                if (lifetime->load()) completeScanOnControl (std::move (results), importErrors, wasFactoryScan);
            });
            return;
        }
        if (wasFactoryScan)
            entries_.erase (std::remove_if (entries_.begin(), entries_.end(),
                [] (const CatalogEntry& e) { return e.factory; }), entries_.end());
        for (auto e : results)
        {
            const auto iter = std::find_if (entries_.begin(), entries_.end(),
                [&e] (const CatalogEntry& old) { return old.key() == e.key(); });
            if (e.factory) e.favorite = factoryFavorites_.contains (e.factoryProductId);
            if (iter == entries_.end())
                entries_.push_back (e);
            else
            {
                const bool favorite = iter->favorite, hidden = iter->hidden;
                *iter = e;
                iter->favorite = favorite; // Rescan must NEVER erase user favorites.
                iter->hidden = hidden; // Rescan must not re-list an explicitly removed entry.
            }
        }
        std::sort (entries_.begin(), entries_.end(),
            [] (const CatalogEntry& a, const CatalogEntry& b)
            { return a.name.compareIgnoreCase (b.name) < 0; });
        scanMessage_ = importErrors.isNotEmpty()
            ? (wasFactoryScan ? importErrors : "Import incomplete: " + importErrors)
            : (results.empty()
                ? "No compatible VST3 effects found; check plugin architecture and vendor dependencies."
                : "Ready: " + juce::String (results.size()) + " VST3 variants inspected");
        scanReported_ = ! wasFactoryScan;
        scanIssues_ = importErrors.isNotEmpty();
        if (defaultScanInFlight_) defaultScanAttempted_ = true;
        defaultScanInFlight_ = false;
        if (! save())
        {
            scanIssues_ = true;
            scanMessage_ << " | Could not save the VST3 catalog.";
        }
        phase_.store (0, std::memory_order_release);
        scanning_.store (false);
        if (onChanged) onChanged();
        // If the first manager visit coincided with FactoryFX discovery,
        // continue afterwards instead of asking the user to click again.
        if (initialScanRequested_) {
            initialScanRequested_ = false;
            scanDefaultsOnFirstUse();
        }
    }

    void scan (const juce::StringArray& paths, bool copyToVault = false, bool factoryOnly = false,
               bool retryQuarantined = false)
    {
        if (busy()) return;
        completed_.store (0);
        total_.store (0);
        found_.store (0);
        phase_.store (1);
        { const juce::ScopedLock lock (progressLock_); current_.clear(); }
        scanning_.store (true);
        scanReported_ = ! factoryOnly;
        scanIssues_ = false;
        scanMessage_ = factoryOnly ? "Verifying bundled Factory VST3..." :
            (copyToVault ? "Importing selected VST3 into Studio (only chosen module)..."
                         : "Scanning VST3 metadata (background)...");
        worker_.requested_ = paths;
        worker_.copyToVault_ = copyToVault;
        worker_.factoryOnly_ = factoryOnly;
        worker_.retryQuarantined_ = retryQuarantined;
        if (! worker_.startThread())
        {
            scanMessage_ = "Could not start the VST3 scan. Retry.";
            scanIssues_ = true;
            scanReported_ = true;
            phase_.store (0, std::memory_order_release);
            scanning_.store (false);
        }
        if (onChanged) onChanged();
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

    bool save()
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
        return dataFolder_.getChildFile ("plugin-catalog.json")
            .replaceWithText (juce::JSON::toString (juce::var (o.release()), true));
    }

    juce::File dataFolder_;
    std::vector<CatalogEntry> entries_;
    juce::StringArray defaultFolders_, customFolders_, disabledSystemFolders_, factoryFavorites_, builtInFavorites_, hiddenBuiltIns_;
    std::atomic<bool> alive_ { true }, scanning_ { false };
    std::shared_ptr<std::atomic<bool>> lifetime_ = std::make_shared<std::atomic<bool>> (true);
    mutable juce::CriticalSection progressLock_;
    juce::String current_;
    std::atomic<int> phase_ { 0 }, total_ { 0 }, completed_ { 0 }, found_ { 0 };
    juce::String scanMessage_ = "Ready";
    bool scanReported_ = false, scanIssues_ = false;
    bool defaultScanAttempted_ = false, defaultScanInFlight_ = false, initialScanRequested_ = false;
    Scanner worker_;
};
