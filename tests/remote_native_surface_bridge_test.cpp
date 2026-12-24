// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteSurfaceBridge.h"
#include <cstdlib>
#include <iostream>
using namespace armix::remote;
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
    std::cout<<"ARSONLINK_NATIVE_SURFACE_TYPED_DECODER_PASS\n";
}
