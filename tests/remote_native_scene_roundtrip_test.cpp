// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <cassert>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
using A=SceneAction;using R=SceneResult;
int main(){
    // State/IO receipt fixture; no physical audio, paths, media or external FX.
    auto snap=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"0","readOnly":false,"entries":[]},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    NativeRemoteHelpHost host([&]{return snap;},[](const juce::var&){assert(false);});
    SceneHostState state{0,2,3,4,true,true,true,true};
    juce::var request;unsigned calls=0;
    host.setSceneTransport([&]{return std::optional(state);},[&](const juce::var& q){request=q;++calls;});
    using namespace std::chrono_literals;
    auto wait=[&](auto fn){const auto end=std::chrono::steady_clock::now()+8s;while(std::chrono::steady_clock::now()<end){
        host.pump();if(fn())return true;std::this_thread::sleep_for(3ms);
    }return false;};
    assert(host.beginShortSupport("127.0.0.1"));LanInvite invite;assert(wait([&]{return host.invite(invite);}));
    auto helper=NativeRemoteHelper::start(invite,"Scene supporter");assert(helper);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return helper->phase()==HelperPhase::active;}));
    helper->selectScenes(true);
    assert(wait([&]{auto v=helper->sceneView();return helper->sceneViewAvailable()&&v&&v->allows(A::browse);}));
    SceneAck ack;
    auto makeAck=[&]{auto a=sceneObject();scenePut(a,"requestId",request.getProperty("requestId",{}));scenePut(a,"ok",true);return a;};
    auto browseReceipt=[&]{
        auto r=makeAck();scenePut(r,"items",juce::JSON::parse(R"([{"id":"11111111-1111-4111-8111-111111111111","name":"Karaoke scene","needsRecovery":false}])"));
        assert(host.acceptSceneReceipt("arMixNativeShowListAck",r));
    };
    auto ticket=helper->submitSceneAction(A::browse);assert(ticket);
    assert(wait([&]{return calls==1;})&&request.getProperty("action",{})==juce::var("routingDryShowList"));
    assert(!helper->takeSceneAck(ack)); // actual owner receipt is required
    browseReceipt();
    assert(wait([&]{return helper->takeSceneAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    auto v=helper->sceneView();assert(v&&v->verifiedList&&v->rows.size()==1);
    const auto first=v->rows[0].token;
    ticket=helper->submitSceneAction(A::save);assert(ticket);
    assert(wait([&]{return calls==2;})&&request.getProperty("action",{})==juce::var("routingDryShowSave")&&!request.hasProperty("value"));
    auto saved=makeAck();scenePut(saved,"showId","22222222-2222-4222-8222-222222222222");
    scenePut(saved,"snapshotId","33333333-3333-4333-8333-333333333333");
    assert(host.acceptSceneReceipt("arMixNativeShowSaveAck",saved));
    assert(wait([&]{return helper->takeSceneAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    assert(!helper->sceneView()->verifiedList&&helper->submitSceneAction(A::recall,first)==0);
    ticket=helper->submitSceneAction(A::browse);assert(ticket);assert(wait([&]{return calls==3;}));browseReceipt();
    assert(wait([&]{return helper->takeSceneAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    const auto token=helper->sceneView()->rows[0].token;assert(token!=first);
    ticket=helper->submitSceneAction(A::recall,token);assert(ticket);
    assert(wait([&]{return calls==4;})&&request.getProperty("action",{})==juce::var("routingDryShowRecall")&&
           request.getProperty("value",{})==juce::var("11111111-1111-4111-8111-111111111111"));
    // A queued edit to the old graph is rejected while Recall owns replacement,
    // with its own receipt and no disconnect or native dispatch.
    assert(wait([&]{const auto view=helper->readback();return view&&view->live;}));
    const auto stale=helper->submit(1,Operation::faderDb,-8.0);assert(stale);
    HelperAck scalarAck;assert(wait([&]{return helper->takeAck(scalarAck);})&&scalarAck.ticket==stale&&!scalarAck.accepted);
    // The canonical owner commits a new actual graph/workspace before publishing
    // its matching terminal Recall receipt.
    scenePut(snap,"workspaceGeneration","1");auto graph=snap.getProperty("graph",{}),session=snap.getProperty("mixerSession",{});
    scenePut(graph,"revision","4");scenePut(graph,"rosterRevision","5");scenePut(session,"routeRevision","4");scenePut(session,"rosterRevision","5");
    auto firstRow=graph.getProperty("channels",{})[0];scenePut(firstRow,"id","2");scenePut(firstRow,"name","Vocal");
    auto edge=graph.getProperty("edges",{})[0];scenePut(edge,"from","2");
    state.workspace=1;state.graph=4;
    auto recall=makeAck();scenePut(recall,"showId","11111111-1111-4111-8111-111111111111");
    assert(host.acceptSceneReceipt("arMixNativeShowRecallAck",recall));
    assert(wait([&]{return helper->takeSceneAck(ack);})&&ack.ticket==ticket&&ack.result==R::accepted);
    assert(helper->sceneView()->workspace==1&&!helper->sceneView()->verifiedList);
    assert(wait([&]{const auto view=helper->readback();return view&&view->live&&view->context.workspace==1&&
        std::any_of(view->rows.begin(),view->rows.end(),[](const auto& row){return row.channel==2&&row.known&&row.permitted[0];})&&
        !std::any_of(view->rows.begin(),view->rows.end(),[](const auto& row){return row.channel==1;});}));
    assert(helper->phase()==HelperPhase::active);
    helper->stop();host.stop();assert(wait([&]{return host.done()&&helper->done();}));
    assert(host.beginPhone("127.0.0.1"));LanInvite phone;assert(wait([&]{return host.invite(phone);}));
    auto parsed=LanInvite::parsePhoneLink(phone.phoneLink());assert(parsed);std::atomic<bool> phoneDone=false;
    std::thread phoneClient([&]{
        LanClient c;assert(c.connectPhone(*parsed,"Phone tester"));assert(c.awaitApproval());
        auto ask=[&](std::string_view q){LanFrame packet,answer;assert(LanFrame::make(q,packet));assert(c.exchange(packet,answer));return std::string(answer.view());};
        assert(ask("SCSTATE")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("SCSET\t1\t1\t1\tSAVE\t0")=="ERROR\tPHONE_ROLE_REJECTED");
        assert(ask("SCRESULT\t1")=="ERROR\tPHONE_ROLE_REJECTED");phoneDone.store(true);
    });
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    assert(wait([&]{return phoneDone.load();}));phoneClient.join();host.stop();assert(calls==4);
    std::cout<<"ARSONLINK_SCENE_TLS_OWNER_RECEIPTS_REBIND_PASS\n";
}
