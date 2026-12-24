// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelper.h"
// rpcndr.h defines small as char in Windows SDK consumers. Keep the
// bridge compilable even when that legacy macro is already in scope.
#ifndef small
#define small char
#define ARMIX_TEST_DEFINED_SMALL 1
#endif
#include "../src/remote/NativeRemoteSurfaceBridge.h"
#ifdef ARMIX_TEST_DEFINED_SMALL
#undef small
#undef ARMIX_TEST_DEFINED_SMALL
#endif
#include <cstdlib>
#include <iostream>
using namespace armix::remote;
namespace {
struct FakeHelper{
    HelperPhase current=HelperPhase::active;
    std::shared_ptr<HelperReadback> scalar=std::make_shared<HelperReadback>();
    std::vector<Operation> submitted;
    std::uint64_t next=0;
    std::uint64_t selectedDetail=0;
    bool selectedRoster=false;
    FakeHelper(){scalar->live=true;scalar->context={0,2,3,4};scalar->revision=10;}
    HelperPhase phase()const{return current;}
    std::shared_ptr<const HelperReadback> readback()const{return scalar;}
    std::uint64_t submit(std::uint64_t,Operation op,std::variant<double,bool>){submitted.push_back(op);return ++next;}
    void selectDetail(std::uint64_t id){selectedDetail=id;}
    std::shared_ptr<const HelperDetailReadback> detail()const{return {};}
    std::uint64_t submitDetail(DetailIntent){return 0;}
    bool rosterAvailable()const{return true;}
    void selectRoster(bool v){selectedRoster=v;}
    std::shared_ptr<const HelperAuxView> rosterView()const{return {};}
    std::uint64_t submitRoster(RosterIntent){return 0;}
    std::shared_ptr<const HelperParamView> paramView()const{return {};}
};
std::shared_ptr<HelperAuxView> nativeView(std::uint64_t revision,double db,double pan){
    auto view=std::make_shared<HelperAuxView>();view->revision=revision;view->live=true;
    view->data=juce::JSON::parse(R"json({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO","LOAD_INSERT"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[]},"remoteView":true,"remoteViewScope":{"1":["SET_FADER","SET_PAN","SET_MUTE","LOAD_INSERT"],"5":["SET_FADER","SET_MUTE"]}})json");
    auto c=view->data.getProperty("graph",{}).getProperty("channels",{})[0].getProperty("controls",{});
    c.getDynamicObject()->setProperty("faderDb",db);c.getDynamicObject()->setProperty("pan",pan);
    return view;
}
juce::var scalarRequest(const char* request,const char* op,double value){
    auto q=juce::JSON::parse(R"({"requestId":"x","deviceEpoch":"2","baseGraphRevision":"3","baseRosterRevision":"4","targetChannelId":"1","operation":"SET_FADER","payload":{"valueDb":0,"value":0}})");
    q.getDynamicObject()->setProperty("requestId",request);q.getDynamicObject()->setProperty("operation",op);
    q.getProperty("payload",{}).getDynamicObject()->setProperty(juce::String(op)=="SET_FADER"?"valueDb":"value",value);return q;
}
}
int main(){
    using Bridge=NativeRemoteSurfaceBridge;
    using Projection=armix::native_mixer::MixerProjection;
    Projection p;
    auto require=[](bool value,const char* why){if(!value){std::cerr<<why<<'\n';std::abort();}};
    auto parsed=[](const char* text){return juce::JSON::parse(juce::String(text));};
    DetailIntent d;d.channel=10;
    require(Bridge::decodeDetail("LOAD_INSERT",parsed(R"({"slot":0,"catalogId":"valid.builtin"})"),p,d)&&
        d.kind==DetailKind::addFx&&d.catalog.view()=="valid.builtin","typed FX add");
    d={};d.channel=10;
    require(!Bridge::decodeDetail("LOAD_INSERT",parsed(R"({"slot":0,"catalogId":"C:/path.dll"})"),p,d),"reject file path");
    d={};d.channel=10;
    require(!Bridge::decodeDetail("MOVE_INSERT",parsed(R"({"slot":0,"instanceId":"a","toChannelId":"11","toSlot":1})"),p,d),"cross-rack unsupported");
    d={};d.channel=10;
    require(Bridge::decodeDetail("MOVE_INSERT",parsed(R"({"slot":0,"instanceId":"a","toChannelId":"10","toSlot":1})"),p,d)&&
        d.kind==DetailKind::moveFx&&d.toSlot==1,"exact same rack move");
    d={};d.channel=10;
    require(Bridge::decodeDetail("APPLY_WIRE_TRANSACTION",parsed(R"({"changes":[{"from":"10","op":"CONNECT","to":"11","tap":"POST_FADER","gainLinear":0}]})"),p,d)&&
        d.kind==DetailKind::addSend&&d.destination==11,"silent send only");
    d={};d.channel=10;
    require(!Bridge::decodeDetail("APPLY_WIRE_TRANSACTION",parsed(R"({"changes":[{"from":"10","op":"CONNECT","to":"11","tap":"POST_FADER","gainLinear":1}]})"),p,d),"no reinterpretation of full gain send");
    d={};d.channel=10;
    require(!Bridge::decodeDetail("APPLY_WIRE_TRANSACTION",parsed(R"({"changes":[{"from":"10","op":"REMOVE","edgeId":"9"}]})"),p,d),"unknown edge rejected");
    d={};d.channel=10;
    require(!Bridge::decodeDetail("SET_WIRE_GAIN",parsed(R"({"edgeId":"9","gainLinear":4})"),p,d),"out of range gain rejected");
    require(!Bridge::decodeDetail("FILE_OPEN",parsed(R"({"path":"x"})"),p,d),"no arbitrary forwarding");
    RosterIntent r;r.channel=10;
    require(Bridge::decodeRoster("SET_PROCESSING_FORMAT",parsed(R"({"format":"STEREO"})"),r)&&r.kind==RosterKind::setStereo&&r.enabled,"typed width");
    r={};r.channel=10;
    require(Bridge::decodeRoster("SET_INPUT_GAIN",parsed(R"({"valueDb":-12})"),r)&&r.kind==RosterKind::setInputGain&&r.value==-12.,"typed input gain");
    require(!Bridge::decodeRoster("SET_INPUT_GAIN",parsed(R"({"valueDb":100})"),r),"reject invalid gain");
    r={};r.channel=10;
    require(Bridge::decodeRoster("SET_INPUT_POLARITY",parsed(R"({"value":true})"),r)&&r.kind==RosterKind::setPolarity&&r.enabled,"typed polarity");
    require(!Bridge::decodeRoster("SET_INPUT_POLARITY",parsed(R"({"value":1})"),r),"reject numeric polarity");
    // Exercise the same templated bridge implementation with controlled
    // worker receipts; no sockets or GUI required for this lane regression.
    FakeHelper helper;std::vector<juce::var> receipts;
    NativeRemoteSurfaceBridgeT<FakeHelper> bridge(helper,[&](const juce::var& a){receipts.push_back(a);});
    auto v=nativeView(1,-10.,0.);
    require(Projection::read(v->data).has_value(),"native projection fixture");
    bridge.observeNativeSnapshot(v);
    auto fader=scalarRequest("fader1","SET_FADER",-8.);
    auto pan=scalarRequest("pan1","SET_PAN",.4);
    require(bridge.dispatch(fader)&&bridge.dispatch(pan)&&bridge.scalarInFlight()==2&&helper.submitted.size()==2,
        "unrelated native scalar targets do not block");
    require(!bridge.dispatch(scalarRequest("fader2","SET_FADER",-7.))&&bridge.scalarInFlight()==2,
        "same-target pending does not replay stale fence");
    const auto before=receipts.size();
    bridge.acceptScalarAck({2,true,11});bridge.acceptScalarAck({1,true,11});
    require(receipts.size()==before,"terminal ACK alone cannot paint success");
    helper.scalar->revision=11;bridge.observeNativeSnapshot(nativeView(2,-8.,.4));
    require(bridge.scalarInFlight()==0&&receipts.size()==before+2&&
        receipts[before].getProperty("ok",{})==juce::var(true)&&receipts[before+1].getProperty("ok",{})==juce::var(true),
        "out of order ACK correlated with actual later readback");
    auto fx=juce::JSON::parse(R"({"requestId":"fx1","deviceEpoch":"2","baseGraphRevision":"3","baseRosterRevision":"4","targetChannelId":"1","operation":"LOAD_INSERT","payload":{"slot":0,"catalogId":"valid.builtin"}})");
    require(bridge.dispatch(fx)&&helper.selectedDetail==1,"structural detail waiting on actual fence");
    require(bridge.dispatch(scalarRequest("pan2","SET_PAN",.2))&&bridge.scalarInFlight()==1,
        "waiting structural detail cannot block independent scalar lane");
    helper.current=HelperPhase::ended;bridge.pump();
    require(bridge.scalarInFlight()==0,"disconnect retires pending scalar");
    const auto terminal=receipts.size();bridge.acceptScalarAck({3,true,12});bridge.pump();
    require(receipts.size()==terminal&&helper.submitted.size()==3,"late ACK cannot resurrect or replay disconnected command");
    bridge.reset();
    std::cout<<"ARSONLINK_NATIVE_SURFACE_TYPED_DECODER_PASS\n";
}
