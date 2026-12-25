// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../native_mixer/CanonicalMixerProjection.h"
#include "../../engine/remote/RemotePlayerTransport.h"
#include <functional>
#include <optional>
#include <vector>

namespace armix::remote {
enum class SceneAction : std::uint8_t {browse,save,recall};
enum class SceneResult : std::uint8_t {idle,pending,accepted,rejected,unavailable,outcomeUnknown};
inline constexpr std::array<std::string_view,3> sceneActionNames{"BROWSE","SAVE","RECALL"};
inline constexpr std::array<std::string_view,6> sceneResultNames{"IDLE","PENDING","ACCEPTED","REJECTED","UNAVAILABLE","OUTCOME_UNKNOWN"};
struct SceneRow final {std::uint64_t token=0;juce::String name;bool needsRecovery=false;};
struct SceneView final {
    std::uint64_t workspace=0,context=0,revision=0;
    bool busy=false,outputsDisarmed=false,canBrowse=false,canSave=false,canRecall=false,verifiedList=false;
    std::vector<SceneRow> rows;
    SceneResult result=SceneResult::idle;
    bool allows(SceneAction action,std::uint64_t token=0)const noexcept{
        if(!context||busy)return false;
        if(action==SceneAction::browse)return !token&&canBrowse;
        if(action==SceneAction::save)return !token&&canSave&&outputsDisarmed;
        return action==SceneAction::recall&&token&&canRecall&&outputsDisarmed&&verifiedList&&
            std::any_of(rows.begin(),rows.end(),[&](const auto& row){return row.token==token&&!row.needsRecovery;});
    }
};
struct SceneRequest final {std::uint64_t ticket=0,workspace=0,context=0,token=0;SceneAction action=SceneAction::browse;};
struct SceneAck final {std::uint64_t ticket=0;SceneResult result=SceneResult::unavailable;};
inline bool sceneUuid(const juce::String& id){
    return id.length()==36&&juce::Uuid(id).toDashedString().toLowerCase()==id&&
        id!="00000000-0000-0000-0000-000000000000";
}
inline juce::String sceneLabel(juce::String name){
    // Owner display labels, not paths, UUIDs or raw file metadata.
    if(name.containsChar('/')||name.containsChar('\\')||name.containsChar(':'))return "Saved Show";
    auto safe=name.replaceCharacters("\r\n\t","   ").trim().substring(0,40).trim();
    return safe.isEmpty()?"Saved Show":safe;
}
inline bool sceneRequestShape(const SceneRequest& q)noexcept{
    return q.ticket&&q.context&&((q.action==SceneAction::browse||q.action==SceneAction::save)?!q.token:q.action==SceneAction::recall&&q.token);
}
inline std::string encodeSceneRequest(const SceneRequest& q){
    if(!sceneRequestShape(q))return {};
    return "SCSET\t"+std::to_string(q.ticket)+"\t"+std::to_string(q.workspace)+"\t"+std::to_string(q.context)+"\t"+
        std::string(playerName(sceneActionNames,q.action))+"\t"+std::to_string(q.token);
}
inline std::optional<SceneRequest> decodeSceneRequest(std::string_view wire){
    std::array<std::string_view,6> f{};SceneRequest q;
    if(!playerFields(wire,f)||f[0]!="SCSET"||!playerDecimal(f[1],q.ticket)||!playerDecimal(f[2],q.workspace)||
       !playerDecimal(f[3],q.context)||!playerDecimal(f[5],q.token))return {};
    const auto action=playerToken<SceneAction>(sceneActionNames,f[4]);if(!action)return {};q.action=*action;
    return sceneRequestShape(q)?std::optional(q):std::nullopt;
}
inline std::string encodeSceneAck(std::string_view prefix,std::uint64_t ticket,SceneResult result){
    return std::string(prefix)+"\t"+std::to_string(ticket)+"\t"+std::string(playerName(sceneResultNames,result));
}
inline std::optional<SceneAck> decodeSceneAck(std::string_view wire,std::string_view prefix){
    std::array<std::string_view,3> f{};SceneAck a;
    if(!playerFields(wire,f)||f[0]!=prefix||!playerDecimal(f[1],a.ticket)||!a.ticket)return {};
    const auto r=playerToken<SceneResult>(sceneResultNames,f[2]);if(!r||*r==SceneResult::idle)return {};
    a.result=*r;return a;
}
inline juce::var sceneObject(){return juce::var(new juce::DynamicObject());}
inline void scenePut(juce::var& o,const char* k,const juce::var& value){o.getDynamicObject()->setProperty(k,value);}
inline juce::String sceneNumber(std::uint64_t n){return armix::native_mixer::decimalText(n);}
inline bool sceneFlag(const juce::var& o,const char* key,bool& out){
    const auto v=o.getProperty(key,{});if(!v.isBool())return false;out=bool(v);return true;
}
inline juce::var encodeSceneView(const SceneView& v){
    auto o=sceneObject();scenePut(o,"type","arsonlink.scenes.v1");scenePut(o,"workspace",sceneNumber(v.workspace));
    scenePut(o,"context",sceneNumber(v.context));scenePut(o,"revision",sceneNumber(v.revision));
    scenePut(o,"busy",v.busy);scenePut(o,"outputsDisarmed",v.outputsDisarmed);
    scenePut(o,"canBrowse",v.canBrowse);scenePut(o,"canSave",v.canSave);scenePut(o,"canRecall",v.canRecall);
    scenePut(o,"verifiedList",v.verifiedList);scenePut(o,"result",juce::String(std::string(playerName(sceneResultNames,v.result))));
    juce::Array<juce::var> rows;
    for(const auto& row:v.rows){auto r=sceneObject();scenePut(r,"token",sceneNumber(row.token));scenePut(r,"name",row.name);
        scenePut(r,"needsRecovery",row.needsRecovery);rows.add(r);}
    scenePut(o,"rows",juce::var(rows));return o;
}
inline std::optional<SceneView> decodeSceneView(const juce::var& o){
    using armix::native_mixer::decimalId;
    if(!o.isObject()||o.getProperty("type",{})!=juce::var("arsonlink.scenes.v1"))return {};
    const auto w=decimalId(o.getProperty("workspace",{}),true),c=decimalId(o.getProperty("context",{})),v=decimalId(o.getProperty("revision",{}));
    if(!w||!c||!v)return {};
    SceneView view;view.workspace=*w;view.context=*c;view.revision=*v;
    if(!sceneFlag(o,"busy",view.busy)||!sceneFlag(o,"outputsDisarmed",view.outputsDisarmed)||
       !sceneFlag(o,"canBrowse",view.canBrowse)||!sceneFlag(o,"canSave",view.canSave)||
       !sceneFlag(o,"canRecall",view.canRecall)||!sceneFlag(o,"verifiedList",view.verifiedList))return {};
    auto result=playerToken<SceneResult>(sceneResultNames,o.getProperty("result",{}).toString().toStdString());
    if(!result||view.busy!=(*result==SceneResult::pending))return {};view.result=*result;
    const auto rows=o.getProperty("rows",{});if(!rows.isArray()||rows.size()>64||(!view.verifiedList&&rows.size()!=0))return {};
    for(const auto& r:*rows.getArray()){
        const auto id=decimalId(r.getProperty("token",{}));const auto name=r.getProperty("name",{});bool repair=false;
        if(!id||!name.isString()||name.toString()!=sceneLabel(name.toString())||!sceneFlag(r,"needsRecovery",repair)||
           std::any_of(view.rows.begin(),view.rows.end(),[&](const auto& row){return row.token==*id;}))return {};
        view.rows.push_back({*id,name.toString(),repair});
    }
    return view;
}
struct SceneHostState final {
    std::uint64_t workspace=0,device=0,graph=0,output=0;
    bool outputsDisarmed=false,canBrowse=false,canSave=false,canRecall=false;
    bool operator==(const SceneHostState&)const noexcept=default;
};

// CONTROL-only finite Scene gateway. All IO and graph adoption remain in the
// existing NativeShowSaveWorker/ConsoleWindow owner. Only new Save (no update),
// explicit Browse and opaque catalogue Recall are exposed. No filesystem API.
class NativeRemoteSceneGateway final {
public:
    using Read=std::function<std::optional<SceneHostState>()>;
    using Dispatch=std::function<void(const juce::var&)>;
    void bind(Read read,Dispatch dispatch){read_=std::move(read);dispatch_=std::move(dispatch);reset();}
    bool available()const noexcept{return bool(read_)&&bool(dispatch_);}
    bool busy()const noexcept{return bool(pending_);}
    bool recallPending()const noexcept{return pending_&&pending_->q.action==SceneAction::recall;}
    void reset(){
        pending_.reset();last_.reset();entries_.clear();context_=revision_=lastTicket_=0;result_=SceneResult::idle;verified_=false;
        // nextToken_ is monotonic for this host; no recycled catalogue ID.
    }
    void localChanged(){
        // Local mutating Show wins; refresh immutable catalogue before Recall.
        if(pending_)finish(SceneResult::outcomeUnknown);
        invalidateList();
    }
    void markRecallUnknown(){result_=SceneResult::outcomeUnknown;bump(revision_);}
    void adoptRecallWorkspace(std::uint64_t workspace){
        // Only called by the authenticated host after exact successful Recall.
        last_.reset();invalidateList();(void)observe(workspace);
    }
    std::optional<SceneView> state(std::uint64_t workspace){
        if(!observe(workspace))return {};
        SceneView result{workspace,context_,revision_,busy(),last_->outputsDisarmed,last_->canBrowse,
                         last_->canSave,last_->canRecall,verified_,{},result_};
        if(verified_)for(const auto& entry:entries_)result.rows.push_back(entry.row);
        return result;
    }
    SceneResult begin(SceneRequest q,std::uint64_t session,std::uint64_t workspace,std::uint64_t now){
        using R=SceneResult;
        if(!session||busy()||q.workspace!=workspace||!sceneRequestShape(q))return R::rejected;
        const auto view=state(workspace);if(!view||view->context!=q.context||!view->allows(q.action,q.token))return R::rejected;
        juce::String target;
        if(q.action==SceneAction::recall){
            const auto i=std::find_if(entries_.begin(),entries_.end(),[&](const auto& e){return e.row.token==q.token&&!e.row.needsRecovery;});
            if(i==entries_.end())return R::rejected;target=i->uuid;
        }
        auto request=sceneObject();
        const auto id="arsonlink-scene-"+sceneNumber(session)+"-"+sceneNumber(q.ticket);
        scenePut(request,"requestId",id);
        scenePut(request,"action",q.action==SceneAction::browse?"routingDryShowList":
            q.action==SceneAction::save?"routingDryShowSave":"routingDryShowRecall");
        if(q.action==SceneAction::recall)scenePut(request,"value",target);
        // Save new is explicit; no UUID value -> no existing Show overwritten.
        pending_=Pending{q,id,target,now};lastTicket_=q.ticket;result_=R::pending;bump(revision_);
        dispatch_(request); // canonical owner may emit synchronous rejection
        return result_;
    }
    struct Receipt {bool matched=false,recallAccepted=false;};
    Receipt accept(const juce::String& event,const juce::var& ack){
        using R=SceneResult;
        if(!pending_||ack.getProperty("requestId",{})!=juce::var(pending_->id)||!ack.getProperty("ok",{}).isBool())return {};
        const auto p=*pending_;
        const auto expected=p.q.action==SceneAction::browse?"arMixNativeShowListAck":
            p.q.action==SceneAction::save?"arMixNativeShowSaveAck":"arMixNativeShowRecallAck";
        if(event!=expected)return {};
        if(!bool(ack.getProperty("ok",false))){if(p.q.action==SceneAction::browse)invalidateList();finish(R::rejected);return {true,false};}
        if(p.q.action==SceneAction::browse){
            if(!acceptList(ack.getProperty("items",{}))){invalidateList();finish(R::outcomeUnknown);return {true,false};}
        }else if(p.q.action==SceneAction::save){
            const auto id=ack.getProperty("showId",{}).toString(),snapshot=ack.getProperty("snapshotId",{}).toString();
            const bool newId=sceneUuid(id)&&sceneUuid(snapshot)&&
                !std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){return e.uuid==id;});
            invalidateList();
            if(!newId){finish(R::outcomeUnknown);return {true,false};}
        }else{
            const bool exact=ack.getProperty("showId",{})==juce::var(p.target);
            invalidateList();
            if(!exact){finish(R::outcomeUnknown);return {true,false};}
        }
        finish(R::accepted);return {true,p.q.action==SceneAction::recall};
    }
    void service(std::uint64_t workspace,std::uint64_t now){
        if(!pending_)return;
        // A canonical Recall may commit a new workspace just before its exact
        // receipt. Keep that bounded pending ticket through this handoff.
        const bool current=observe(workspace);
        if((!current&&!recallPending())||(now>=pending_->started&&now-pending_->started>=30000)){
            invalidateList();finish(SceneResult::outcomeUnknown);
        }
    }
    SceneResult result(std::uint64_t ticket)const noexcept{return ticket&&lastTicket_==ticket?result_:SceneResult::unavailable;}
