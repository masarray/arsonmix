// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeDryShowRecall.h"
#include "NativeMixerSessionDocument.h"

namespace armix::shows {
class NativeDryShowChannelMigration final {
public:
    // Convert the verified legacy Show to the same ChannelId document used
    // by native Show recall. No vendor instance, driver open or publication
    // here: the caller stages real isolated owners on the existing IO worker.
    template<class Resolve>
    static juce::String prepareChannelDocument(const SnapshotV2& saved,
            const juce::var& command,const armix::session::HardwareBinding& binding,
            std::span<const int> inputPins,std::span<const int> outputPins,
            const juce::String& sessionId,Resolve&& resolve,
            armix::session::MixerSessionDocument& destination) {
        using namespace armix::mixer;
        SnapshotV2 verified;
        if(!Codec::decode(Codec::encode(saved),verified))
            return "Saved Show failed native schema validation";
        NativeDryRouteCommand decoded;
        juce::String error;
        if(!NativeDryRouteCommand::decode(command,decoded,error))return error;
        if(outputPins.size()<2||outputPins.size()>256||binding.frames<16||binding.frames>8192)
            return "Verified Show output layout or quantum unavailable";
        int mainL=0,mainR=1;
        const auto pair=command.getProperty("mainOutputs",{});
        if(!pair.isVoid()){
            const auto* pins=pair.getArray();
            if(!pins||pins->size()!=2||!(*pins)[0].isInt()||!(*pins)[1].isInt())
                return "Invalid Show MAIN output pair";
            const auto locate=[&](int physical){
                const auto it=std::find(outputPins.begin(),outputPins.end(),physical);
                return it==outputPins.end()?-1:static_cast<int>(it-outputPins.begin());
            };
            mainL=locate(static_cast<int>((*pins)[0]));
            mainR=locate(static_cast<int>((*pins)[1]));
        }
        VerifiedNativeOutputs outputs{static_cast<int>(outputPins.size()),mainL,mainR,-1,-1,false};
        if(!outputs.valid())return "Current Show MAIN output pair is unavailable";
        LegacyMigratedGraph graph;
        LegacyMigrationError migration;
        const std::array<float,stripCount+auxBusCount> monitorGains{};
        if(!LegacyGraphMigration::compile(decoded.channels,inputPins,decoded.sends,decoded.aux,
                false,monitorGains,juce::jmax(32,binding.frames),32u*1024u*1024u,graph,migration))
            return "Legacy Show cannot migrate to the accepted ChannelId graph";
        armix::session::MixerSessionDocument doc;
        doc.id=sessionId;doc.savedMs=verified.modifiedMs;doc.resumeMain=false;
        doc.binding=binding;doc.outputs=outputs;
        doc.roster=std::move(graph.roster);doc.request=std::move(graph.request);doc.legacyIds=graph.ids;
        doc.masterGain=static_cast<float>(verified.masterGain);
        doc.masterMute=verified.masterMute;doc.masterMono=verified.masterMono;
        std::vector<ChannelEdit> edits;
        const auto add=[&](ChannelId id,const std::vector<FxRef>& refs)->juce::String{
            const auto* row=doc.roster.find(id);
            if(!row||refs.size()>maxFxPerStrip)return "Invalid legacy Show FX channel";
            if(!refs.empty()&&row->insertCatalogIds.size()==1&&row->insertCatalogIds[0]=="legacy:aux-rack"){
                ChannelEdit remove;remove.kind=ChannelEdit::Kind::removeInsertReference;
                remove.id=id;remove.position=0;edits.push_back(std::move(remove));
            }
            for(std::size_t slot=0;slot<refs.size();++slot){
                const auto& ref=refs[slot];
                armix::session::StoredInsert insert;
                insert.channel=id;insert.slot=slot;insert.catalogId=ref.catalogId;
                insert.uid=ref.uid;insert.sha256=ref.stateSha256;insert.bypass=ref.bypass;
                insert.instanceId="g5c-"+juce::String(static_cast<juce::int64>(
                    LiveChannelFxGraph::FxInstance::nextId.fetch_add(1,std::memory_order_relaxed)));
                const auto failure=resolve(ref,insert);
                if(failure.isNotEmpty())return failure;
                if(insert.catalogId!=ref.catalogId||insert.uid!=ref.uid)
                    return "Legacy Show VST3 identity changed";
                ChannelEdit op;op.kind=ChannelEdit::Kind::addInsertReference;
                op.id=id;op.text=ref.catalogId.toStdString();edits.push_back(std::move(op));
                doc.inserts.push_back(std::move(insert));
            }
            return {};
        };
        for(int i=0;i<stripCount;++i)
            if(auto failure=add(doc.legacyIds.inputs[i],verified.strips[i].fx);failure.isNotEmpty())
                return failure;
        for(int i=0;i<auxBusCount;++i)
            if(auto failure=add(doc.legacyIds.aux[i],verified.aux[i].fx);failure.isNotEmpty())
                return failure;
        if(!edits.empty()&&!doc.roster.edit(doc.roster.revision(),edits).ok())
            return "Legacy Show FX roster rejected";
        doc.acceptedRevision=doc.roster.revision();
        armix::session::MixerSessionDocument checked;
        if(!armix::session::Codec::decode(armix::session::Codec::encode(doc),checked))
            return "Migrated legacy Show document failed canonical validation";
        destination=std::move(checked);
        return {};
    }
};
} // namespace armix::shows
