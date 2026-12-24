// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeRemoteHelper.h"
#include <functional>
#include <utility>

namespace armix::remote {
// Message-thread adapter. A native mixer bank issues its ordinary request;
// only the finite typed ArSonLink vocabulary leaves this process. Correlation
// to a terminal host receipt AND later readback is required before native ACK.
template<class Helper> class NativeRemoteSurfaceBridgeT final {
    using Projection=armix::native_mixer::MixerProjection;
public:
    using AckSink=std::function<void(const juce::var&)>;
    explicit NativeRemoteSurfaceBridgeT(Helper& helper,AckSink ack)
      :helper_(helper),ack_(std::move(ack)){}
    std::function<bool(std::uint64_t,juce::String,juce::String)> onOpenFx;
    void reset(){view_.reset();finishScalars(false);if(pending_)finish(false);finishEditor(false);helper_.selectDetail(0);helper_.selectRoster(false);}
    std::size_t scalarInFlight()const noexcept{return scalars_.size();}
    bool dispatch(const juce::var& req){
        // Native Plugin Manager issues this single closed action without a
        // graph request ID. It remains independent of audio device/PCM state.
        if(req.getProperty("action",{})==juce::var("scanVst3")){
            if constexpr(requires(Helper& h){h.requestPluginScan();})return helper_.requestPluginScan()!=0;
            return false;
        }
        const auto id=req.getProperty("requestId",{});if(!id.isString()||id.toString().isEmpty()||id.toString().length()>96)return false;
        if(!view_||!view_->live||helper_.phase()!=HelperPhase::active)return reject(req);
        auto p=Projection::read(view_->data);if(!p||!p->admitted||!p->liveRosterVerified||p->logicalOnly)return reject(req);
        const auto action=req.getProperty("action",{}).toString();
        const auto operation=req.getProperty("operation",{}).toString();
        const auto payload=req.getProperty("payload",{});
        if(action=="routingFxEditor")return openEditor(req,*p);
        std::uint64_t channel=0;
        Pending q;q.request=req;q.baseline=view_->revision;q.context={p->workspace,p->epoch,p->revision,p->roster};q.started=now();
        if(action=="routingM4Control"){
            if(req.getProperty("channel",{})!=juce::var(-1)||!same(req,"deviceEpoch",p->epoch)||!same(req,"revision",p->legacyRevision))return reject(req);
            q.kind=Kind::scalar;channel=p->main;
            auto value=req.getProperty("controlValue",{});const auto param=req.getProperty("parameter",{}).toString();
            if(param=="masterGain"){q.op=Operation::faderDb;auto n=number(value);if(!n)return reject(req);q.value=*n;}
            else if(param=="masterMute"&&value.isBool()){q.op=Operation::mute;q.value=bool(value);}
            else return reject(req);
        }else if(action=="routingNativeFxRackBypass"||action=="routingNativeFxInsertBypass"){
            auto c=decimal(req.getProperty("channelId",{}));auto value=req.getProperty("value",{});
            if(!c||!value.isBool()||!same(req,"deviceEpoch",p->epoch)||!same(req,"revision",p->revision))return reject(req);
            channel=*c;q.kind=Kind::detail;q.detail.channel=channel;q.detail.enabled=!bool(value);
            if(action=="routingNativeFxRackBypass")q.detail.kind=DetailKind::rackPower;
            else{
                auto slot=slotIndex(req.getProperty("slot",{}));if(!slot||!token(req.getProperty("insertId",{}),q.detail.instance))return reject(req);
                q.detail.kind=DetailKind::slotPower;q.detail.slot=*slot;
            }
        }else if(action=="routingNativeSourcePatch"){
            auto c=decimal(req.getProperty("channelId",{}));const auto l=req.getProperty("left",{}),r=req.getProperty("right",{});
            if(!c||!same(req,"deviceEpoch",p->epoch)||!same(req,"graphRevision",p->revision)||!same(req,"rosterRevision",p->roster)||
               !l.isInt()||!r.isInt()||!armix::native_mixer::remoteInputPatchAdmitted(*p,view_->data,*c))return reject(req);
            const int left=int(l),right=int(r);const auto mode=req.getProperty("mode",{}).toString();
            if(left < -1||left>=64||right < -1||right>=64||
               !(mode=="NONE"?left==-1&&right==-1:mode=="MONO"?left>=0&&right==-1:mode=="STEREO"&&left>=0&&right>=0&&left!=right))return reject(req);
            channel=*c;q.kind=Kind::physical;
            q.physical.observed=q.context;q.physical.channel=channel;q.physical.left=std::uint64_t(left+1);q.physical.right=std::uint64_t(right+1);
        }else if(action=="routingPhysicalBusOutput"){
            const auto bus=req.getProperty("bus",{}).toString();
            const auto l=req.getProperty("left",{}),r=req.getProperty("right",{}),oldL=req.getProperty("previousLeft",{}),oldR=req.getProperty("previousRight",{});
            if(!same(req,"deviceEpoch",p->epoch)||!same(req,"revision",p->revision)||
               !armix::native_mixer::remoteBusPatchAdmitted(*p,view_->data)||
               (bus!="MAIN"&&bus!="MONITOR")||!l.isInt()||!r.isInt()||!oldL.isInt()||!oldR.isInt()||
               req.getProperty("confirmed",{})!=juce::var(true))return reject(req);
            channel=p->main;q.kind=Kind::bus;q.bus.observed=q.context;q.bus.bus=bus=="MONITOR"?1:0;
            q.bus.left=int(l);q.bus.right=int(r);q.bus.previousLeft=int(oldL);q.bus.previousRight=int(oldR);
            auto validate=q.bus;validate.sequence=1;if(!validate.valid())return reject(req);
        }else if(action=="routingNativeTrackDelete"||action=="routingNativeBusDelete"){
            auto c=decimal(req.getProperty("channelId",{}));auto batch=req.getProperty("channelIds",{});
            if(!c||!same(req,"deviceEpoch",p->epoch)||!same(req,"graphRevision",p->revision)||!same(req,"rosterRevision",p->roster))return reject(req);
            if(!batch.isVoid()&&(!batch.isArray()||batch.size()!=1||decimal(batch[0])!=c))return reject(req);
            const auto* row=p->find(*c);if(!row||row->id==p->main||
                (action=="routingNativeTrackDelete"?row->role!="INPUT":(row->role!="GROUP"&&row->role!="FX_RETURN")))return reject(req);
            channel=*c;q.kind=Kind::roster;q.roster.channel=channel;q.roster.kind=RosterKind::deleteStrip;
        }else if(action.isEmpty()){
            auto c=decimal(req.getProperty("targetChannelId",{}));
            if(!c||!same(req,"deviceEpoch",p->epoch)||!same(req,"baseGraphRevision",p->revision)||!same(req,"baseRosterRevision",p->roster)||!payload.isObject())return reject(req);
            channel=*c;
            if(operation=="SET_FADER"||operation=="SET_PAN"||operation=="SET_MUTE"||operation=="SET_SOLO"){
                q.kind=Kind::scalar;
                if(operation=="SET_FADER"||operation=="SET_PAN"){
                    q.op=operation=="SET_FADER"?Operation::faderDb:Operation::pan;
                    auto n=number(payload.getProperty(operation=="SET_FADER"?"valueDb":"value",{}));if(!n)return reject(req);q.value=*n;
                }else{
                    q.op=operation=="SET_MUTE"?Operation::mute:Operation::solo;auto value=payload.getProperty("value",{});
                    if(!value.isBool())return reject(req);q.value=bool(value);
                }
            }else if(operation=="SET_PROCESSING_FORMAT"||operation=="SET_INPUT_GAIN"||operation=="SET_INPUT_POLARITY"){
                q.kind=Kind::roster;q.roster.channel=channel;
                if(!decodeRoster(operation,payload,q.roster))return reject(req);
            }else{
                q.kind=Kind::detail;q.detail.channel=channel;
                if(!decodeDetail(operation,payload,*p,q.detail))return reject(req);
            }
        }else return reject(req);
        q.channel=channel;
        const auto scope=q.kind==Kind::scalar?juce::String(std::string(wireOperation(q.op))):
            action=="routingNativeFxRackBypass"?juce::String("FX_RACK_POWER"):action=="routingNativeFxInsertBypass"?juce::String("FX_SLOT_POWER"):
            action=="routingPhysicalBusOutput"?juce::String("REMOTE_BUS_PATCH"):action=="routingNativeSourcePatch"?juce::String("REMOTE_INPUT_PATCH"):action=="routingNativeTrackDelete"?juce::String("DELETE_CHANNEL"):action=="routingNativeBusDelete"?juce::String("REMOVE_BUS"):operation;
        const auto ops=view_->data.getProperty("remoteViewScope",{}).getProperty(juce::Identifier(idText(channel)),{});
        if(!p->find(channel)||!ops.isArray()||!std::any_of(ops.getArray()->begin(),ops.getArray()->end(),[&](const auto& x){return x==juce::var(scope);}))return reject(req);
        if(q.kind==Kind::scalar){
            // Native bank coalesces same-target final edits behind its
            // own pending receipt. Admit independent targets without
            // an additional global bridge lock. Never replay stale fences.
            if(scalars_.size()>=maxScalarPending||std::any_of(scalars_.begin(),scalars_.end(),[&](const auto& old){
                return (old.channel==channel&&old.op==q.op)||old.request.getProperty("requestId",{})==id; }))return reject(req);
            const auto v=helper_.readback();
            if(!v||!v->live||v->context!=q.context)return reject(req);
            q.ticket=helper_.submit(channel,q.op,q.value);
            if(!q.ticket)return reject(req);
            scalars_.push_back(std::move(q));pump();return true;
        }else if(q.kind==Kind::bus){
            if(pending_||!helper_.rosterAvailable())return reject(req);
            if constexpr(requires { helper_.submitPhysicalBusOutput(q.bus); })q.ticket=helper_.submitPhysicalBusOutput(q.bus);
            if(!q.ticket)return reject(req);
        }else if(q.kind==Kind::physical){
            if(pending_||!helper_.rosterAvailable())return reject(req);
            if constexpr(requires { helper_.submitPhysicalInput(q.physical); })q.ticket=helper_.submitPhysicalInput(q.physical);
            if(!q.ticket)return reject(req);
        }else if(q.kind==Kind::roster){
            if(pending_)return reject(req);
            if(!helper_.rosterAvailable())return reject(req);
            helper_.selectRoster(true);
        }else{
            if(pending_)return reject(req);
            // DETAIL pages provide exact current fence and slot identity.
            // Do not create a fence from a native UI snapshot.
            helper_.selectDetail(channel);
        }
        pending_=std::move(q);pump();return true;
    }
    void observeNativeSnapshot(std::shared_ptr<const HelperAuxView> view){view_=std::move(view);pump();}
    void acceptScalarAck(const HelperAck& a){
        auto it=std::find_if(scalars_.begin(),scalars_.end(),[&](const auto& q){return q.ticket==a.ticket;});
        if(it==scalars_.end())return; // no resurrection of timed-out ticket
        if(!a.accepted){auto req=it->request;scalars_.erase(it);emit(req,false,{});return;}
        it->accepted=true;it->minimum=a.minReadbackRevision;pump();
    }
    void acceptDetailAck(const HelperDetailAck& a){if(pending_&&pending_->kind==Kind::detail)accept(a.ticket,a.accepted,a.minReadbackRevision);}
    void acceptRosterAck(const HelperDetailAck& a){if(pending_&&(pending_->kind==Kind::roster||pending_->kind==Kind::physical||pending_->kind==Kind::bus))accept(a.ticket,a.accepted,a.minReadbackRevision);}
    void pump(){
        serviceEditor();pumpScalars();if(!pending_)return;
        if(helper_.phase()!=HelperPhase::active||!view_||!view_->live){finish(false);return;}
        auto p=Projection::read(view_->data);if(!p||!p->admitted||!p->liveRosterVerified||
            p->workspace!=pending_->context.workspace||p->epoch!=pending_->context.device){finish(false);return;}
        // Native bank also has its own timeout; reject deferred commands
        // before its control owner loses the corresponding pending request.
        if(!pending_->ticket&&now()-pending_->started>1400.){finish(false);return;}
        if(now()-pending_->started>16000.){finish(false);return;}
        if(pending_->kind==Kind::detail&&!pending_->ticket){
            const Revision context{p->workspace,p->epoch,p->revision,p->roster};
            if(context!=pending_->context){finish(false);return;}
            auto d=helper_.detail();
            if(!d||!d->live||d->channel!=pending_->channel||d->context!=context)return;
            pending_->ticket=helper_.submitDetail(pending_->detail);
            if(!pending_->ticket){finish(false);return;}
        }
        if(pending_->kind==Kind::roster&&!pending_->ticket){
            const Revision context{p->workspace,p->epoch,p->revision,p->roster};
            if(context!=pending_->context){finish(false);return;}
            auto r=helper_.rosterView();Revision observed;
            if(!r||!r->live||!detailRevision(r->data,observed)||observed!=context)return;
            auto rows=r->data.getProperty("rows",{});
            if(!rows.isArray()){finish(false);return;}
            juce::var row;
            for(const auto& x:*rows.getArray())if(decimal(x.getProperty("channel",{}))==pending_->channel){row=x;break;}
            const auto kind=pending_->roster.kind;
            const auto cap=kind==RosterKind::deleteStrip?"canDelete":kind==RosterKind::setStereo?"canStereo":kind==RosterKind::setInputGain?"canInputGain":"canPolarity";
            if(!row.isObject()||row.getProperty(cap,{})!=juce::var(true)){finish(false);return;}
            pending_->ticket=helper_.submitRoster(pending_->roster);
            if(!pending_->ticket){finish(false);return;}
        }
        if(!pending_->accepted||view_->revision<=pending_->baseline)return;
        if(pending_->kind==Kind::bus){
            const auto& q=pending_->bus;
            const auto pair=armix::native_mixer::busPairReadback(view_->data,q.bus==1);
            if(view_->data.getProperty("physicalBusOutputObserved",{})==juce::var(true)&&pair.isArray()&&pair.size()==2&&
               pair[0]==juce::var(int(q.left))&&pair[1]==juce::var(int(q.right)))finish(true,*p);
            return;
        }
        if(pending_->kind==Kind::physical){
            const auto& q=pending_->physical;
            const armix::native_mixer::PhysicalChoice choice{{},q.right?"STEREO":q.left?"MONO":"NONE",int(q.left)-1,int(q.right)-1};
            if(armix::native_mixer::physicalChoiceMatches(view_->data,pending_->channel,false,choice))finish(true,*p);
            return;
        }
        if(pending_->kind==Kind::roster){
            auto r=helper_.rosterView();if(!r||!r->live||r->revision<pending_->minimum)return;
        }else{
            auto d=helper_.detail();if(!d||!d->live||d->channel!=pending_->channel||d->revision<pending_->minimum)return;
        }
        if(matches(*p,*pending_))finish(true,*p);
    }
private:
    struct EditorPending{juce::var request;ParamSelection selection;double started=0.;};
    bool openEditor(const juce::var& req,const Projection& p){
        if(!onOpenFx||editor_||!same(req,"deviceEpoch",p.epoch)||!same(req,"revision",p.revision))return reject(req);
        auto id=decimal(req.getProperty("channelId",{}));auto slot=slotIndex(req.getProperty("slot",{}));
        if(!id||!slot)return reject(req);
        const auto* row=p.find(*id);if(!row||*slot>=row->effects.size()||row->effects[*slot].instance!=req.getProperty("instanceId",{}).toString())return reject(req);
        const auto& fx=row->effects[*slot];ParamSelection sel;sel.channel=*id;
        if(!sel.instance.assign(fx.instance.toStdString())||!sel.catalog.assign(fx.catalog.toStdString())||!sel.valid())return reject(req);
        if(!onOpenFx(*id,fx.instance,fx.catalog))return reject(req);
        editor_=EditorPending{req,sel,now()};return true;
    }
    void serviceEditor(){
        if(!editor_)return;
        if(helper_.phase()!=HelperPhase::active||!view_||!view_->live||now()-editor_->started>8000.){finishEditor(false);return;}
        auto v=helper_.paramView();
        auto p=Projection::read(view_->data);
        if(v&&p&&v->live&&v->context==Revision{p->workspace,p->epoch,p->revision,p->roster}&&sameParameterSelection(v->selection,editor_->selection))finishEditor(true);
    }
    void finishEditor(bool accepted){
        if(!editor_)return;
        auto req=editor_->request;editor_.reset();juce::var a(new juce::DynamicObject());auto& o=*a.getDynamicObject();
        o.setProperty("requestId",req.getProperty("requestId",{}));o.setProperty("instanceId",req.getProperty("instanceId",{}));
        o.setProperty("ok",accepted);if(ack_)ack_(a);
    }
    enum class Kind{scalar,detail,roster,physical,bus};
    struct Pending{
        juce::var request;Kind kind=Kind::scalar;Revision context{};
        std::uint64_t channel=0,ticket=0,baseline=0,minimum=0;
        double started=0.;bool accepted=false;Operation op{};std::variant<double,bool> value{};DetailIntent detail{};RosterIntent roster{};PhysicalInputIntent physical{};PhysicalBusOutputIntent bus{};
    };
    static constexpr std::size_t maxScalarPending=32;
    void finishScalars(bool /*accepted*/){
        auto pending=std::exchange(scalars_,std::vector<Pending>{});
        for(const auto& q:pending)emit(q.request,false,{});
    }
    void pumpScalars(){
        if(scalars_.empty())return;
        if(helper_.phase()!=HelperPhase::active||!view_||!view_->live){finishScalars(false);return;}
        auto p=Projection::read(view_->data);
        if(!p||!p->admitted||!p->liveRosterVerified||p->logicalOnly){finishScalars(false);return;}
        auto v=helper_.readback();
        struct Done {juce::var request;bool accepted;};
        std::vector<Done> done;
        const auto time=now();
        // Keep a bounded independent lane per exact channel/op. Remove
        // terminal entries before invoking native UI callbacks (reentrant).
        std::erase_if(scalars_,[&](const auto& q){
            if(p->workspace!=q.context.workspace||p->epoch!=q.context.device||
               p->roster!=q.context.roster||time-q.started>2400.){
                done.push_back({q.request,false});return true;
            }
            if(q.accepted&&view_->revision>q.baseline&&v&&v->live&&v->revision>=q.minimum&&
               v->context.workspace==q.context.workspace&&v->context.device==q.context.device&&
               v->context.roster==q.context.roster&&matches(*p,q)){
                done.push_back({q.request,true});return true;
            }
            return false;
        });
        for(const auto& q:done)emit(q.request,q.accepted,p);
    }
    static double now(){return double(juce::Time::getMillisecondCounterHiRes());}
    static std::optional<std::uint64_t> decimal(const juce::var& v){return armix::native_mixer::decimalId(v);}
    static juce::String idText(std::uint64_t n){return armix::native_mixer::decimalText(n);}
    static std::optional<double> number(const juce::var& v){return armix::native_mixer::finiteNumber(v);}
    static bool same(const juce::var& q,const char* name,std::uint64_t n){
        return q.getProperty(name,{})==juce::var(idText(n));
    }
    static std::optional<std::uint32_t> slotIndex(const juce::var& x){
        if(!x.isInt()||int(x)<0||int(x)>=8)return {};return std::uint32_t(int(x));
    }
    template<std::size_t N> static bool token(const juce::var& value,DetailToken<N>& t){
        return value.isString()&&t.assign(value.toString().toStdString())&&!t.view().empty();
    }
public:
    static bool decodeRoster(const juce::String& op,const juce::var& payload,RosterIntent& r){
        if(op=="SET_PROCESSING_FORMAT"){
            auto f=payload.getProperty("format",{});if(f!=juce::var("MONO")&&f!=juce::var("STEREO"))return false;
            r.kind=RosterKind::setStereo;r.enabled=f==juce::var("STEREO");return true;
        }
        if(op=="SET_INPUT_GAIN"){
            auto g=number(payload.getProperty("valueDb",{}));if(!g||*g< -24.||*g>24.)return false;
            r.kind=RosterKind::setInputGain;r.value=*g;return true;
        }
        if(op=="SET_INPUT_POLARITY"){
            auto v=payload.getProperty("value",{});if(!v.isBool())return false;
            r.kind=RosterKind::setPolarity;r.enabled=bool(v);return true;
        }
        return false;
    }
    static bool decodeDetail(const juce::String& op,const juce::var& payload,const Projection& p,DetailIntent& d){
        if(op=="LOAD_INSERT"||op=="REMOVE_INSERT"||op=="MOVE_INSERT"){
            auto slot=slotIndex(payload.getProperty("slot",{}));if(!slot)return false;d.slot=*slot;
            if(op=="LOAD_INSERT"){d.kind=DetailKind::addFx;return token(payload.getProperty("catalogId",{}),d.catalog);}
            if(!token(payload.getProperty("instanceId",{}),d.instance))return false;
            if(op=="REMOVE_INSERT"){d.kind=DetailKind::removeFx;return true;}
            auto dest=decimal(payload.getProperty("toChannelId",{}));auto pos=slotIndex(payload.getProperty("toSlot",{}));
            if(!dest||*dest!=d.channel||!pos||*pos==d.slot)return false;
            d.kind=DetailKind::moveFx;d.toSlot=*pos;return true;
        }
        if(op=="SET_WIRE_GAIN"||op=="SET_SEND_ENABLED"){
            auto id=decimal(payload.getProperty("edgeId",{}));if(!id)return false;d.edge=*id;
            if(op=="SET_WIRE_GAIN"){
                auto g=number(payload.getProperty("gainLinear",{}));if(!g||*g<0||*g>std::pow(10.,.3))return false;
                d.kind=DetailKind::sendGain;d.gainDb=*g<=.001?-60.:20.*std::log10(*g);return true;
            }
            auto enabled=payload.getProperty("enabled",{});if(!enabled.isBool())return false;
            d.kind=DetailKind::sendEnabled;d.enabled=bool(enabled);return true;
        }
        if(op!="APPLY_WIRE_TRANSACTION")return false;
        auto changes=payload.getProperty("changes",{});if(!changes.isArray()||changes.size()!=1)return false;
        const auto change=changes[0];auto from=decimal(change.getProperty("from",{}));
        if(!from||*from!=d.channel)return false;
        const auto kind=change.getProperty("op",{}).toString();
        if(kind=="ROUTE_ONLY"||kind=="CONNECT"){
            auto to=decimal(change.getProperty("to",{}));
            if(!to||*to==d.channel)return false;
            // The existing gateway supports silent send connection only.
            // Never quietly reinterpret a nonzero-gain connection.
            if(kind=="CONNECT"){
                auto g=number(change.getProperty("gainLinear",{}));if(!g||*g!=0.||change.getProperty("tap",{})!=juce::var("POST_FADER"))return false;
            }
            d.kind=kind=="ROUTE_ONLY"?DetailKind::routePrimary:DetailKind::addSend;d.destination=*to;return true;
        }
        auto edge=decimal(change.getProperty("edgeId",{}));if(!edge)return false;
        if(!std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& x){return x.id==*edge&&x.from==d.channel&&!x.primary;}))return false;
        d.edge=*edge;
        if(kind=="REMOVE"){d.kind=DetailKind::removeSend;return true;}
        if(kind=="SET_TAP"){const auto tap=change.getProperty("tap",{}).toString();if(tap!="PRE_FADER"&&tap!="POST_FADER")return false;
            d.kind=DetailKind::sendTap;d.pre=tap=="PRE_FADER";return true;}
        return false;
    }
