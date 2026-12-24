// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include "../src/remote/NativeRemoteHelper.h"
#include "../integration/ApprovedNativeControlIntent.h"
#include <chrono>
#include <thread>
#include <iostream>
#include <cstdlib>
using namespace armix::remote;
using namespace std::chrono_literals;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::abort();}}
template<class T> bool waitFor(T fn){auto end=std::chrono::steady_clock::now()+10s;
 while(std::chrono::steady_clock::now()<end){if(fn())return true;std::this_thread::sleep_for(2ms);}return false;}
juce::var obj(){return juce::var(new juce::DynamicObject());}
void put(juce::var& o,const char* name,const juce::var& value){o.getDynamicObject()->setProperty(name,value);}
struct Fixture {
    juce::var snapshot=juce::JSON::parse(R"json({"schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},"legacyM4":{"routingRevision":"8"},"graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO","LOAD_INSERT","REMOVE_INSERT","MOVE_INSERT","APPLY_WIRE_TRANSACTION","SET_WIRE_GAIN","SET_SEND_ENABLED"]},"channels":[{"id":"1","name":"MIC","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","fxRackBypassed":false,"controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"inserts":[{"id":"fx-1","catalogId":"armix.builtin.eq.test","name":"EQ","bypassed":false}]},{"id":"2","name":"AUX 1","role":"GROUP","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]}})json");
    juce::var catalog=juce::JSON::parse(R"json({"builtIns":[{"id":"armix.builtin.comp.test","name":"Compressor","showInPicker":true,"hidden":false},{"id":"hidden","name":"Hidden","showInPicker":true,"hidden":true}],"items":[{"id":"C:/PRIVATE/test.vst3|123|0","path":"C:/PRIVATE/test.vst3","name":"External Test VST3","vendor":"Vendor","category":"Dynamics"},{"id":"C:/HIDDEN/hide.vst3|9|0","path":"C:/HIDDEN/hide.vst3","name":"Hidden VST","hidden":true}]})json");
    std::uint64_t graphRev=3,rosterRev=4;int calls=0;bool localDetail=false;NativeRemoteHelpHost* host=nullptr;
    juce::var graph(){return snapshot.getProperty("graph",{});}
    juce::var channel(){return (*graph().getProperty("channels",{}).getArray())[0];}
    void bump(){++graphRev;++rosterRev;auto g=graph();auto session=snapshot.getProperty("mixerSession",{});
        put(g,"revision",armix::native_mixer::decimalText(graphRev));put(g,"rosterRevision",armix::native_mixer::decimalText(rosterRev));
        put(session,"routeRevision",armix::native_mixer::decimalText(graphRev));put(session,"rosterRevision",armix::native_mixer::decimalText(rosterRev));}
    juce::var installed(){
        auto bus=obj();put(bus,"graphRevision",armix::native_mixer::decimalText(graphRev));put(bus,"rosterRevision",armix::native_mixer::decimalText(rosterRev));
        put(bus,"supportedOps",juce::JSON::parse(R"(["NATIVE_APPLY_WIRE_TRANSACTION","NATIVE_SET_WIRE_GAIN","NATIVE_SET_SEND_ENABLED","NATIVE_LOAD_INSERT","NATIVE_MOVE_INSERT","NATIVE_REMOVE_INSERT"])"));
        juce::Array<juce::var> rows,edges;
        for(auto row:*graph().getProperty("channels",{}).getArray()){
            auto out=obj();put(out,"id",row.getProperty("id",{}));put(out,"role",row.getProperty("role",{}));
            juce::Array<juce::var> inserts;
            for(auto f:*row.getProperty("inserts",{}).getArray()){
                auto x=obj();put(x,"instanceId",f.getProperty("id",{}));put(x,"catalogId",f.getProperty("catalogId",{}));inserts.add(x);
            }
            put(out,"inserts",juce::var(inserts));rows.add(out);
        }
        for(auto e:*graph().getProperty("edges",{}).getArray()){
            auto out=obj();for(const char* k:{"edgeId","from","to","tap","primaryOutput","gainLinear"})put(out,k,e.getProperty(k,{}));
            put(out,"enabled",e.getProperty("sendEnabled",{}));edges.add(out);
        }
        put(bus,"channels",juce::var(rows));put(bus,"edges",juce::var(edges));return bus;
    }
    void dispatch(const juce::var& q){
        ++calls;const auto action=q.getProperty("action",{}).toString();auto ch=channel();
        auto receipt=obj();put(receipt,"requestId",q.getProperty("requestId",{}));
        if(action=="routingNativeFxRackBypass"||action=="routingNativeFxInsertBypass"){
            const auto value=q.getProperty("value",{});
            if(action=="routingNativeFxRackBypass")put(ch,"fxRackBypassed",value);
            else{auto f=(*ch.getProperty("inserts",{}).getArray())[int(q.getProperty("slot",{}))];
                require(f.getProperty("id",{})==q.getProperty("insertId",{}),"exact current FX instance");put(f,"bypassed",value);}
            put(receipt,"ok",true);put(receipt,"channelId",q.getProperty("channelId",{}));put(receipt,"bypassed",value);
            require(host->acceptAck(receipt),"actual FX power receipt");return;
        }
        const auto verified=armix::console::translateApprovedNativeControl(q,snapshot,installed());
        if(!verified.ok())std::cerr<<verified.error.toStdString()<<'\n';
        require(verified.ok(),"actual canonical translator");
        const auto op=verified.translated.getProperty("operation",{}).toString();const auto payload=verified.translated.getProperty("payload",{});
        auto g=graph();auto edges=g.getProperty("edges",{});auto inserts=ch.getProperty("inserts",{});
        if(op=="NATIVE_APPLY_WIRE_TRANSACTION"){
            auto change=payload.getProperty("changes",{})[0];const auto kind=change.getProperty("op",{}).toString();
            if(kind=="CONNECT"){
                require(double(change.getProperty("gainLinear",{}))==0.&&change.getProperty("to",{})==juce::var("2"),"silent explicit send");
                auto edge=juce::JSON::parse(R"({"edgeId":"9","from":"1","to":"2","gainLinear":0,"primaryOutput":false,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"})");
                edges.getArray()->add(edge);
            }else if(kind=="SET_TAP"){
                require(change.getProperty("edgeId",{})==juce::var("9")&&change.getProperty("tap",{})==juce::var("PRE_FADER"),"exact post-FX pre-fader tap");
                auto edge=(*edges.getArray())[1];put(edge,"tap","PRE_FADER");
            }else if(kind=="REMOVE"){
                require(change.getProperty("edgeId",{})==juce::var("9"),"remove parallel edge only");edges.getArray()->remove(1);
            }else if(kind=="ROUTE_ONLY"){
                require(change.getProperty("to",{})==juce::var("2"),"exact primary destination");
                auto edge=(*edges.getArray())[0];put(edge,"to","2");put(ch,"primaryOutId","2");
            }else require(false,"unexpected wire change");
            bump();
        }else if(op=="NATIVE_SET_WIRE_GAIN"){
            require(payload.getProperty("edgeId",{})==juce::var("9"),"gain exact edge");
            auto edge=(*edges.getArray())[1];put(edge,"gainLinear",payload.getProperty("gainLinear",{}));
        }else if(op=="NATIVE_SET_SEND_ENABLED"){
            auto edge=(*edges.getArray())[1];put(edge,"sendEnabled",payload.getProperty("enabled",{}));
        }else if(op=="NATIVE_LOAD_INSERT"){
            const auto key=payload.getProperty("catalogId",{}).toString();
            require(key=="armix.builtin.comp.test"||key=="C:/PRIVATE/test.vst3|123|0","exact local catalog resolution, no helper path");
            auto fx=juce::JSON::parse(R"({"id":"fx-2","catalogId":"armix.builtin.comp.test","name":"Compressor","bypassed":false})");
            if(key!="armix.builtin.comp.test"){put(fx,"catalogId",key);put(fx,"name","External Test VST3");}
            inserts.getArray()->add(fx);bump();
        }else if(op=="NATIVE_MOVE_INSERT"){
            inserts.getArray()->move(int(payload.getProperty("slot",{})),int(payload.getProperty("toSlot",{})));bump();
        }else if(op=="NATIVE_REMOVE_INSERT"){
            inserts.getArray()->remove(int(payload.getProperty("slot",{})));bump();
        }else require(false,"unexpected native operation");
        put(receipt,"status","ACCEPTED");put(receipt,"deviceEpoch","2");put(receipt,"graphRevision",armix::native_mixer::decimalText(graphRev));put(receipt,"rosterRevision",armix::native_mixer::decimalText(rosterRev));
        require(host->acceptAck(receipt),"actual native route/rack receipt");
    }
};
}
int main(){
    DetailIntent syntax;syntax.sequence=1;syntax.channel=1;syntax.fence=1;syntax.observed={0,2,3,4};syntax.kind=DetailKind::addFx;
    require(!syntax.catalog.assign("C:/private/file.vst3"),"no raw file path token");syntax.catalog.assign("armix.builtin.comp.test");
    require(bool(decodeDetailEdit(encodeDetailEdit(syntax)))&&!decodeDetailEdit("EDIT\tEXEC_OS"),"strict typed vocabulary");
    Fixture f;
    {
        NativeRemoteEditGateway gate([&]{return f.catalog;});auto p=armix::native_mixer::MixerProjection::read(f.snapshot);require(bool(p),"actual projection");
        const auto scope=[](ChannelId id){return id.value==1||id.value==2||id.value==5;};
        auto d=gate.state(*p,1,0,scope);require(bool(d)&&!gate.state(*p,99,0,scope),"scope exact");
        auto fence=armix::native_mixer::decimalId(d->getProperty("fence",{}));require(bool(fence),"host-issued detail fence");
        syntax.fence=*fence;syntax.slot=1;syntax.catalog.assign("private-path");
        require(!gate.begin(*p,syntax,scope,0).request.isObject(),"host independently denies unlisted catalog");
    }
    const auto inventory=NativeRemotePluginCatalog::read(f.catalog);
    require(inventory.rows.size()==2,"only real listed built-in and installed VST3");
    const auto token=inventory.rows[1].wire;
    require(token.startsWith("host-vst3:")&&token!=inventory.rows[1].host&&
        NativeRemotePluginCatalog::resolve(inventory,token)=="C:/PRIVATE/test.vst3|123|0"&&
        NativeRemotePluginCatalog::resolve(inventory,"C:/PRIVATE/test.vst3|123|0").isEmpty(),"opaque exact host VST3 token");
    const auto safe=NativeRemotePluginCatalog::presentation(inventory,true);
    require(juce::JSON::toString(safe,true).contains("External Test VST3")&&
        !juce::JSON::toString(safe,true).contains("PRIVATE")&&!juce::JSON::toString(safe,true).contains("HIDDEN"),"privacy-safe inventory");
    NativeRemoteHelpHost owner([&]{return f.snapshot;},[&](const juce::var& q){f.dispatch(q);},{},[&]{return f.catalog;},[&](std::uint64_t id){return f.localDetail&&id==1;});f.host=&owner;
    int scanCalls=0;
    owner.setPluginScan([&]{++scanCalls;put(f.catalog,"scanning",true);return true;});
    require(owner.begin("127.0.0.1"),"owner invite");LanInvite invite;require(waitFor([&]{return owner.invite(invite);}),"invite ready");
    auto helper=NativeRemoteHelper::start(invite,"Detail tester");require(bool(helper),"helper");
    require(waitFor([&]{return owner.phase()==LanPhase::awaitingConsent;}),"owner consent");require(owner.approve(),"one grant");
    helper->selectNativeSnapshot(true);
    require(waitFor([&]{owner.pump();auto c=helper->pluginCatalogView();return c.getProperty("remoteCanScan",{})==juce::var(true)&&c.getProperty("items",{}).size()==1;}),"host catalog available in native view");
    require(helper->requestPluginScan()!=0&&helper->requestPluginScan()==0,"bounded scan request");
    require(waitFor([&]{owner.pump();return helper->pluginCatalogView().getProperty("scanning",{})==juce::var(true)&&scanCalls==1;}),"host scan worker state confirmed; one start");
    require(helper->requestPluginScan()==0,"busy scan cannot be repeated");
    put(f.catalog,"scanning",false);
    require(waitFor([&]{owner.pump();return helper->pluginCatalogView().getProperty("remoteCanScan",{})==juce::var(true);}),"host catalog refresh after worker completion");
    helper->selectDetail(1);
    require(waitFor([&]{owner.pump();auto v=helper->detail();return v&&v->live&&v->fx.size()==1&&v->catalog.size()==2&&v->targets.size()==1;}),"external catalog included in genuine detail");
    HelperDetailAck ack{};
    auto apply=[&](DetailIntent q,auto check){
        q.channel=1;const auto ticket=helper->submitDetail(q);require(ticket!=0,"admitted detail command");
        require(waitFor([&]{owner.pump();return helper->takeDetailAck(ack);})&&ack.ticket==ticket&&ack.accepted,"terminal canonical structural/rack receipt");
        require(waitFor([&]{owner.pump();auto v=helper->detail();return v&&v->live&&v->revision>=ack.minReadbackRevision&&check(*v);}),"later actual selected-channel readback");
    };
    DetailIntent q;q.kind=DetailKind::addSend;q.destination=2;
    apply(q,[](const auto& v){return v.edges.size()==2&&!v.edges[1].primary&&v.edges[1].gainDb==-60;});
    q={};q.kind=DetailKind::sendTap;q.edge=9;q.pre=true;
    apply(q,[](const auto& v){return v.edges[1].tap=="PRE_FADER";});
    q={};q.kind=DetailKind::sendGain;q.edge=9;q.gainDb=-12;
    apply(q,[](const auto& v){return std::abs(v.edges[1].gainDb+12)<.05;});
    q={};q.kind=DetailKind::sendEnabled;q.edge=9;q.enabled=false;
    apply(q,[](const auto& v){return !v.edges[1].enabled;});
    q={};q.kind=DetailKind::rackPower;q.enabled=false;
    apply(q,[](const auto& v){return v.rackBypassed&&*v.rackBypassed;});
    q={};q.kind=DetailKind::slotPower;q.slot=0;q.enabled=false;q.instance.assign("fx-1");
    apply(q,[](const auto& v){return v.fx[0].bypassed&&*v.fx[0].bypassed;});
    q={};q.kind=DetailKind::addFx;q.slot=1;q.catalog.assign("armix.builtin.comp.test");
    apply(q,[](const auto& v){return v.fx.size()==2&&v.fx[1].instance=="fx-2";});
    q={};q.kind=DetailKind::moveFx;q.slot=1;q.toSlot=0;q.instance.assign("fx-2");
    apply(q,[](const auto& v){return v.fx[0].instance=="fx-2";});
    q={};q.kind=DetailKind::removeFx;q.slot=0;q.instance.assign("fx-2");
    apply(q,[](const auto& v){return v.fx.size()==1&&v.fx[0].instance=="fx-1";});
    q={};q.kind=DetailKind::addFx;q.slot=1;require(q.catalog.assign(token.toStdString()),"token is wire-safe");
    apply(q,[&](const auto& v){return v.fx.size()==2&&v.fx[1].catalog==token&&v.fx[1].instance=="fx-2"&&!v.fx[1].canParams;});
    q={};q.kind=DetailKind::removeFx;q.slot=1;q.instance.assign("fx-2");
    apply(q,[](const auto& v){return v.fx.size()==1;});
    q={};q.kind=DetailKind::removeSend;q.edge=9;
    apply(q,[](const auto& v){return v.edges.size()==1&&v.edges[0].primary;});
    q={};q.kind=DetailKind::routePrimary;q.destination=2;
    apply(q,[](const auto& v){return v.edges.size()==1&&v.edges[0].to==2&&v.edges[0].primary;});
    require(f.calls==13,"thirteen canonical detail operations dispatched once");
    f.localDetail=true;
    q={};q.kind=DetailKind::rackPower;q.channel=1;q.enabled=true;
    const auto denied=helper->submitDetail(q);require(denied!=0,"prior view before local edit");
    require(waitFor([&]{owner.pump();return helper->takeDetailAck(ack);})&&ack.ticket==denied&&!ack.accepted&&f.calls==13,"local detail owner wins");
    helper->stop();owner.stop();
    std::cout<<"ARSONLINK_R3_TYPED_FX_WIRE_GATE_READBACK_PASS\n";
}
