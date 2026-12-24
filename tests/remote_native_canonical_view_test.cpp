// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteHelpHost.h"
#include <cassert>
#include <atomic>
#include <chrono>
#include <thread>
#include <iostream>
using namespace armix::remote;
using armix::native_mixer::MixerProjection;
namespace {
juce::var obj(){return juce::var(new juce::DynamicObject());}
void put(juce::var& a,const char* k,const juce::var& v){a.getDynamicObject()->setProperty(k,v);}
juce::var fixture(){
    auto s=juce::JSON::parse(R"({
      "schemaVersion":6,"workspaceGeneration":"0","device":{"epoch":"2","localDevicePath":"C:/SECRET_DEVICE"},
      "mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"2","routeRevision":"3","rosterRevision":"4","main":{"db":0,"mute":false}},
      "legacyM4":{"routingRevision":"8"},"channelAppearance":{"schema":"arsonmix.native.channel-appearance.v1","revision":"1","readOnly":false,"entries":[]},
      "logicalMixer":{"workspaceToken":"SECRET_LOGICAL"},"applicationInputLabel":"C:/SECRET_PROCESS",
      "graph":{"revision":"3","rosterRevision":"4","mainChannelId":"5","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_PAN","SET_MUTE","SET_SOLO","LOAD_INSERT","REMOVE_INSERT","MOVE_INSERT","APPLY_WIRE_TRANSACTION","SET_WIRE_GAIN","SET_SEND_ENABLED","CREATE_CHANNEL","CREATE_GROUP","SET_PFL"]},
      "channels":[
        {"id":"1","name":"Vokal","role":"INPUT","processingFormat":"MONO","primaryOutId":"5","controls":{"faderDb":-10,"pan":0,"mute":false,"solo":false},"source":{"label":"C:/SECRET_SOURCE","file":"SECRET_AUDIO"},"fxRackBypassed":false,"inserts":[{"id":"slot1","name":"PEQ","catalogId":"armix.peq","bypassed":false}]},
        {"id":"5","name":"MAIN","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]},
        {"id":"6","name":"MON","role":"MONITOR","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]},
        {"id":"9","name":"OUTSIDE_SCOPE","role":"GROUP","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"inserts":[]}
      ],"edges":[{"edgeId":"8","from":"1","to":"5","gainLinear":1,"primaryOutput":true,"enabled":true,"sendEnabled":true,"tap":"POST_FADER"}]},
      "telemetry":{"channelMeterGraphRevision":"3","channelMeterRmsPeak":{"1":{"peakL":0.5}}}
    })");
    auto graph=s.getProperty("graph",{}),rows=graph.getProperty("channels",{});
    for(int i=100;i<180;++i){
        auto row=juce::JSON::parse(R"({"name":"Müzik","role":"INPUT","processingFormat":"STEREO","primaryOutId":"5","controls":{"faderDb":-5,"pan":0,"mute":false,"solo":false},"inserts":[]})");
        put(row,"id",juce::String(i));rows.getArray()->add(row);
    }
    return s;
}
juce::var catalog(){return juce::JSON::parse(R"({"builtIns":[{"id":"armix.peq","name":"PEQ","showInPicker":true},{"id":"C:/SECRET_PLUGIN","name":"SECRET_PLUGIN","showInPicker":true},{"id":"hidden","name":"SECRET_HIDDEN","showInPicker":true,"hidden":true}],"items":[{"id":"SECRET_LOCAL_VST"},{"id":"C:/SECRET_PLUGIN/audio.vst3|45|1","path":"C:/SECRET_PLUGIN/audio.vst3","name":"Installed VST3","vendor":"Vendor","category":"Dynamics"}],"folders":["C:/SECRET_SCAN"]})");}
}
int main(){
    using View=NativeRemoteCanonicalView;
    auto raw=fixture();auto projection=MixerProjection::read(raw);assert(projection&&projection->liveRosterVerified);
    NativeRemoteCanonicalView view;
    auto scope=[](ChannelId id){return id.value!=9&&id.value!=6;};
    auto allow=[](const auto& row,const juce::String& op){return !(row.id==1&&op=="SET_MUTE");};
    assert(!View::decodeRequest("NVIEW\t0\t1"));assert(!View::decodeRequest("NVIEW\t1\t176"));
    assert(!View::decodePage("NVIEW\t1\t0\t2\nsmall"));
    assert(!view.request({0,0},*projection,raw,1,0,1,scope,allow,true,false,catalog()));
    auto response=view.request({0,0},*projection,raw,1,0,1,scope,allow,true,true,catalog());
    assert(response);auto first=View::decodePage(*response);assert(first&&first->count>1);
    const auto serial=first->serial,count=first->count;std::string joined(first->bytes);
    // A newer producer snapshot cannot replace bytes of this serial.
    auto graph=raw.getProperty("graph",{}),rows=graph.getProperty("channels",{}),firstrow=(*rows.getArray())[0];put(firstrow,"name","CHANGED_AFTER_FREEZE");
    for(std::uint64_t page=1;page<count;++page){
        const auto next=view.page({serial,page},1,0,2,true);assert(next);auto p=View::decodePage(*next);
        assert(p&&p->serial==serial&&p->page==page&&p->count==count);joined+=p->bytes;
    }
    assert(joined.find("SECRET_")==std::string::npos&&joined.find("OUTSIDE_SCOPE")==std::string::npos&&joined.find("CHANGED_AFTER_FREEZE")==std::string::npos);
    const auto parsed=juce::JSON::parse(juce::String::fromUTF8(joined.data(),int(joined.size())));
    auto accepted=MixerProjection::read(parsed);assert(accepted&&accepted->find(1)&&accepted->find(1)->name=="Vokal");
    assert(accepted->channels.size()==82&&accepted->edges.size()==1&&!accepted->pflSelectable);
    assert(accepted->find(1)->effects.size()==1&&accepted->find(1)->effects[0].catalog=="armix.peq");
    assert(parsed.getProperty("remoteFxCatalog",{}).getProperty("builtIns",{}).size()==1);
    const auto cat=parsed.getProperty("remoteFxCatalog",{});
    const auto external=cat.getProperty("items",{})[0];
    assert(external.getProperty("name",{})==juce::var("Installed VST3"));
    assert(external.getProperty("id",{}).toString().startsWith("host-vst3:")&&external.getProperty("path",{}).isVoid());
    const auto catRev=parsed.getProperty("remoteFxCatalogRevision",{}).toString().toStdString();
    assert(NativeRemotePluginCatalog::validRevision(catRev));
    // Accepted catalogue revision suppresses repeat payload on a complete
    // graph refresh. Authority and the graph still travel independently.
    NativeRemoteCanonicalView cached;
    auto cachedRequest=std::string("NVIEW\t0\t0\t")+catRev;
    const auto cacheQuery=View::decodeRequest(cachedRequest);assert(cacheQuery&&cacheQuery->catalogRevision==catRev);
    auto unchanged=cached.request(*cacheQuery,*projection,raw,1,0,4,scope,allow,true,true,catalog());
    assert(unchanged);auto cf=View::decodePage(*unchanged);assert(cf);
    std::string cachedBytes(cf->bytes);
    for(std::uint64_t page=1;page<cf->count;++page){
        auto frame=cached.page({cf->serial,page},1,0,5,true);assert(frame);
        auto decoded=View::decodePage(*frame);cachedBytes+=decoded->bytes;
    }
    auto cachedView=juce::JSON::parse(juce::String(cachedBytes));
    assert(cachedView.isObject()&&cachedView.getProperty("remoteFxCatalog",{}).isVoid()&&
        cachedView.getProperty("remoteFxCatalogRevision",{})==juce::var(juce::String(catRev)));
    assert(!View::decodeRequest("NVIEW\t0\t0\tbad")&&!View::decodeRequest("NVIEW\t1\t0\t"+catRev));
    auto mask=parsed.getProperty("remoteViewScope",{}).getProperty("1",{});
    assert(mask.isArray()&&mask.getArray()->contains(juce::var("SET_FADER"))&&!mask.getArray()->contains(juce::var("SET_MUTE")));
    assert(!view.page({serial,0},2,0,3,true));
    assert(!view.page({serial,0},1,0,3,true)); // revoked/old transfer
    response=view.request({0,0},*projection,raw,1,0,4,scope,allow,true,true,catalog());
    assert(response);auto newer=View::decodePage(*response);assert(newer&&newer->serial>serial);
    assert(!view.page({newer->serial,0},1,0,16000,true)); // timed out
    std::cout<<"ARSONLINK_NATIVE_VIEW_BOUNDED_SANITIZED_ROUNDTRIP_PASS\n";
    // Detached host retains a saved logical document with real channel IDs.
    // It is observable within the same support scope without exporting its
    // edit token, live meters or any mutation capability.
    auto offline=fixture();
    auto offlineGraph=offline.getProperty("graph",{}),offlineCaps=offlineGraph.getProperty("capabilities",{});
    put(offlineCaps,"callbackOwnsChannelIds",false);
    for(auto& edge:*offlineGraph.getProperty("edges",{}).getArray())put(edge,"tapStage",edge.getProperty("tap",{}));
    auto logical=obj();put(logical,"schema","arsonmix.native.logical-mixer.v1");put(logical,"authority","LOGICAL_ONLY");
    put(logical,"physicalOutputAdmitted",false);put(logical,"outputArmed",false);put(logical,"readOnly",false);
    put(logical,"workspaceToken","11111111-1111-4111-8111-111111111111");put(logical,"revision","3");put(logical,"graph",offlineGraph);
    put(offline,"logicalMixer",logical);
    auto detached=MixerProjection::read(offline);
    assert(detached&&detached->logicalOnly&&!detached->admitted&&!detached->logicalToken.isEmpty());
    response=view.request({0,0},*detached,offline,1,0,20,scope,allow,true,true,catalog());
    assert(response);first=View::decodePage(*response);assert(first&&first->count>1);
    joined=std::string(first->bytes);
    const auto detachedSerial=first->serial,detachedCount=first->count;
    for(std::uint64_t i=1;i<detachedCount;++i){
        const auto next=view.page({detachedSerial,i},1,0,21,false);assert(next);
        const auto page=View::decodePage(*next);assert(page);joined+=page->bytes;
    }
    assert(joined.find("11111111-1111")==std::string::npos&&joined.find("SECRET_")==std::string::npos&&
           joined.find("OUTSIDE_SCOPE")==std::string::npos);
    auto detachedData=juce::JSON::parse(juce::String::fromUTF8(joined.data(),int(joined.size())));
    auto readOnly=MixerProjection::read(detachedData);
    assert(readOnly&&readOnly->logicalOnly&&!readOnly->admitted&&!readOnly->liveRosterVerified&&
           readOnly->logicalToken.isEmpty()&&readOnly->find(1)&&readOnly->find(1)->name=="Vokal"&&
           readOnly->find(1)->db==-10.f&&readOnly->channels.size()==82&&readOnly->edges.size()==1&&
           !readOnly->allows(*readOnly->find(1),"SET_FADER"));
    assert(detachedData.getProperty("telemetry",{}).isVoid()&&
           detachedData.getProperty("logicalMixer",{}).getProperty("readOnly",{})==juce::var(true));
    assert(!view.page({detachedSerial,0},1,0,22,true)); // no replay across auto-connect
    std::cout<<"ARSONLINK_OFFLINE_LOGICAL_VIEW_NO_AUTHORITY_PASS\n";


    // Real support transport and actual phone policy -- no mutation dispatch.
    NativeRemoteHelpHost host([&]{return raw;},[](const juce::var&){assert(false);},{},catalog);
    using namespace std::chrono_literals;
    auto wait=[&](auto predicate){auto end=std::chrono::steady_clock::now()+8s;
        while(std::chrono::steady_clock::now()<end){host.pump();if(predicate())return true;std::this_thread::sleep_for(3ms);}return false;};
    for(const bool phone:{false,true}){
        assert(phone?host.beginPhone("127.0.0.1"):host.begin("127.0.0.1"));
        LanInvite invite;assert(wait([&]{return host.invite(invite);}));
        std::atomic<bool> done=false;
        std::thread client([&]{
            LanClient c;assert(phone?c.connectPhone(invite,"HP"):c.connectPinned(invite,"Helper"));
            assert(c.awaitApproval());LanFrame request,answer;assert(LanFrame::make("NVIEW\t0\t0",request));
            assert(c.exchange(request,answer));
            if(phone)assert(answer.view()=="ERROR\tPHONE_ROLE_REJECTED");
            else assert(View::decodePage(answer.view()).has_value());
            done.store(true);
        });
        assert(wait([&]{return host.phase()==LanPhase::awaitingConsent;}));assert(host.approve());
        assert(wait([&]{return done.load();}));client.join();host.stop();assert(wait([&]{return host.done();}));
    }
    std::cout<<"ARSONLINK_NATIVE_VIEW_SUPPORT_ONLY_TLS_PASS\n";
}
