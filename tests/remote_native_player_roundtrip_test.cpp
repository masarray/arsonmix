// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
using S=PlayerTransportState;using O=PlayerTransportOperation;using R=PlayerTransportResult;
int main(){
    // Silent state fixture; exactly the host authority/readback path, not an
    // audio generator or second PCM player.
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    NativeRemoteHelpHost host([&]{return snap;},[](const juce::var&){assert(false);});
    PlayerTransportSnapshot player;player.workspace=0;player.deviceEpoch=2;player.deckGeneration=8;
    player.activeSet=0;player.current=1;player.selected=1;player.playTarget=1;player.previousTarget=0;player.nextTarget=2;
    player.state=S::paused;player.capabilities=31;
    unsigned calls=0;O last=O::play;
    host.setPlayerTransport([&]{return std::optional(player);},[&](O operation){++calls;last=operation;return true;});
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto helper=NativeRemoteHelper::start(invite,"Player support");assert(helper);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return helper->phase()==HelperPhase::active;}));
    helper->selectPlayerTransport(true);
    assert(wait([&]{auto v=helper->playerTransportView();return helper->playerTransportAvailable()&&v&&v->allows(O::play);}));
    PlayerTransportAck ack;
    auto ticket=helper->submitPlayerTransport(O::play);assert(ticket);
    assert(wait([&]{return calls==1;})&&last==O::play);
    assert(!helper->takePlayerTransportAck(ack)); // no synthetic ACK from dispatch alone
    assert(helper->submitPlayerTransport(O::play)==0);
    player.state=S::playing;
    assert(wait([&]{return helper->takePlayerTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    assert(helper->playerTransportView()->state==S::playing);
    ticket=helper->submitPlayerTransport(O::next);assert(ticket);
    assert(wait([&]{return calls==2;})&&last==O::next);
    player.pending=2;player.preparingTransition=true;
    assert(!helper->takePlayerTransportAck(ack));
    player.pending=-1;player.preparingTransition=false;player.current=2;player.selected=2;++player.transitionCommit;
    assert(wait([&]{return helper->takePlayerTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    ticket=helper->submitPlayerTransport(O::previous);assert(ticket);
    assert(wait([&]{return calls==3;})&&last==O::previous);
    host.noteLocalPlayerIntent();
    assert(wait([&]{return helper->takePlayerTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::superseded);
    ticket=helper->submitPlayerTransport(O::stop);assert(ticket);
    assert(wait([&]{return calls==4;})&&last==O::stop);
    player.state=S::stopped;
    assert(wait([&]{return helper->takePlayerTransportAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    assert(helper->playerTransportView()->state==S::stopped);
    helper->stop();host.stop();assert(wait([&]{return host.done()&&helper->done();}));
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);
    std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"Phone tester"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame request,answer;assert(LanFrame::make(q,request));assert(c.exchange(request,answer));return std::string(answer.view());};
        assert(ask("PLYSTATE")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("PLYSET\t1\t0\t1\tPLAY")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("PLYRESULT\t1")=="ERROR\tPHONE_ROLE_REJECTED");
        phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();
    assert(calls==4);
    std::cout<<"ARSONLINK_PLAYER_LAN_HOST_RECEIPTS_AND_PHONE_ROLE_PASS\n";
}
