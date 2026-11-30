// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
#include "RuntimeVst3GraphProcessor.h"
#include "NativeMixerSessionDocument.h"
#include "Vst3DescriptionCache.h"
#include <unordered_map>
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
        for(const auto& insert:doc.inserts){
            if(skip(insert.catalogId))continue;
            if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
            const auto found=byHash.find(insert.sha256.toStdString());
            if(found==byHash.end()||found->second->bytes.isEmpty()||
               found->second->bytes.getSize()>armix::storage::NativePresetArchive::maxStateBytes||
               juce::SHA256(found->second->bytes).toHexString()!=insert.sha256)
                return "Missing or corrupt isolated VST3 state: "+insert.catalogId;
            const auto desc=cache.find(insert.path,insert.uid,insert.name);
            if(!desc)return "Isolated VST3 scan cache required: "+insert.catalogId;
            if(insert.instanceId.isEmpty()||entries_.count(insert.instanceId.toStdString()))
                return "Duplicate or missing isolated VST3 instance identity";
            auto worker=std::make_unique<armix::vst::RuntimeVst3Process>();
            if(!worker->start(executable,*desc,rate,frames,found->second->bytes))
                return "Isolated VST3 worker launch failed: "+insert.catalogId;
            while(!worker->serviceStartup()){
                if(worker->startupFailed()||std::chrono::steady_clock::now()>=deadline)
                    return "Isolated VST3 restore failed or timed out: "+insert.catalogId;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if(std::chrono::steady_clock::now()>=deadline)return "Isolated VST3 restore timed out";
            entries_.emplace(insert.instanceId.toStdString(),Entry{insert,*desc,std::move(worker)});
        }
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
