// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerSessionDocument.h"
#include "BoundedDataInput.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <set>
#include <map>
#include <utility>
#include <vector>

// One durable device-independent MixerSessionDocument per Studio workspace.
// No audio thread access. Generations are immutable. A single atomic HEAD
// pointer is the commit boundary, and PREVIOUS remains explicit recovery only.
namespace armix::session {
class NativeMixerSessionStore final {
public:
    explicit NativeMixerSessionStore(juce::File studio)
        : root_(studio.getChildFile("MixerSession")) {}
    using Input=armix::storage::BoundedDataInput;
    // Cold-start emergency path only, before any session worker or driver exists.
    // Preserve even corrupt journals byte-for-byte; do not read or delete them.
    juce::String quarantineForStartupRecovery(juce::File& archived) const {
        archived=juce::File{};
        if(!root_.exists())return {};
        const auto id=juce::Uuid().toDashedString().toLowerCase();
        if(!armix::shows::detail::uuid(id))return "Cannot allocate recovery identity";
        const auto target=root_.getSiblingFile("MixerSession-Recovery-"+id);
        if(target.exists()||!root_.moveFileTo(target))
            return "Cannot archive MixerSession; close ArSonMix and verify folder access";
        archived=target;
        return {};
    }
    static constexpr juce::int64 maxJson=4*1024*1024;
    static constexpr juce::int64 maxState=8*1024*1024;
    static constexpr juce::int64 maxTotal=128*1024*1024;
    static constexpr std::size_t maxStates=16384;

