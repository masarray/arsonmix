// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteDetailContract.h"
#include "NativeRemotePluginCatalog.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include "../native_mixer/NativePhysicalPatch.h"
#include <functional>
#include <limits>
#include <string>
#include <string_view>
namespace armix::remote {

// Bounded support-only mirror. Every field is reconstructed from the accepted
// projection, never by serializing an engine snapshot wholesale. The result
// has the same display schema the native mixer consumes; not a command or
// proof of hardware ownership on the helper.
class NativeRemoteCanonicalView final {
public:
    using Projection=armix::native_mixer::MixerProjection;
    using Channel=armix::native_mixer::ChannelView;
    using Scope=std::function<bool(ChannelId)>;
    using Allowed=std::function<bool(const Channel&,const juce::String&)>;
    static constexpr std::size_t chunkLimit=12000,byteLimit=2*1024*1024,pageLimit=176;
    struct Request {std::uint64_t serial=0,page=0;std::string_view catalogRevision;};
    struct Page {std::uint64_t serial=0,page=0,count=0;std::string_view bytes;};
    static std::optional<Request> decodeRequest(std::string_view s)noexcept{
        if(!s.starts_with("NVIEW\t"))return {};s.remove_prefix(6);
        const auto split=s.find('\t');Request q;
        if(split==s.npos||!decimal(s.substr(0,split),q.serial))return {};
        auto tail=s.substr(split+1);const auto extra=tail.find('\t');
        if(!decimal(tail.substr(0,extra),q.page)||q.page>=pageLimit||(!q.serial&&q.page))return {};
        if(extra!=tail.npos){
            q.catalogRevision=tail.substr(extra+1);
            if(q.serial||q.page||!NativeRemotePluginCatalog::validRevision(q.catalogRevision))return {};
        }
        return q;
    }
    static std::optional<Page> decodePage(std::string_view frame)noexcept{
        if(!frame.starts_with("NVIEW\t"))return {};frame.remove_prefix(6);
        const auto lf=frame.find('\n');if(lf==frame.npos)return {};
        auto header=frame.substr(0,lf);const auto a=header.find('\t');if(a==header.npos)return {};
        const auto b=header.find('\t',a+1);if(b==header.npos)return {};
        Page p;
        if(!decimal(header.substr(0,a),p.serial)||!decimal(header.substr(a+1,b-a-1),p.page)||
           !decimal(header.substr(b+1),p.count)||!p.serial||!p.count||p.count>pageLimit||p.page>=p.count)return {};
        p.bytes=frame.substr(lf+1);
        if(p.bytes.empty()||p.bytes.size()>chunkLimit||(p.page+1<p.count&&p.bytes.size()!=chunkLimit)||
            (p.count-1)*chunkLimit>=byteLimit||(p.page+1==p.count&&(p.count-1)*chunkLimit+p.bytes.size()>byteLimit))return {};
        return p;
    }
    // Serial is monotonic for this host object and never reset on a lease.
    void clear()noexcept{data_.clear();frozen_=session_=workspace_=0;expires_=0;frozenLive_=false;}
    static bool liveAuthority(const Projection& p)noexcept{return p.admitted&&p.liveRosterVerified&&!p.logicalOnly;}
    std::optional<std::string> request(const Request& q,const Projection& p,const juce::var& raw,
        std::uint64_t session,std::uint64_t workspace,std::uint64_t now,const Scope& scope,const Allowed& allowed,
        bool rosterEnabled,bool support,const juce::var& catalog={},bool canScan=false){
        if(!support||!session||p.workspace!=workspace||!scope||!allowed){clear();return {};}
        if(!q.serial){
            clear();
            if(q.page||serial_==UINT64_MAX)return {};
            auto view=build(p,raw,scope,allowed,rosterEnabled,session,serial_+1,catalog,canScan);
            if(!view.isObject())return {};
            const auto fxRevision=view.getProperty("remoteFxCatalogRevision",{}).toString().toStdString();
            if(!fxRevision.empty()&&q.catalogRevision==fxRevision)
                view.getDynamicObject()->removeProperty("remoteFxCatalog");
            auto data=juce::JSON::toString(view,true).toStdString();
            if(data.empty()||data.size()>byteLimit)return {};
            data_=std::move(data);frozen_=++serial_;session_=session;workspace_=workspace;expires_=now+15000;frozenLive_=liveAuthority(p);
        }
        return page(q,session,workspace,now,liveAuthority(p));
    }
    std::optional<std::string> page(const Request& q,std::uint64_t session,std::uint64_t workspace,std::uint64_t now,bool live){
        if(live!=frozenLive_||!frozen_||(q.serial&&q.serial!=frozen_)||session_!=session||workspace_!=workspace||now>=expires_){clear();return {};}
        const auto count=(data_.size()+chunkLimit-1)/chunkLimit;
        if(q.page>=count||count>pageLimit)return {};
        return "NVIEW\t"+std::to_string(frozen_)+"\t"+std::to_string(q.page)+"\t"+std::to_string(count)+"\n"+
            data_.substr(std::size_t(q.page)*chunkLimit,chunkLimit);
    }
    static juce::var build(const Projection& p,const juce::var& raw,const Scope& scope,const Allowed& allowed,
        bool rosterEnabled,std::uint64_t session,std::uint64_t serial,const juce::var& catalog={},bool canScan=false){
        if(!scope||!allowed||!session||!serial||!p.find(p.main))return {};
        const bool live=liveAuthority(p);
        // MAIN is a graph anchor even when it is not admitted. Its private
        // controls, appearance, FX and telemetry are absent outside scope.
        const auto included=[&](std::uint64_t id){return id==p.main||scope(ChannelId{id});};
        const auto visible=[&](std::uint64_t id){return scope(ChannelId{id});};
        juce::var result=obj(),graph=obj(),device=obj(),caps=obj(),mixer=obj(),legacy=obj(),style=obj(),
            remoteScope=obj(),telemetry=obj(),meters=obj(),outputLabels=obj(),externalLabels=obj();
        set(result,"schemaVersion",6);set(result,"remoteView",true);set(result,"workspaceGeneration",id(p.workspace));
        set(result,"remoteViewSession",id(session));set(result,"remoteViewSerial",id(serial));
        set(device,"epoch",id(p.epoch));set(result,"device",device);
        // Read-only host hardware descriptors for the narrowly typed INPUT
        // patch capability. Never publish device paths or output authority.
        const bool physicalInputs=live&&rosterEnabled&&armix::native_mixer::physicalPatchAdmitted(p,raw)&&
            raw.getProperty("driverReadbackStale",false)==juce::var(false);
        if(physicalInputs){
            juce::Array<juce::var> endpoints,enabled;
            for(const auto& [port,name]:armix::native_mixer::verifiedPhysicalPins(raw,false)){
                auto row=obj();set(row,"port",port);set(row,"label",label(name,"Input"));set(row,"active",true);
                endpoints.add(row);enabled.add(port);
            }
            set(device,"inputEndpoints",juce::var(endpoints));set(device,"enabledInputs",juce::var(enabled));
            set(device,"captureDevice",label(raw.getProperty("device",{}).getProperty("captureDevice",{}).toString(),"Host input"));
            set(result,"remoteInputPatch",true);
        }
        // Only exact host-approved ASIO stereo alternatives; never export raw
        // output registry, arbitrary EXT destinations, or vendor identifiers.
        const auto* main=p.find(p.main);
        const bool physicalBuses=physicalInputs&&main&&visible(p.main)&&allowed(*main,"REMOTE_BUS_PATCH")&&
            raw.getProperty("device",{}).getProperty("backend",{})==juce::var("ASIO")&&
            raw.getProperty("physicalBusPatchSupported",{})==juce::var(true)&&
            raw.getProperty("physicalBusOutputObserved",{})==juce::var(true);
        if(physicalBuses){
            juce::Array<juce::var> endpoints,enabled;
            for(const auto& [port,name]:armix::native_mixer::verifiedPhysicalPins(raw,true)){
                auto row=obj();set(row,"port",port);set(row,"label",label(name,"Output"));set(row,"active",true);
                endpoints.add(row);enabled.add(port);
            }
            auto patch=obj();set(patch,"admitted",true);
            for(bool monitor:{false,true}){
                juce::Array<juce::var> choices;
                for(const auto& pair:armix::native_mixer::busPairs(p,raw,monitor)){
                    auto row=obj();set(row,"left",pair.left);set(row,"right",pair.right);choices.add(row);
                }
                set(patch,monitor?"monitor":"main",juce::var(choices));
                const auto current=armix::native_mixer::busPairReadback(raw,monitor);
                if(current.isArray()&&current.size()==2)set(result,monitor?"physicalMonitorOutputs":"physicalMainOutputs",current.clone());
            }
            set(result,"physicalBusOutputObserved",true);set(result,"remoteBusPatch",patch);
            set(device,"outputEndpoints",juce::var(endpoints));set(device,"enabledOutputs",juce::var(enabled));
            set(device,"playbackDevice",label(raw.getProperty("device",{}).getProperty("playbackDevice",{}).toString(),"Host output"));
        }
        set(graph,"revision",id(p.revision));set(graph,"rosterRevision",id(p.roster));set(graph,"mainChannelId",id(p.main));
        set(caps,"callbackOwnsChannelIds",live);
        // Only commands that already have a typed remote gateway. Global
        // supportedOps are union for legacy presentation; remoteViewScope
        // carries per-row permission and must additionally gate helper UI.
        static constexpr const char* channelOps[]={"SET_FADER","SET_PAN","SET_MUTE","SET_SOLO","LOAD_INSERT","REMOVE_INSERT","MOVE_INSERT",
            "FX_RACK_POWER","FX_SLOT_POWER","APPLY_WIRE_TRANSACTION","SET_WIRE_GAIN","SET_SEND_ENABLED",
            "DELETE_CHANNEL","REMOVE_BUS","SET_PROCESSING_FORMAT","SET_INPUT_GAIN","SET_INPUT_POLARITY"};
        juce::Array<juce::var> rows,edges,styles,ops;
        const auto addOp=[&](const juce::String& op){const juce::var v(op);if(!ops.contains(v))ops.add(v);};
        const auto inventory=NativeRemotePluginCatalog::read(catalog);
        const auto safeCatalog=NativeRemotePluginCatalog::presentation(inventory,canScan);
        const bool canAddFx=std::any_of(inventory.rows.begin(),inventory.rows.end(),[&](const auto& row){return row.builtin||!inventory.scanning;});
        set(result,"remoteFxCatalog",safeCatalog);
        set(result,"remoteFxCatalogRevision",NativeRemotePluginCatalog::revision(safeCatalog));
        const auto meterRaw=raw.getProperty("telemetry",{});
        const bool meterMatches=live&&meterRaw.getProperty("channelMeterGraphRevision",{})==juce::var(id(p.revision));
        const auto meterRows=meterMatches?meterRaw.getProperty("channelMeterRmsPeak",{}):juce::var{};
        for(const auto& c:p.channels){
            if(!included(c.id)||c.role=="MONITOR")continue;
            const bool admitted=visible(c.id);
            if(admitted&&c.role!="MAIN")externalLabels.getDynamicObject()->setProperty(juce::Identifier(id(c.id)),label(armix::native_mixer::stripExtLabel(p,raw,c.id),"Unavailable"));
            auto row=obj(),controls=obj();set(row,"id",id(c.id));set(row,"role",c.role);
            set(row,"name",admitted?label(c.name,"Channel"):juce::String("MAIN"));
            set(row,"processingFormat",c.stereo?"STEREO":"MONO");
            if(c.out&&included(c.out)&&p.find(c.out)->role!="MONITOR")set(row,"primaryOutId",id(c.out));
            if(admitted&&c.known){
                set(controls,"faderDb",double(c.db));set(controls,"pan",double(c.pan));
                set(controls,"mute",c.mute);set(controls,"solo",c.solo);
                if(c.inputGain)set(controls,"inputGainDb",*c.inputGain);
                if(c.wireGain)set(controls,"wireSumGainDb",*c.wireGain);
                if(c.polarityInverted)set(controls,"polarityInverted",*c.polarityInverted);
            }
            if(admitted&&c.rackBypassed)set(row,"fxRackBypassed",*c.rackBypassed);
            if(admitted&&c.role=="INPUT"){
                auto source=obj();set(source,"label",label(c.source,"Input"));
                if(physicalInputs){
                    const auto original=armix::native_mixer::physicalRow(raw.getProperty("graph",{}).getProperty("channels",{}),c.id,"id").getProperty("source",{});
                    const auto mode=original.getProperty("sourceFormat",{}).toString();
                    if(!original.isObject()||(mode.isEmpty()&&c.source=="None"))set(source,"sourceFormat","NONE");
                    if(mode=="MONO"||mode=="STEREO"||mode=="NONE"||mode=="PLAYER"||mode=="BROWSER")set(source,"sourceFormat",mode);
                    for(const auto* key:{"portId","portIdRight"}){
                        const auto port=original.getProperty(key,{}).toString();
                        if(port.startsWith("in:")&&port.length()>3&&port.substring(3).containsOnly("0123456789")&&port.length()<=5&&port.substring(3).getIntValue()<64)set(source,key,port);
                    }
                    if(original.getProperty("bindingState",{})==juce::var("NEEDS_REMAP"))set(source,"bindingState","NEEDS_REMAP");
                    for(const auto* key:{"requestedSwitchTicket","appliedSwitchTicket"})
                        if(const auto ticket=armix::native_mixer::decimalId(original.getProperty(key,{}),true))set(source,key,id(*ticket));
                }
                set(row,"source",source);
            }
            set(row,"controls",controls);
            juce::Array<juce::var> inserts,permitted;
            if(admitted){
                for(const auto& f:c.effects){
                    auto fx=obj();set(fx,"name",label(f.name,"FX"));
                    DetailToken<128> token;
                    if(token.assign(f.instance.toStdString())&&!token.view().empty())set(fx,"id",f.instance);
                    if(const auto wire=NativeRemotePluginCatalog::wireId(f.catalog);wire.isNotEmpty())set(fx,"catalogId",wire);
                    if(f.bypassed)set(fx,"bypassed",*f.bypassed);
                    inserts.add(fx);
                }
                if(physicalBuses&&c.id==p.main){permitted.add("REMOTE_BUS_PATCH");addOp("REMOTE_BUS_PATCH");}
                if(physicalInputs&&c.role=="INPUT"&&allowed(c,"REMOTE_INPUT_PATCH")){permitted.add("REMOTE_INPUT_PATCH");addOp("REMOTE_INPUT_PATCH");}
                for(const auto* op:channelOps){
                    const juce::String name(op);
                    if(!rosterEnabled&&(name=="DELETE_CHANNEL"||name=="REMOVE_BUS"||name=="SET_PROCESSING_FORMAT"||
                        name=="SET_INPUT_GAIN"||name=="SET_INPUT_POLARITY"))continue;
                    if(name=="LOAD_INSERT"&&!canAddFx)continue;
                    if(live&&p.allows(c,name)&&allowed(c,name)){permitted.add(name);addOp(name);}
                }
                if(armix::appearance::Store::validColor(c.color)){
                    auto s=obj();set(s,"id",id(c.id));set(s,"name",label(c.name,"Channel"));set(s,"color",c.color);
                    if(armix::appearance::Store::validIcon(c.icon)){
                        set(s,"icon",armix::appearance::Store::fallbackIcon(c.icon));
                        if(armix::appearance::Store::isInstrument(c.icon))set(s,"instrumentIcon",c.icon);
                    }else set(s,"icon",armix::appearance::Store::icons().front());
                    styles.add(s);
                }
                const auto m=meterRows.getProperty(juce::Identifier(id(c.id)),{});
                const auto l=armix::native_mixer::finiteNumber(m.getProperty("peakL",{}));
                const auto r=armix::native_mixer::finiteNumber(m.getProperty("peakR",{}));
                if(l&&*l>=0.&&(!c.stereo||(r&&*r>=0.))){
                    auto out=obj();set(out,"peakL",std::min(*l,4.));if(c.stereo)set(out,"peakR",std::min(*r,4.));
                    meters.getDynamicObject()->setProperty(juce::Identifier(id(c.id)),out);
                }
            }
            set(row,"inserts",juce::var(inserts));rows.add(row);
            remoteScope.getDynamicObject()->setProperty(juce::Identifier(id(c.id)),juce::var(permitted));
        }
        for(const auto& e:p.edges){
            if(!included(e.from)||!included(e.to)||!visible(e.from)||(!visible(e.to)&&!e.primary)||
               p.find(e.from)->role=="MONITOR"||p.find(e.to)->role=="MONITOR")continue;
            auto edge=obj();set(edge,"edgeId",id(e.id));set(edge,"from",id(e.from));set(edge,"to",id(e.to));set(edge,"gainLinear",e.gain);
            set(edge,"primaryOutput",e.primary);set(edge,"enabled",e.enabled);set(edge,"sendEnabled",e.sendEnabled);set(edge,p.logicalOnly?"tapStage":"tap",e.tap);
            edges.add(edge);
        }
        // Creation uses the dedicated authenticated roster editor until native create receipts carry the returned ChannelId.
        set(caps,"supportedOps",juce::var(ops));set(graph,"capabilities",caps);
        set(graph,"channels",juce::var(rows));set(graph,"edges",juce::var(edges));set(result,"graph",graph);
        set(mixer,"authority",live?"CHANNEL_ID":"VIEW_ONLY");set(mixer,"deviceEpoch",id(p.epoch));set(mixer,"routeRevision",id(p.revision));set(mixer,"rosterRevision",id(p.roster));
        if(live&&p.mainAvailable&&visible(p.main)){
            const auto primary=raw.getProperty("mixerSession",{}).getProperty("main",{});auto face=obj();
            set(face,"db",primary.getProperty("db",{}));set(face,"mute",primary.getProperty("mute",{}));
            set(mixer,"main",face);set(legacy,"routingRevision",id(p.legacyRevision));set(result,"legacyM4",legacy);
        }
        set(result,"mixerSession",mixer);
        if(visible(p.main)){
            set(outputLabels,"main",label(armix::native_mixer::mixerMainOutLabel(p,raw),"Unavailable"));
            set(outputLabels,"monitor",label(armix::native_mixer::mixerMainMonitorLabel(p,raw),"Unavailable"));
        }
        set(outputLabels,"external",externalLabels);set(result,"remoteOutputLabels",outputLabels);
        if(p.globalFxBypassed)set(result,"globalFxBypassed",*p.globalFxBypassed); // display-only
        if(live&&p.mainIntegratedLufs&&visible(p.main))set(result,"nativeMainIntegratedLufs",*p.mainIntegratedLufs);
        if(live&&p.mainTruePeakDbtp&&visible(p.main))set(result,"nativeMainTruePeakDbtp",*p.mainTruePeakDbtp);
        const auto appearance=raw.getProperty("channelAppearance",{});
        const auto appearanceRev=armix::native_mixer::decimalId(appearance.getProperty("revision",{}),true);
        set(style,"schema","arsonmix.native.channel-appearance.v1");set(style,"revision",id(appearanceRev.value_or(0)));
        set(style,"readOnly",true);set(style,"entries",juce::var(styles));set(result,"channelAppearance",style);
        if(meterMatches){set(telemetry,"channelMeterGraphRevision",id(p.revision));set(telemetry,"channelMeterRmsPeak",meters);set(result,"telemetry",telemetry);}
        // A detached logical document is presentation-only on the helper.
        // Preserve actual host ChannelIds, routes and controls; never send
        // its edit token, grant logical operations or fabricate PCM authority.
        if(p.logicalOnly){
            auto logical=obj();
            set(logical,"schema","arsonmix.native.logical-mixer.v1");
            set(logical,"authority","LOGICAL_ONLY");set(logical,"physicalOutputAdmitted",false);
            set(logical,"outputArmed",false);set(logical,"readOnly",true);
            set(logical,"revision",id(p.revision));set(logical,"graph",graph);
            set(result,"logicalMixer",logical);
        }
        set(result,"remoteViewScope",remoteScope);
        return Projection::read(result)?result:juce::var{};
    }
private:
    static juce::var obj(){return juce::var(new juce::DynamicObject());}
    static void set(juce::var& a,const char* k,const juce::var& v){a.getDynamicObject()->setProperty(k,v);}
    static juce::String id(std::uint64_t n){return armix::native_mixer::decimalText(n);}
    static juce::String label(juce::String name,const char* fallback){
        // Never forward raw source descriptors / device file paths. A label
        // is just display text; constrain likely path strings and controls.
        if(name.containsChar('\\')||name.startsWithChar('/')||name.contains(":/"))return fallback;
        auto result=name.substring(0,96).replaceCharacters("\r\n\t","   ").trim();
        return result.isEmpty()?juce::String(fallback):result;
    }
    std::string data_;
    std::uint64_t serial_=0,frozen_=0,session_=0,workspace_=0,expires_=0;
    bool frozenLive_=false;
};
} // namespace armix::remote
