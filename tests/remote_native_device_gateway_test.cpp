// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteDeviceGateway.h"
#include <cstdlib>
#include <iostream>
using Gateway=armix::remote::NativeRemoteDeviceGateway;
namespace {
void require(bool v,const char* text){if(!v){std::cerr<<text<<'\n';std::abort();}}
void put(juce::var& x,const char* key,const juce::var& y){x.getDynamicObject()->setProperty(key,y);}
juce::var obj(){return juce::var(new juce::DynamicObject());}
std::uint64_t token(const juce::var& p){return std::stoull(p.getProperty("token",{}).toString().toStdString());}
std::uint64_t revision(const juce::var& p){return std::stoull(p.getProperty("revision",{}).toString().toStdString());}
struct Fixture {
    juce::var inv=juce::JSON::parse(R"json({
      "driverReadbackStale":false,
      "active":{"backend":"Windows Audio","captureDevice":"Mic","playbackDevice":"Speakers","deviceGeneration":7,
      "open":true,"authorized":true,"driverReadbackStale":false,"outputMuted":false,"rate":48000,"buffer":480},
      "types":[
       {"name":"Windows Audio","separate":true,"inputs":["Mic","Mic2"],"outputs":["Speakers","USB","Duplicate","Duplicate"]},
       {"name":"ASIO","separate":false,"inputs":["Maono","Other"],"outputs":["Maono","Other"]}]})json");
    int requests=0,cancellations=0,builds=0;bool local=false;juce::var submitted;
    juce::String cancelled;
    juce::var build(const juce::var& snapshot,const juce::String& backend,const juce::String& capture,
                      const juce::String& playback,double rate,int buffer,const juce::String& request){
        ++builds;auto config=obj();put(config,"backend",backend);put(config,"captureDevice",capture);
        put(config,"playbackDevice",playback);put(config,"sampleRate",rate);put(config,"bufferSize",buffer);
        // Fixture matches the existing NativeAudioIoPanel::nativeDeviceRequest
        // shape. Real production callback passes that canonical function.
        auto out=obj();put(out,"action","audioDeviceApply");put(out,"requestId",request);
        put(out,"expectedDeviceGeneration",snapshot.getProperty("active",{}).getProperty("deviceGeneration",{}));
        put(out,"config",config);return out;
    }
    juce::var ack(const juce::String& state,bool ok,bool muted){
        auto a=obj();put(a,"requestId",submitted.getProperty("requestId",{}));put(a,"state",state);
        put(a,"ok",ok);put(a,"mixerBound",true);put(a,"outputMuted",muted);
        put(a,"active",inv.getProperty("active",{}));return a;
    }
};
}
int main(){
    Fixture f;
    Gateway g([&]{return f.inv;},
        [&](auto& i,auto& b,auto& c,auto& p,double r,int n,auto& id){return f.build(i,b,c,p,r,n,id);},
        [&](const juce::var& r){++f.requests;f.submitted=r;},
        [&](const juce::String& id){++f.cancellations;f.cancelled=id;},[&]{return f.local;});
    require(!g.state(1,false).isObject(),"no inventory before consent");
    auto state=g.state(1,true);auto rev=revision(state);auto back=state.getProperty("choices",{});
    require(back.size()==2&&state.getProperty("canSelect",{})==juce::var(true),"actual cached choices");
    auto win=back[0],asio=back[1];
    auto winIn=win.getProperty("capture",{}),winOut=win.getProperty("playback",{}),
        asioIn=asio.getProperty("capture",{}),asioOut=asio.getProperty("playback",{});
    require(winOut.size()==2,"ambiguous duplicate endpoint is not offered");
    Gateway::Choice usb{token(win),token(winIn[0]),token(winOut[1])};
    Gateway::Choice maono{token(asio),token(asioIn[0]),token(asioOut[0])};
    Gateway::Choice mismatch{token(asio),token(asioIn[1]),token(asioOut[0])};
    Gateway::Choice crossBackend{token(win),token(asioIn[0]),token(winOut[1])};
    Gateway::Choice existing{token(win),token(winIn[0]),token(winOut[0])};
    require(!g.begin(1,1,rev,usb,false,0)&&!g.begin(2,1,rev,existing,true,0),"consent plus no unnecessary reopen");
    require(!g.begin(3,1,rev,mismatch,true,0)&&!g.begin(4,1,rev,crossBackend,true,0),"no invalid duplex or foreign token");
    require(revision(g.state(1,true))==rev,"unchanged inventory preserves tokens");
    require(g.begin(5,1,rev,usb,true,0)&&g.result(5).result==Gateway::Result::pending&&f.requests==0,"PENDING before dispatch");
    g.service(1,true,1);
    require(f.requests==1&&f.builds==1,"one canonical dispatch");
    auto config=f.submitted.getProperty("config",{});
    require(config.getProperty("backend",{})==juce::var("Windows Audio")&&
        config.getProperty("captureDevice",{})==juce::var("Mic")&&config.getProperty("playbackDevice",{})==juce::var("USB")&&
        config.getProperty("sampleRate",{})==juce::var(0.),"host-issued exact endpoint, AUTO format");
    g.service(1,true,2);require(f.requests==1,"no duplicate in-flight dispatch");
    auto wrong=f.ack("ACCEPTED_LIVE",true,false);put(wrong,"requestId","unrelated-local");
    require(!g.acceptAck(wrong)&&g.busy(),"unrelated native receipt ignored");
    auto actual=f.inv.getProperty("active",{});put(actual,"playbackDevice","USB");put(actual,"deviceGeneration",8);
    require(g.acceptAck(f.ack("ACCEPTED_LIVE",true,false))&&g.result(5).result==Gateway::Result::acceptedLive,"exact actual receipt");
    require(!g.begin(6,1,rev,maono,true,3),"old device generation rotates host tokens");
    state=g.state(1,true);rev=revision(state);back=state.getProperty("choices",{});asio=back[1];
    asioIn=asio.getProperty("capture",{});asioOut=asio.getProperty("playback",{});
    maono={token(asio),token(asioIn[0]),token(asioOut[0])};
    require(g.begin(7,1,rev,maono,true,4),"admit actual paired ASIO endpoint");
    f.local=true;g.service(1,true,5);
    require(g.result(7).result==Gateway::Result::superseded&&f.requests==1,"local owner takes precedence before dispatch");
    f.local=false;
    require(g.begin(8,1,rev,maono,true,6),"new remote choice");
    g.service(1,true,7);require(f.requests==2,"dispatched actual request");
    g.reset();require(f.cancellations==1&&f.cancelled==f.submitted.getProperty("requestId",{}).toString()&&
        !g.acceptAck(f.ack("ACCEPTED_LIVE",true,false)),"revocation cancels exact pending request, ignores late ACK");
    state=g.state(1,true);rev=revision(state);
    require(g.begin(9,1,rev,maono,true,10),"new consent view");
    put(actual,"deviceGeneration",9);g.service(1,true,11);
    require(g.result(9).result==Gateway::Result::rejected&&f.requests==2,"new generation invalidates queued selection");
    state=g.state(1,true);rev=revision(state);
    require(g.begin(10,1,rev,maono,true,12),"fresh selection");
    g.service(1,true,13);
    require(g.acceptAck(f.ack("ACCEPTED_LIVE",true,true))&&g.result(10).result==Gateway::Result::outcomeUnknown,
        "never report live when actual ACK reports muted output");
    state=g.state(1,true);rev=revision(state);
    require(g.begin(11,1,rev,maono,true,14),"next selection");
    g.service(1,true,15);
    require(g.acceptAck(f.ack("NEEDS_REMAP",false,true))&&g.result(11).result==Gateway::Result::needsRemap,
        "canonical needs-remap receipt distinct from acceptance");
    put(f.inv,"driverReadbackStale",true);
    state=g.state(1,true);
    require(state.getProperty("canSelect",{})==juce::var(false)&&!g.begin(12,1,revision(state),maono,true,16),"stale driver readback cannot authorize a device change");
    std::cout<<"ARSONLINK_DEVICE_GATEWAY_OPAQUE_SELECTION_CANONICAL_ACK_PASS\n";
    put(f.inv,"driverReadbackStale",false);
    put(actual,"inputNames",juce::JSON::parse(R"(["Mic","Line","Line 2"])"));
    put(actual,"outputNames",juce::JSON::parse(R"(["L","R","Alt L","Alt R"])"));
    put(actual,"enabledInputs",juce::JSON::parse("[0]"));put(actual,"enabledOutputs",juce::JSON::parse("[0,1]"));
    put(actual,"rates",juce::JSON::parse("[48000,96000]"));put(actual,"buffers",juce::JSON::parse("[128,480]"));
    state=g.state(1,true);rev=revision(state);win=state.getProperty("choices",{})[0];winIn=win.getProperty("capture",{});winOut=win.getProperty("playback",{});
    const auto hw=state.getProperty("hardware",{});
    require(hw.getProperty("canFormat",{})==juce::var(true)&&hw.getProperty("canPins",{})==juce::var(true)&&
        hw.getProperty("rates",{}).size()==2&&hw.getProperty("enabledInputs",{}).size()==1,"exact active hardware capabilities");
    Gateway::Choice format{token(win),token(winIn[0]),token(winOut[1])};
    format.kind=Gateway::ChoiceKind::format;format.rateToken=2;format.bufferToken=1;
    auto invalid=format;invalid.rateToken=3;
    require(!g.begin(20,1,rev,invalid,true,20),"unadvertised rate token rejected");
    require(g.begin(21,1,rev,format,true,21),"explicit actual opened endpoint format");
    g.service(1,true,22);config=f.submitted.getProperty("config",{});
    require(f.submitted.getProperty("action",{})==juce::var("audioDeviceApply")&&double(config.getProperty("sampleRate",{}))==96000&&
        int(config.getProperty("bufferSize",{}))==128&&config.getProperty("enableAllDevicePins",{})==juce::var(false)&&
        config.getProperty("enabledInputs",{}).size()==1&&config.getProperty("enabledOutputs",{}).size()==2,
        "format apply preserves exact existing hardware masks");
    put(actual,"rate",96000);put(actual,"buffer",128);put(actual,"deviceGeneration",10);
    require(g.acceptAck(f.ack("ACCEPTED_LIVE",true,false))&&g.result(21).result==Gateway::Result::acceptedLive,"negotiated format and exact mask accepted");
    state=g.state(1,true);rev=revision(state);win=state.getProperty("choices",{})[0];winIn=win.getProperty("capture",{});winOut=win.getProperty("playback",{});
    Gateway::Choice pins{token(win),token(winIn[0]),token(winOut[1])};
    pins.kind=Gateway::ChoiceKind::pins;pins.inputMask=5;pins.outputMask=3;
    invalid=pins;invalid.inputMask=8;require(!g.begin(22,1,rev,invalid,true,23),"invalid physical pin rejected");
    invalid=pins;invalid.outputMask=1;require(!g.begin(23,1,rev,invalid,true,24),"cannot arm one output");
    require(g.begin(24,1,rev,pins,true,25),"native pin mask admission");
    g.service(1,true,26);config=f.submitted.getProperty("config",{});
    require(f.submitted.getProperty("action",{})==juce::var("nativeAudioPinsApply")&&
        config.getProperty("enabledInputs",{})[1]==juce::var(2)&&double(config.getProperty("sampleRate",{}))==96000,
        "exact native pin owner with preserved format");
    require(g.acceptAck(f.ack("ACCEPTED_LIVE",true,false))&&g.result(24).result==Gateway::Result::outcomeUnknown,
        "accepted receipt with old pin mask never claims success");
    std::cout<<"ARSONLINK_DEVICE_FORMAT_AND_PIN_MASK_CANONICAL_ACK_PASS\n";

}