    enum class Retention { preserve, rollingCheckpoint };
    juce::String commit(const MixerSessionDocument& doc,
                        const std::vector<armix::shows::BinaryState>& states,
                        juce::String* committedGeneration=nullptr,
                        Retention retention=Retention::preserve) const {
        const auto head=root_.getChildFile("HEAD");
        const auto previousPointer=root_.getChildFile("PREVIOUS");
        // A missing HEAD with PREVIOUS is recovery evidence, not a new
        // workspace. A directory or invalid pointer is likewise not fresh.
        if(!head.existsAsFile() && (head.exists()||root_.getChildFile("PREVIOUS").exists()))
            return "Mixer checkpoint requires recovery before saving";
        if(!armix::shows::detail::uuid(doc.id)||states.size()>maxStates)
            return "Mixer session ID/state count invalid";
        const auto json=Codec::encode(doc);
        if(json.getNumBytesAsUTF8()>maxJson)return "Mixer session document exceeds 4 MB";
        MixerSessionDocument verified;
        if(!Codec::decode(json,verified))return "Mixer session graph cannot be serialized safely";
        std::set<juce::String> hashes,referenced;
        juce::int64 total=json.getNumBytesAsUTF8();
        for(const auto& fx:doc.inserts)if(!fx.stateUnavailable)referenced.insert(fx.sha256.toLowerCase());
        for(const auto& state:states) {
            if(!safeHash(state.sha256)||!hashes.insert(state.sha256.toLowerCase()).second||
               state.bytes.getSize()>static_cast<size_t>(maxState)||
               juce::SHA256(state.bytes).toHexString()!=state.sha256.toLowerCase())
                return "Mixer vendor state duplicate, oversized or wrong SHA";
            total+=static_cast<juce::int64>(state.bytes.getSize());
            if(total>maxTotal)return "Mixer session exceeds 128 MB budget";
        }
        if(hashes!=referenced)return "Mixer vendor state manifest is incomplete";
        if(!Input::managedPath(root_,root_.getChildFile("versions"))||
           !Input::managedPath(root_,root_.getChildFile("HEAD"))||
           !Input::managedPath(root_,root_.getChildFile("PREVIOUS")))return "Unsafe mixer session storage path";
        if(!root_.isDirectory()&&root_.createDirectory().failed())
            return "MixerSession directory is not writable";
        const auto versions=root_.getChildFile("versions");
        if(!versions.isDirectory()&&versions.createDirectory().failed())
            return "MixerSession versions directory unavailable";
        const auto id=juce::Uuid().toDashedString().toLowerCase();
        if(!armix::shows::detail::uuid(id))return "Cannot allocate generation";
        const auto stage=root_.getChildFile(".staging-"+id);
        if(stage.exists()||stage.createDirectory().failed())
            return "Cannot create mixer staging directory";
        struct Clean final {
            juce::File dir;
            ~Clean(){if(dir.exists())dir.deleteRecursively();}
        } cleanup{stage};
        const auto payload=stage.getChildFile("blobs");
        if(payload.createDirectory().failed())return "Cannot create vendor state directory";
        const auto checksum=juce::SHA256(json.toRawUTF8(),json.getNumBytesAsUTF8()).toHexString();
        if(!stage.getChildFile("mixer.json").replaceWithText(json)||
           !stage.getChildFile("mixer.sha256").replaceWithText(checksum))
            return "Cannot write mixer document or checksum";
        // Only new automatically managed checkpoint generations are eligible
        // for rotation. Never collect historical unmarked or explicit saves.
        if(retention==Retention::rollingCheckpoint&&
           !stage.getChildFile("ROLLING_CHECKPOINT").replaceWithText(id+"\n"))
            return "Cannot mark rolling mixer checkpoint";
        // Legacy hash filenames remain unchanged for short paths. On deep
        // Windows/portable roots the hash plus TemporaryFile suffix can
        // exceed MAX_PATH even though the generation directory is valid.
        // Use deterministic ordinals of the FULL sorted SHA manifest only
        // when necessary; document/schema, hashes and atomic HEAD are unchanged.
        const bool compact=needsCompactBlobPaths(payload);
        if(compact&&!stage.getChildFile("blob-layout").replaceWithText("ordinal-v1\n"))
            return "Cannot stage compact mixer blob layout";
        std::vector<const armix::shows::BinaryState*> ordered;
        ordered.reserve(states.size());
        for(const auto& state:states)ordered.push_back(&state);
        std::sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){
            return a->sha256<b->sha256;
        });
        for(std::size_t i=0;i<ordered.size();++i){
            const auto& state=*ordered[i];
            const auto path=payload.getChildFile(blobFileName(state.sha256,i,compact));
            // The generation directory is private staging, not yet visible
            // from HEAD. No extra TemporaryFile or duplicate copy is needed.
            auto output=path.createOutputStream();
            if(!output||!output->openedOk()||
               !output->write(state.bytes.getData(),state.bytes.getSize()))
                return "Cannot write staged vendor state; verify storage path and permissions";
            output->flush();
            if(output->getStatus().failed())return "Cannot flush staged vendor state";
            output.reset();
            if(path.getSize()!=static_cast<juce::int64>(state.bytes.getSize())||
               !juce::SHA256(path).toHexString().equalsIgnoreCase(state.sha256))
                return "Cannot verify staged vendor state";
        }
        MixerSessionDocument reread;
        std::vector<armix::shows::BinaryState> copies;
        const auto stageError=readGeneration(stage,reread,copies,true,false);
        if(stageError.isNotEmpty())return "Staged session verification failed: "+stageError;
        if(Codec::encode(reread)!=json)return "Staged session document readback changed";
        const auto committed=versions.getChildFile(id);
        if(committed.exists()||!stage.moveFileTo(committed))
            return "Cannot publish immutable mixer generation";
        juce::String previous,retired;
        if(head.existsAsFile()) {
            previous=readPointer(head);
            if(previous.isEmpty())return "Current mixer HEAD invalid; recover explicitly";
            MixerSessionDocument older;
            std::vector<armix::shows::BinaryState> oldStates;
            const auto error=readGeneration(versions.getChildFile(previous),older,oldStates,true,false);
            if(error.isNotEmpty())
                return "Current mixer generation invalid; preserve it for recovery: "+error;
            retired=readPointer(previousPointer);
            const auto backupError=writePointer(previousPointer,previous);
            if(backupError.isNotEmpty())return backupError;
        }
        const auto error=writePointer(head,id);
        if(error.isEmpty()){
            if(committedGeneration)*committedGeneration=id;
            // Staging and both pointers are already committed. Retirement is
            // opportunistic IO only; a cleanup failure is not a Save failure.
            if(retention==Retention::rollingCheckpoint)
                try{retireRollingGeneration(retired,id,previous);}catch(...){}
        }
        return error;
    }

    // Explicit NEW replaces HEAD only after archiving the independently
    // verified previous checkpoint. PREVIOUS alone is not enough: the next
    // normal edit rotates it. All IO stays on the existing session worker.
    enum class ArchiveMode { none, newSession, resetIo, reopenArchive, verifiedFallback };
    juce::File archiveDirectory() const {return root_.getSiblingFile("SessionArchive");}
    juce::String commitNewSession(const MixerSessionDocument& doc,
                        const std::vector<armix::shows::BinaryState>& states,
                        ArchiveMode mode=ArchiveMode::newSession,const juce::var& archivedSoundPadBank={}) const {
        const bool reset=mode==ArchiveMode::resetIo;
        const bool reopen=mode==ArchiveMode::reopenArchive;
        const bool fallback=mode==ArchiveMode::verifiedFallback;
        if(fallback && (doc.logicalOnly || doc.outputs.secondaryMain() ||
           !MixerDeviceBindingPolicy::sameVerifiedPhysicalAsioMain(doc.binding,doc.outputs)))
            return "Fallback checkpoint requires verified physical ASIO MAIN";
        if(mode==ArchiveMode::none || (!fallback&&doc.resumeMain.value_or(false)) ||
           (!fallback && !reopen && (!doc.logicalOnly ||
             !doc.logicalInputs.references().empty() || !doc.logicalOutputs.references().empty() ||
             (!reset && (!states.empty() || !doc.inserts.empty() || !doc.hotkeys.empty() ||
                         !doc.request.sources.empty())))))
            return "New/reset session must be an unbound workspace";
        const auto head=root_.getChildFile("HEAD");
        if(head.exists()) {
            MixerSessionDocument old,checked;
            std::vector<armix::shows::BinaryState> oldStates,checkedStates;
            auto error=load(old,oldStates);
            if(error.isNotEmpty())return error;
            // The local SoundPad journal may be newer than the offline
            // checkpoint; archive the operator-captured bank with old graph.
            if(!archivedSoundPadBank.isVoid())old.soundPadBank=archivedSoundPadBank;
            if(reset){
                if(old.id!=doc.id || !old.logicalOnly ||
                   !old.logicalInputs.references().empty() || !old.logicalOutputs.references().empty())
                    return "Reset requires the same unassigned offline session";
                auto before=old,after=doc;
                before.logicalInputs={};before.logicalOutputs={};
                after.logicalInputs={};after.logicalOutputs={};
                if(Codec::encode(before)!=Codec::encode(after))
                    return "Reset would change mixer state outside I/O definitions";
            }else if(!reopen&&old.id==doc.id)return "New session identity must differ";
            const auto archive=archiveDirectory();
            if(archive.createDirectory().failed())return "Cannot create session archive";
            const auto file=archive.getNonexistentChildFile(old.id+"-"+juce::Uuid().toDashedString(),".smix",false);
            error=writeFile(file,old,oldStates);
            if(error.isNotEmpty())return error;
            old.resumeMain.reset(); // portable archive cannot auto-arm
            error=readFile(file,checked,checkedStates);
            if(error.isNotEmpty() || Codec::encode(old)!=Codec::encode(checked))
                return "Previous session archive readback failed";
        }else if(root_.getChildFile("PREVIOUS").exists())
            return "Previous checkpoint requires explicit recovery";
        else if(reset)return "Save an offline session before resetting its I/O";
        else if(fallback)return "Original session not available to archive";
        return commit(doc,states);
    }

    // A single portable JSON file, with content-addressed plug-in state.
    static juce::String writeFile(const juce::File& file,MixerSessionDocument doc,
                                  const std::vector<armix::shows::BinaryState>& states) {
        doc.resumeMain.reset();
        const auto json=Codec::encode(doc);
        MixerSessionDocument verified;
        if(!Codec::decode(json,verified))return "Cannot encode mixer file";
        auto root=juce::JSON::parse(json);
        auto blobs=juce::var(new juce::DynamicObject());
        std::set<juce::String> hashes,referenced;
        for(const auto& insert:doc.inserts)if(!insert.stateUnavailable)referenced.insert(insert.sha256);
        juce::int64 total=0;
        for(const auto& state:states) {
            const auto size=static_cast<juce::int64>(state.bytes.getSize());
            total+=size;
            if(!safeHash(state.sha256)||!hashes.insert(state.sha256).second||
               size>maxState||total>maxTotal||
               juce::SHA256(state.bytes).toHexString()!=state.sha256)
                return "Invalid mixer plug-in state";
            blobs.getDynamicObject()->setProperty(state.sha256,
                juce::Base64::toBase64(state.bytes.getData(),state.bytes.getSize()));
        }
        if(hashes!=referenced||hashes.size()>maxStates)
            return "Incomplete mixer plug-in state";
        root.getDynamicObject()->setProperty("pluginState",blobs);
        juce::TemporaryFile staging(file);
        // Hash the exact UTF-8 payload once, then verify the staged bytes on
        // IO before replacing the selected target. The previous file survives
        // a failed write/readback; no second JSON parse or vendor blob copy.
        const auto payload=juce::JSON::toString(root,false);
        const auto bytes=payload.getNumBytesAsUTF8();
        const auto expected=juce::SHA256(payload.toRawUTF8(),bytes);
        // TemporaryFile is already a fresh, private sibling. replaceWithData
        // would allocate another nested TemporaryFile (and a longer path);
        // direct write avoids the second replacement and Windows path limit.
        auto output=staging.getFile().createOutputStream();
        if(!output||!output->openedOk()||!output->write(payload.toRawUTF8(),bytes))
            return "Could not write mixer file; previous file preserved";
        output->flush();
        if(output->getStatus().failed())
            return "Could not flush mixer file; previous file preserved";
        output.reset(); // close before checksum and final atomic overwrite
        if(staging.getFile().getSize()!=static_cast<juce::int64>(bytes) ||
           juce::SHA256(staging.getFile())!=expected)
            return "Mixer file verification failed; previous file preserved";
        if(!staging.overwriteTargetFileWithTemporary())
            return "Could not replace mixer file; previous file preserved";
        return {};
    }

    static juce::String readFile(const juce::File& file,MixerSessionDocument& out,
                                 std::vector<armix::shows::BinaryState>& states) {
        constexpr auto maxFile=maxJson+(maxTotal*4/3)+maxStates*80;
        const auto size=file.getSize();
        if(!file.hasFileExtension(".smix")||!file.existsAsFile()||size<1||size>maxFile)
            return "Mixer file is missing, invalid or too large";
        juce::MemoryBlock contents;
        if(!Input::read(file,maxFile,contents))
            return "Could not read mixer file";
        juce::String text;
        if(!Input::decodeUtf8(contents,text)||!Input::jsonStructure(text))return "Mixer JSON exceeds structural bounds";
        auto root=juce::JSON::parse(text);
        if(!root.isObject())return "Invalid mixer JSON";
        const auto blobs=root.getProperty("pluginState",{});
        if(!blobs.isObject())return "Mixer plug-in state is missing";
        root.getDynamicObject()->removeProperty("pluginState");
        root.getDynamicObject()->removeProperty("resumeMain");
        MixerSessionDocument doc;
        if(!Codec::decode(juce::JSON::toString(root,false),doc))
            return "Invalid mixer session";
        std::set<juce::String> referenced;
        for(const auto& insert:doc.inserts)if(!insert.stateUnavailable)referenced.insert(insert.sha256);
        const auto& properties=blobs.getDynamicObject()->getProperties();
        if(referenced.size()>maxStates||static_cast<int>(referenced.size())!=properties.size())
            return "Incomplete mixer plug-in state";
        std::vector<armix::shows::BinaryState> verified;
        juce::int64 total=0;
        for(const auto& hash:referenced) {
            const auto state=blobs.getProperty(hash,{});
            if(!safeHash(hash)||!state.isString()||state.toString().length()>((maxState+2)/3)*4)
                return "Invalid mixer plug-in state";
            juce::MemoryOutputStream decoded;
            if(!juce::Base64::convertFromBase64(decoded,state.toString()))
                return "Invalid mixer plug-in state encoding";
            const auto bytes=static_cast<juce::int64>(decoded.getDataSize());
            total+=bytes;
            if(bytes>maxState||total>maxTotal||juce::SHA256(decoded.getMemoryBlock()).toHexString()!=hash)
                return "Mixer plug-in state failed verification";
            verified.push_back({hash,decoded.getMemoryBlock()});
        }
        out=std::move(doc);
        states=std::move(verified);
        return {};
    }

    // Serialized session IO worker only. A small atomic overlay references
    // the immutable HEAD's verified FX blobs; never copy them on each fader
    // change. New FX without a captured binary require a full idle checkpoint.
    juce::String commitLiveControls(MixerSessionDocument draft) const {
        if(draft.logicalOnly||!armix::shows::detail::uuid(draft.id))
            return "Invalid live checkpoint identity";
        const auto head=root_.getChildFile("HEAD");
        const auto generation=readPointer(head);
        if(generation.isEmpty()) {
            if(exists()||!draft.inserts.empty())
                return "Live checkpoint awaits first verified FX snapshot";
            return commit(draft,{},nullptr,Retention::rollingCheckpoint);
        }
        MixerSessionDocument base;
        std::vector<armix::shows::BinaryState> blobs;
        // The immutable generation was fully verified when committed. During
        // live updates validate metadata and bounded blob paths/sizes only;
        // full binary SHA verification remains mandatory on restore.
        auto error=readGeneration(root_.getChildFile("versions").getChildFile(generation),base,blobs,false);
        if(error.isNotEmpty())return error;
        if(!attachLiveHashes(base,draft))
            return "Live checkpoint awaits verified FX snapshot for current session";
        const auto json=Codec::encode(draft);
        MixerSessionDocument verified;
        if(json.getNumBytesAsUTF8()>maxJson||!Codec::decode(json,verified))
            return "Live checkpoint document rejected";
        const auto file=root_.getChildFile("LIVE_CONTROLS");
        if(!Input::managedPath(root_,file))return "Unsafe live checkpoint path";
        // Compare canonical metadata only; do not rewrite identical state.
        const auto prior=readLiveControls(generation,base,blobs);
        if(prior!=OverlayResult::invalid) {
            base.savedMs=draft.savedMs;
            if(Codec::encode(base)==json)return {};
        }
        const auto hash=juce::SHA256(json.toRawUTF8(),json.getNumBytesAsUTF8()).toHexString();
        const auto payload=generation+"\n"+hash+"\n"+json;
        juce::TemporaryFile staging(file);
        // The receipt has LF separators, but Codec::encode emits CRLF JSON
        // in JUCE. Text-mode writing normalises the JSON after hashing it.
        // Preserve the exact UTF-8 bytes (no BOM or line-ending conversion).
        auto output=staging.getFile().createOutputStream();
        if(!output||!output->openedOk()||
           !output->write(payload.toRawUTF8(),payload.getNumBytesAsUTF8()))
            return "Cannot stage live checkpoint";
        output->flush();
        if(output->getStatus().failed())return "Cannot flush live checkpoint";
        output.reset(); // close before bounded readback and atomic replacement
        juce::String check;
        if(!Input::text(staging.getFile(),maxJson+128,check)||check!=payload||
           readPointer(head)!=generation)
            return "Live checkpoint readback or HEAD changed";
        return staging.overwriteTargetFileWithTemporary()
            ?juce::String{}:juce::String("Cannot atomically publish live checkpoint");
    }

    struct LivePortableResult {
        bool usedVerifiedFx=false;
        std::size_t omittedFx=0;
    };

    // IO worker only. Export to the exact user-selected file; never advance
    // durable HEAD. A recovery snapshot using cached or omitted FX state
    // is not a current complete Save and must never replace an existing file.
    juce::String exportLiveSnapshot(const juce::File& file,MixerSessionDocument draft,
                                    LivePortableResult& result,bool allowOmittedFx=false) const {
        result={};
        if(file.isDirectory()||draft.logicalOnly||!armix::shows::detail::uuid(draft.id))
            return "Cannot save mixer file";
        std::vector<armix::shows::BinaryState> states;
        const auto count=draft.inserts.size();
        if(count){
            // Exact rack identity does NOT prove that its current parameters
            // equal the previously verified FX blob. This path was entered
            // because a fresh complete capture could not be obtained.
            if(file.exists())
                return "FX settings not ready to save. Previous mixer preserved; retry Save or choose a new name for a recovery copy.";
            const auto head=root_.getChildFile("HEAD");
            const auto generation=readPointer(head);
            MixerSessionDocument verified;
            auto candidate=draft;
            if(generation.isNotEmpty()&&
               readGeneration(root_.getChildFile("versions").getChildFile(generation),verified,states).isEmpty()&&
               generation==readPointer(head)&&attachLiveHashes(verified,candidate)){
                std::set<juce::String> wanted;
                for(const auto& insert:candidate.inserts)wanted.insert(insert.sha256);
                std::erase_if(states,[&](const auto& blob){return !wanted.contains(blob.sha256);});
                draft=std::move(candidate);
                result.usedVerifiedFx=true;
            }else{
                // Normal Save must never create a file missing FX. The
                // controls-only path is reserved for an explicit recovery
                // export (if requested), not an automatic Save fallback.
                if(!allowOmittedFx)return "FX settings not ready to save. No complete mixer file was written; previous mixer preserved.";
                result.omittedFx=count;
                states.clear();
                draft.inserts.clear();
                draft.rackBypassed.clear();
                auto roster=draft.roster.channels();
                for(auto& channel:roster)channel.insertCatalogIds.clear();
                if(!draft.roster.restoreExact(draft.acceptedRevision,roster))
                    return "Cannot encode the controls-only mixer roster";
            }
        }
        return writeFile(file,std::move(draft),states);
    }

    // Read normal HEAD only: no silent fallback to an older performance.
    juce::String load(MixerSessionDocument& out,
                      std::vector<armix::shows::BinaryState>& states,
                      juce::String* loadedGeneration=nullptr) const {
        const auto pointer=readPointer(root_.getChildFile("HEAD"));
        if(pointer.isEmpty())return "Mixer session HEAD missing or invalid";
        MixerSessionDocument doc;
        std::vector<armix::shows::BinaryState> binary;
        const auto error=readGeneration(root_.getChildFile("versions").getChildFile(pointer),
                                        doc,binary);
        if(error.isNotEmpty())return error;
        if(readPointer(root_.getChildFile("HEAD"))!=pointer)
            return "Mixer HEAD changed during read";
        // Only a matching, validated overlay may replace base metadata.
        // Missing/corrupt overlay never discards the verified FX checkpoint.
        if(readLiveControls(pointer,doc,binary)==OverlayResult::invalid)
            doc.resumeMain=false;
        if(readPointer(root_.getChildFile("HEAD"))!=pointer)
            return "Mixer HEAD changed during live checkpoint read";
        // A recovered generation must stay muted even if the process dies
        // before its first new checkpoint. The marker is bound to this HEAD.
        const auto recovery=root_.getChildFile("RECOVERED_MUTED");
        if(recovery.exists()) {
            const auto recovered=readPointer(recovery);
            if(recovered.isEmpty()||recovered==pointer)doc.resumeMain=false;
        }
        out=std::move(doc);states=std::move(binary);
        if(loadedGeneration)*loadedGeneration=pointer;
        return {};
    }
    // Bounded metadata for Show browsing. No blob copies or vendor code;
    // full load/recovery still validates every hash before recall.
    juce::String inspectGeneration(bool previous,MixerSessionDocument& out) const {
        const auto file=root_.getChildFile(previous?"PREVIOUS":"HEAD");
        if(!Input::managedPath(root_,file))return "Unsafe mixer generation pointer";
        const auto pointer=readPointer(file);
        if(pointer.isEmpty())return "Mixer generation pointer missing";
        MixerSessionDocument doc;
        std::vector<armix::shows::BinaryState> unused;
        auto error=readGeneration(root_.getChildFile("versions").getChildFile(pointer),doc,unused,false);
        if(error.isNotEmpty())return error;
        if(readPointer(file)!=pointer)return "Mixer generation changed during inspection";
        out=std::move(doc);return {};
    }
    // Presence is distinct from validity; callers must load/recover.
    bool exists() const noexcept {
        return root_.getChildFile("HEAD").exists()||root_.getChildFile("PREVIOUS").exists();
    }
    // Recovery does NOT arm output or publish a graph. Valid HEAD wins.
    juce::String recoverPrevious() const {
        MixerSessionDocument recovered;
        std::vector<armix::shows::BinaryState> states;
        return recoverPrevious(recovered,states);
    }
    juce::String recoverPrevious(MixerSessionDocument& out,
                     std::vector<armix::shows::BinaryState>& states) const {
        const auto head=root_.getChildFile("HEAD");
        const auto before=readPointer(head);
        MixerSessionDocument verified;
        std::vector<armix::shows::BinaryState> binary;
        if(load(verified,binary).isEmpty())
            return "Saved mixer generation is already verified";
        const auto pointer=readPointer(root_.getChildFile("PREVIOUS"));
        if(pointer.isEmpty())return "Last-good mixer pointer missing";
        auto error=readGeneration(root_.getChildFile("versions").getChildFile(pointer),
                                  verified,binary);
        if(error.isNotEmpty())return "Previous mixer generation invalid: "+error;
        if(readPointer(head)!=before)
            return "Mixer HEAD changed during recovery";
        // Publish the disarm marker BEFORE HEAD: a crash between these
        // atomic writes cannot allow the recovered generation to auto-arm.
        const auto marker=root_.getChildFile("RECOVERED_MUTED");
        if(!Input::managedPath(root_,marker))return "Unsafe mixer recovery marker path";
        error=writePointer(marker,pointer);
        if(error.isNotEmpty())return error;
        error=writePointer(head,pointer);
        if(error.isNotEmpty())return error;
        if(readPointer(head)!=pointer)
            return "Mixer HEAD changed after recovery";
        // Return the same verified immutable generation that was published.
        // No second blob read or hash pass is needed on the control thread.
        verified.resumeMain=false;
        out=std::move(verified);
        states=std::move(binary);
        return {};
    }
