// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeShowStore.h"
#include "NativeMixerSessionStore.h"
#include <juce_events/juce_events.h>
#include <algorithm>
#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// Message-thread controller owns one long-lived IO worker. Read/list/commit
// are mutually exclusive. No callback, WebView render or third-party VST
// processor ever executes any file operation or JSON decode.
namespace armix::shows {
class NativeShowSaveWorker final : private juce::Thread {
public:
    enum class Operation { save, list, read, recover };
    struct Summary {
        juce::String id,name;
        juce::int64 modifiedMs=0;
        bool needsRecovery=false,hasPrevious=false;
    };
    struct Result {
        Operation operation=Operation::save;
        juce::String showId, snapshotId, name, error;
        juce::int64 requestEpoch=0,requestRevision=0;
        std::vector<Summary> items;
        SnapshotV2 loaded;
        std::optional<session::MixerSessionDocument> channelDocument;
        std::vector<BinaryState> loadedStates; // fully checked bytes from IO worker
        bool ok() const noexcept {return error.isEmpty();}
    };
    using Completion=std::function<void(Result)>;
    NativeShowSaveWorker() : juce::Thread("ArSonMix Native Show IO") {}
    ~NativeShowSaveWorker() override {
        alive_->store(false,std::memory_order_release);
        signalThreadShouldExit();
        stopThread(-1);
    }
    bool launch(juce::File studio,SnapshotV2 snapshot,Completion completion) {
        return launch(std::move(studio),std::move(snapshot),{},
                      std::move(completion));
    }
    bool launch(juce::File studio,SnapshotV2 snapshot,
                std::vector<BinaryState> binaryStates,Completion completion,
                juce::String updateShowId={}) {
        // Reject invalid requests BEFORE reserving or retaining a potentially
        // large vendor-state payload on this long-lived worker.
        if(!detail::uuid(snapshot.id) ||
           (updateShowId.isNotEmpty()&&!detail::uuid(updateShowId)) ||
           !reserve(Operation::save,std::move(studio),std::move(completion)))
            return false;
        snapshot_=std::move(snapshot);
        blobs_=std::move(binaryStates);
        updateShowId_=std::move(updateShowId);
        return startOrRelease();
    }
    // A Show is a named/versioned container around the canonical .smix
    // document. Its UUID is independent of the mixer session UUID.
    bool launchChannel(juce::File studio,session::MixerSessionDocument document,
                std::vector<BinaryState> binaryStates,Completion completion,
                juce::String updateShowId={}) {
        if(!detail::uuid(document.id)||document.logicalOnly||
           (updateShowId.isNotEmpty()&&!detail::uuid(updateShowId))||
           !reserve(Operation::save,std::move(studio),std::move(completion)))return false;
        document.resumeMain=false;
        channelDocument_=std::move(document);
        blobs_=std::move(binaryStates);updateShowId_=std::move(updateShowId);
        return startOrRelease();
    }
    bool list(juce::File studio,Completion completion) {
        if(!reserve(Operation::list,std::move(studio),std::move(completion)))
            return false;
        return startOrRelease();
    }
    // Explicit recovery runs only on this serialized storage worker.
    bool recover(juce::File studio,juce::String showId,Completion completion) {
        if(!detail::uuid(showId)||
           !reserve(Operation::recover,std::move(studio),std::move(completion)))
            return false;
        requestedId_=std::move(showId);
        return startOrRelease();
    }
    bool read(juce::File studio,juce::String showId,
              juce::int64 epoch,juce::int64 revision,Completion completion) {
        if(!detail::uuid(showId)||epoch<=0||revision<=0 ||
           !reserve(Operation::read,std::move(studio),std::move(completion)))
            return false;
        requestedId_=std::move(showId);
        requestEpoch_=epoch;requestRevision_=revision;
        return startOrRelease();
    }
private:
    // Start failure must release captured Show snapshots, binary-state blobs
    // and completion closures. The worker never transfers these to RT.
    bool startOrRelease() {
        if(startThread())return true;
        releaseJob();
        return false;
    }
    // Exclusively invoked after the worker's IO is finished or before it
    // started. No concurrent use with the caller/message thread.
    void releaseJob() {
        snapshot_=SnapshotV2{};
        channelDocument_.reset();
        blobs_.clear();
        blobs_.shrink_to_fit();
        requestedId_={};
        updateShowId_={};
        requestEpoch_=0;requestRevision_=0;
        studio_=juce::File{};
        finished_={};
    }
    bool reserve(Operation mode,juce::File studio,Completion completion) {
        if(isThreadRunning()||!completion)return false;
        operation_=mode;studio_=std::move(studio);
        finished_=std::move(completion);
        return true;
    }
    void run() override {
        Result result;
        result.operation=operation_;
        result.requestEpoch=requestEpoch_;
        result.requestRevision=requestRevision_;
        try {
            NativeShowStore store(studio_);
            if(operation_==Operation::save){
                if(channelDocument_)saveChannel(result);
                else save(store,result);
            }
            else if(operation_==Operation::list)listShows(store,result);
            else if(operation_==Operation::recover)recoverShow(store,result);
            else readShow(store,result);
        } catch(const std::exception& e) {
            result.error="Native Show IO exception: "+juce::String(e.what());
        } catch(...) {
            result.error="Unknown native Show IO exception; session unchanged";
        }
        // Move the completion closure out: the worker must not retain a
        // second copy of UI captures or a large Show snapshot between jobs.
        auto done=std::move(finished_);
        releaseJob(); // IO worker thread, never audio callback
        auto alive=alive_;
        // A 128 MB vendor-blob result must not be copied by std::function
        // when JUCE queues an async callback on the message thread.
        auto delivered=std::make_shared<Result>(std::move(result));
        juce::MessageManager::callAsync(
            [this,alive,done=std::move(done),delivered]() mutable {
                if(alive->load(std::memory_order_acquire))
                    deliverOnControl(std::move(done),std::move(delivered));
            });
    }
    void deliverOnControl(Completion done,std::shared_ptr<Result> delivered) {
        // A save/recover ACK can immediately cause LIST in the WebView.
        // JUCE may still own the previous thread handle when callAsync runs.
        // Never advertise idle before that worker can really accept a job.
        if(isThreadRunning()) {
            juce::Timer::callAfterDelay(1,[this,alive=alive_,done=std::move(done),
                                         delivered=std::move(delivered)]() mutable {
                if(alive->load(std::memory_order_acquire))
                    deliverOnControl(std::move(done),std::move(delivered));
            });
            return;
        }
        if(done)done(std::move(*delivered));
    }
    juce::File showFolder(const juce::String& id) const {
        return studio_.getChildFile("Shows").getChildFile(id.toLowerCase());
    }
    bool safeShowFolder(const juce::File& folder) const {
        return session::NativeMixerSessionStore::Input::managedPath(studio_,folder)&&
            session::NativeMixerSessionStore::Input::managedPath(studio_,folder.getChildFile("MixerSession"));
    }
    static juce::String channelName(const session::MixerSessionDocument& doc) {
        return "Native Show "+juce::Time(doc.savedMs).formatted("%Y%m%d %H%M%S");
    }
    void saveChannel(Result& result) {
        result.showId=updateShowId_.isNotEmpty()?updateShowId_:juce::Uuid().toDashedString().toLowerCase();
        const auto folder=showFolder(result.showId);
        if(!safeShowFolder(folder)){result.error="Unsafe Show storage path";return;}
        session::NativeMixerSessionStore store(folder);
        if(updateShowId_.isNotEmpty()){
            // Never overwrite a legacy Show with a different schema, or
            // turn an unknown update UUID into a new Show.
            if(!store.exists()){result.error="Select a ChannelId Show to update";return;}
        }else if(folder.exists()){
            result.error="Show identity already exists";return;
        }
        result.name=channelName(*channelDocument_);
        result.error=store.commit(*channelDocument_,blobs_,&result.snapshotId);
        // commit() validates staged canonical metadata + all binary hashes
        // before HEAD, preserving the verified previous generation.
        // Snapshot identity is the exact immutable generation, not session UUID.
    }
    void save(NativeShowStore& store,Result& result) {
        result.snapshotId=snapshot_.id;
        ShowV2 show;
        if(updateShowId_.isNotEmpty()) {
            if(!safeShowFolder(showFolder(updateShowId_))||
               showFolder(updateShowId_).getChildFile("MixerSession").exists()){
                result.error="Select a legacy Show to update";return;
            }
            // Verify every byte of the existing Show before introducing a
            // replacement generation. Never overwrite damaged or stale work.
            std::vector<SnapshotV2> verifiedOld;
            result.error=store.load(updateShowId_,show,verifiedOld);
            if(result.error.isNotEmpty())return;
            // The old snapshot remains immutable in PREVIOUS; only the
            // current head gets the new accepted performance snapshot.
            show.snapshotOrder.clear();
            show.modifiedMs=juce::jmax(show.modifiedMs+1,snapshot_.modifiedMs);
        } else {
            show.id=juce::Uuid().toDashedString().toLowerCase();
            show.name=snapshot_.name;
            show.createdMs=snapshot_.createdMs;
            show.modifiedMs=snapshot_.modifiedMs;
        }
        show.currentSnapshotId=snapshot_.id;
        show.snapshotOrder.push_back(snapshot_.id);
        result.showId=show.id;
        result.name=show.name;
        result.error=store.commit(show,{snapshot_},blobs_);
        if(result.error.isNotEmpty())return;
        ShowV2 verified;
        std::vector<SnapshotV2> snapshots;
        result.error=store.load(show.id,verified,snapshots);
        if(result.error.isEmpty() &&
           (verified.currentSnapshotId!=snapshot_.id ||
            snapshots.size()!=1 ||
            Codec::encode(snapshots[0])!=Codec::encode(snapshot_)))
            result.error="Saved native Show readback mismatch";
    }
    // Lightweight bounded metadata listing. Full data+SHA verification is
    // performed again by NativeShowStore::load before any recall can apply.
    void listShows(NativeShowStore& store,Result& result) {
        const auto root=studio_.getChildFile("Shows");
        if(!root.isDirectory())return;
        juce::DirectoryIterator iter(root,false,"*",juce::File::findDirectories);
        int inspected=0;
        while(iter.next()) {
            if(++inspected>256) {
                result.error="Too many Shows to browse safely (256 limit)";
                result.items.clear();return;
            }
            const auto folder=iter.getFile();
            const auto id=folder.getFileName();
            if(!detail::uuid(id)||!safeShowFolder(folder))continue;
            const auto canonicalRoot=folder.getChildFile("MixerSession");
            if(canonicalRoot.exists()){
                session::NativeMixerSessionStore canonical(folder);
                session::MixerSessionDocument doc;
                const bool prior=canonicalRoot.getChildFile("PREVIOUS").existsAsFile();
                if(canonical.inspectGeneration(false,doc).isEmpty())
                    result.items.push_back({id,channelName(doc),doc.savedMs,false,prior});
                else if(prior&&canonical.inspectGeneration(true,doc).isEmpty())
                    result.items.push_back({id,channelName(doc),doc.savedMs,true,true});
                continue; // no fallback from damaged canonical to legacy
            }
            const bool hasPrevious=folder.getChildFile("PREVIOUS").existsAsFile();
            const auto head=folder.getChildFile("HEAD");
            juce::String version;
            if(head.existsAsFile()&&head.getSize()>0&&head.getSize()<=128)
                version=head.loadFileAsString().trim();
            const auto meta=detail::uuid(version)
                ?folder.getChildFile("versions").getChildFile(version).getChildFile("show.json")
                :juce::File{};
            ShowV2 show;
            if(meta.existsAsFile()&&meta.getSize()>0&&meta.getSize()<=maxJsonBytes&&
               Codec::decode(meta.loadFileAsString(),show)&&
               show.id.equalsIgnoreCase(id)&&!show.snapshotOrder.empty()) {
                result.items.push_back({show.id,show.name,show.modifiedMs,false,hasPrevious});
            } else if(hasPrevious) {
                // A damaged HEAD must not make a verified prior Show invisible.
                std::vector<SnapshotV2> verified;
                if(store.loadPrevious(id,show,verified).isEmpty() &&
                   !show.snapshotOrder.empty())
                    result.items.push_back({show.id,show.name,show.modifiedMs,true,true});
            }
        }
        std::sort(result.items.begin(),result.items.end(),
            [](const Summary& a,const Summary& b) {
                if(a.modifiedMs!=b.modifiedMs)return a.modifiedMs>b.modifiedMs;
                return a.id<b.id;
            });
        if(result.items.size()>64)result.items.resize(64);
    }
    void recoverShow(NativeShowStore& store,Result& result) {
        result.showId=requestedId_;
        const auto folder=showFolder(requestedId_);
        if(!safeShowFolder(folder)){result.error="Unsafe Show storage path";return;}
        if(folder.getChildFile("MixerSession").exists()){
            session::NativeMixerSessionStore canonical(folder);
            session::MixerSessionDocument doc;
            result.error=canonical.recoverPrevious(doc,result.loadedStates);
            if(result.ok())result.name=channelName(doc);
            return;
        }
        result.error=store.recoverPrevious(requestedId_);
        if(result.error.isNotEmpty())return;
        ShowV2 verified;
        std::vector<SnapshotV2> checked;
        result.error=store.load(requestedId_,verified,checked);
        if(result.error.isEmpty())result.name=verified.name;
    }
    void readShow(NativeShowStore& store,Result& result) {
        result.showId=requestedId_;
        const auto folder=showFolder(requestedId_);
        if(!safeShowFolder(folder)){result.error="Unsafe Show storage path";return;}
        if(folder.getChildFile("MixerSession").exists()){
            session::NativeMixerSessionStore canonical(folder);
            session::MixerSessionDocument doc;
            result.error=canonical.load(doc,result.loadedStates,&result.snapshotId);
            if(result.ok()){
                if(doc.logicalOnly){result.error="Show is not a physical mixer snapshot";return;}
                doc.resumeMain=false;
                result.name=channelName(doc);
                result.channelDocument.emplace(std::move(doc));
            }
            return;
        }
        ShowV2 show;
        std::vector<SnapshotV2> saved;
        result.error=store.loadWithStates(requestedId_,show,saved,result.loadedStates);
        if(result.error.isNotEmpty())return;
        if(show.currentSnapshotId.isEmpty()) {
            result.error="Saved Show has no current snapshot";return;
        }
        const auto at=std::find_if(saved.begin(),saved.end(),[&](const SnapshotV2& s) {
            return s.id.equalsIgnoreCase(show.currentSnapshotId);
        });
        if(at==saved.end()) {
            result.error="Saved Show current snapshot missing";return;
        }
        result.loaded=*at;
        result.snapshotId=at->id;
        result.name=show.name;
    }
    Operation operation_=Operation::save;
    juce::File studio_;
    SnapshotV2 snapshot_;
    std::optional<session::MixerSessionDocument> channelDocument_;
    std::vector<BinaryState> blobs_; // captured on CONTROL, hashed/written on IO worker
    juce::String requestedId_;
    juce::String updateShowId_; // target of an EXPLICIT user version save
    juce::int64 requestEpoch_=0,requestRevision_=0;
    Completion finished_;
    std::shared_ptr<std::atomic<bool>> alive_=
        std::make_shared<std::atomic<bool>>(true);
};
} // namespace armix::shows
