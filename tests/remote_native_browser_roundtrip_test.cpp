// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
using R=BrowserTransportResult;
int main(){
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["CREATE_CHANNEL","CREATE_GROUP","DELETE_CHANNEL","REMOVE_BUS","SET_INPUT_GAIN","SET_INPUT_POLARITY","SET_PROCESSING_FORMAT","SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false,"inputGainDb":0,"polarityInverted":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    // A synthetic mailbox receipt adapter only. Never instantiate playback.
    armix::browser::MediaTransportReceipt broker;bool ready=true,busy=false;
    int starts=0,scalarCalls=0;
    NativeRemoteHelpHost host([&]{return snap;},[&](const juce::var&){++scalarCalls;});
    host.setBrowserTransport([&]{return broker.observe(ready,busy);},
        [&](auto context,auto revision)->std::optional<BrowserMediaObservation>{
            const auto v=broker.observe(ready,busy);
            if(!v.ready||v.busy||v.context!=context||v.revision!=revision)return {};
            ++starts;busy=true;broker.submitted();return broker.observe(ready,busy);
        });
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto client=NativeRemoteHelper::start(invite,"Browser receipt test");assert(client);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return client->phase()==HelperPhase::active;}));
    assert(!client->browserTransportAvailable()&&!client->submitBrowserToggle());
    client->selectBrowserTransport(true);
    assert(wait([&]{auto v=client->browserTransportView();return v&&v->ready&&!v->busy;}));
    auto ticket=client->submitBrowserToggle();assert(ticket&&!client->submitBrowserToggle());
    assert(wait([&]{return starts==1;}));BrowserTransportAck ack;
    assert(!client->takeBrowserTransportAck(ack)); // broker not yet settled
    busy=false;broker.complete(R::playing);
    assert(wait([&]{return client->takeBrowserTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::playing);
    assert(wait([&]{auto v=client->browserTransportView();return v&&v->result==R::playing&&!v->busy;}));
    ticket=0;assert(wait([&]{ticket=client->submitBrowserToggle();return ticket!=0;}));
    assert(wait([&]{return starts==2;}));
    broker.contextChanged();host.pump();busy=false;broker.complete(R::paused);
    assert(wait([&]{return client->takeBrowserTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::outcomeUnknown);
    assert(wait([&]{auto v=client->browserTransportView();return v&&v->result==R::idle&&!v->busy;}));
    ready=false;assert(wait([&]{auto v=client->browserTransportView();return v&&!v->ready;}));assert(!client->submitBrowserToggle());
    client->selectBrowserTransport(false);
    assert(wait([&]{return !client->browserTransportView();}));
    client->stop();host.stop();assert(wait([&]{return host.done()&&client->done();}));
    assert(starts==2&&scalarCalls==0);
    // Phone token cannot reach either observation or mutation gateway.
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);
    std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"HP test"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame req,answer;assert(LanFrame::make(q,req));assert(c.exchange(req,answer));return std::string(answer.view());};
        assert(ask("BSTATE")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("BSET\t1\t0\t1\t1")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("BRESULT\t1")=="ERROR\tPHONE_ROLE_REJECTED");phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();
    assert(starts==2&&scalarCalls==0);
    std::cout<<"ARSONLINK_BROWSER_TLS_RECEIPTS_AND_PHONE_SCOPE_PASS\n";
}
