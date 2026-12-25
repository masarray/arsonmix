// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteRosterContract.h"
#include "../../engine/remote/RemotePhysicalInputContract.h"
#include "../native_mixer/NativePhysicalPatch.h"
#include "../native_mixer/CanonicalMixerProjection.h"
#include <functional>
#include <limits>

namespace armix::remote {
// CONTROL/message-thread only. Same native creation, delete and identity
// actions as the desktop; only typed RosterIntent can generate them.
// Structural operations are independent of the ordinary scalar queue.
class NativeRemoteRosterGateway final {
    using Projection=armix::native_mixer::MixerProjection;
    using Gate=armix::native_mixer::MixerIntentGate;
    using Strip=armix::native_mixer::MixerStripKind;
    using Channel=armix::native_mixer::ChannelView;
    using Appearance=armix::appearance::Store;
public:
    using Scope=std::function<bool(ChannelId)>;
    // id=0: local global roster/structural activity (not scalar gestures).
    using LocalOwns=std::function<bool(std::uint64_t)>;
    enum class Result {unknown,pending,accepted,rejected,outcomeUnknown};
    struct Started {juce::var request;Result result=Result::rejected;};
    explicit NativeRemoteRosterGateway(LocalOwns owns={}):localOwns_(std::move(owns)){}
    void reset(){busPatch_.invalidate();physical_.invalidate();gate_.invalidate();pending_={};sequence_=generation_=created_=0;signature_.clear();result_=Result::unknown;}
    bool busy()const noexcept{return result_==Result::pending;}
    Result result(std::uint64_t seq)const noexcept{return seq&&seq==sequence_?result_:Result::unknown;}
    std::uint64_t created(std::uint64_t seq)const noexcept{return result(seq)==Result::accepted?created_:0;}
    void localChanged(std::uint64_t channel){signature_.clear();if(busy()&&(pending_.physical||pending_.bus)&&(!channel||channel==pending_.channel)){physical_.invalidate();busPatch_.invalidate();result_=Result::outcomeUnknown;}}
    bool ownsBusRequest(const juce::String& id)const noexcept{
        return busy()&&pending_.bus&&pending_.id==id&&busPatch_.pending.has_value()&&!owned(0)&&!owned(pending_.channel);
    }
    static std::string_view name(Result r)noexcept{
        switch(r){case Result::pending:return "PENDING";case Result::accepted:return "ACCEPTED";case Result::rejected:return "REJECTED";case Result::outcomeUnknown:return "OUTCOME_UNKNOWN";default:return "UNKNOWN";}
    }
    std::optional<juce::var> state(const Projection& p,const juce::var& snapshot,std::uint64_t page,const Scope& scope,bool canCreate){
        if(!live(p)||!scope||page>=32)return {};
        const auto fence=observeFence(p,snapshot,canCreate);
        if(!fence)return {};
        juce::var packet(new juce::DynamicObject());auto& d=*packet.getDynamicObject();
        d.setProperty("schema","arsonlink.roster.v1");
        d.setProperty("page",id(page));d.setProperty("workspace",id(p.workspace));d.setProperty("device",id(p.epoch));
        d.setProperty("graph",id(p.revision));d.setProperty("roster",id(p.roster));d.setProperty("fence",id(fence));d.setProperty("live",true);
        const bool fresh=canCreate&&!owned(0)&&!busy();
        d.setProperty("canCreateInput",fresh&&Gate::canCreateStrip(p,Strip::audio));
        d.setProperty("canCreateAux",fresh&&Gate::canCreateStrip(p,Strip::aux));
        d.setProperty("canCreateFx",fresh&&Gate::canCreateStrip(p,Strip::fxReturn));
        d.setProperty("canCreateGroup",fresh&&Gate::canCreateStrip(p,Strip::group));
        const bool writableAppearance=appearanceRevision(snapshot).has_value();
        juce::Array<juce::var> rows;std::size_t n=0;
        for(const auto& c:p.channels){
            if(!scope(ChannelId{c.id})||!eligible(c,p))continue;
            const auto index=n++;if(index/32!=page)continue;
            juce::var item(new juce::DynamicObject());auto& r=*item.getDynamicObject();
            r.setProperty("channel",id(c.id));r.setProperty("name",c.name.substring(0,48));r.setProperty("role",c.role);
            r.setProperty("stereo",c.stereo);if(c.inputGain)r.setProperty("inputGainDb",*c.inputGain);
            if(c.polarityInverted)r.setProperty("polarityInverted",*c.polarityInverted);
            const bool local=owned(c.id);
            r.setProperty("canDelete",!local&&!owned(0)&&!busy()&&p.allows(c,c.role=="INPUT"?"DELETE_CHANNEL":"REMOVE_BUS"));
            r.setProperty("canRename",!local&&!busy()&&writableAppearance);
            r.setProperty("canStereo",!local&&!owned(0)&&!busy()&&p.allows(c,"SET_PROCESSING_FORMAT"));
            r.setProperty("canInputGain",!local&&!busy()&&c.role=="INPUT"&&c.inputGain.has_value()&&p.allows(c,"SET_INPUT_GAIN"));
            r.setProperty("canPolarity",!local&&!busy()&&c.role=="INPUT"&&c.polarityInverted.has_value()&&p.allows(c,"SET_INPUT_POLARITY"));
            rows.add(item);
        }
        d.setProperty("rows",juce::var(rows));d.setProperty("more",n>(page+1)*32);return packet;
    }
    Started begin(const Projection& p,const juce::var& snapshot,const RosterIntent& q,const Scope& scope,bool canCreate,double now){
        if(!live(p)||!scope||!validRosterIntent(q)||busy()||q.sequence<=sequence_||
           q.observed!=revision(p)||q.fence!=observeFence(p,snapshot,canCreate))return {};
        juce::var request;
        Pending next;next.kind=q.kind;next.context=q.observed;next.channel=q.channel;next.started=now;
        if(rosterCreation(q.kind)){
            if(!canCreate||owned(0))return {};
            const auto strip=q.kind==RosterKind::createInput?Strip::audio:q.kind==RosterKind::createAux?Strip::aux:
                q.kind==RosterKind::createFx?Strip::fxReturn:Strip::group;
            request=gate_.beginCreateStrip(p,strip,now);
            next.gated=true;
        }else{
            const auto* c=p.find(q.channel);
            if(!c||!eligible(*c,p)||!scope(ChannelId{q.channel})||owned(q.channel))return {};
            switch(q.kind){
                case RosterKind::deleteStrip:{
                    if(owned(0)||!p.allows(*c,c->role=="INPUT"?"DELETE_CHANNEL":"REMOVE_BUS"))return {};
                    request=juce::var(new juce::DynamicObject());auto& out=*request.getDynamicObject();
                    out.setProperty("action",c->role=="INPUT"?"routingNativeTrackDelete":"routingNativeBusDelete");
                    out.setProperty("requestId",juce::String(c->role=="INPUT"?"track-delete-":"bus-delete-")+juce::Uuid().toDashedString());
                    context(out,p,q.channel);
                    break;
                }
                case RosterKind::renameStrip:{
                    const auto ar=appearanceRevision(snapshot);if(!ar)return {};
                    const auto text=q.name.view();const auto proposed=juce::String::fromUTF8(text.data(),int(text.size()));
                    if(!Appearance::validName(proposed)||proposed==c->name||
                       std::any_of(p.channels.begin(),p.channels.end(),[&](const auto& row){return row.id!=c->id&&row.name.equalsIgnoreCase(proposed);}))return {};
                    request=juce::var(new juce::DynamicObject());auto& out=*request.getDynamicObject();
                    out.setProperty("action","arsonlinkNativeIdentitySet");
                    out.setProperty("requestId","remote-identity-"+juce::Uuid().toDashedString());
                    context(out,p,q.channel);
                    out.setProperty("appearanceRevision",id(*ar));out.setProperty("name",proposed);
                    out.setProperty("color",Appearance::validColor(c->color)?c->color:juce::String("#1699cd"));
                    out.setProperty("icon",Appearance::validIcon(c->icon)?c->icon:Appearance::icons().front());
                    out.setProperty("iconSelectionExplicit",true);
                    next.appearance=*ar;next.expectedName=proposed;break;
                }
                case RosterKind::setStereo:
                    if(owned(0)||c->stereo==q.enabled)return {};
                    request=gate_.begin(p,q.channel,"SET_PROCESSING_FORMAT",q.enabled?"STEREO":"MONO",now);next.gated=true;break;
                case RosterKind::setInputGain:
                    if(c->role!="INPUT"||!c->inputGain)return {};
                    request=gate_.begin(p,q.channel,"SET_INPUT_GAIN",q.value,now);next.gated=true;break;
                case RosterKind::setPolarity:
                    if(c->role!="INPUT")return {};
                    request=gate_.begin(p,q.channel,"SET_INPUT_POLARITY",q.enabled,now);next.gated=true;break;
                default:return {};
            }
        }
        if(!request.isObject())return {};
        next.id=request.getProperty("requestId",{}).toString();
        if(next.id.isEmpty()){if(next.gated)gate_.invalidate();return {};}
        sequence_=q.sequence;created_=0;pending_=std::move(next);result_=Result::pending;
        return {request,result_};
    }
    Started beginPhysical(const Projection& p,const juce::var& snapshot,const PhysicalInputIntent& q,const Scope& scope,double now){
        using namespace armix::native_mixer;
        if(!live(p)||!scope||!q.valid()||busy()||q.sequence<=sequence_||
           q.observed!=revision(p)||!scope(ChannelId{q.channel})||owned(q.channel)||owned(0)||
           !physicalPatchAdmitted(p,snapshot))return {};
        const auto* c=p.find(q.channel);if(!c||!c->known||c->role!="INPUT")return {};
        const auto source=physicalRow(snapshot.getProperty("graph",{}).getProperty("channels",{}),q.channel,"id").getProperty("source",{});
        if(source.getProperty("bindingState",{})==juce::var("NEEDS_REMAP")||
           source.getProperty("requestedSwitchTicket",{}).toString()!=source.getProperty("appliedSwitchTicket",{}).toString())return {};
        const int left=int(q.left)-1,right=int(q.right)-1;
        auto choices=physicalChoices(p,snapshot,q.channel,false);
        const auto mode=q.right?"STEREO":q.left?"MONO":"NONE";
        auto chosen=std::find_if(choices.begin(),choices.end(),[&](const auto& x){return x.mode==mode&&x.left==left&&x.right==right;});
        std::optional<PhysicalChoice> custom;
        if(chosen==choices.end()&&q.right)custom=customStereoInputChoice(p,snapshot,q.channel,left,right);
        if(chosen==choices.end()&&!custom)return {};
        const auto& choice=custom?*custom:*chosen;
        auto request=physical_.begin(p,snapshot,q.channel,false,choice,now);
        if(!request.isObject())return {};
        Pending next;next.physical=true;next.context=q.observed;next.channel=q.channel;next.started=now;
        next.id=request.getProperty("requestId",{}).toString();
        sequence_=q.sequence;created_=0;pending_=std::move(next);result_=Result::pending;
        return {request,result_};
    }
    Started beginBus(const Projection& p,const juce::var& snapshot,const PhysicalBusOutputIntent& q,const Scope& scope,double now){
        using namespace armix::native_mixer;
        if(!live(p)||!scope||!q.valid()||busy()||q.sequence<=sequence_||
           q.observed!=revision(p)||!scope(ChannelId{p.main})||owned(p.main)||owned(0)||
           snapshot.getProperty("driverReadbackStale",false)!=juce::var(false))return {};
        const bool monitor=q.bus==1;
        const auto choices=busPairs(p,snapshot,monitor);
        const auto selected=std::find_if(choices.begin(),choices.end(),[&](const auto& x){return x.left==int(q.left)&&x.right==int(q.right);});
        if(selected==choices.end())return {};
        juce::Array<juce::var> previous;previous.add(int(q.previousLeft));previous.add(int(q.previousRight));
        auto request=busPatch_.begin(p,snapshot,monitor,*selected,juce::var(previous),now);
        if(!request.isObject())return {};
        Pending next;next.bus=true;next.context=q.observed;next.channel=p.main;next.started=now;
        next.id=request.getProperty("requestId",{}).toString();
        sequence_=q.sequence;created_=0;pending_=std::move(next);result_=Result::pending;
        return {request,result_};
    }
    bool acceptAck(const juce::var& ack){
        if(!busy()||ack.getProperty("requestId",{})!=juce::var(pending_.id))return false;
        if(pending_.bus){if(!busPatch_.acceptAck(ack))return false;if(!busPatch_.pending)result_=Result::rejected;return true;}
        if(pending_.physical){if(!physical_.acceptAck(ack))return false;if(!physical_.pending)result_=Result::rejected;return true;}
        if(pending_.ack)return true;
        if(pending_.gated){
            if(!gate_.acceptAck(ack))return false;
            if(!gate_.pending){result_=Result::rejected;return true;}
            pending_.ack=gate_.pending->ack;
            if(rosterCreation(pending_.kind))created_=gate_.pending->destination;
            return true;
        }
        if(ack.getProperty("ok",{})!=juce::var(true)){result_=Result::rejected;return true;}
        if(pending_.kind==RosterKind::deleteStrip){
            const auto graph=armix::native_mixer::decimalId(ack.getProperty("graphRevision",{}));
            if(ack.getProperty("channelId",{})!=juce::var(id(pending_.channel))||!graph||*graph<=pending_.context.graph){
                result_=Result::outcomeUnknown;return true;
            }
            pending_.acceptedGraph=*graph;
        }
        pending_.ack=true;return true;
    }
    void service(const std::optional<Projection>& p,const juce::var& snapshot,double now){
        if(!busy())return;
        if(now-pending_.started>16000.){
            busPatch_.invalidate();physical_.invalidate();gate_.invalidate();result_=Result::outcomeUnknown;return;
        }
        if(!p)return;
        if(p->workspace!=pending_.context.workspace||p->epoch!=pending_.context.device){
            gate_.invalidate();result_=Result::outcomeUnknown;return;
        }
        if(!live(*p))return;
        if(pending_.bus){busPatch_.observe(*p,snapshot,now);if(!busPatch_.pending)result_=busPatch_.status=="Bus mapping verified"?Result::accepted:Result::outcomeUnknown;return;}
        if(pending_.physical){physical_.observe(*p,snapshot,now);if(!physical_.pending)result_=physical_.status=="Physical patch verified"?Result::accepted:Result::outcomeUnknown;return;}
        if(pending_.gated){
            gate_.observe(*p,now);
            if(!gate_.pending)result_=gate_.status=="Accepted"?Result::accepted:Result::outcomeUnknown;
            return;
        }
        if(!pending_.ack)return;
        if(pending_.kind==RosterKind::deleteStrip){
            if(p->revision>=pending_.acceptedGraph&&p->roster>pending_.context.roster&&!p->find(pending_.channel))
                result_=Result::accepted;
        }else if(pending_.kind==RosterKind::renameStrip){
            const auto ar=appearanceRevision(snapshot);const auto* c=p->find(pending_.channel);
            if(ar&&*ar>pending_.appearance&&c&&c->known&&c->name==pending_.expectedName)
                result_=Result::accepted;
        }
    }
private:
    struct Pending {RosterKind kind{};Revision context{};std::uint64_t channel=0,acceptedGraph=0,appearance=0;double started=0;bool ack=false,gated=false,physical=false,bus=false;juce::String id,expectedName;};
    static bool live(const Projection& p){return p.admitted&&p.liveRosterVerified&&!p.logicalOnly;}
    static bool eligible(const Channel& c,const Projection& p){return c.known&&c.id!=p.main&&(c.role=="INPUT"||c.role=="GROUP"||c.role=="FX_RETURN");}
    bool owned(std::uint64_t channel)const{return localOwns_&&localOwns_(channel);}
    static Revision revision(const Projection& p){return {p.workspace,p.epoch,p.revision,p.roster};}
    static juce::String id(std::uint64_t value){return armix::native_mixer::decimalText(value);}
    static std::optional<std::uint64_t> appearanceRevision(const juce::var& s){
        const auto a=s.getProperty("channelAppearance",{});
        if(a.getProperty("schema",{})!=juce::var("arsonmix.native.channel-appearance.v1")||
           a.getProperty("readOnly",{})!=juce::var(false))return {};
        return armix::native_mixer::decimalId(a.getProperty("revision",{}),true);
    }
    static void context(juce::DynamicObject& out,const Projection& p,std::uint64_t channel){
        out.setProperty("channelId",id(channel));out.setProperty("deviceEpoch",id(p.epoch));
        out.setProperty("graphRevision",id(p.revision));out.setProperty("rosterRevision",id(p.roster));
    }
    std::uint64_t observeFence(const Projection& p,const juce::var& s,bool canCreate){
        const auto ar=appearanceRevision(s);
        const auto sig=id(p.workspace)+":"+id(p.epoch)+":"+id(p.revision)+":"+id(p.roster)+":"+(ar?id(*ar):juce::String("none"))+":"+
           juce::String(canCreate?1:0)+":"+juce::String(owned(0)?1:0);
        if(signature_!=sig){
            if(generation_==std::numeric_limits<std::uint64_t>::max())return 0;
            signature_=sig;++generation_;
        }
        return generation_;
    }
    Gate gate_;armix::native_mixer::PhysicalPatchIntent physical_;armix::native_mixer::PhysicalBusIntent busPatch_;LocalOwns localOwns_;
    Pending pending_;Result result_=Result::unknown;
    std::uint64_t sequence_=0,generation_=0,created_=0;
    juce::String signature_;
};
} // namespace armix::remote
