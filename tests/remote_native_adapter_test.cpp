// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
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
 auto snapshot=juce::JSON::parse(R"json({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4"},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[]}})json");
 auto installed=juce::JSON::parse(R"json({"graphRevision":"3","rosterRevision":"4","supportedOps":["NATIVE_SET_CHANNEL_MIX","NATIVE_SET_CHANNEL_MUTE_SOLO"],"channels":[{"id":"1","role":"INPUT","gain":0.31622776601683794,"faderGain":0.31622776601683794,"fader":0.31622776601683794,"pan":0,"mute":false,"solo":false}]})json");
 NativeRemoteHelpHost* host=nullptr; int calls=0;
 NativeRemoteHelpHost owner([&]{return snapshot;},[&](const juce::var& q){
    ++calls;auto translated=armix::console::translateApprovedNativeControl(q,snapshot,installed);
    if(!translated.ok())std::cerr<<translated.error.toStdString()<<'\n';
    require(translated.ok(),"native control translator");
    require(translated.translated.getProperty("operation",{}).toString()=="NATIVE_SET_CHANNEL_MIX","native command surface");
    auto c=(*snapshot.getProperty("graph",{}).getProperty("channels",{}).getArray())[0].getProperty("controls",{});
    c.getDynamicObject()->setProperty("faderDb",q.getProperty("payload",{}).getProperty("valueDb",{}));
    juce::var ack(new juce::DynamicObject());ack.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));ack.getDynamicObject()->setProperty("status","ACCEPTED");
    require(host->acceptAck(ack),"canonical receipt routed to correct helper");
 });host=&owner;
 require(owner.begin("127.0.0.1"),"host starts");LanInvite invite;
 require(waitFor([&]{return owner.invite(invite);}),"invite");
 std::atomic<bool> complete=false;
 std::thread helper([&]{
    LanClient client;require(client.connectPinned(invite,"Helper"),"TLS");
    require(client.awaitApproval(),"consent");
    LanFrame q,a;require(LanFrame::make("STATE\t0",q)&&client.exchange(q,a),"real state");
    auto state=juce::JSON::parse(juce::String::fromUTF8(a.bytes.data(),int(a.size)));
    require(state.getProperty("status",{}).toString()=="READY","accepted view");
    auto rows=state.getProperty("channels",{});require(rows.isArray()&&rows.size()==1,"limited scope excludes main");
    auto fence=(*rows.getArray())[0].getProperty("SET_FADERFence",{}).toString().toStdString();
    auto set="SET\t1\t0\t2\t3\t4\t"+fence+"\tSET_FADER\t1\t0\t-8.5";
    require(LanFrame::make(set,q)&&client.exchange(q,a)&&a.view()=="ACK\t1\tACCEPTED","terminal native receipt and later actual readback");
    require(client.exchange(q,a)&&a.view()=="ACK\t1\tREJECTED_REPLAY","replay");
    complete.store(true);
 });
 require(waitFor([&]{return owner.phase()==LanPhase::awaitingConsent;}),"owner asked");
 require(owner.approve(),"one explicit owner grant");
 require(waitFor([&]{owner.pump();return complete.load();}),"control roundtrip");
 helper.join();require(calls==1,"exactly one canonical dispatch");
 owner.stop();
 std::cout<<"ARSONLINK_NATIVE_TRANSLATOR_ACK_READBACK_PASS\n";
}
