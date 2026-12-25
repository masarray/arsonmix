// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
int main(){
    // No audio/device or media. Actual private TLS, consent and typed host
    // adapter, with a silent accepted design fixture.
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    NativeRemoteHelpHost host([&]{return snap;},[](const juce::var&){assert(false);});
    DlmsView design{0,2,0,false,{},true};
    unsigned writes=0;bool falseSuccess=false;
    host.setDlmsControl([&]{return std::optional(design);},[&](const DlmsRequest& q){
        ++writes;if(falseSuccess)return true;
        if(q.field==DlmsField::prepare){
            design.preparable=false;design.editable=true;++design.revision;
            for(std::size_t i=0;i<8;++i)design.rows.push_back({i+1,int(i/2),int(i%2),0.,0.,-1.,true});
            return true;
        }
        auto& row=design.rows.at(q.token-1);
        switch(q.field){case DlmsField::gain:row.gainDb=q.value;break;
            case DlmsField::delay:row.delayMs=q.value;break;
            case DlmsField::ceiling:row.ceilingDbfs=q.value;break;case DlmsField::prepare:return false;}
        ++design.revision;return true;
    });
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){const auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto helper=NativeRemoteHelper::start(invite,"DLMS support");assert(helper);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return helper->phase()==HelperPhase::active;}));
    helper->selectDlms(true);
    assert(wait([&]{const auto v=helper->dlmsView();return helper->dlmsAvailable()&&v&&v->preparable&&v->rows.empty()&&!v->editable;}));
    assert(writes==0&&!helper->submitDlms(DlmsField::gain,1,0.));
    DlmsAck ack;const auto prepare=helper->submitDlmsPrepare();assert(prepare);
    assert(wait([&]{return helper->takeDlmsAck(ack);})&&ack.ticket==prepare&&ack.accepted&&ack.revision==1);
    assert(helper->dlmsView()->rows.size()==8&&!helper->dlmsView()->preparable&&writes==1&&!helper->submitDlmsPrepare());
    const auto ticket=helper->submitDlms(DlmsField::delay,2,8.4);assert(ticket);
    assert(wait([&]{return helper->takeDlmsAck(ack);})&&ack.ticket==ticket&&ack.accepted&&ack.revision==2);
    assert(helper->dlmsView()->revision==2&&helper->dlmsView()->rows[1].delayMs==8.4&&writes==2);
    assert(!helper->submitDlms(DlmsField::ceiling,2,1.0));
    falseSuccess=true;const auto failed=helper->submitDlms(DlmsField::gain,1,-12.);
    assert(failed&&wait([&]{return helper->takeDlmsAck(ack);})&&ack.ticket==failed&&!ack.accepted&&writes==3);
    assert(design.rows[0].gainDb==0.&&design.rows[0].limiterEnabled&&design.rows[1].limiterEnabled);
    helper->selectDlms(false);assert(!helper->dlmsView()&&!helper->submitDlms(DlmsField::gain,1,0.));
    helper->stop();host.stop();assert(wait([&]{return host.done()&&helper->done();}));
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    const auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);
    std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"Phone tester"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame request,answer;assert(LanFrame::make(q,request));assert(c.exchange(request,answer));return std::string(answer.view());};
        assert(ask("DLMS_GET")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("DLMS_SET\t2\t0\t2\t2\t0\t3\t0")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("DLMS_SET\t1\t0\t2\t1\t1\t0\t-6")=="ERROR\tPHONE_ROLE_REJECTED");
        phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();assert(writes==3);
    std::cout<<"ARSONLINK_DLMS_LAN_ACCEPTED_SETTINGS_AND_PHONE_ROLE_PASS\n";
}
