// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
namespace {
void put(juce::var& x,const char* key,const juce::var& value){x.getDynamicObject()->setProperty(key,value);}
juce::var obj(){return juce::var(new juce::DynamicObject());}
}
int main(){
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["CREATE_CHANNEL","CREATE_GROUP","DELETE_CHANNEL","REMOVE_BUS","SET_INPUT_GAIN","SET_INPUT_POLARITY","SET_PROCESSING_FORMAT","SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false,"inputGainDb":0,"polarityInverted":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    auto inv=juce::JSON::parse(R"({"driverReadbackStale":false,"active":{"backend":"Windows Audio","captureDevice":"Mic","playbackDevice":"Speakers","deviceGeneration":7,"open":true,"authorized":true,"driverReadbackStale":false,"outputMuted":false,"rate":48000,"buffer":480},"types":[{"name":"Windows Audio","separate":true,"inputs":["Mic"],"outputs":["Speakers","USB"]}]})");
    auto physicalDevice=snap.getProperty("device",{});
    put(physicalDevice,"inputEndpoints",juce::JSON::parse(R"([{"port":0,"label":"MIC","active":true},{"port":2,"label":"LINE","active":true}])"));
    put(physicalDevice,"enabledInputs",juce::JSON::parse("[0,2]"));
    put(physicalDevice,"backend","ASIO");put(physicalDevice,"playbackDevice","Test interface");
    put(physicalDevice,"outputEndpoints",juce::JSON::parse(R"([{"port":0,"label":"Out 1","active":true},{"port":1,"label":"Out 2","active":true},{"port":2,"label":"Out 3","active":true},{"port":3,"label":"Out 4","active":true},{"port":4,"label":"Out 5","active":true},{"port":5,"label":"Out 6","active":true},{"port":6,"label":"Out 7","active":true},{"port":7,"label":"Out 8","active":true}])"));
    put(physicalDevice,"enabledOutputs",juce::JSON::parse("[0,1,2,3,4,5,6,7]"));
    put(snap,"physicalBusPatchSupported",true);put(snap,"physicalBusOutputObserved",true);
    put(snap,"physicalMainOutputs",juce::JSON::parse("[0,1]"));put(snap,"physicalMonitorOutputs",juce::JSON::parse("[2,3]"));
    put(snap,"externalOutputs",juce::JSON::parse(R"([{"channelId":"1","physicalLeft":6,"physicalRight":7}])"));
    put(snap,"logicalOutputRegistry",juce::JSON::parse(R"({"ports":[],"references":[]})"));
    auto firstStrip=snap.getProperty("graph",{}).getProperty("channels",{})[0];put(firstStrip,"source",juce::JSON::parse(R"({"label":"None","sourceFormat":"NONE"})"));
    NativeRemoteHelpHost* owner=nullptr;int rosterCalls=0,deviceCalls=0,physicalCalls=0,busCalls=0;juce::var pendingBus;
    NativeRemoteHelpHost host([&]{return snap;},[&](const juce::var& req){
        if(req.getProperty("action",{})==juce::var("routingPhysicalBusOutput")){
            ++busCalls;pendingBus=req;
            assert(req.getProperty("confirmed",{})==juce::var(true));
            assert(owner->ownsBusRequest(req.getProperty("requestId",{}).toString()));return;
        }
        if(req.getProperty("action",{})==juce::var("routingNativeSourcePatch")){
            ++physicalCalls;assert(req.getProperty("channelId",{})==juce::var("1"));
            const auto mode=req.getProperty("mode",{}).toString();
            auto source=obj();put(source,"sourceFormat",mode);
            if(mode=="MONO"){assert(req.getProperty("left",{})==juce::var(2));put(source,"label","LINE");put(source,"portId","in:2");}
            else{assert(mode=="NONE");put(source,"label","None");}
            auto row=snap.getProperty("graph",{}).getProperty("channels",{})[0];put(row,"source",source);
            auto ack=obj();put(ack,"requestId",req.getProperty("requestId",{}));put(ack,"channelId","1");put(ack,"ok",true);
            assert(owner->acceptAck(ack));return;
        }
        ++rosterCalls;assert(req.getProperty("action",{})==juce::var("routingNativeBusCreate"));
        auto ack=obj();put(ack,"requestId",req.getProperty("requestId",{}));put(ack,"ok",true);
        put(ack,"createdId","7");put(ack,"graphRevision","4");assert(owner->acceptAck(ack));
        auto graph=snap.getProperty("graph",{}),session=snap.getProperty("mixerSession",{});
        auto rows=graph.getProperty("channels",{});
        rows.getArray()->add(juce::JSON::parse(R"({"id":"7","name":"AUX","role":"GROUP","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]})"));
        put(graph,"revision","4");put(graph,"rosterRevision","5");put(session,"routeRevision","4");put(session,"rosterRevision","5");
    },{},{},{},{},{},[](std::uint64_t){return false;},[&]{return inv;},
    [](const juce::var& inventory,const juce::String& backend,const juce::String& capture,const juce::String& playback,double rate,int buffer,const juce::String& id){
        auto r=obj(),config=obj();put(r,"action","audioDeviceApply");put(r,"requestId",id);
        put(r,"expectedDeviceGeneration",inventory.getProperty("active",{}).getProperty("deviceGeneration",{}));
        put(config,"backend",backend);put(config,"captureDevice",capture);put(config,"playbackDevice",playback);
        put(config,"sampleRate",rate);put(config,"bufferSize",buffer);put(r,"config",config);return r;
    },[&](const juce::var& req){
        ++deviceCalls;auto config=req.getProperty("config",{});assert(config.getProperty("playbackDevice",{})==juce::var("USB"));
        auto active=inv.getProperty("active",{});put(active,"playbackDevice","USB");put(active,"deviceGeneration",8);
        auto ack=obj();put(ack,"requestId",req.getProperty("requestId",{}));put(ack,"ok",true);put(ack,"state","ACCEPTED_LIVE");
        put(ack,"active",active);put(ack,"mixerBound",true);put(ack,"outputMuted",false);assert(owner->acceptAck(ack));
    },{},[]{return false;});
    owner=&host;
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto client=NativeRemoteHelper::start(invite,"Admin tester");assert(client);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return client->deviceAvailable()&&client->rosterAvailable();}));
    client->selectRoster(true);client->selectDevice(true);
    assert(wait([&]{auto v=client->rosterView(),d=client->deviceView();return v&&v->live&&d&&d->live;}));
    RosterIntent q;q.kind=RosterKind::createAux;auto ticket=client->submitRoster(q);assert(ticket);
    HelperDetailAck ack;assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&ack.accepted);
    assert(wait([&]{auto v=client->rosterView();return v&&v->revision>=ack.minReadbackRevision&&v->data.getProperty("rows",{}).size()==2;}));
    auto d=client->deviceView();assert(d&&d->live);
    auto row=d->data.getProperty("choices",{})[0];auto id=[](const juce::var& x){return armix::native_mixer::decimalId(x.getProperty("token",{})).value();};
    ticket=client->submitDevice({id(row),id(row.getProperty("capture",{})[0]),id(row.getProperty("playback",{})[1])});assert(ticket);
    assert(wait([&]{return client->takeDeviceAck(ack);})&&ack.ticket==ticket&&ack.accepted);
    assert(wait([&]{auto v=client->deviceView();return v&&v->revision>=ack.minReadbackRevision&&v->data.getProperty("playback",{})==juce::var("USB");}));
    assert(rosterCalls==1&&deviceCalls==1);
    client->selectNativeSnapshot(true);
    assert(wait([&]{auto v=client->nativeSnapshot();return v&&v->live&&v->data.getProperty("remoteInputPatch",{})==juce::var(true);}));
    auto read=client->nativeSnapshot();auto p=armix::native_mixer::MixerProjection::read(read->data);
    assert(p&&armix::native_mixer::remoteInputPatchAdmitted(*p,read->data,1)&&!armix::native_mixer::physicalPatchAdmitted(*p,read->data));
    PhysicalInputIntent physical;physical.observed={p->workspace,p->epoch,p->revision,p->roster};physical.channel=1;physical.left=3;
    const auto bind=client->submitPhysicalInput(physical);assert(bind);
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==bind&&ack.accepted);
    assert(wait([&]{auto v=client->nativeSnapshot();return v&&armix::native_mixer::physicalChoiceMatches(v->data,1,false,{"LINE","MONO",2,-1});}));
    assert(wait([&]{physical.left=2;const auto t=client->submitPhysicalInput(physical);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&!ack.accepted); // inactive pin must not dispatch
    assert(wait([&]{physical.left=0;const auto t=client->submitPhysicalInput(physical);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&ack.accepted);
    assert(wait([&]{auto v=client->nativeSnapshot();return v&&armix::native_mixer::physicalChoiceMatches(v->data,1,false,{"None","NONE",-1,-1});}));
    assert(physicalCalls==2);
    std::cout<<"ARSONLINK_PHYSICAL_INPUT_TLS_SCOPED_READBACK_PASS\n";
    assert(wait([&]{auto v=client->nativeSnapshot();return v&&v->data.getProperty("remoteBusPatch",{}).getProperty("admitted",{})==juce::var(true);}));
    read=client->nativeSnapshot();p=armix::native_mixer::MixerProjection::read(read->data);
    assert(p&&armix::native_mixer::remoteBusPatchAdmitted(*p,read->data)&&!armix::native_mixer::physicalPatchAdmitted(*p,read->data));
    auto options=armix::native_mixer::busPairs(*p,read->data,false);assert(options.size()==1&&options[0].left==4);
    PhysicalBusOutputIntent bus;bus.observed={p->workspace,p->epoch,p->revision,p->roster};bus.left=2;bus.right=3;bus.previousLeft=0;bus.previousRight=1;
    assert(wait([&]{const auto t=client->submitPhysicalBusOutput(bus);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&!ack.accepted&&busCalls==0); // MON reserved
    assert(wait([&]{bus.left=4;bus.right=5;bus.previousLeft=2;bus.previousRight=3;auto t=client->submitPhysicalBusOutput(bus);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&!ack.accepted&&busCalls==0); // stale prior pair
    assert(wait([&]{bus.previousLeft=0;bus.previousRight=1;auto t=client->submitPhysicalBusOutput(bus);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return busCalls==1;}));assert(pendingBus.getProperty("left",{})==juce::var(4));
    assert(pendingBus.getProperty("leftName",{})==juce::var("Out 5"));
    auto busAck=obj();put(busAck,"requestId",pendingBus.getProperty("requestId",{}));put(busAck,"ok",true);
    assert(owner->acceptAck(busAck));
    for(int i=0;i<10;++i){host.pump();std::this_thread::sleep_for(3ms);}
    assert(!client->takeRosterAck(ack)); // ACK alone is not accepted without callback readback
    put(snap,"physicalMainOutputs",juce::JSON::parse("[4,5]"));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&ack.accepted);
    assert(wait([&]{auto v=client->nativeSnapshot();return v&&v->data.getProperty("physicalMainOutputs",{})[0]==juce::var(4);}));
    assert(wait([&]{bus.bus=1;bus.left=0;bus.right=1;bus.previousLeft=2;bus.previousRight=3;auto t=client->submitPhysicalBusOutput(bus);if(!t)return false;ticket=t;return true;}));
    assert(wait([&]{return busCalls==2;}));
    const auto pendingId=pendingBus.getProperty("requestId",{}).toString();assert(owner->ownsBusRequest(pendingId));
    auto local=obj();put(local,"action","routingPhysicalBusOutput");host.noteLocalIntent(local);
    assert(!owner->ownsBusRequest(pendingId));
    assert(wait([&]{return client->takeRosterAck(ack);})&&ack.ticket==ticket&&!ack.accepted);
    std::cout<<"ARSONLINK_PHYSICAL_BUS_TLS_SCOPED_READBACK_PASS\n";
    client->stop();host.stop();
    assert(wait([&]{return host.done()&&client->done();}));
    std::cout<<"ARSONLINK_R4_ADMIN_DEVICE_TLS_RECEIPTS_PASS\n";
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);
    std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"HP test"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame request,answer;assert(LanFrame::make(q,request));assert(c.exchange(request,answer));return std::string(answer.view());};
        assert(ask("CAPS")=="CAPS\t0\t0");
        auto state=juce::JSON::parse(juce::String(ask("STATE\t0")));
        assert(state.getProperty("schema",{})==juce::var("arsonlink.state.v2"));
        auto channels=state.getProperty("channels",{});assert(channels.size()==2&&state.getProperty("edges",{}).size()==0);
        auto row=channels[0];assert(row.getProperty("id",{})==juce::var("1"));
        assert(row.getProperty("SET_FADERAllowed",{})==juce::var(true));
        assert(row.getProperty("SET_SOLOAllowed",{})==juce::var(false));
        assert(ask("IOSTATE")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("ROSTER\t0")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("EDIT\tinvalid")=="ERROR\tPHONE_ROLE_REJECTED");
        phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();
    assert(rosterCalls==1&&deviceCalls==1);
    std::cout<<"ARSONLINK_PHONE_ROLE_NATIVE_AUTHORIZATION_PASS\n";
}
