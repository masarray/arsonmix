// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteRosterGateway.h"
#include <iostream>
#include <cstdlib>
using namespace armix::remote;
namespace {
using namespace armix::native_mixer;
void require(bool b,const char* why){if(!b){std::cerr<<why<<'\n';std::abort();}}
juce::var obj(){return juce::var(new juce::DynamicObject());}
void put(juce::var& o,const char* key,const juce::var& value){o.getDynamicObject()->setProperty(key,value);}
struct Fixture {
    juce::var snapshot=juce::JSON::parse(R"json({
      "schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},
      "mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},
      "legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},
      "graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["CREATE_CHANNEL","CREATE_GROUP","DELETE_CHANNEL","REMOVE_BUS","SET_PROCESSING_FORMAT","SET_INPUT_GAIN","SET_INPUT_POLARITY"]},
      "channels":[
        {"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false,"inputGainDb":0,"polarityInverted":false},"inserts":[]},
        {"id":"2","name":"AUX 1","role":"GROUP","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]},
        {"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]},
        {"id":"6","name":"MON","role":"MONITOR","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}
      ],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})json");
    bool owned=false;NativeRemoteRosterGateway gateway{[this](std::uint64_t id){return owned&&(id==0||id==1);}};
    std::uint64_t seq=0,graph=3,roster=4;double now=1.;
    auto scope(){return [](ChannelId id){return id.value!=9;};}
    MixerProjection projection(){auto p=MixerProjection::read(snapshot);require(bool(p),"accepted native projection");return *p;}
    void advance(bool rosterChange){
        ++graph;if(rosterChange)++roster;
        auto g=snapshot.getProperty("graph",{}),m=snapshot.getProperty("mixerSession",{});
        put(g,"revision",decimalText(graph));put(m,"routeRevision",decimalText(graph));
        put(g,"rosterRevision",decimalText(roster));put(m,"rosterRevision",decimalText(roster));
    }
    juce::var rows(){return snapshot.getProperty("graph",{}).getProperty("channels",{});}
    juce::var mic(){return (*rows().getArray())[0];}
    RosterIntent intent(RosterKind kind,std::uint64_t channel=0){
        auto p=projection();auto state=gateway.state(p,snapshot,0,scope(),true);require(bool(state),"roster state");
        RosterIntent q;q.kind=kind;q.channel=channel;q.sequence=++seq;q.observed={p.workspace,p.epoch,p.revision,p.roster};
        q.fence=*decimalId(state->getProperty("fence",{}));return q;
    }
    NativeRemoteRosterGateway::Started start(const RosterIntent& q,bool create=true){
        return gateway.begin(projection(),snapshot,q,scope(),create,now);
    }
    juce::var ack(const juce::var& request,bool ok=true){auto a=obj();put(a,"requestId",request.getProperty("requestId",{}));put(a,"ok",ok);return a;}
    void service(){gateway.service(projection(),snapshot,++now);}
    void check(const RosterIntent& q,NativeRemoteRosterGateway::Result r){require(gateway.result(q.sequence)==r,"terminal result");}
};
}
int main(){
    using R=NativeRemoteRosterGateway::Result;
    Fixture f;
    auto p=f.projection();auto state=f.gateway.state(p,f.snapshot,0,f.scope(),true);
    require(state&&state->getProperty("rows",{}).size()==2,"main and monitor not mutable roster rows");
    auto q=f.intent(RosterKind::createAux);
    auto wire=encodeRosterEdit(q);require(decodeRosterEdit(wire).has_value(),"strict request roundtrip");
    require(!decodeRosterEdit(wire+"\t extra").has_value(),"reject additional fields");
    require(!f.start(q,false).request.isObject(),"must have explicit roster-create grant");
    q=f.intent(RosterKind::createAux);auto started=f.start(q);require(started.request.isObject(),"canonical create bus request");
    require(started.request.getProperty("action",{})==juce::var("routingNativeBusCreate")&&started.request.getProperty("purpose",{})==juce::var("AUX"),"actual action and purpose");
    auto a=f.ack(started.request);put(a,"createdId","7");put(a,"graphRevision","4");
    require(f.gateway.acceptAck(a),"consume exact create receipt");f.service();f.check(q,R::pending);
    auto newrow=juce::JSON::parse(R"({"id":"7","name":"Aux Bus 2","role":"GROUP","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]})");
    f.rows().getArray()->add(newrow);f.advance(true);f.service();f.check(q,R::accepted);require(f.gateway.created(q.sequence)==7,"only exact accepted created id");
    auto protectedMain=f.intent(RosterKind::deleteStrip,5);require(!f.start(protectedMain).request.isObject(),"MAIN protected");
    auto protectedMon=f.intent(RosterKind::deleteStrip,6);require(!f.start(protectedMon).request.isObject(),"MON protected");
    auto deletion=f.intent(RosterKind::deleteStrip,7);started=f.start(deletion);
    require(started.request.getProperty("action",{})==juce::var("routingNativeBusDelete"),"actual bus retirement action");
    a=f.ack(started.request);put(a,"channelId","7");put(a,"graphRevision","5");
    require(f.gateway.acceptAck(a),"delete receipt");f.service();f.check(deletion,R::pending);
    f.rows().getArray()->remove(4);f.advance(true);f.service();f.check(deletion,R::accepted);
    auto rename=f.intent(RosterKind::renameStrip,1);require(rename.name.assign("Vokal"),"valid name");started=f.start(rename);
    require(started.request.getProperty("action",{})==juce::var("arsonlinkNativeIdentitySet"),"appearance store dispatch");
    require(started.request.getProperty("appearanceRevision",{})==juce::var("0"),"captured appearance revision");
    a=f.ack(started.request);require(f.gateway.acceptAck(a),"rename receipt");f.service();f.check(rename,R::pending);
    auto appearance=f.snapshot.getProperty("channelAppearance",{});put(appearance,"revision","1");
    juce::Array<juce::var> styles;auto entry=obj();put(entry,"id","1");put(entry,"name","Vokal");put(entry,"color",started.request.getProperty("color",{}));put(entry,"icon",started.request.getProperty("icon",{}));styles.add(entry);put(appearance,"entries",styles);
    f.service();f.check(rename,R::accepted);
    auto gain=f.intent(RosterKind::setInputGain,1);gain.value=6.;started=f.start(gain);
    require(started.request.getProperty("operation",{})==juce::var("SET_INPUT_GAIN")&&started.request.getProperty("payload",{}).getProperty("valueDb",{})==juce::var(6.),"typed gain follows canonical gate");
    a=f.ack(started.request);put(a,"status","ACCEPTED");put(a,"deviceEpoch","2");put(a,"graphRevision",decimalText(f.graph));put(a,"rosterRevision",decimalText(f.roster));
    require(f.gateway.acceptAck(a),"scalar native receipt");f.service();f.check(gain,R::pending);
    auto ctl=f.mic().getProperty("controls",{});put(ctl,"inputGainDb",6.);f.service();f.check(gain,R::accepted);
    auto polarity=f.intent(RosterKind::setPolarity,1);polarity.enabled=true;f.owned=true;
    require(!f.start(polarity).request.isObject(),"local owner wins");f.owned=false;
    auto stale=f.intent(RosterKind::setStereo,1);stale.enabled=true;f.advance(false);require(!f.start(stale).request.isObject(),"exact graph stale rejected");
    auto invalid=f.intent(RosterKind::renameStrip,1);require(!invalid.name.assign(std::string("\xC0\x80",2)),"invalid UTF8");require(!invalid.name.assign("a\tb"),"no delimiters");
    std::cout<<"ARSONLINK_R4_TYPED_ROSTER_GATE_READBACK_PASS\n";
}
