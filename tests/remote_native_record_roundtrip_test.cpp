// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
using S=RecordState;using O=RecordOperation;using R=RecordResult;
int main(){
    // Silent state fixture; exactly the host authority/readback path, not an
    // audio generator or second PCM player.
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    NativeRemoteHelpHost host([&]{return snap;},[](const juce::var&){assert(false);});
    RecordSnapshot record;record.state=S::ready;record.configured=true;record.capabilities=1;record.viewSequence=1;
    unsigned calls=0,cancels=0;O last=O::start;
    host.setRecordTransport([&]{return std::optional(record);},[&](O operation,const RecordSnapshot& before){
        assert(before.intent==record.intent);++calls;last=operation;++record.intent;
        record.requested=operation==O::start;if(operation==O::stop)record.stopped=true;return record.intent;
    },[&](std::uint64_t intent){if(intent==record.intent){++cancels;++record.intent;record.stopped=true;record.requested=false;}});
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto helper=NativeRemoteHelper::start(invite,"Player support");assert(helper);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve(true));
    assert(wait([&]{return helper->phase()==HelperPhase::active;}));
    helper->selectRecord(true);
    assert(wait([&]{auto v=helper->recordView();return helper->recordViewAvailable()&&v&&v->allows(O::start);}));
    RecordAck ack;auto ticket=helper->submitRecord(O::start);assert(ticket);
    assert(wait([&]{return calls==1;})&&last==O::start);
    assert(!helper->takeRecordAck(ack));
    record.state=S::starting;record.session=1;record.stopped=false;record.capabilities=2;
    assert(!helper->takeRecordAck(ack));record.state=S::recording;
    assert(wait([&]{return helper->takeRecordAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    ticket=helper->submitRecord(O::stop);assert(ticket);
    assert(wait([&]{return calls==2;})&&last==O::stop);
    record.state=S::stopping;assert(!helper->takeRecordAck(ack));record.state=S::ready;record.capabilities=1;
    assert(wait([&]{return helper->takeRecordAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    ticket=helper->submitRecord(O::start);assert(ticket);
    assert(wait([&]{return calls==3;})&&last==O::start);
    helper->stop();host.stop();assert(wait([&]{return host.done()&&helper->done();}));assert(cancels==1);
    // Earlier or limited consent must not silently expand to recording.
    assert(host.beginShortSupport("127.0.0.1"));LanInvite limited;assert(wait([&]{return host.invite(limited);}));
    auto legacy=NativeRemoteHelper::start(limited,"Limited consent");assert(legacy);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return legacy->phase()==HelperPhase::active;}));legacy->selectRecord(true);
    assert(legacy->submitRecord(O::start)==0);
    legacy->stop();host.stop();assert(wait([&]{return host.done()&&legacy->done();}));
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);
    std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"Phone tester"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame request,answer;assert(LanFrame::make(q,request));assert(c.exchange(request,answer));return std::string(answer.view());};
        assert(ask("RECSTATE")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("RECSET\t1\t0\t1\tSTART")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("RECRESULT\t1")=="ERROR\tPHONE_ROLE_REJECTED");
        phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve(true));
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();
    assert(calls==3);
    std::cout<<"ARSONLINK_RECORD_LAN_HOST_RECEIPTS_AND_PHONE_ROLE_PASS\n";
}
