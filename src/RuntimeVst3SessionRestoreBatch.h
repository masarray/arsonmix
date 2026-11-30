// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "RuntimeVst3GraphProcessor.h"
#include "NativeMixerSessionDocument.h"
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
            juce::PluginDescription description;
        };
        std::vector<Planned> plan;
        std::unordered_set<std::string> identities,verifiedHashes;
        plan.reserve(doc.inserts.size());
        for(const auto& insert:doc.inserts){
            if(skip(insert.catalogId))continue;
            if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
            const auto found=byHash.find(insert.sha256.toStdString());
            if(found==byHash.end()||found->second->bytes.isEmpty()||
               found->second->bytes.getSize()>armix::storage::NativePresetArchive::maxStateBytes||
               (verifiedHashes.insert(found->first).second&&
                juce::SHA256(found->second->bytes).toHexString()!=insert.sha256))
                return "Missing or corrupt isolated VST3 state: "+insert.catalogId;
            const auto desc=cache.find(insert.path,insert.uid,insert.name);
            if(!desc)return "Isolated VST3 scan cache required: "+insert.catalogId;
            if(insert.instanceId.isEmpty()||!identities.insert(insert.instanceId.toStdString()).second)
                return "Duplicate or missing isolated VST3 instance identity";
            plan.push_back({&insert,found->second,*desc});
        }
        // Bound simultaneous cold starts (not total resident owners).
        // All process preparation remains on the same existing IO thread.
        // A failed batch destroys every staged process, never exposes a
        // partially restored rack, and never waits on vendor termination.
        decltype(entries_) staged;
        constexpr std::size_t maxLaunching=4;
        for(std::size_t base=0;base<plan.size();base+=maxLaunching){
            const auto end=std::min(base+maxLaunching,plan.size());
            std::vector<Entry> launching;
            launching.reserve(end-base);
            for(auto i=base;i<end;++i){
                if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
                const auto& p=plan[i];
                auto worker=std::make_unique<armix::vst::RuntimeVst3Process>();
                if(!worker->start(executable,p.description,rate,frames,p.state->bytes))
                    return "Isolated VST3 worker launch failed: "+p.insert->catalogId;
                launching.push_back({*p.insert,p.description,std::move(worker)});
            }
            while(!launching.empty()){
                if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
                for(auto i=launching.begin();i!=launching.end();){
                    if(i->worker->serviceStartup()){
                        const auto key=i->insert.instanceId.toStdString();
                        staged.emplace(key,std::move(*i));i=launching.erase(i);
                    }else{
                        if(i->worker->startupFailed())
                            return "Isolated VST3 restore failed: "+i->insert.catalogId;
                        ++i;
                    }
                }
                if(!launching.empty())std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        entries_=std::move(staged);
        return {};
    }
    // CONTROL only after IO completion. Consume one exact stable owner.
    juce::String take(const armix::session::StoredInsert& insert,const armix::shows::BinaryState& state,
            std::unique_ptr<juce::AudioProcessor>& out) {
        const auto found=entries_.find(insert.instanceId.toStdString());
        if(found==entries_.end())return "Isolated VST3 prepared owner missing";
        auto& e=found->second;
        if(e.insert.channel!=insert.channel||e.insert.slot!=insert.slot||
           e.insert.catalogId!=insert.catalogId||e.insert.path!=insert.path||
           e.insert.uid!=insert.uid||e.insert.name!=insert.name||
           e.insert.sha256!=insert.sha256||state.sha256!=insert.sha256)
            return "Isolated VST3 prepared identity changed";
        using Proxy=armix::vst::RuntimeVst3GraphProcessor;
        auto proxy=Proxy::create(executable_,e.description,rate_,frames_,state.bytes,
            std::move(e.worker),Proxy::Host::Fallback::silence);
        if(!proxy)return "Isolated VST3 prepared worker no longer ready";
        entries_.erase(found);
        out=std::move(proxy);return {};
    }
private:
    struct Entry {
        armix::session::StoredInsert insert;
        juce::PluginDescription description;
        std::unique_ptr<armix::vst::RuntimeVst3Process> worker;
    };
    std::unordered_map<std::string,Entry> entries_;
    juce::File executable_;
    double rate_=0.;
    int frames_=0;
};
} // namespace armix::vst
#endif