private:
    struct Entry {SceneRow row;juce::String uuid;};
    struct Pending {SceneRequest q;juce::String id,target;std::uint64_t started=0;};
    static void bump(std::uint64_t& n)noexcept{if(n!=UINT64_MAX)++n;}
    void invalidateList(){verified_=false;entries_.clear();bump(context_);bump(revision_);}
    void finish(SceneResult result){pending_.reset();result_=result;bump(revision_);}
    bool observe(std::uint64_t workspace){
        if(!available()||context_==UINT64_MAX||revision_==UINT64_MAX)return false;
        auto now=read_();if(!now||now->workspace!=workspace)return false;
        if(!last_||*last_!=*now){last_=*now;bump(context_);bump(revision_);}
        return true;
    }
    bool acceptList(const juce::var& items){
        if(!items.isArray()||items.size()>64)return false;
        std::vector<Entry> next;next.reserve(std::size_t(items.size()));
        for(const auto& row:*items.getArray()){
            const auto id=row.getProperty("id",{}).toString();
            bool repair=false;const auto name=row.getProperty("name",{});
            if(!sceneUuid(id)||!name.isString()||!sceneFlag(row,"needsRecovery",repair)||nextToken_==UINT64_MAX||
               std::any_of(next.begin(),next.end(),[&](const auto& item){return item.uuid==id;}))return false;
            next.push_back({{++nextToken_,sceneLabel(name.toString()),repair},id});
        }
        entries_=std::move(next);verified_=true;bump(context_);bump(revision_);return true;
    }
    Read read_;Dispatch dispatch_;std::optional<SceneHostState> last_;std::optional<Pending> pending_;
    std::vector<Entry> entries_;
    std::uint64_t context_=0,revision_=0,nextToken_=0,lastTicket_=0;
    SceneResult result_=SceneResult::idle;bool verified_=false;
};
}
