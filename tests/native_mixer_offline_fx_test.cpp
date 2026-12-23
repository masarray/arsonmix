// SPDX-License-Identifier: AGPL-3.0-only
#include "CanonicalMixerProjection.h"
#include <cstdlib>
#include <iostream>
using namespace armix::native_mixer;
namespace {
void check(bool condition,const char* description){
    if(!condition){std::cerr<<description<<'\n';std::exit(1);}
}
juce::var ack(juce::var request,bool admitted=false){
    juce::var result(new juce::DynamicObject());
    auto* obj=result.getDynamicObject();
    obj->setProperty("requestId",request.getProperty("requestId",{}));
    obj->setProperty("status","ACCEPTED");
    obj->setProperty("revision","6");
    obj->setProperty("physicalOutputAdmitted",admitted);
    return result;
}
}
int main(){
    const std::vector<EdgeView> routed{{6,12,13,-9.0,false,true,true,"POST"}};
    auto edited=routed;
    edited.front().gain=-14.0;edited.front().tap="PRE";
    check(sameWireAppearance(routed,edited)&&routed!=edited,
          "level/PRE-POST are still accepted state but must not rebuild the cable or strip layout");
    edited.front().sendEnabled=false;
    check(!sameWireAppearance(routed,edited),"send ON/OFF must recolour the cable");
    edited=routed;edited.front().to=14;
    check(!sameWireAppearance(routed,edited),"replug must redraw the new endpoint");
    edited=routed;edited.front().enabled=false;
    check(!sameWireAppearance(routed,edited)&&!sameWireAppearance(routed,{}),
          "disabled and disconnected cables must disappear");
    const auto source=[](const char* json){return juce::JSON::parse(juce::String(json));};
    check(acceptedInputSourceLabel(source(R"({"sourceFormat":"BROWSER","sourceId":"3"})"))=="Browser",
          "a real Browser route without label or physical pin must not show None");
    check(acceptedInputSourceLabel(source(R"({"sourceFormat":"BROWSER","sourceId":"4","label":"Browser"})"))!="Browser",
          "do not infer Browser from a stale display string or wrong source identity");
    check(acceptedInputSourceLabel(source(R"({"sourceFormat":"BROWSER","sourceId":"3","bindingState":"NEEDS_REMAP"})"))=="Needs remap",
          "a retained unbound preset is not an active source");
    const auto app=source(R"({"sourceFormat":"APPLICATION","sourceId":"4"})");
    check(acceptedInputSourceLabel(app,"Brave")=="Brave"&&acceptedInputSourceLabel(app)=="Application Audio",
          "application audio uses the accepted app identity or an honest fallback");
    check(acceptedInputSourceLabel(source(R"({"sourceFormat":"MONO","portId":"in:0"})"))=="IN 1"&&
          acceptedInputSourceLabel(source(R"({"sourceFormat":"STEREO","portId":"in:0","portIdRight":"in:2"})"))=="IN 1/3"&&
          acceptedInputSourceLabel(source(R"({"sourceFormat":"STEREO","portId":"in:0"})"))=="Needs remap",
          "physical labels use both actual accepted pins, without guessing");
    check(acceptedInputSourceLabel(source(R"({"sourceFormat":"PLAYER","playerDeckId":"1"})"))=="Music Player"&&
          acceptedInputSourceLabel(source(R"({"sourceFormat":"PLAYER","playerDeckId":"2"})"))=="SoundPad"&&
          acceptedInputSourceLabel(source(R"({"sourceFormat":"NONE","label":"Old route"})"))=="None",
          "player, pad and detach reflect canonical source identity");
    auto snap=source(R"({
      "schemaVersion":6,"workspaceGeneration":"1","device":{"epoch":"7"},
      "graph":{"revision":"2","rosterRevision":"1","mainChannelId":"15","edges":[],
        "capabilities":{"callbackOwnsChannelIds":true,"supportedOps":[]},
        "channels":[
          {"id":"12","name":"CH 2","role":"INPUT","processingFormat":"STEREO",
           "primaryOutId":"15","source":{"sourceFormat":"BROWSER","sourceId":"3"},"inserts":[]},
          {"id":"15","name":"MAIN","role":"MAIN","processingFormat":"STEREO","inserts":[]}]},
      "telemetry":{"channelMeterGraphRevision":"2","channelMeterRmsPeak":{"12":{"peakL":0.5,"peakR":0.4}}}
    })");
    const auto active=MixerProjection::read(snap);
    check(active&&active->find(12)&&active->find(12)->source=="Browser"&&active->find(12)->peakL>-12,
          "CH2 SVG projection labels Browser from the same graph whose meter is active");
    auto channels=snap.getProperty("graph",{}).getProperty("channels",{});
    channels[0].getDynamicObject()->setProperty("source",source(R"({"sourceFormat":"NONE"})"));
    const auto detached=MixerProjection::read(snap);
    check(detached&&detached->find(12)&&detached->find(12)->source=="None",
          "meter energy alone must never invent an input route");

    auto retained=snap.clone();
    retained.getDynamicObject()->setProperty("retainedOfflineFxPending",true);
    auto graph=retained.getProperty("graph",{});
    graph.getDynamicObject()->setProperty("bindingState","NEEDS_REMAP");
    graph.getProperty("capabilities",{}).getDynamicObject()->setProperty("callbackOwnsChannelIds",false);
    auto logicalGraph=graph.clone();
    auto logicalRows=logicalGraph.getProperty("channels",{});
    logicalRows[0].getDynamicObject()->setProperty("controls",
        source(R"({"faderDb":0.0,"pan":0.0,"mute":false,"solo":false})"));
    logicalGraph.getProperty("capabilities",{}).getDynamicObject()->setProperty(
        "supportedOps",source(R"(["ADD_FX_REFERENCE"])"));
    auto logical=source(R"({"schema":"arsonmix.native.logical-mixer.v1","authority":"LOGICAL_ONLY",
        "physicalOutputAdmitted":false,"outputArmed":false,"readOnly":false,"revision":"2",
        "workspaceToken":"c782ba3a-a064-43fb-87eb-3cfc96113874","retainedOffline":true,
        "retainedDeviceEpoch":"7","retainedGraphRevision":"2"})");
    logical.getDynamicObject()->setProperty("graph",logicalGraph);
    retained.getDynamicObject()->setProperty("logicalMixer",logical);
    auto projected=MixerProjection::read(retained);
    check(projected&&projected->logicalOnly&&!projected->admitted&&projected->find(12)&&
          projected->allows(*projected->find(12),"LOAD_INSERT"),"committed detached FX can be edited without PCM authority");
    auto* telemetry=retained.getProperty("telemetry",{}).getDynamicObject();
    telemetry->setProperty("channelMeterGraphRevision",juce::var());
    telemetry->setProperty("standbyChannelMeterGraphRevision","2");
    telemetry->setProperty("standbyChannelMeterPeak",source(R"({"12":{"peakL":0.3,"peakR":0.1}})"));
    logical.getDynamicObject()->setProperty("standbyMeterMatches",true);
    projected=MixerProjection::read(retained);
    check(projected&&projected->find(12)&&projected->find(12)->peakL>-12&&
          projected->find(12)->peakR<-16&&!projected->admitted&&
          !projected->allows(*projected->find(12),"SET_PFL"),
          "matching standby meter displays real PCM, not a hardware admission");
    logical.getDynamicObject()->setProperty("standbyMeterMatches",false);
    projected=MixerProjection::read(retained);
    check(projected&&projected->find(12)->peakL==-60,
          "edited offline workspace cannot display retained pre-edit levels");
    logical.getDynamicObject()->setProperty("standbyMeterMatches",true);
    telemetry->setProperty("standbyChannelMeterGraphRevision","1");
    projected=MixerProjection::read(retained);
    check(projected&&projected->find(12)->peakL==-60,
          "meter receipt from a previous PCM revision is rejected");
    telemetry->setProperty("standbyChannelMeterGraphRevision","2");
    logical.getDynamicObject()->setProperty("retainedDeviceEpoch","6");
    projected=MixerProjection::read(retained);
    check(projected&&projected->logicalToken.isEmpty()&&!projected->admitted&&projected->find(12)->peakL==-60,
          "stale retained workspace cannot edit or arm hardware");

    MixerProjection saved;
    saved.logicalOnly=true;
    saved.logicalToken="c782ba3a-a064-43fb-87eb-3cfc96113874";
    saved.workspace=2;saved.roster=3;saved.revision=5;saved.main=15;
    for(const auto* operation:{"ADD_FX_REFERENCE","REMOVE_FX_REFERENCE","SET_FX_RACK_BYPASS","SET_FX_SLOT_BYPASS"})
        saved.ops.add(operation);
    ChannelView input; input.id=13; input.known=true; input.role="INPUT"; input.rackBypassed=false;
    input.effects.push_back({"EQ","logical-13-0",false,"eq"});
    input.effects.push_back({"Compressor","logical-13-1",false,"comp"});
    ChannelView main=input;main.id=15;main.role="MAIN";main.effects.clear();
    ChannelView monitor=main;monitor.id=16;monitor.role="MONITOR";
    saved.channels={input,main,monitor};
    {
        auto selected=saved;selected.ops.add("SET_FADER");
        auto other=input;other.id=12;other.db=-15;selected.channels.push_back(other);
        selected.channels.front().db=-10;
        MixerIntentGate linked;
        auto changes=planLinkedScalar(LinkedScalarOp::fader,{{13,0,-10.},{12,0,-15.}},13,-6.);
        check(changes&&changes->size()==2,"two selected channel deltas");
        auto command=linked.beginLinked(selected,"SET_FADER",*changes,0);
        check(command.getProperty("operation",{})==juce::var("LINKED_SCALAR")&&
            command.getProperty("changes",{}).getArray()->size()==2,"one batch for both selected strips");
        check(linked.acceptAck(ack(command)),"linked logical ACK accepted");
        selected.revision=6;selected.channels.front().db=-6;
        linked.observe(selected,1);
        check(linked.pending.has_value(),"anchor only readback never settles whole gesture");
        selected.channels.back().db=-11;
        linked.observe(selected,2);
        check(!linked.pending,"both selected values read back");
        auto forbidden=*changes;forbidden[1].channel=15;
        check(!linked.beginLinked(selected,"SET_FADER",forbidden,3).isObject(),"MAIN excluded");
    }
    MixerIntentGate gate;
    check(!gate.begin(saved,13,"DELETE_CHANNEL",{},0).isObject(),"missing DELETE capability");
    saved.ops.add("DELETE_CHANNEL");
    auto locked=saved;locked.logicalToken.clear();
    check(!gate.begin(locked,13,"DELETE_CHANNEL",{},0).isObject(),"no locked workspace deletion");
    check(!gate.begin(saved,15,"DELETE_CHANNEL",{},0).isObject()&&
          !gate.begin(saved,16,"DELETE_CHANNEL",{},0).isObject(),"MAIN and MON cannot be deleted");
    auto removal=gate.begin(saved,13,"DELETE_CHANNEL",{},0);
    check(removal.getProperty("operation",{})==juce::var("DELETE_CHANNEL")&&
          removal.getProperty("workspaceToken",{})==juce::var(saved.logicalToken)&&
          removal.getProperty("baseRevision",{})==juce::var("5")&&
          removal.getProperty("channelId",{})==juce::var("13")&&
          removal.getProperty("deviceEpoch",{}).isVoid(),"delete only exact logical track, not hardware");
    check(!gate.begin(saved,13,"DELETE_CHANNEL",{},1).isObject(),"duplicate delete blocked while pending");
    auto retired=saved;retired.revision=6;retired.channels.erase(retired.channels.begin());
    gate.observe(retired,2);check(gate.pending.has_value(),"removal before ACK must not settle");
    check(gate.acceptAck(ack(removal)),"exact logical ACK");
    auto stale=saved;stale.revision=6;
    gate.observe(stale,3);check(gate.pending.has_value(),"ACK without track removal is not sufficient");
    gate.observe(retired,4);
    check(!gate.pending&&gate.status=="Accepted"&&retired.find(15)&&retired.find(16),
          "exact channel retirement preserves MAIN and MON");
    auto bulk=saved;
    auto second=input;second.id=14;bulk.channels.push_back(second);
    const juce::var selected(juce::Array<juce::var>{juce::var("13"),juce::var("14")});
    check(!gate.begin(bulk,13,"DELETE_CHANNEL",
        juce::var(juce::Array<juce::var>{juce::var("13"),juce::var("15")}),4).isObject(),
        "multi-delete never targets MAIN");
    auto bulkRemoval=gate.begin(bulk,13,"DELETE_CHANNEL",selected,4);
    check(bulkRemoval.getProperty("payload",{}).getProperty("channelIds",{})==selected&&
          gate.acceptAck(ack(bulkRemoval)),"one offline request carries the entire selection");
    auto partial=bulk;partial.revision=6;partial.channels.erase(partial.channels.begin());
    gate.observe(partial,5);check(gate.pending.has_value(),"partial deletion does not settle");
    partial.channels.pop_back();gate.observe(partial,6);
    check(!gate.pending&&gate.status=="Accepted","all target IDs absent after exact ACK");
    auto busMixer=saved;
    auto group=input;group.id=17;group.role="GROUP";
    auto aux=group;aux.id=18;aux.role="FX_RETURN";
    busMixer.channels.push_back(group);busMixer.channels.push_back(aux);
    busMixer.ops.add("REMOVE_BUS");
    for(const auto id:{13,15,16})
        check(!gate.begin(busMixer,id,"REMOVE_BUS",{},7).isObject(),"bus deletion excludes input, MAIN and MON");
    for(const auto id:{17,18}){
        auto busRemoval=gate.begin(busMixer,id,"REMOVE_BUS",{},7);
        check(busRemoval.getProperty("operation",{})==juce::var("REMOVE_BUS")&&
              busRemoval.getProperty("channelId",{})==juce::var(decimalText(id))&&
              gate.acceptAck(ack(busRemoval)),"exact logical Group/AUX retirement");
        auto after=busMixer;after.revision=6;
        gate.observe(after,8);check(gate.pending.has_value(),"bus ACK alone cannot settle");
        std::erase_if(after.channels,[&](const auto& row){return row.id==id;});
        gate.observe(after,9);check(!gate.pending&&gate.status=="Accepted"&&after.find(13)&&after.find(15)&&after.find(16),
            "deleted bus readback preserves unrelated strips");
    }
    // Delete while working on a later bank: choose the next survivor in that
    // bank (or the last survivor when a final bank disappears).
    auto large=saved;large.main=99;large.channels.clear();
    for(std::uint64_t id=1;id<=20;++id){auto row=input;row.id=id;large.channels.push_back(row);}
    auto successor=large;
    const auto visible=[](const auto& row){return row.role=="INPUT";};
    std::erase_if(successor.channels,[](const auto& row){return row.id==13;});
    check(channelAfterRemoval(large,successor,13,2,5,visible)==14,"delete keeps later bank and next strip");
    std::erase_if(successor.channels,[](const auto& row){return row.id>=16;});
    check(channelAfterRemoval(large,successor,20,3,5,visible)==15,"empty last bank clamps to last surviving strip");
    auto multiple=large;
    std::erase_if(multiple.channels,[](const auto& row){return row.id==11||row.id==12||row.id==13;});
    check(channelAfterRemoval(large,multiple,12,2,5,visible)==14,"bulk deletion continues at nearest survivor");
    check(!channelAfterRemoval(large,multiple,5,0,5,visible),"accepted surviving selection stays unchanged");
    check(!gate.begin(saved,16,"LOAD_INSERT","new",0).isObject(),"MONITOR is not an FX rack");
    check(!gate.begin(saved,13,"REMOVE_INSERT","old-slot",0,0).isObject(),"captured instance required before removal");
    check(!gate.begin(saved,13,"LOAD_INSERT","new",0,1).isObject(),"do not overwrite occupied slot");
    check(!gate.begin(saved,13,"LOAD_INSERT","untrusted\nidentifier",0,2).isObject(),"disallow malformed catalog");
    auto absent=saved;absent.logicalToken.clear();
    check(!gate.begin(absent,13,"LOAD_INSERT","new",0,2).isObject(),"no editable authority, no command");
    auto request=gate.begin(saved,13,"LOAD_INSERT","new",0,2);
    check(request.getProperty("operation",{})==juce::var("ADD_FX_REFERENCE")&&
          request.getProperty("workspaceToken",{})==juce::var(saved.logicalToken)&&
          request.getProperty("baseRevision",{})==juce::var("5")&&
          request.getProperty("payload",{}).getProperty("catalogId",{})==juce::var("new")&&
          request.getProperty("deviceEpoch",{}).isVoid(),"same offline envelope as WebView, no PCM authority");
    check(gate.acceptAck(ack(request,true))&&!gate.pending,"reject any ACK claiming physical outputs");
    request=gate.begin(saved,13,"LOAD_INSERT","new",1,2);
    check(gate.acceptAck(ack(request)),"matching add ACK");
    gate.observe(saved,2);check(gate.pending.has_value(),"old readback never completes");
    auto next=saved;next.revision=6;
    next.channels[0].effects.push_back({"Wrong","logical-13-2",false,"wrong"});
    gate.observe(next,3);check(gate.pending.has_value(),"wrong catalog never completes");
    next.channels[0].effects.back().catalog="new";
    gate.observe(next,4);check(!gate.pending&&gate.status=="Accepted","matching ordered rack commits");
    request=gate.begin(saved,13,"REMOVE_INSERT","logical-13-0",5,0);
    check(request.getProperty("operation",{})==juce::var("REMOVE_FX_REFERENCE")&&
          request.getProperty("payload",{}).getProperty("slot",{})==juce::var(0),"remove points at exact reviewed ordinal");
    check(gate.acceptAck(ack(request)),"matching remove ACK");
    next=saved;next.revision=6;next.channels[0].effects.erase(next.channels[0].effects.begin());
    next.channels[0].effects.front().instance="logical-13-0";
    gate.observe(next,7);check(!gate.pending&&gate.status=="Accepted","remaining catalog survives logical slot rekey");
    request=gate.begin(saved,13,"FX_SLOT_POWER",true,8,1);
    check(request.getProperty("operation",{})==juce::var("SET_FX_SLOT_BYPASS")&&
          request.getProperty("payload",{}).getProperty("enabled",{})==juce::var(true),"slot bypass preserves stored intent");
    check(gate.acceptAck(ack(request)),"matching slot ACK");
    next=saved;next.revision=6;next.channels[0].effects[1].bypassed=true;
    gate.observe(next,9);check(!gate.pending&&gate.status=="Accepted","slot face follows committed readback");
    request=gate.begin(saved,15,"FX_RACK_POWER",true,10);
    check(request.getProperty("operation",{})==juce::var("SET_FX_RACK_BYPASS")&&
          request.getProperty("value",{})==juce::var(true),"MAIN rack takes document-only bypass");
    check(gate.acceptAck(ack(request)),"matching rack ACK");
    next=saved;next.revision=6;next.channels[1].rackBypassed=true;
    next.logicalToken="a-new-workspace";
    gate.observe(next,12);check(!gate.pending&&gate.status!="Accepted","late ACK cannot settle a different session");
    check(!gate.beginLogicalTrack(saved,13).isObject(),"create requires canonical operation capability");
    saved.ops.add("CREATE_CHANNEL");
    request=gate.beginLogicalTrack(saved,13);
    check(request.getProperty("operation",{})==juce::var("CREATE_CHANNEL")&&
          request.getProperty("channelId",{}).isVoid()&&
          request.getProperty("deviceEpoch",{}).isVoid(),"offline +Audio uses roster authority only");
    auto created=ack(request);
    created.getDynamicObject()->setProperty("createdId","24");
    check(gate.acceptAck(created),"create ACK accepted");
    next=saved;next.revision=6;
    gate.observe(next,14);check(gate.pending.has_value(),"creation requires actual accepted readback");
    auto added=input;added.id=24;added.stereo=true;added.out=saved.main;next.channels.push_back(added);
    gate.observe(next,15);check(!gate.pending&&gate.status=="Accepted","new stereo track reaches MAIN without PCM");
    // The same operator command uses live topology, never a logical edit
    // or an invented device epoch, when the admitted PCM roster is current.
    auto live=saved;live.admitted=true;live.logicalOnly=false;live.logicalToken.clear();
    live.epoch=77;
    check(!gate.beginTrack(live,16).isObject(),"live create requires independently verified roster");
    live.liveRosterVerified=true;
    request=gate.beginTrack(live,16);
    check(request.getProperty("action",{})==juce::var("routingNativeTrackCreate")&&
          request.getProperty("deviceEpoch",{})==juce::var("77")&&
          request.getProperty("graphRevision",{})==juce::var("5")&&
          request.getProperty("rosterRevision",{})==juce::var("3")&&
          request.getProperty("workspaceToken",{}).isVoid(),"live +Audio uses existing topology owner");
    auto result=juce::var(new juce::DynamicObject());
    auto* reply=result.getDynamicObject();
    reply->setProperty("requestId","other");
    reply->setProperty("ok",true);
    reply->setProperty("graphRevision","6");
    reply->setProperty("createdId","13");
    check(!gate.acceptAck(result)&&!gate.pending->ack,"ignore other in-flight commands");
    reply->setProperty("requestId",request.getProperty("requestId",{}));
    check(gate.acceptAck(result)&&!gate.pending,"do not accept an existing ID as a created track");
    request=gate.beginTrack(live,18);
    reply->setProperty("requestId",request.getProperty("requestId",{}));
    reply->setProperty("createdId","24");
    next=live;next.revision=6;next.roster=4;next.channels.push_back(added);
    gate.observe(next,19);check(gate.pending&&!gate.pending->ack,"readback may precede the ACK but cannot settle alone");
    check(gate.acceptAck(result)&&gate.pending->ack,"matching live ACK arms readback");
    next.roster=3;
    gate.observe(next,20);check(gate.pending.has_value(),"live roster must advance");
    next.roster=4;next.channels.back().out=0;
    gate.observe(next,21);check(gate.pending.has_value(),"created track must route to MAIN");
    next.channels.back().out=next.main;
    gate.observe(next,22);check(!gate.pending&&gate.status=="Accepted","live creation confirmed by accepted stereo MAIN route");
    request=gate.beginTrack(live,23);
    next.epoch=78;
    gate.observe(next,24);check(!gate.pending&&gate.status!="Accepted","device change drops pending request");

    FxEditorIntent editor;
    check(!editor.begin(absent,13,0,"logical-13-0",15).isObject(),"no FX editor without workspace authority");
    check(!editor.begin(saved,13,0,"stale",15).isObject(),"stale offline slot cannot open");
    auto edit=editor.begin(saved,13,0,"logical-13-0",15);
    check(edit.getProperty("action",{})==juce::var("logicalVendorFxEditor")&&
          edit.getProperty("workspaceToken",{})==juce::var(saved.logicalToken)&&
          edit.getProperty("graphRevision",{})==juce::var("5")&&
          edit.getProperty("deviceEpoch",{})==juce::var("0"),"offline editor uses canonical logical FX envelope");
    next=saved;next.revision=6;
    next.channels[0].effects[0].instance="rekeyed";
    editor.observe(next,16);
    check(editor.hasPending(),"ordinary document revision rekeys logical token without replacing plugin");
    next.channels[0].effects[0].catalog="different";
    editor.observe(next,17);check(!editor.hasPending(),"replacement invalidates pending editor display");
    auto liveEdit=editor.begin(live,13,0,"logical-13-0",18);
    check(liveEdit.getProperty("action",{})==juce::var("routingFxEditor")&&
          liveEdit.getProperty("revision",{})==juce::var("5")&&
          liveEdit.getProperty("workspaceToken",{}).isVoid(),"live editor keeps the existing PCM envelope");
    saved.ops.add("SET_PROCESSING_FORMAT");saved.channels[0].out=saved.main;
    check(!gate.begin(saved,15,"SET_PROCESSING_FORMAT","STEREO",25).isObject(),"no M/ST operation on MAIN");
    check(!gate.begin(saved,13,"SET_PROCESSING_FORMAT","MONO",25).isObject(),"no unchanged format command");
    request=gate.begin(saved,13,"SET_PROCESSING_FORMAT","STEREO",25);
    check(request.getProperty("payload",{}).getProperty("format",{})==juce::var("STEREO")&&
          request.getProperty("workspaceToken",{})==juce::var(saved.logicalToken)&&
          request.getProperty("deviceEpoch",{}).isVoid(),"offline M/ST edits format only, no PCM");
    check(gate.acceptAck(ack(request))&&gate.pending.has_value(),"offline ACK alone never changes the face");
    next=saved;next.revision=6;next.channels[0].stereo=true;
    next.channels[0].out=0;gate.observe(next,26);check(gate.pending.has_value(),"do not settle M/ST against a different route");
    next.channels[0].out=saved.main;gate.observe(next,27);
    check(!gate.pending&&gate.status=="Accepted","offline accepts exact document format and unchanged route");

    live.ops.add("SET_PROCESSING_FORMAT");live.channels[0].out=live.main;
    request=gate.begin(live,13,"SET_PROCESSING_FORMAT","STEREO",28);
    const auto patch=request.getProperty("payload",{});
    check(request.getProperty("operation",{})==juce::var("SET_PROCESSING_FORMAT")&&
          request.getProperty("deviceEpoch",{})==juce::var("77")&&
          request.getProperty("baseGraphRevision",{})==juce::var("5")&&
          patch.getProperty("format",{})==juce::var("STEREO")&&patch.getDynamicObject()->getProperties().size()==1,
          "live format changes no source, pins, or route payload");
    reply->setProperty("requestId",request.getProperty("requestId",{}));
    reply->setProperty("status","ACCEPTED");reply->setProperty("deviceEpoch","77");
    reply->setProperty("graphRevision","5");reply->setProperty("rosterRevision","3");
    check(gate.acceptAck(result)&&!gate.pending&&gate.status!="Accepted","stale graph ACK cannot assert a new processing format");
    request=gate.begin(live,13,"SET_PROCESSING_FORMAT","STEREO",29);
    reply->setProperty("requestId",request.getProperty("requestId",{}));
    reply->setProperty("graphRevision","6");reply->setProperty("rosterRevision","4");
    check(gate.acceptAck(result)&&gate.pending&&gate.pending->ack,"live format ACK arms accepted readback");
    next=live;next.revision=6;next.roster=4;
    gate.observe(next,30);check(gate.pending.has_value(),"old M face stays until ST installed");
    next.channels[0].stereo=true;gate.observe(next,31);
    check(!gate.pending&&gate.status=="Accepted","format is confirmed by matching live graph");
    GlobalFxIntent allFx;
    live.globalFxBypassed=false;
    check(!allFx.begin(saved,32).isObject(),"global FX is not a logical edit");
    auto ab=allFx.begin(live,32);
    check(ab.getProperty("action",{})==juce::var("routingGlobalFxBypass")&&
          ab.getProperty("deviceEpoch",{})==juce::var("77")&&
          ab.getProperty("revision",{})==juce::var("5")&&ab.getProperty("value",{})==juce::var(true)&&
          ab.getProperty("channelId",{}).isVoid(),"A/B command uses the exact admitted graph, no individual FX target");
    check(!allFx.begin(live,33).isObject(),"duplicate pending A/B is coalesced at the control");
    reply->setProperty("requestId","another");
    reply->setProperty("ok",true);reply->setProperty("bypassed",true);
    check(!allFx.acceptAck(result),"ignore a different A/B request");
    reply->setProperty("requestId",ab.getProperty("requestId",{}));
    check(allFx.acceptAck(result)&&allFx.pending&&allFx.pending->acked,"correlated A/B ACK arms accepted readback");
    allFx.observe(live,34);check(allFx.pending.has_value(),"A/B ACK does not invent installed gate");
    auto observed=live;observed.globalFxBypassed=true;
    allFx.observe(observed,35);check(!allFx.pending,"live A/B settles after matching graph readback");
    ab=allFx.begin(observed,36);
    check(ab.getProperty("value",{})==juce::var(false),"restore reads actual gate; no slot settings changed");
    observed.epoch++;
    allFx.observe(observed,37);check(!allFx.pending,"A/B is invalidated on hardware epoch change");
    std::cout<<"Native offline FX document intent/readback pass\n";
}
