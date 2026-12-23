// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include "../integration/ApprovedNativeControlIntent.h"
#include <atomic>
#include <chrono>
#include <thread>
#include <iostream>
#include <cstdlib>
using namespace armix::remote;
using namespace std::chrono_literals;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::abort();}}
template<class T> bool waitFor(T fn){auto end=std::chrono::steady_clock::now()+8s;
 while(std::chrono::steady_clock::now()<end){if(fn())return true;std::this_thread::sleep_for(2ms);}return false;}
}
int main(){
 auto snapshot=juce::JSON::parse(R"json({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"telemetry":{"channelMeterGraphRevision":"3","channelMeterRmsPeak":{"1":{"peakL":0.5},"5":{"peakL":0.25,"peakR":0.35}}},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[]}})json");
 auto installed=juce::JSON::parse(R"json({"graphRevision":"3","rosterRevision":"4","supportedOps":["NATIVE_SET_CHANNEL_MIX","NATIVE_SET_CHANNEL_MUTE_SOLO"],"channels":[{"id":"1","role":"INPUT","gain":0.31622776601683794,"faderGain":0.31622776601683794,"fader":0.31622776601683794,"pan":0,"mute":false,"solo":false}]})json");
 NativeRemoteHelpHost* host=nullptr; int calls=0;bool localFader=false;
 NativeRemoteHelpHost owner([&]{return snapshot;},[&](const juce::var& q){
    ++calls;
    if(q.getProperty("action",{}).toString()=="routingM4Control"){
        const auto param=q.getProperty("parameter",{}).toString();
        require(q.getProperty("channel",{})==juce::var(-1)&&(param=="masterGain"||param=="masterMute"),"canonical MAIN request");
        const auto value=q.getProperty("controlValue",{});
        auto control=(*snapshot.getProperty("graph",{}).getProperty("channels",{}).getArray())[1].getProperty("controls",{});
        control.getDynamicObject()->setProperty(param=="masterGain"?"faderDb":"mute",value);
        snapshot.getProperty("mixerSession",{}).getProperty("main",{}).getDynamicObject()->setProperty(param=="masterGain"?"db":"mute",value);
        juce::var ack(new juce::DynamicObject());auto& a=*ack.getDynamicObject();
        a.setProperty("requestId",q.getProperty("requestId",{}));a.setProperty("ok",true);
        a.setProperty("channel",-1);a.setProperty("parameter",param);
        a.setProperty("routingRevision","8");a.setProperty("deviceEpoch","2");
        require(host->acceptAck(ack),"exact MAIN ACK");return;
    }
    auto translated=armix::console::translateApprovedNativeControl(q,snapshot,installed);
    if(!translated.ok())std::cerr<<translated.error.toStdString()<<'\n';
    require(translated.ok(),"native control translator");
    const auto op=translated.translated.getProperty("operation",{}).toString();
    require(op=="NATIVE_SET_CHANNEL_MIX"||op=="NATIVE_SET_CHANNEL_MUTE_SOLO","native command surface");
    auto c=(*snapshot.getProperty("graph",{}).getProperty("channels",{}).getArray())[0].getProperty("controls",{});
    auto native=(*installed.getProperty("channels",{}).getArray())[0];
    const auto payload=translated.translated.getProperty("payload",{});
    if(op=="NATIVE_SET_CHANNEL_MIX"){
        native.getDynamicObject()->setProperty("fader",payload.getProperty("gain",{}));
        native.getDynamicObject()->setProperty("pan",payload.getProperty("pan",{}));
        c.getDynamicObject()->setProperty("pan",payload.getProperty("pan",{}));
        if(q.getProperty("operation",{}).toString()=="SET_FADER")
            c.getDynamicObject()->setProperty("faderDb",q.getProperty("payload",{}).getProperty("valueDb",{}));
    }else{
        for(const char* field:{"mute","solo"}){
            const auto v=payload.getProperty(field,{});native.getDynamicObject()->setProperty(field,v);
            c.getDynamicObject()->setProperty(field,v);
        }
    }
    juce::var ack(new juce::DynamicObject());ack.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));ack.getDynamicObject()->setProperty("status","ACCEPTED");
    require(host->acceptAck(ack),"canonical receipt routed to correct helper");
 },[&](const ControlTarget& key){return localFader&&key.channel.value==1&&key.operation==Operation::faderDb;});host=&owner;
 require(owner.begin("127.0.0.1"),"host starts");LanInvite invite;
 require(waitFor([&]{return owner.invite(invite);}),"invite");
 std::atomic<bool> complete=false;
 std::thread rawHelper([&]{
    LanClient client;require(client.connectPinned(invite,"Helper"),"TLS");
    require(client.awaitApproval(),"consent");
    LanFrame q,a;require(LanFrame::make("STATE\t0",q)&&client.exchange(q,a),"real state");
    auto state=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
    require(state.getProperty("status",{}).toString()=="READY","accepted view");
    auto rows=state.getProperty("channels",{});require(rows.isArray()&&rows.size()==2,"limited scope includes admitted MAIN");
    auto fence=(*rows.getArray())[0].getProperty("SET_FADERFence",{}).toString().toStdString();
    auto set="SET\t1\t0\t2\t3\t4\t"+fence+"\tSET_FADER\t1\t0\t-8.5";
    require(LanFrame::make(set,q)&&client.exchange(q,a)&&a.view()=="ACK\t1\tACCEPTED","terminal native receipt and later actual readback");
    require(client.exchange(q,a)&&a.view()=="ACK\t1\tREJECTED_REPLAY","replay");
    complete.store(true);
 });
 require(waitFor([&]{return owner.phase()==LanPhase::awaitingConsent;}),"owner asked");
 require(owner.approve(),"one explicit owner grant");
 require(waitFor([&]{owner.pump();return complete.load();}),"control roundtrip");
 rawHelper.join();require(calls==1,"exactly one canonical dispatch");
 owner.stop();
 require(waitFor([&]{return owner.done();}),"first session closed");
 // Second actual session runs the same typed native helper worker used by
 // the emerging GUI. Local ownership is evaluated at dispatch, not trusted
 // from a helper and not a global lock.
 require(owner.begin("127.0.0.1"),"second owner invitation");
 require(waitFor([&]{return owner.invite(invite);}),"second invite");
 auto helper=NativeRemoteHelper::start(invite,"Second helper");
 require(bool(helper),"native helper worker start");
 require(waitFor([&]{return owner.phase()==LanPhase::awaitingConsent;}),"owner consent phase");
 require(owner.approve(),"owner approve");
 require(waitFor([&]{owner.pump();auto v=helper->readback();return v&&v->live&&v->rows.size()==2;}),"actual helper readback");
 require(helper->readback()->rows[0].peakL&&std::abs(*helper->readback()->rows[0].peakL+6.0206f)<.01f&&helper->readback()->rows[1].peakR,"real revision-matched accepted meter telemetry");
 localFader=true;
 auto t1=helper->submit(1,Operation::faderDb,-4.);require(t1!=0,"stale client saw available");
 HelperAck ack{};
 require(waitFor([&]{owner.pump();return helper->takeAck(ack);})&&ack.ticket==t1&&!ack.accepted&&calls==1,"active local gesture rejects only matching target");
 auto t2=helper->submit(5,Operation::faderDb,-2.);
 require(t2!=0,"unrelated MAIN remains eligible");
 require(waitFor([&]{owner.pump();return helper->takeAck(ack);})&&ack.ticket==t2&&ack.accepted&&calls==2,"MAIN canonical builder ACK/readback");
 require(waitFor([&]{owner.pump();auto v=helper->readback();return v&&v->live&&v->rows[1].faderDb==-2.f;}),"helper actual MAIN readback");
 auto submitAndWait=[&](std::uint64_t id,Operation op,std::variant<double,bool> value,auto check){
    const auto ticket=helper->submit(id,op,value);require(ticket!=0,"supported helper control");
    require(waitFor([&]{owner.pump();return helper->takeAck(ack);})&&ack.ticket==ticket&&ack.accepted,"helper actual canonical receipt");
    require(waitFor([&]{owner.pump();auto v=helper->readback();return v&&v->live&&v->revision>=ack.minReadbackRevision&&check(*v);}),"later accepted control readback");
 };
 submitAndWait(1,Operation::pan,.4,[](const auto& v){return std::abs(v.rows[0].pan-.4f)<.001f;});
 submitAndWait(1,Operation::mute,true,[](const auto& v){return v.rows[0].mute;});
 submitAndWait(1,Operation::solo,true,[](const auto& v){return v.rows[0].solo;});
 submitAndWait(5,Operation::mute,true,[](const auto& v){return v.rows[1].mute;});
 require(calls==6,"one dispatcher call for each admitted scalar, local fader denied");
 localFader=false;
 snapshot.getProperty("telemetry",{}).getDynamicObject()->setProperty("channelMeterGraphRevision","2");
 require(waitFor([&]{owner.pump();auto v=helper->readback();return v&&v->live&&!v->rows[0].peakL&&!v->rows[1].peakR;}),"stale meter omitted, no synthetic level");
 helper->stop();owner.stop();
 require(waitFor([&]{return helper->done()&&owner.done();}),"both cancel without owner join");
 require(owner.begin("127.0.0.1"),"third invite");
 require(waitFor([&]{return owner.invite(invite);}),"third invite ready");
 auto cancelled=NativeRemoteHelper::start(invite,"Cancelled helper");require(bool(cancelled),"start cancellable helper");
 require(waitFor([&]{return cancelled->phase()==HelperPhase::awaitingApproval;}),"waiting consent");
 cancelled->stop();
 require(waitFor([&]{return cancelled->done()&&owner.done();}),"pre-consent helper cancellation terminates owner promptly");
 std::cout<<"ARSONLINK_HELPER_WORKER_LOCAL_PRIORITY_MAIN_PASS\n";
 std::cout<<"ARSONLINK_NATIVE_TRANSLATOR_ACK_READBACK_PASS\n";
}