private:
    static bool matches(const Projection& p,const Pending& q){
        auto c=p.find(q.channel);
        if(q.kind==Kind::roster&&q.roster.kind==RosterKind::deleteStrip)return !c&&p.revision>q.context.graph&&p.roster>q.context.roster;
        if(!c||!c->known)return false;
        if(q.kind==Kind::roster){
            switch(q.roster.kind){
                case RosterKind::setStereo:return c->stereo==q.roster.enabled&&p.revision>q.context.graph;
                case RosterKind::setInputGain:return c->inputGain&&std::abs(*c->inputGain-q.roster.value)<=.12;
                case RosterKind::setPolarity:return c->polarityInverted&&*c->polarityInverted==q.roster.enabled;
                default:return false;
            }
        }
        if(q.kind==Kind::scalar){
            switch(q.op){
                case Operation::faderDb:return std::holds_alternative<double>(q.value)&&std::abs(c->db-std::get<double>(q.value))<=.12;
                case Operation::pan:return std::holds_alternative<double>(q.value)&&std::abs(c->pan-std::get<double>(q.value))<=.01;
                case Operation::mute:return std::holds_alternative<bool>(q.value)&&c->mute==std::get<bool>(q.value);
                case Operation::solo:return std::holds_alternative<bool>(q.value)&&c->solo==std::get<bool>(q.value);
                default:return false;
            }
        }
        const auto& d=q.detail;const auto instance=juce::String(std::string(d.instance.view()));
        const auto catalog=juce::String(std::string(d.catalog.view()));
        auto edge=std::find_if(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.id==d.edge&&e.from==d.channel;});
        switch(d.kind){
            case DetailKind::rackPower:return c->rackBypassed&&*c->rackBypassed!=d.enabled;
            case DetailKind::slotPower:return d.slot<c->effects.size()&&c->effects[d.slot].instance==instance&&
                c->effects[d.slot].bypassed&&*c->effects[d.slot].bypassed!=d.enabled;
            case DetailKind::addFx:return d.slot<c->effects.size()&&c->effects[d.slot].catalog==catalog;
            case DetailKind::removeFx:return std::none_of(c->effects.begin(),c->effects.end(),[&](const auto& f){return f.instance==instance;});
            case DetailKind::moveFx:return d.toSlot<c->effects.size()&&c->effects[d.toSlot].instance==instance;
            case DetailKind::routePrimary:return c->out==d.destination;
            case DetailKind::addSend:return std::any_of(p.edges.begin(),p.edges.end(),[&](const auto& e){return e.from==d.channel&&e.to==d.destination&&!e.primary;});
            case DetailKind::removeSend:return edge==p.edges.end();
            case DetailKind::sendTap:return edge!=p.edges.end()&&edge->tap==(d.pre?"PRE_FADER":"POST_FADER");
            case DetailKind::sendEnabled:return edge!=p.edges.end()&&edge->sendEnabled==d.enabled;
            case DetailKind::sendGain:return edge!=p.edges.end()&&std::abs(double(edge->gain)-(d.gainDb<=-60?0.:std::pow(10.,d.gainDb/20.)))<.001;
        }
        return false;
    }
    bool reject(const juce::var& req){emit(req,false,{});return false;}
    void accept(std::uint64_t ticket,bool accepted,std::uint64_t minimum){
        if(!pending_||pending_->ticket!=ticket)return;
        if(!accepted){finish(false);return;}
        pending_->accepted=true;pending_->minimum=minimum;pump();
    }
    void finish(bool accepted,std::optional<Projection> p={}){
        if(!pending_)return;
        auto req=pending_->request;const auto kind=pending_->kind;
        pending_.reset();if(kind==Kind::detail)helper_.selectDetail(0);if(kind==Kind::roster)helper_.selectRoster(false);
        emit(req,accepted,p);
    }
    void emit(const juce::var& req,bool accepted,const std::optional<Projection>& p){
        juce::var a(new juce::DynamicObject());auto& o=*a.getDynamicObject();
        o.setProperty("requestId",req.getProperty("requestId",{}));o.setProperty("ok",accepted);
        o.setProperty("status",accepted?"ACCEPTED":"REJECTED");
        if(req.getProperty("action",{})==juce::var("routingNativeSourcePatch"))o.setProperty("channelId",req.getProperty("channelId",{}));
        if(accepted&&p){
            o.setProperty("deviceEpoch",idText(p->epoch));o.setProperty("graphRevision",idText(p->revision));o.setProperty("rosterRevision",idText(p->roster));
            const auto action=req.getProperty("action",{}).toString();
            if(action=="routingM4Control"){
                o.setProperty("channel",-1);o.setProperty("parameter",req.getProperty("parameter",{}));
                o.setProperty("routingRevision",idText(p->legacyRevision));
            }else if(action=="routingNativeTrackDelete"||action=="routingNativeBusDelete"){
                o.setProperty("channelId",req.getProperty("channelId",{}));
            }else if(action=="routingNativeFxRackBypass"||action=="routingNativeFxInsertBypass"){
                o.setProperty("channelId",req.getProperty("channelId",{}));o.setProperty("bypassed",req.getProperty("value",{}));
            }
        }else o.setProperty("errorCode","Remote control unavailable or not accepted");
        if(ack_)ack_(a);
    }
    Helper& helper_;AckSink ack_;
    std::shared_ptr<const HelperAuxView> view_;std::vector<Pending> scalars_;std::optional<Pending> pending_;std::optional<EditorPending> editor_;
};
using NativeRemoteSurfaceBridge=NativeRemoteSurfaceBridgeT<NativeRemoteHelper>;
} // namespace armix::remote
