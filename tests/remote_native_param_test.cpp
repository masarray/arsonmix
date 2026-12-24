// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include <thread>
#include <cassert>
#include <iostream>
using namespace armix::remote;
namespace {
struct NativeOwner final : armix::builtin_fx::NativeMidiScalarOwner {
    double raw=-20.;std::uint64_t request=0,generation=0;
    double queued=0.;const std::atomic<std::uint64_t>* fence=nullptr;
    NativeOwner():NativeMidiScalarOwner(1){}
    size_t midiCount()const noexcept override{return 1;}
    bool midiNativeReady()const noexcept override{return true;}
    bool midiNativeQuiescent()const noexcept override{return request==0;}
    std::optional<armix::builtin_fx::MidiScalarSpec> midiSpec(size_t i)const noexcept override{
        if(i)return {};return armix::builtin_fx::MidiScalarSpec{"threshold","Threshold",-60,0,false};
    }
    double midiRaw(size_t)const noexcept override{return raw;}
    bool midiSubmit(size_t,double v,std::uint64_t r,const std::atomic<std::uint64_t>* f,std::uint64_t gen)noexcept override{
        if(request)return false;request=r;queued=v;fence=f;generation=gen;return true;
    }
    void serviceMidiScalar()noexcept override{
        if(!request)return;const auto r=request;request=0;
        const bool applied=fence&&fence->load(std::memory_order_acquire)==generation;
        if(applied)raw=queued;
        settleMidiScalar(r,applied);
    }
};
}
int main(){
    auto snapshot=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[{"id":"fx-1","catalogId":"armix.builtin.channel-compressor.v1","name":"Compressor","bypassed":false}]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})");
    auto p=armix::native_mixer::MixerProjection::read(snapshot);
    assert(p);NativeOwner owner;
    auto read=[&](const ParamSelection&){
        const auto accepted=owner.midiRead(0);NativeRemoteParamGateway::Rows rows;
        if(accepted)rows.push_back({"threshold","Threshold",*accepted,!owner.midiPending()&&owner.midiNativeQuiescent()});
        return rows;
    };auto write=[&](const ParamSelection&,const juce::String& id,double n,const auto& fence,std::uint64_t gen){
        if(id!="threshold"||!owner.queueMidiScalar(0,n,fence,gen))return NativeRemoteParamGateway::Start{};
        auto r=owner.midiRead(0);return NativeRemoteParamGateway::Start{bool(r),r?r->pendingTicket:0};
    };NativeRemoteParamGateway g(read,write);
    const auto scope=[](ChannelId c){return c.value==1;};
    ParamIntent q;q.selection.channel=1;q.selection.instance.assign("fx-1");q.selection.catalog.assign("armix.builtin.channel-compressor.v1");
    q.parameter.assign("threshold");q.sequence=1;q.observed={0,2,3,4};q.normalized=.5;
    auto state=g.state(*p,q.selection,scope);assert(state);
    q.fence=*armix::native_mixer::decimalId(state->getProperty("fence",{}));
    const auto wire=encodeParam(q);assert(decodeParam(wire)&&!decodeParam("PSET\tOS_EXEC"));
    assert(g.begin(*p,q,scope,0)==NativeRemoteParamGateway::Result::pending);
    assert(owner.raw==-20.);g.service(p,scope,1);assert(g.busy());
    // Polling accepted state cannot revoke the current native packet.
    assert(g.state(*p,q.selection,scope));owner.serviceMidiScalar();g.service(p,scope,2);
    assert(g.result(1)==NativeRemoteParamGateway::Result::accepted&&std::abs(owner.raw+30.)<1e-6);
    state=g.state(*p,q.selection,scope);q.fence=*armix::native_mixer::decimalId(state->getProperty("fence",{}));
    q.sequence=2;q.normalized=.8;assert(g.begin(*p,q,scope,3)==NativeRemoteParamGateway::Result::pending);
    // Explicit Stop revokes the shared fence BEFORE the native callback sees
    // the packet. No stale post-disconnect parameter change.
    g.reset();owner.serviceMidiScalar();assert(std::abs(owner.raw+30.)<1e-6);
    using namespace std::chrono_literals;
    NativeRemoteHelpHost host([&]{return snapshot;},[](const juce::var&){},{},{},{},read,write);
    auto wait=[&](auto predicate){
        const auto until=std::chrono::steady_clock::now()+8s;
        while(std::chrono::steady_clock::now()<until){
            owner.serviceMidiScalar();host.pump();
            if(predicate())return true;std::this_thread::sleep_for(2ms);
        }return false;
    };
    assert(host.begin("127.0.0.1"));LanInvite invite;
    assert(wait([&]{return host.invite(invite);}));
    auto client=NativeRemoteHelper::start(invite,"Parameter tester");assert(client);
    assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
    client->selectParam(q.selection);
    assert(wait([&]{const auto v=client->paramView();return v&&v->live&&v->rows.size()==1;}));
    q.normalized=.25;
    const auto command=client->submitParam(q);assert(command);
    HelperDetailAck ack;
    assert(wait([&]{return client->takeParamAck(ack);})&&ack.ticket==command&&ack.accepted);
    assert(wait([&]{const auto v=client->paramView();return v&&v->live&&v->revision>=ack.minReadbackRevision&&std::abs(v->rows[0].normalized-.25f)<.001f;}));
    assert(std::abs(owner.raw+45.)<.001f);
    client->stop();host.stop();
    // External identity is a host-owned opaque catalogue token. The same
    // typed gateway requires exact live instance, then a real settled
    // mailbox receipt; no arbitrary vendor path or second processor.
    auto graph=snapshot.getProperty("graph",{}),row=graph.getProperty("channels",{})[0],fx=row.getProperty("inserts",{})[0];
    const juce::String localKey("C:/HOST_PRIVATE/test.vst3|7|0");
    fx.getDynamicObject()->setProperty("catalogId",localKey);
    p=armix::native_mixer::MixerProjection::read(snapshot);assert(p);
    NativeRemoteParamGateway ext(read,write);
    q.selection.catalog.assign(NativeRemotePluginCatalog::wireId(localKey).toStdString());
    assert(q.selection.catalog.view().starts_with("host-vst3:"));
    state=ext.state(*p,q.selection,scope);assert(state);
    assert(!juce::JSON::toString(*state,true).contains("HOST_PRIVATE"));
    q.sequence=3;q.normalized=.6;q.fence=*armix::native_mixer::decimalId(state->getProperty("fence",{}));
    assert(ext.begin(*p,q,scope,0)==NativeRemoteParamGateway::Result::pending);
    ext.service(p,scope,1);assert(ext.busy());
    owner.serviceMidiScalar();ext.service(p,scope,2);
    assert(ext.result(q.sequence)==NativeRemoteParamGateway::Result::accepted&&std::abs(owner.raw+24.)<.001);
    // Local editor ownership revokes a queued packet before application.
    state=ext.state(*p,q.selection,scope);q.fence=*armix::native_mixer::decimalId(state->getProperty("fence",{}));
    q.sequence=4;q.normalized=.8;
    assert(ext.begin(*p,q,scope,3)==NativeRemoteParamGateway::Result::pending);
    ext.localChanged(1);owner.serviceMidiScalar();ext.service(p,scope,4);
    assert(ext.result(q.sequence)==NativeRemoteParamGateway::Result::rejected&&std::abs(owner.raw+24.)<.001);
    std::cout<<"ARSONLINK_NATIVE_PARAMETER_MAILBOX_RECEIPT_REVOKE_PASS\n";
}
