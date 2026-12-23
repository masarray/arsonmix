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
    NativeRemoteHelpHost* owner=nullptr;int rosterCalls=0,deviceCalls=0;
    NativeRemoteHelpHost host([&]{return snap;},[&](const juce::var& req){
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
