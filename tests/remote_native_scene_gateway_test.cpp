// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteSceneGateway.h"
#include <cassert>
#include <iostream>
using namespace armix::remote;
using A=SceneAction;using R=SceneResult;
int main(){
    NativeRemoteSceneGateway gateway;SceneHostState host{0,2,3,4,false,true,false,false};
    juce::var dispatched;unsigned calls=0;
    gateway.bind([&]{return std::optional(host);},[&](const juce::var& request){dispatched=request;++calls;});
    auto v=gateway.state(0);assert(v&&v->allows(A::browse)&&!v->allows(A::save));
    auto q=SceneRequest{1,0,v->context,0,A::browse};
    assert(decodeSceneRequest(encodeSceneRequest(q))->action==A::browse);
    assert(!decodeSceneRequest("SCSET\t9\t0\t1\tRECALL\tC:/private.smix"));
    assert(!decodeSceneRequest("SCSET\t9\t0\t1\tSAVE\t12"));
    assert(!decodeSceneRequest("SCSET\t9\t0\t1\tDELETE\t12"));
    assert(gateway.begin(q,3,0,100)==R::pending&&calls==1);
    assert(dispatched.getProperty("action",{})==juce::var("routingDryShowList")&&!dispatched.hasProperty("value"));
    auto receipt=sceneObject();scenePut(receipt,"requestId","wrong");scenePut(receipt,"ok",true);
    assert(!gateway.accept("arMixNativeShowListAck",receipt).matched);
    scenePut(receipt,"requestId",dispatched.getProperty("requestId",{}));
    scenePut(receipt,"items",juce::JSON::parse(R"([{"id":"11111111-1111-4111-8111-111111111111","name":"C:/secret/mixer","needsRecovery":false},{"id":"22222222-2222-4222-8222-222222222222","name":"Damaged show","needsRecovery":true}])"));
    assert(!gateway.accept("arMixNativeShowSaveAck",receipt).matched);
    assert(gateway.accept("arMixNativeShowListAck",receipt).matched&&gateway.result(1)==R::accepted);
    v=gateway.state(0);assert(v&&v->verifiedList&&v->rows.size()==2&&v->rows[0].name=="Saved Show");
    const auto token=v->rows[0].token,damaged=v->rows[1].token;
    const auto wire=juce::JSON::toString(encodeSceneView(*v),true);
    assert(!wire.contains("secret")&&!wire.contains("11111111-1111-4111-8111-111111111111"));
    assert(decodeSceneView(juce::JSON::parse(wire))->rows[0].token==token);
    assert(!v->allows(A::recall,token)); // native safety: outputs still armed
    assert(gateway.begin({2,0,v->context,token,A::recall},3,0,200)==R::rejected&&calls==1);
    host.outputsDisarmed=host.canSave=host.canRecall=true;host.output++;
    v=gateway.state(0);assert(v->allows(A::save)&&v->allows(A::recall,token)&&!v->allows(A::recall,damaged));
    assert(gateway.begin({3,0,v->context,0,A::save},3,0,300)==R::pending&&calls==2);
    assert(dispatched.getProperty("action",{})==juce::var("routingDryShowSave")&&!dispatched.hasProperty("value"));
    receipt=sceneObject();scenePut(receipt,"requestId",dispatched.getProperty("requestId",{}));scenePut(receipt,"ok",true);
    scenePut(receipt,"showId","33333333-3333-4333-8333-333333333333");
    scenePut(receipt,"snapshotId","44444444-4444-4444-8444-444444444444");
    assert(gateway.accept("arMixNativeShowSaveAck",receipt).matched&&gateway.result(3)==R::accepted);
    v=gateway.state(0);assert(!v->verifiedList&&!v->allows(A::recall,token)&&v->rows.empty());
    assert(gateway.begin({4,0,v->context,0,A::browse},3,0,400)==R::pending);
    receipt=sceneObject();scenePut(receipt,"requestId",dispatched.getProperty("requestId",{}));scenePut(receipt,"ok",true);
    scenePut(receipt,"items",juce::JSON::parse(R"([{"id":"11111111-1111-4111-8111-111111111111","name":"Stage","needsRecovery":false}])"));
    assert(gateway.accept("arMixNativeShowListAck",receipt).matched);
    v=gateway.state(0);const auto fresh=v->rows[0].token;assert(fresh!=token);
    assert(gateway.begin({5,0,v->context,token,A::recall},3,0,450)==R::rejected);
    assert(gateway.begin({6,0,v->context,fresh,A::recall},3,0,500)==R::pending);
    assert(dispatched.getProperty("value",{})==juce::var("11111111-1111-4111-8111-111111111111"));
    receipt=sceneObject();scenePut(receipt,"requestId",dispatched.getProperty("requestId",{}));scenePut(receipt,"ok",true);
    scenePut(receipt,"showId","11111111-1111-4111-8111-111111111111");
    auto r=gateway.accept("arMixNativeShowRecallAck",receipt);
    assert(r.matched&&r.recallAccepted&&gateway.result(6)==R::accepted);
    ++host.workspace;++host.graph;gateway.adoptRecallWorkspace(1);
    v=gateway.state(1);assert(v&&v->workspace==1&&!v->verifiedList);
    assert(gateway.begin({7,0,v->context,0,A::save},3,1,600)==R::rejected);
    assert(gateway.begin({8,1,v->context,0,A::browse},3,1,700)==R::pending);
    gateway.service(1,30700);assert(gateway.result(8)==R::outcomeUnknown);
    v=gateway.state(1);assert(!v->verifiedList&&!v->busy);
    std::cout<<"ARSONLINK_SCENE_TYPED_CATALOGUE_RECEIPTS_PASS\n";
}
