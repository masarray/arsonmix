// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "RuntimeVst3GraphProcessor.h"
#include "NativeMixerSessionDocument.h"
#include "NativeMixerSessionFxIdentity.h"
#include "NativeLogicalMixerWorkspace.h"
#include "NativeFxRackArchive.h"
#include "Vst3DescriptionCache.h"
#include <unordered_map>
#include <unordered_set>
#include <string>

namespace armix::vst {
// Persisted external worker staging shared by the actual session factory
// and the real DLL fixture, without depending on every built-in DSP target.
class RuntimeVst3SessionRestoreBatch final {
public:
    // Existing mixer-session IO thread only. No main-process vendor
    // instantiation, no callback and no additional host thread.
    template<class Skip>
    juce::String stage(const armix::session::MixerSessionDocument& doc,
            const std::vector<armix::shows::BinaryState>& states,
            const juce::File& executable,double rate,int frames,Skip&& skip,
            const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{}) {
        return stageImpl(doc,states,executable,rate,frames,skip,cache,{},nullptr);
    }
    // Capture missing logical default state from the SAME worker later
    // consumed by the physical bank. Publish the candidate only on success.
    template<class Skip>
    juce::String stage(armix::session::MixerSessionDocument& doc,
            std::vector<armix::shows::BinaryState>& states,
            const juce::File& executable,double rate,int frames,Skip&& skip,
            const std::vector<armix::session::StoredInsert>& defaults,
            const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{}) {
        if(defaults.empty())return stageImpl(doc,states,executable,rate,frames,skip,cache,{},nullptr);
        armix::session::NativeLogicalMixerWorkspace candidate;
        if(!doc.logicalOnly||!candidate.load(doc,states))return "Invalid logical default preparation";
        const auto error=stageImpl(doc,states,executable,rate,frames,skip,cache,defaults,&candidate);
        if(error.isEmpty()){doc=candidate.document();states=candidate.states();}
        return error;
    }
    // Physical session restore isolates worker refusal in the slot that
    // owns it. Strict rack import and newly-authored default slots keep
    // their existing all-or-nothing admission semantics.
    template<class Skip>
    juce::String stageSession(armix::session::MixerSessionDocument& doc,
            std::vector<armix::shows::BinaryState>& states,const juce::File& executable,
            double rate,int frames,Skip&& skip,
            const std::vector<armix::session::StoredInsert>& defaults={},
            const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{}) {
        if(defaults.empty())return stageImpl(doc,states,executable,rate,frames,skip,cache,{},nullptr,false,true);
        armix::session::NativeLogicalMixerWorkspace candidate;
        if(!doc.logicalOnly||!candidate.load(doc,states))return "Invalid logical default preparation";
        const auto error=stageImpl(doc,states,executable,rate,frames,skip,cache,defaults,&candidate,false,true);
        if(error.isEmpty()){doc=candidate.document();states=candidate.states();}
        return error;
    }
    // Explicit legacy routing APPLY uses transient lane/slot keys, never
    // persisted ChannelIds. Prepare only missing owners on the same IO
    // worker and retain the receipt from the actual worker used for PCM.
    juce::String stageRoutingDefaults(const std::vector<armix::session::StoredInsert>& defaults,
            const juce::File& executable,double rate,int frames,
            const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{}) {
        armix::session::MixerSessionDocument doc;
        return stageImpl(doc,{},executable,rate,frames,[](const juce::String&){return false;},
            cache,defaults,nullptr,true);
    }
private:
    static std::string slotKey(const armix::session::StoredInsert& insert) {
        return std::to_string(insert.channel.value)+":"+std::to_string(insert.slot);
    }
    template<class Skip>
    juce::String stageImpl(const armix::session::MixerSessionDocument& doc,
            const std::vector<armix::shows::BinaryState>& states,
            const juce::File& executable,double rate,int frames,Skip&& skip,
            const armix::vst::DescriptionCache& cache,
            const std::vector<armix::session::StoredInsert>& defaults,
            armix::session::NativeLogicalMixerWorkspace* candidate,bool routingDefaults=false,
            bool recoverStored=false) {
        if(!entries_.empty())return "Runtime restore batch already used";
        rate_=rate;frames_=frames;executable_=executable;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
        std::unordered_map<std::string,const armix::shows::BinaryState*> byHash;
        for(const auto& state:states)
            if(!byHash.emplace(state.sha256.toStdString(),&state).second)
                return "Duplicate mixer vendor-state blob identity";
        // Validate all identities and state receipts before launching any
        // vendor. Shared state blobs are hashed once even for cloned racks.
        struct Planned {
            const armix::session::StoredInsert* insert;
            const armix::shows::BinaryState* state;
            std::optional<juce::PluginDescription> description;
        };
        std::vector<Planned> plan;
        std::unordered_set<std::string> identities,verifiedHashes,slots;
        plan.reserve(doc.inserts.size()+defaults.size());
        const auto resolve=[&](const armix::session::StoredInsert& insert){
            const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline-std::chrono::steady_clock::now()).count();
            // One uncached module must not consume the batch deadline.
            const auto budget=recoverStored&&insert.sha256.isNotEmpty()?
                std::min<std::int64_t>(remaining,1500):remaining;
            return cache.findOrScanOnIo(insert.path,insert.uid,insert.name,
                static_cast<int>(std::max<std::int64_t>(0,budget)));
        };
        for(const auto& insert:doc.inserts){
            if(skip(insert.catalogId))continue;
            if(!recoverStored&&std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
            const auto found=byHash.find(insert.sha256.toStdString());
            if(found==byHash.end()||(!recoverStored&&found->second->bytes.isEmpty())||
               found->second->bytes.getSize()>armix::storage::NativePresetArchive::maxStateBytes||
               (verifiedHashes.insert(found->first).second&&
                juce::SHA256(found->second->bytes).toHexString()!=insert.sha256))
                return "Missing or corrupt isolated VST3 state: "+insert.catalogId;
            const auto desc=std::chrono::steady_clock::now()<deadline&&!found->second->bytes.isEmpty()?
                resolve(insert):std::optional<juce::PluginDescription>{};
            if(!desc&&!recoverStored)return "Isolated VST3 identity unavailable: "+insert.catalogId;
            if(!slots.insert(slotKey(insert)).second||
               (insert.instanceId.isNotEmpty()&&!identities.insert(insert.instanceId.toStdString()).second))
                return "Duplicate isolated VST3 slot or instance identity";
            plan.push_back({&insert,found->second,desc});
        }
        for(const auto& insert:defaults){
            if((!routingDefaults&&(!candidate||!doc.logicalOnly))||skip(insert.catalogId)||
               std::chrono::steady_clock::now()>=deadline)
                return "Invalid isolated VST3 default preparation";
            const auto* row=doc.roster.find(insert.channel);
            if((!routingDefaults&&(!row||insert.slot>=row->insertCatalogIds.size()||
               row->insertCatalogIds[insert.slot]!=insert.catalogId.toStdString()||
               candidate->storedFx(insert.channel,insert.slot)))||
               (routingDefaults&&(!insert.channel.value||insert.slot>=8||insert.catalogId.isEmpty()))||
               insert.sha256.isNotEmpty()||
               !slots.insert(slotKey(insert)).second||
               (insert.instanceId.isNotEmpty()&&!identities.insert(insert.instanceId.toStdString()).second))
                return "Invalid or duplicate logical VST3 default slot";
            const auto desc=resolve(insert);
            if(!desc)return "Isolated VST3 identity unavailable: "+insert.catalogId;
            plan.push_back({&insert,nullptr,*desc});
        }
        // Bound simultaneous cold starts (not total resident owners).
        // All process preparation remains on the same existing IO thread.
        // No partially published graph: stage every ready or locally
        // unavailable owner, then hand off one complete bank on CONTROL.
        decltype(entries_) staged;
        constexpr std::size_t maxLaunching=4;
        std::size_t routingStateBytes=0;
        for(std::size_t base=0;base<plan.size();base+=maxLaunching){
            const auto end=std::min(base+maxLaunching,plan.size());
            std::vector<Entry> launching;
            launching.reserve(end-base);
            for(auto i=base;i<end;++i){
                const auto& p=plan[i];
                if(!p.description||std::chrono::steady_clock::now()>=deadline){
                    if(!recoverStored||!p.state)return "Isolated VST3 restore timed out";
                    stageUnavailable(staged,*p.insert,p.description?&*p.description:nullptr);
                    continue;
                }
                auto worker=std::make_unique<armix::vst::RuntimeVst3Process>();
                const bool started=p.state?
                    worker->start(executable,*p.description,rate,frames,p.state->bytes):
                    worker->start(executable,*p.description,rate,frames);
                if(!started){
                    if(!recoverStored||!p.state)return "Isolated VST3 worker launch failed: "+p.insert->catalogId;
                    stageUnavailable(staged,*p.insert,&*p.description);
                    continue;
                }
                launching.push_back({*p.insert,*p.description,std::move(worker),p.state==nullptr,false});
                if(recoverStored&&p.state)launching.back().restoreDeadline=
                    std::chrono::steady_clock::now()+std::chrono::seconds(4);
            }
            while(!launching.empty()){
                const auto now=std::chrono::steady_clock::now();
                for(auto i=launching.begin();i!=launching.end();){
                    if(now>=deadline&&(!recoverStored||i->needsDefaultState))
                        return "Isolated VST3 restore timed out";
                    if(i->worker->serviceStartup()){
                        if(i->needsDefaultState){
                            using Result=RuntimeVst3Process::ControlResult;
                            if(!i->worker->serviceMessageHealth())return "Isolated default worker unavailable";
                            if(!i->captureStarted){
                                if(!i->worker->beginControl(RuntimeVst3Shared::captureState))
                                    return "Isolated default capture rejected";
                                i->captureStarted=true;++i;continue;
                            }
                            auto receipt=i->worker->pollControl();
                            if(receipt.result==Result::pending){++i;continue;}
                            if(!i->worker->initialStateReceiptCurrent(receipt))
                                return "Invalid isolated default state: "+i->insert.catalogId;
                            if(routingDefaults){
                                routingStateBytes+=receipt.state.getSize();
                                if(routingStateBytes>128u*1024u*1024u)
                                    return "Routing FX state exceeds 128 MB";
                                i->defaultReceipt=std::move(receipt);
                            }else{
                                if(!candidate->saveFx(i->insert,std::move(receipt.state)))
                                    return "Invalid isolated default state: "+i->insert.catalogId;
                                const auto* accepted=candidate->storedFx(i->insert.channel,i->insert.slot);
                                if(!accepted)return "Isolated default slot unavailable";
                                i->insert=*accepted;
                            }
                        }
                        const auto key=slotKey(i->insert);
                        staged.emplace(key,std::move(*i));i=launching.erase(i);
                    }else if(now>=deadline||now>=i->restoreDeadline||i->worker->startupFailed()){
                        if(!recoverStored||i->needsDefaultState)
                            return "Isolated VST3 restore failed: "+i->insert.catalogId;
                        stageUnavailable(staged,i->insert,&i->description);
                        i=launching.erase(i); // dropped worker retires without waiting
                    }else ++i;
                }
                if(!launching.empty())std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        entries_=std::move(staged);
        return {};
    }
public:
    // CONTROL only. One-use owner, exact transient slot and catalog identity.
    juce::String takeRoutingDefault(const armix::session::StoredInsert& insert,
            std::unique_ptr<juce::AudioPluginInstance>& out) {
        const auto found=entries_.find(slotKey(insert));
        if(found==entries_.end())return "Isolated routing owner missing";
        auto& e=found->second;
        if(!e.defaultReceipt||e.insert.catalogId!=insert.catalogId||
           e.insert.path!=insert.path||e.insert.uid!=insert.uid||e.insert.name!=insert.name||
           !e.worker||!e.worker->initialStateReceiptCurrent(*e.defaultReceipt))
            return "Isolated routing owner identity/state changed";
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        auto proxy=Proxy::create(executable_,e.description,rate_,frames_,e.defaultReceipt->state,
            std::move(e.worker),Proxy::Host::Fallback::silence);
        if(!proxy)return "Isolated routing owner no longer ready";
        entries_.erase(found);out=std::move(proxy);return {};
    }
    // Portable rack imports share the session worker preparation path.
    // Rack files carry no owner IDs; staging assigns private one-use IDs.
    template<class Skip>
    juce::String stageRack(const armix::storage::FxRackFile& rack,
            armix::mixer::ChannelId channel,const juce::File& executable,
            double rate,int frames,Skip&& skip,
            const armix::vst::DescriptionCache& cache=armix::vst::DescriptionCache{},
            bool legacyDefaultState=false) {
        if(!rackInserts_.empty()||!entries_.empty()||rack.effects.size()>8||
           (rack.single&&rack.effects.size()!=1))
            return "Invalid isolated rack preparation";
        armix::session::MixerSessionDocument doc;
        std::vector<armix::shows::BinaryState> states;
        std::unordered_set<std::string> hashes;
        std::vector<armix::session::StoredInsert> defaults,all;
        for(const auto& fx:rack.effects){
            armix::session::StoredInsert insert;
            insert.channel=channel;insert.slot=all.size();
            insert.catalogId=fx.catalogId;insert.path=fx.path;insert.uid=fx.uid;
            insert.name=fx.name;insert.bypass=fx.bypass;
            insert.instanceId=juce::Uuid().toDashedString().toLowerCase();
            insert.sha256=juce::SHA256(fx.binary).toHexString();
            all.push_back(insert);
            if(legacyDefaultState&&!skip(insert.catalogId)&&fx.binary.isEmpty()){
                // v1 permits empty binary state (factory default). Capture
                // the receipt from the actual isolated worker used for PCM.
                insert.sha256.clear();defaults.push_back(std::move(insert));continue;
            }
            if(!skip(insert.catalogId)&&hashes.insert(insert.sha256.toStdString()).second)
                states.push_back({insert.sha256,fx.binary});
            doc.inserts.push_back(std::move(insert));
        }
        const auto error=defaults.empty()?stage(doc,states,executable,rate,frames,skip,cache):
            stageImpl(doc,states,executable,rate,frames,skip,cache,defaults,nullptr,true);
        if(error.isEmpty())rackInserts_=std::move(all);
        return error;
    }
    juce::String takeRack(const armix::session::StoredInsert& insert,
            const armix::shows::BinaryState& state,std::unique_ptr<juce::AudioProcessor>& out) {
        if(insert.slot>=rackInserts_.size())return "Isolated rack slot missing";
        const auto& staged=rackInserts_[insert.slot];
        if(staged.bypass!=insert.bypass)return "Isolated rack bypass changed";
        if(staged.channel!=insert.channel||staged.catalogId!=insert.catalogId||
           staged.path!=insert.path||staged.uid!=insert.uid||staged.name!=insert.name||
           staged.sha256!=insert.sha256||state.sha256!=insert.sha256)
            return "Isolated rack identity changed";
        auto exact=insert;
        exact.instanceId=staged.instanceId;
        const auto found=entries_.find(slotKey(exact));
        if(found!=entries_.end()&&found->second.defaultReceipt){
            if(!state.bytes.isEmpty()||juce::SHA256(state.bytes).toHexString()!=state.sha256)
                return "Isolated legacy default state changed";
            std::unique_ptr<juce::AudioPluginInstance> owner;
            const auto failure=takeRoutingDefault(exact,owner);
            if(failure.isEmpty())out=std::move(owner);
            return failure;
        }
        return take(exact,state,out);
    }
    // CONTROL only after IO completion. Consume one exact stable owner.
    juce::String take(const armix::session::StoredInsert& insert,const armix::shows::BinaryState& state,
            std::unique_ptr<juce::AudioProcessor>& out) {
        return takeImpl(insert,state,out,false).error;
    }
    armix::session::FxRestoreResult takeSession(const armix::session::StoredInsert& insert,
            const armix::shows::BinaryState& state,std::unique_ptr<juce::AudioProcessor>& out) {
        return takeImpl(insert,state,out,true);
    }
private:
    armix::session::FxRestoreResult takeImpl(const armix::session::StoredInsert& insert,
            const armix::shows::BinaryState& state,std::unique_ptr<juce::AudioProcessor>& out,
            bool recoverStored) {
        using Result=armix::session::FxRestoreResult;
        const auto found=entries_.find(slotKey(insert));
        if(found==entries_.end())return {juce::String("Isolated VST3 prepared owner missing")};
        auto& e=found->second;
        if(e.insert.channel!=insert.channel||e.insert.slot!=insert.slot||
           e.insert.instanceId!=insert.instanceId||e.insert.bypass!=insert.bypass||
           e.insert.catalogId!=insert.catalogId||e.insert.path!=insert.path||
           e.insert.uid!=insert.uid||e.insert.name!=insert.name||
           e.insert.sha256!=insert.sha256||state.sha256!=insert.sha256)
            return {juce::String("Isolated VST3 prepared identity changed")};
        const auto fallback=e.unavailable!=Result::Local::none?e.unavailable:
            e.description.isInstrument?Result::Local::silent:Result::Local::drySerial;
        if(!e.worker){
            entries_.erase(found);
            return {juce::String("Isolated VST3 slot unavailable"),recoverStored?fallback:Result::Local::none};
        }
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        auto proxy=Proxy::create(executable_,e.description,rate_,frames_,state.bytes,
            std::move(e.worker),Proxy::Host::Fallback::silence);
        entries_.erase(found);
        if(!proxy)return {juce::String("Isolated VST3 prepared worker no longer ready"),
            recoverStored?fallback:Result::Local::none};
        out=std::move(proxy);return {};
    }
    struct Entry {
        armix::session::StoredInsert insert;
        juce::PluginDescription description;
        std::unique_ptr<armix::vst::RuntimeVst3Process> worker;
        bool needsDefaultState=false,captureStarted=false;
        std::optional<RuntimeVst3Process::ControlReceipt> defaultReceipt;
        armix::session::FxRestoreResult::Local unavailable=armix::session::FxRestoreResult::Local::none;
        std::chrono::steady_clock::time_point restoreDeadline=std::chrono::steady_clock::time_point::max();
    };
    static void stageUnavailable(std::unordered_map<std::string,Entry>& staged,
            const armix::session::StoredInsert& insert,const juce::PluginDescription* description) {
        using Local=armix::session::FxRestoreResult::Local;
        Entry entry;entry.insert=insert;
        entry.unavailable=description&&!description->isInstrument?Local::drySerial:Local::silent;
        staged.emplace(slotKey(insert),std::move(entry));
    }
    std::unordered_map<std::string,Entry> entries_;
    std::vector<armix::session::StoredInsert> rackInserts_;
    juce::File executable_;
    double rate_=0.;
    int frames_=0;
};
} // namespace armix::vst
#endif