private:
    juce::File root_;
    void retireRollingGeneration(const juce::String& retired,const juce::String& current,
                                 const juce::String& previous) const {
        if(retired.isEmpty()||retired==current||retired==previous||
           !armix::shows::detail::uuid(retired))return;
        const auto head=root_.getChildFile("HEAD"),prev=root_.getChildFile("PREVIOUS");
        const auto marker=root_.getChildFile("RECOVERED_MUTED");
        const auto stillRetired=[&]{
            return readPointer(head)==current&&readPointer(prev)==previous&&
                readPointer(marker)!=retired;
        };
        if(!stillRetired())return;
        const auto generation=root_.getChildFile("versions").getChildFile(retired);
        const auto owned=generation.getChildFile("ROLLING_CHECKPOINT");
        const auto blobs=generation.getChildFile("blobs");
        if(!Input::managedPath(root_,owned)||readPointer(owned)!=retired||
           !Input::managedPath(root_,blobs)||!blobs.isDirectory())return;
        // Retired directories are not a user archive. Still reject unexpected
        // files, symlinks/reparse points or invalid manifests rather than
        // recursively deleting a directory. Inspect metadata, not blob bytes.
        MixerSessionDocument doc;
        std::vector<armix::shows::BinaryState> unused;
        if(readGeneration(generation,doc,unused,false,false).isNotEmpty())return;
        const bool compact=generation.getChildFile("blob-layout").existsAsFile();
        std::set<juce::String> generationNames{"mixer.json","mixer.sha256","blobs","ROLLING_CHECKPOINT"};
        if(compact)generationNames.insert("blob-layout");
        const auto validChildren=[&](const juce::File& dir,const std::set<juce::String>& names){
            if(!Input::managedPath(root_,dir))return false;
            const auto children=dir.findChildFiles(juce::File::findFilesAndDirectories,false,"*",
                juce::File::FollowSymlinks::no);
            if(children.size()!=static_cast<int>(names.size()))return false;
            for(const auto& child:children)
                if(!names.contains(child.getFileName())||!Input::managedPath(root_,child))return false;
            return true;
        };
        std::set<juce::String> hashes,blobNames;
        for(const auto& fx:doc.inserts)if(!fx.stateUnavailable)hashes.insert(fx.sha256);
        std::size_t ordinal=0;
        for(const auto& hash:hashes)blobNames.insert(blobFileName(hash,ordinal++,compact));
        if(!validChildren(generation,generationNames)||!validChildren(blobs,blobNames)||
           !stillRetired())return;
        // Delete only files from the exact known manifest and then the empty
        // directories. A failed cleanup leaves an unreferenced remnant; HEAD,
        // PREVIOUS, explicitly saved files and the older legacy journal stay.
        const auto removeOwned=[&](const juce::File& file){
            return Input::managedPath(root_,file)&&file.deleteFile();
        };
        for(const auto& name:blobNames)if(!removeOwned(blobs.getChildFile(name)))return;
        if(!removeOwned(blobs))return;
        for(const auto& name:generationNames)
            if(name!="blobs"&&name!="ROLLING_CHECKPOINT"&&!removeOwned(generation.getChildFile(name)))return;
        if(removeOwned(owned))(void)removeOwned(generation);
    }
    enum class OverlayResult { absent, applied, invalid };
    // Exact durable instance identity, not slot number or plugin display name.
    // MOVE/REMOVE may reuse a blob; ADD/REPLACE with a new instance cannot.
    static bool attachLiveHashes(const MixerSessionDocument& base,MixerSessionDocument& draft) {
        if(base.logicalOnly||draft.logicalOnly||base.id!=draft.id)return false;
        std::map<juce::String,const StoredInsert*> byId;
        for(const auto& fx:base.inserts)
            if(fx.instanceId.isNotEmpty()&&!byId.emplace(fx.instanceId,&fx).second)return false;
        std::set<juce::String> used;
        for(auto& fx:draft.inserts) {
            const auto it=byId.find(fx.instanceId);
            if(fx.instanceId.isEmpty()||it==byId.end()||!used.insert(fx.instanceId).second)
                return false;
            const auto& old=*it->second;
            if(old.stateUnavailable||fx.stateUnavailable||old.catalogId!=fx.catalogId||old.path!=fx.path||old.uid!=fx.uid||
               (fx.sha256.isNotEmpty()&&fx.sha256!=old.sha256))return false;
            fx.sha256=old.sha256;
        }
        return true;
    }
    OverlayResult readLiveControls(const juce::String& generation,MixerSessionDocument& doc,
            std::vector<armix::shows::BinaryState>& blobs) const {
        const auto file=root_.getChildFile("LIVE_CONTROLS");
        if(!file.exists())return OverlayResult::absent;
        juce::String text;
        if(!Input::managedPath(root_,file)||!Input::text(file,maxJson+128,text))
            return OverlayResult::invalid;
        // Fixed-width ASCII header; stale overlays after a new full HEAD
        // (including NEW/Open/archive) cannot replace that generation.
        if(text.length()<102||text[36]!='\n'||text[101]!='\n')
            return OverlayResult::invalid;
        const auto bound=text.substring(0,36);
        if(!armix::shows::detail::uuid(bound))return OverlayResult::invalid;
        if(bound!=generation)return OverlayResult::absent;
        const auto expected=text.substring(37,101),json=text.substring(102);
        MixerSessionDocument candidate;
        if(!safeHash(expected)||juce::SHA256(json.toRawUTF8(),json.getNumBytesAsUTF8()).toHexString()!=expected||
           !Codec::decode(json,candidate)||!attachLiveHashes(doc,candidate))
            return OverlayResult::invalid;
        std::set<juce::String> hashes;
        for(const auto& fx:candidate.inserts)if(!fx.stateUnavailable)hashes.insert(fx.sha256);
        std::erase_if(blobs,[&](const auto& blob){return !hashes.contains(blob.sha256);});
        doc=std::move(candidate);
        return OverlayResult::applied;
    }
    static bool needsCompactBlobPaths(const juce::File& payload) noexcept {
        // UTF-8 byte count is conservative for Windows UTF-16 path length.
        // Allow room for the legacy name, separator and temporary suffix.
        return payload.getFullPathName().getNumBytesAsUTF8()+1u+68u+32u>=260u;
    }
    static juce::String blobFileName(const juce::String& hash,std::size_t ordinal,bool compact) {
        return compact?juce::String(static_cast<int>(ordinal))+".bin":hash+".bin";
    }
    static bool safeHash(const juce::String& hash) {
        return hash.length()==64 && hash.containsOnly("0123456789abcdef");
    }
    static juce::String readPointer(const juce::File& file) {
        if(!file.existsAsFile()||file.getSize()<1||file.getSize()>128)return {};
        juce::String value;
        if(!Input::text(file,128,value))return {};
        const auto name=value.trim();
        return armix::shows::detail::uuid(name)?name:juce::String{};
    }
    static juce::String writePointer(const juce::File& file,const juce::String& id) {
        if(!armix::shows::detail::uuid(id)||file.isSymbolicLink())return "Invalid mixer generation pointer";
        juce::TemporaryFile staging(file);
        auto output=staging.getFile().createOutputStream();
        if(!output||!output->writeText(id+"\n",false,false,"\n"))
            return "Cannot stage mixer HEAD";
        output->flush();
        if(output->getStatus().failed())return "Cannot flush mixer HEAD";
        output.reset();
        return staging.overwriteTargetFileWithTemporary()
            ?juce::String{}:juce::String("Cannot atomically publish mixer HEAD");
    }
    static juce::String readGeneration(const juce::File& generation,
                       MixerSessionDocument& out,
                       std::vector<armix::shows::BinaryState>& states,
                       bool verifyBlobs=true,bool retainBlobs=true) {
        const auto jsonFile=generation.getChildFile("mixer.json");
        const auto sumFile=generation.getChildFile("mixer.sha256");
        if(!generation.isDirectory()||!jsonFile.existsAsFile()||
           jsonFile.getSize()<1||jsonFile.getSize()>maxJson||
           !sumFile.existsAsFile()||sumFile.getSize()!=64)
            return "Mixer JSON generation missing/oversized";
        const auto versions=generation.getParentDirectory();
        const auto root=versions.getFileName()=="versions"?versions.getParentDirectory():versions;
        if(!Input::managedPath(root,jsonFile)||!Input::managedPath(root,sumFile)||
           !Input::managedPath(root,generation.getChildFile("blobs")))return "Unsafe mixer generation storage path";
        juce::String text,sum;
        if(!Input::text(jsonFile,maxJson,text)||!Input::text(sumFile,64,sum))return "Mixer generation read exceeded bounds";
        const auto expected=sum.trim();
        if(!safeHash(expected)||
           juce::SHA256(text.toRawUTF8(),text.getNumBytesAsUTF8()).toHexString()!=expected)
            return "Mixer document SHA mismatch";
        MixerSessionDocument doc;
        if(!Codec::decode(text,doc))
            return "Mixer session semantic validation rejected";
        std::set<juce::String> hashes;
        for(const auto& insert:doc.inserts)if(!insert.stateUnavailable)hashes.insert(insert.sha256);
        if(hashes.size()>maxStates)return "Mixer vendor state reference count exceeded";
        const auto layout=generation.getChildFile("blob-layout");
        bool compact=false;
        if(layout.exists()||layout.isSymbolicLink()){
            juce::String mode;
            if(!Input::managedPath(root,layout)||!Input::text(layout,32,mode)||
                mode.trim()!="ordinal-v1")return "Invalid mixer blob layout";
            compact=true;
        }
        std::vector<armix::shows::BinaryState> binaries;
        juce::int64 total=0;
        std::size_t ordinal=0;
        for(const auto& hash:hashes) {
            if(!safeHash(hash))return "Unsafe mixer state hash";
            const auto file=generation.getChildFile("blobs").getChildFile(blobFileName(hash,ordinal++,compact));
            if(!file.existsAsFile()||file.getSize()<0||file.getSize()>maxState)
                return "Mixer VST3 state missing or oversized";
            if(!Input::managedPath(root,file))return "Unsafe mixer blob path";
            if(!verifyBlobs) {
                const auto size=file.getSize();
                if(size<0||size>maxState||size>maxTotal-total)return "Mixer vendor state budget exceeded";
                total+=size;
                continue;
            }
            armix::shows::BinaryState blob;
            blob.sha256=hash;
            if(!Input::read(file,std::min(maxState,maxTotal-total),blob.bytes,true)||
               juce::SHA256(blob.bytes).toHexString()!=hash)
                return "Mixer vendor state changed on disk";
            total+=static_cast<juce::int64>(blob.bytes.getSize());
            // Commit verification needs every hash, not another resident
            // copy of the entire 128 MB generation. Load/recall retain bytes.
            if(retainBlobs)binaries.push_back(std::move(blob));
        }
        out=std::move(doc);states=std::move(binaries);
        return {};
    }
};
} // namespace armix::session
