// SPDX-License-Identifier: AGPL-3.0-only
// Real host, real disk and asynchronous lanes; deterministic fake OS input
// and mixer scalar port. No JUCE device opening, app build or physical PCM.
#include "../src/midi/NativeMidiHost.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
static const DeviceIdentity info{"Test MIDI Controller","fixture:input"};
struct FakeDevice {
    static inline std::atomic<std::shared_ptr<EndpointInbox>> current;
    static inline std::atomic<bool> failScan{false};
    std::shared_ptr<EndpointInbox> inbox;
    ~FakeDevice(){if(inbox)inbox->closeAdmission();}
    DeviceReply failed(const DeviceJob& j){return {{},j.enable,false,false};}
    DeviceReply execute(const DeviceJob& j){
        if(failScan.exchange(false))return failed(j);
        const auto id=deviceBinding(info);
        if(j.enable==id&&sameDevice(j.expected,info)){
            inbox=std::make_shared<EndpointInbox>(id,j.generation);
            current.store(inbox);
        }
        return {{{id,info,inbox}},j.enable,!j.enable||bool(inbox)};
    }
};
struct FakeFeedback {
    static inline std::atomic<unsigned> sends{0};
    static inline std::atomic<uint32_t> last{0};
    static inline std::atomic<unsigned> motorWords{0};
    static inline const DeviceIdentity info{"LED controller","fixture:output"};
    uint64_t opened=0;
    FeedbackReply failed(const FeedbackJob& j){FeedbackReply r;r.kind=j.kind;r.generation=j.generation;return r;}
    FeedbackReply execute(const FeedbackJob& j){
        auto r=failed(j);r.ok=true;
        if(j.kind==FeedbackJob::Kind::scan){r.outputs.push_back({deviceBinding(info),info});r.output=opened;}
        else if(j.kind==FeedbackJob::Kind::open){opened=j.output;r.output=opened;}
        else if(j.kind==FeedbackJob::Kind::close){opened=0;}
        else if(j.kind==FeedbackJob::Kind::send&&j.fence->load()==j.generation){
            r.output=opened;r.sent=j.words;for(auto word:j.words){last=word;++sends;if((word&0xf0u)==0xe0u)++motorWords;}
        }else r.ok=false;
        return r;
    }
};
struct Engine {
    using MidiChannelId=uint64_t;
    MixerScalar scalar{1,2,3,1,0,false,false,false};unsigned writes=0,mainWrites=0;
    uint64_t channel=UINT64_MAX;
    bool surface=false;std::array<MixerScalar,8> extra{};
    uint64_t lastWrite=0;
    bool outputsOff=true;
    bool allOutputsDisarmed()const{return outputsOff;}
    uint64_t dryRoutingLabEpoch()const{return scalar.epoch;}
    uint64_t outputArmRevision()const{return scalar.graph;}
    std::optional<MixerScalar> nativeMidiScalar(uint64_t id){
        if(id==channel){auto s=scalar;s.mainHost=mainRole;return s;}
        if(surface&&id>=1&&id<=8){auto s=extra[id-1];s.epoch=scalar.epoch;s.graph=scalar.graph;s.roster=scalar.roster;return s;}
        return {};
    }
    bool globalFx=false,slotFx=false,mainRole=false;uint64_t insert=0;size_t slot=0;
    std::optional<MixerScalar> nativeMidiFxScalar(uint64_t id,Param p,uint64_t i){
        if(id!=channel)return {};
        auto s=scalar;
        if(p==Param::fxSlotBypass&&i&&i==insert){s.fxBypassAvailable=true;s.fxBypassed=slotFx;s.fxSlot=slot;return s;}
        if(p==Param::globalFxBypass&&!i){s.fxBypassAvailable=true;s.fxBypassed=globalFx;return s;}
        return {};
    }
    uint64_t edge=0,destination=0;float sendLevel=1;bool sendOn=false,monitorDestination=false;
    std::optional<MixerScalar> nativeMidiSendScalar(uint64_t id,uint64_t eid,uint64_t dest){
        if(id!=channel||!edge||eid!=edge||dest!=destination)return {};
        auto s=scalar;s.sendAvailable=true;s.sendLevel=sendLevel;s.sendOn=sendOn;return s;
    }
    bool parameterReady=false;
    Accepted fxState{.5,1};uint64_t fxSerial=0,fxGeneration=0;
    std::shared_ptr<std::atomic<uint64_t>> fxFence;
    static FxIdentity fxIdentity(){FxIdentity id;assert(FxIdentity::assign(id.parameter,"17")&&FxIdentity::assign(id.catalog,"fixture:vst3"));return id;}
    std::vector<FxParameterOption> nativeMidiFxParameterList(uint64_t id,uint64_t i,uint64_t ep,uint64_t rev,uint64_t roster){
        if(!parameterReady||id!=channel||i!=insert||ep!=scalar.epoch||rev!=scalar.graph||roster!=scalar.roster)return {};
        return {{fxIdentity(),"Cutoff",false}};
    }
    std::optional<Accepted> nativeMidiFxParameterRead(const Target& t,uint64_t ep,uint64_t rev,uint64_t roster){
        if(nativeMidiFxParameterList(t.channel,t.insert,ep,rev,roster).empty()||!(t.fx==fxIdentity())||t.param!=Param::fxParameter)return {};
        return fxState;
    }
    bool nativeMidiFxParameterWrite(const Target& t,uint64_t ep,uint64_t rev,uint64_t roster,double x,const std::shared_ptr<std::atomic<uint64_t>>& fence,uint64_t generation){
        if(!nativeMidiFxParameterRead(t,ep,rev,roster)||fence->load()!=generation)return false;
        fxFence=fence;fxGeneration=generation;fxState.pendingValue=x;fxState.pendingTicket=++fxSerial;++writes;return true;
    }
    void settleFx(){
        fxState.settledTicket=fxState.pendingTicket;fxState.pendingTicket=0;
        fxState.settledOk=fxFence&&fxFence->load()==fxGeneration;
        if(fxState.settledOk){fxState.value=fxState.pendingValue;fxState.settledValue=fxState.value;++fxState.revision;}
    }
    bool setNativeMidiMain(uint64_t ep,uint64_t rev,uint64_t id,Param p,double x){
        if(!mainRole||id!=channel||ep!=scalar.epoch||rev!=scalar.graph)return false;
        if(p==Param::fader)scalar.gain=gainFromTravel(x);else if(p==Param::mute)scalar.mute=x>=.5;else return false;
        ++writes;++mainWrites;return true;
    }
    bool setNativeInputGain(uint64_t,uint64_t,uint64_t,float g){++writes;scalar.trim=g;return true;}
    bool setNativeWireSumGain(uint64_t,uint64_t,uint64_t,float g){++writes;scalar.sum=g;return true;}
    bool setNativeWireGain(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t eid,float g){if(eid!=edge)return false;++writes;sendLevel=g;return true;}
    bool setNativeWireEnabled(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t eid,bool on){if(eid!=edge)return false;++writes;sendOn=on;return true;}
    bool setGlobalFxBypassed(uint64_t ep,uint64_t rev,bool b){if(ep!=scalar.epoch||rev!=scalar.graph)return false;++writes;globalFx=b;return true;}
    bool setNativeMidiFxSlot(uint64_t ep,uint64_t rev,uint64_t id,size_t s,uint64_t i,bool b){
        if(ep!=scalar.epoch||rev!=scalar.graph||id!=channel||s!=slot||i!=insert||!i)return false;
        ++writes;slotFx=b;return true;
    }
    bool bypassNativeFxRack(uint64_t ep,uint64_t rev,uint64_t id,bool bypass){
        if(ep!=scalar.epoch||rev!=scalar.graph||id!=channel||!scalar.rackBypassAvailable)return false;
        ++writes;scalar.rackBypassed=bypass;return true;
    }
    bool setNativeInputMix(uint64_t ep,uint64_t rev,uint64_t id,float g,float p){
        if(ep!=scalar.epoch||rev!=scalar.graph)return false;
        auto* s=id==channel?&scalar:surface&&id>=1&&id<=8?&extra[id-1]:nullptr;
        if(!s)return false;
        ++writes;lastWrite=id;s->gain=g;s->pan=p;return true;
    }
    bool setNativeBusMix(uint64_t ep,uint64_t rev,uint64_t id,float g,float p){return setNativeInputMix(ep,rev,id,g,p);}
    bool setNativeInputMuteSolo(uint64_t ep,uint64_t rev,uint64_t id,bool m,bool s){
        if(ep!=scalar.epoch||rev!=scalar.graph||id!=channel)return false;
        ++writes;scalar.mute=m;scalar.solo=s;return true;
    }
    bool setNativeBusMuteSolo(uint64_t ep,uint64_t rev,uint64_t id,bool m,bool s){return setNativeInputMuteSolo(ep,rev,id,m,s);}
    bool pflReady=false;
};
static juce::var snapshot(Engine& e){
    auto o=object(),g=object(),d=object(),c=object(),s=object(),row=object();
    put(d,"epoch",token(e.scalar.epoch));put(g,"revision",token(e.scalar.graph));put(g,"rosterRevision",token(e.scalar.roster));
    put(s,"authority","CHANNEL_ID");put(c,"callbackOwnsChannelIds",true);
    juce::Array<juce::var> ops;for(const char* op:{"SET_FADER","SET_PAN","SET_MUTE","SET_SOLO"})ops.add(juce::var(op));
    if(e.scalar.trimAvailable)ops.add("SET_INPUT_GAIN");
    if(e.scalar.sumAvailable)ops.add("SET_WIRE_SUM_GAIN");
    if(e.edge){ops.add("SET_WIRE_GAIN");ops.add("SET_SEND_ENABLED");}
    put(c,"supportedOps",juce::var(ops));put(g,"capabilities",c);
    put(row,"id",token(e.channel));put(row,"name","Vocal");put(row,"role",e.mainRole?"MAIN":"INPUT");
    if(e.mainRole)put(o,"globalFxBypassed",e.globalFx);
    if(e.scalar.rackBypassAvailable)put(row,"fxRackBypassed",e.scalar.rackBypassed);
    if(e.insert){auto fx=object();put(fx,"id","g5c-"+token(e.insert));put(fx,"name","Test FX");put(fx,"bypassed",e.slotFx);
        juce::Array<juce::var> list;list.add(fx);put(row,"inserts",juce::var(list));}
    juce::Array<juce::var> rows;rows.add(row);
    if(e.surface)for(uint64_t i=1;i<=8;++i){auto x=object();put(x,"id",token(i));put(x,"name","Input "+token(i));put(x,"role","INPUT");rows.add(x);}
    if(e.edge){auto x=object();put(x,"id",token(e.destination));put(x,"name",e.monitorDestination?"MONITOR":"Send target");put(x,"role",e.monitorDestination?"MONITOR":"GROUP");rows.add(x);
        auto wire=object();put(wire,"edgeId",token(e.edge));put(wire,"from",token(e.channel));put(wire,"to",token(e.destination));put(wire,"primaryOutput",false);
        juce::Array<juce::var> wires;wires.add(wire);put(g,"edges",juce::var(wires));}
    put(g,"channels",juce::var(rows));
    if(e.pflReady){
        auto pfl=object();put(pfl,"selectable",true);put(pfl,"deviceEpoch",token(e.scalar.epoch));
        put(pfl,"graphRevision",token(e.scalar.graph));
        juce::Array<juce::var> eligible;eligible.add(token(e.channel));put(pfl,"eligible",juce::var(eligible));
        put(o,"nativePfl",pfl);
    }
    put(o,"graph",g);put(o,"device",d);put(o,"mixerSession",s);return o;
}
struct Rig {
    BasicNativeMidiHost<FakeDevice,MappingStore,FakeFeedback> host;
    Engine e;juce::String uuid="11111111-2222-4333-8444-555555555555";
    uint64_t now=1,workspace=1,serial=0;bool allowed=true,hold=false;
    juce::var view;std::vector<juce::var> acks;
    std::vector<armix::midi::ActionOption> actionOptions;
    std::vector<armix::midi::Param> fired;
    explicit Rig(juce::File home):host(home){}
    void tick(){
        now+=10;host.tick(e,uuid,workspace,allowed,now,hold);for(const auto& a:host.takeActions())if(host.actionCurrent(a))fired.push_back(a.target.param);host.observe(snapshot(e),e,actionOptions);
        if(auto p=host.projection();p.isObject())view=p;
        for(auto a:host.takeAcks())acks.push_back(a);
    }
    template<class F> void until(F f){
        for(int i=0;i<1500;++i){tick();if(f())return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        std::cerr<<"Host failed to converge: "<<juce::JSON::toString(view).toStdString()<<std::endl;
        assert(false);
    }
    void cmd(const char* action,juce::var payload=object()){
        auto r=object();put(r,"schemaVersion",1);put(r,"requestId",token(++serial));put(r,"action",action);
        put(r,"expectedSessionId",view.getProperty("session","0"));
        put(r,"expectedContextEpoch",view.getProperty("context","0"));put(r,"expectedMappingRevision",view.getProperty("revision","0"));put(r,"payload",payload);
        host.intent(r,now);
    }
    juce::var target(const char* op){
        const auto a=view.getProperty("targets",{});if(const auto* rows=a.getArray())for(const auto& r:*rows)
            if(r.getProperty("operation",{}).toString()==op&&bool(r.getProperty("admitted",false)))return r.getProperty("id",{});
        return {};
    }
    bool ready(){
        const auto a=view.getProperty("devices",{});const auto* rows=a.getArray();
        return rows&&rows->size()==1&&bool((*rows)[0].getProperty("enabled",false));
    }
    unsigned mappings(){const auto a=view.getProperty("mappings",{});const auto* rows=a.getArray();return rows?unsigned(rows->size()):0;}
    bool phase(const char* p){return view.getProperty("phase",{}).toString()==p;}
    void enable(){
        auto p=object();put(p,"device",token(deviceBinding(info)));cmd("enable",p);until([&]{return ready();});
    }
    void learn(const char* op){
        auto p=object();put(p,"target",target(op));cmd("learn",p);until([&]{return phase("armed");});
    }
    void cc(uint8_t value){auto q=FakeDevice::current.load();const uint8_t bytes[]{0xb0,7,value};assert(q&&q->capture(bytes,3));}
    void packet(uint8_t status,uint8_t a,uint8_t b){auto q=FakeDevice::current.load();const uint8_t bytes[]{status,a,b};assert(q&&q->capture(bytes,3));}
    void note(uint8_t value){auto q=FakeDevice::current.load();const uint8_t bytes[]{0x90,48,value};assert(q&&q->capture(bytes,3));}
    void start(){
        cmd("list");
        until([&]{const auto a=view.getProperty("devices",{});return !target("SET_FADER").isVoid()&&a.getArray()&&a.getArray()->size()==1;});
        enable();
        assert(host.hasReadyInput());
    }
};
int main(){
    const auto home=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("arsonmix-midi-host","",false);
    assert(home.createDirectory().wasOk());
    {
        Rig r(home);r.start();
        auto unavailable=object();put(unavailable,"target",r.target("SET_FADER"));put(unavailable,"device",token(999));
        r.cmd("learn",unavailable);r.tick();assert(r.phase("idle")&&!r.acks.empty()&&!bool(r.acks.back().getProperty("ok",false)));
        auto input=object();put(input,"target",r.target("SET_FADER"));put(input,"device",token(deviceBinding(info)));
        r.cmd("learn",input);r.until([&]{return r.phase("armed");});
        r.cc(20);r.cc(30);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        assert(r.e.writes==0&&r.e.scalar.gain==1);
        assert(home.getChildFile("midi-local-sessions").getChildFile(r.uuid+".json").existsAsFile());
        r.now+=200;r.tick();r.cc(80);r.cc(100);r.tick();assert(r.e.scalar.gain==1);
        r.cc(110);r.tick();assert(r.e.scalar.gain>1);
        r.learn("SET_MUTE");r.note(127);r.note(0);r.until([&]{return r.mappings()==2&&r.phase("idle");});
        assert(!r.e.scalar.mute);r.note(127);r.tick();assert(r.e.scalar.mute);
        r.note(0);r.tick();
        const auto before=r.e.scalar.gain;r.learn("SET_PAN");r.cc(40);r.cc(50);
        r.until([&]{return r.phase("candidate");});assert(r.e.scalar.gain==before&&r.e.scalar.pan==0);
        // A forgotten conflict prompt expires, without replacing either map.
        r.now+=30001;r.tick();assert(r.phase("idle")&&r.mappings()==2);
        assert(r.view.getProperty("message",{}).toString().contains("timed out"));
        // Old queued fader event during temporary device/graph transition
        // must be discarded without closing the MIDI port or altering gain.
        r.cc(127);r.allowed=false;r.tick();r.allowed=true;r.tick();
        assert(r.e.scalar.gain==before&&r.ready());
        const auto old=r.uuid;r.uuid="aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee";++r.workspace;
        r.until([&]{return !r.target("SET_FADER").isVoid()&&r.mappings()==0;});
        r.note(127);r.tick();assert(r.e.scalar.mute);
        r.uuid=old;++r.workspace;r.until([&]{return r.mappings()==2;});
        r.host.shutdown();
    }
    {
        Rig r(home);r.start();assert(r.mappings()==2);
        r.note(0);r.note(127);r.tick();assert(r.e.scalar.mute);
        const auto path=home.getChildFile("midi-local-sessions").getChildFile(r.uuid+".json");
        const auto before=path.loadFileAsString();
        MappingStore store;StoreJob bad{home,r.uuid,99,MappingTicket{1,99,1,0},Registry{},Identities{}};
        assert(!store.execute(bad).ok&&path.loadFileAsString()==before);
        assert(!store.execute(StoreJob{home,"../bad",99,{},Registry{},Identities{}}).ok);
        // Enumeration failure is not physical disconnect. The healthy
        // controller must remain admitted and able to operate.
        FakeDevice::failScan.store(true);r.now+=1100;
        r.until([&]{return !FakeDevice::failScan.load();});
        for(int i=0;i<8;++i){r.tick();std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(r.ready()&&r.host.hasReadyInput());r.note(0);r.note(127);r.tick();assert(!r.e.scalar.mute);
        // Simulate more than the descriptor capacity of cumulative channel
        // replacement while preserving the two existing orphan mappings.
        const auto first=r.target("SET_FADER").toString();
        for(uint64_t i=1;i<=530;++i){
            r.e.channel=i;++r.e.scalar.graph;++r.e.scalar.roster;r.tick();
            assert(!r.target("SET_FADER").isVoid()&&r.target("SET_FADER").toString()!=first);
            const auto rows=r.view.getProperty("targets",{});assert(rows.getArray()&&rows.getArray()->size()<=6);
            assert(r.mappings()==2);
        }
        // Stale descriptor id cannot resolve to a replacement channel.
        auto payload=object();put(payload,"target",first);r.cmd("learn",payload);r.tick();assert(r.phase("idle"));
    }
    // Real host and disk: binary rack mapping survives a workspace reload.
    const juce::String rackUuid="eeeeeeee-bbbb-4ccc-8ddd-eeeeeeeeeeee";
    {
        Rig r(home);r.uuid=rackUuid;r.e.scalar.rackBypassAvailable=true;r.start();
        assert(!r.target("SET_FX_RACK_BYPASS").isVoid());
        r.learn("SET_FX_RACK_BYPASS");r.note(127);r.note(0);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});
        assert(r.e.writes==0&&!r.e.scalar.rackBypassed);
        r.note(127);r.tick();assert(r.e.scalar.rackBypassed&&r.e.writes==1);
        r.note(127);r.tick();assert(r.e.writes==1);
        r.note(0);r.tick();r.note(127);r.tick();assert(!r.e.scalar.rackBypassed&&r.e.writes==2);
        r.host.shutdown();
    }
    {
        Rig r(home);r.uuid=rackUuid;r.e.scalar.rackBypassAvailable=true;r.start();assert(r.mappings()==1);
        r.note(0);r.tick();r.note(127);r.tick();assert(r.e.scalar.rackBypassed);
        r.e.scalar.rackBypassAvailable=false;r.tick();
        assert(r.target("SET_FX_RACK_BYPASS").isVoid());
        r.note(0);r.note(127);r.tick();assert(r.e.writes==1);
    }
    const juce::String insertUuid="dddddddd-bbbb-4ccc-8ddd-eeeeeeeeeeee";
    {
        Rig r(home);r.uuid=insertUuid;r.e.insert=42;r.start();r.learn("SET_FX_SLOT_BYPASS");
        r.note(127);r.note(0);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        assert(!r.e.slotFx&&r.e.writes==0);
        r.note(127);r.tick();assert(r.e.slotFx&&r.e.writes==1);
        r.note(0);r.tick();r.e.slot=3;r.note(127);r.tick();assert(!r.e.slotFx&&r.e.writes==2);
        r.note(0);r.tick();r.e.insert=43;r.tick();r.note(127);r.tick();assert(r.e.writes==2);
        r.host.shutdown();
    }
    {
        Rig r(home);r.uuid=insertUuid;r.e.insert=42;r.e.slot=2;r.start();assert(r.mappings()==1);
        r.note(0);r.tick();r.note(127);r.tick();assert(r.e.slotFx&&r.e.writes==1);
    }
    {
        Rig r(home);r.uuid="cccccccc-bbbb-4ccc-8ddd-eeeeeeeeeeee";r.start();
        r.e.mainRole=true;++r.e.scalar.roster;r.tick();
        assert(!r.target("SET_GLOBAL_FX_BYPASS").isVoid()&&!r.target("SET_FADER").isVoid()&&
               !r.target("SET_MUTE").isVoid()&&r.target("SET_PAN").isVoid()&&r.target("SET_SOLO").isVoid());
        r.learn("SET_GLOBAL_FX_BYPASS");r.note(127);r.note(0);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});
        assert(!r.e.globalFx&&r.e.writes==0);
        r.note(127);r.tick();assert(r.e.globalFx&&r.e.writes==1&&!r.e.slotFx&&!r.e.scalar.rackBypassed);
        r.note(0);r.tick();r.note(127);r.tick();assert(!r.e.globalFx&&r.e.writes==2);
    }
    // Banked surface uses the ordered accepted inputs, not a fixed channel
    // ordinal. Page changes fence queued input; partial bank has one slot.
    {
        Rig r(home);r.uuid="aaaaaaaa-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.surface=true;r.start();
        auto page=[&](int n){auto p=object();put(p,"page",n);put(p,"enabled",true);r.cmd("bank",p);r.until([&]{return bool(r.view.getProperty("bankEnabled",false))&&int(r.view.getProperty("bankPage",{}))==n;});};
        auto slot=[&](int n){const auto targets=r.view.getProperty("targets",{});for(const auto& t:*targets.getArray())if(int(t.getProperty("bankSlot",0))==n&&t.getProperty("operation",{}).toString()=="SET_FADER"&&bool(t.getProperty("admitted",false)))return t.getProperty("id",{});return juce::var{};};
        page(0);assert(int(r.view.getProperty("bankCount",{}))==2&&!slot(8).isVoid());
        auto learn=object();put(learn,"target",slot(1));put(learn,"mode",1);r.cmd("learn",learn);r.until([&]{return r.phase("armed");});
        r.cc(1);r.cc(1);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.now+=200;r.tick();r.cc(1);r.cc(1);r.tick();assert(r.e.writes==1&&r.e.lastWrite==r.e.channel);
        // Old queued input cannot operate page 2.
        r.cc(1);page(1);assert(slot(2).isVoid()&&r.e.writes==1);
        r.cc(1);r.tick();assert(r.e.writes==2&&r.e.lastWrite==8);
        r.host.shutdown();
    }
    {
        Rig r(home);r.uuid="aaaaaaaa-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.surface=true;r.start();
        assert(r.mappings()==1&&bool(r.view.getProperty("bankEnabled",false)));
        r.cc(1);r.tick();assert(r.e.lastWrite==r.e.channel);
    }
    {
        Rig r(home);r.uuid="cccccccc-aaaa-4ccc-8ddd-eeeeeeeeeeee";
        r.e.edge=42;r.e.destination=99;r.e.scalar.trimAvailable=true;r.e.scalar.sumAvailable=true;r.start();
        assert(!r.target("SET_INPUT_GAIN").isVoid()&&!r.target("SET_WIRE_SUM_GAIN").isVoid()&&!r.target("SET_WIRE_GAIN").isVoid());
        r.learn("SET_SEND_ENABLED");r.note(127);r.note(0);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.note(127);r.tick();assert(r.e.sendOn&&r.e.writes==1);
        r.note(0);r.tick();r.e.destination=100;r.tick();r.note(127);r.tick();assert(r.e.writes==1); // no retarget
    }
    // A real MONITOR destination is not a synthetic fader; its existing
    // EdgeId SEND enable uses the exact same native owner as GROUP sends.
    {
        Rig r(home);r.uuid="cccccccc-dddd-4ccc-8ddd-eeeeeeeeeeee";
        r.e.edge=43;r.e.destination=101;r.e.monitorDestination=true;r.start();
        assert(!r.target("SET_WIRE_GAIN").isVoid()&&!r.target("SET_SEND_ENABLED").isVoid());
        const auto targets=r.view.getProperty("targets",{});
        bool monitorSend=false;
        for(const auto& t:*targets.getArray()){
            const auto label=t.getProperty("label",{}).toString();
            if(label.contains("MONITOR")){
                const auto op=t.getProperty("operation",{}).toString();
                assert(op=="SET_WIRE_GAIN"||op=="SET_SEND_ENABLED");
                monitorSend=true;
            }
        }
        assert(monitorSend);
        r.learn("SET_SEND_ENABLED");r.note(127);r.note(0);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.note(127);r.tick();assert(r.e.sendOn&&r.e.writes==1);
        r.note(0);r.tick();r.e.destination=102;r.tick();r.note(127);r.tick();assert(r.e.writes==1);
    }
    // The selected-channel layer uses a real ChannelId and fences the
    // previous gesture, with fixed assignments still authoritative.
    {
        Rig r(home);r.uuid="abcdefab-1234-4234-8234-abcdefabcdef";r.e.surface=true;r.start();
        auto choose=[&](uint64_t id){auto p=object();put(p,"channel",token(id));r.cmd("selectChannel",p);r.until([&]{return r.view.getProperty("selectedChannel",{}).toString()==token(id);});};
        auto slot=[&](){
            const auto targets=r.view.getProperty("targets",{});
            for(const auto& t:*targets.getArray()){
                if(bool(t.getProperty("selectedScope",false))&&t.getProperty("operation",{}).toString()=="SET_FADER"&&bool(t.getProperty("admitted",false)))
                    return t.getProperty("id",{});
            }
            return juce::var{};
        };
        choose(1);assert(!slot().isVoid());
        auto p=object();put(p,"target",slot());put(p,"mode",1);r.cmd("learn",p);r.until([&]{return r.phase("armed");});
        r.cc(1);r.cc(1);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.now+=200;r.tick();r.cc(1);r.tick();assert(r.e.writes==1&&r.e.lastWrite==1);
        r.cc(1);choose(2);assert(r.e.writes==1);
        r.cc(1);r.tick();assert(r.e.writes==2&&r.e.lastWrite==2);
        choose(0);r.cc(1);r.tick();assert(r.e.writes==2);
        auto follow=object();put(follow,"enabled",true);put(follow,"channel",token(1));r.cmd("followSelection",follow);
        r.until([&]{return bool(r.view.getProperty("followSelection",false));});
        const auto lease=r.view.getProperty("followToken",{});
        auto event=object();put(event,"followToken",lease);put(event,"channel",token(2));
        r.cc(1);r.cmd("selectionChanged",event);
        r.until([&]{return r.view.getProperty("selectedChannel",{}).toString()=="2";});assert(r.e.writes==2);
        r.cc(1);r.tick();assert(r.e.writes==3&&r.e.lastWrite==2);
        put(event,"channel",token(0));r.cmd("selectionChanged",event);r.tick();
        r.cc(1);r.tick();assert(r.e.writes==3);
        choose(0);r.tick();assert(!bool(r.view.getProperty("followSelection",true)));
        put(event,"channel",token(1));r.cmd("selectionChanged",event);r.tick();assert(r.view.getProperty("selectedChannel",{}).toString()=="0");
        choose(1);auto bank=object();put(bank,"enabled",true);put(bank,"page",0);r.cmd("bank",bank);
        r.until([&]{return bool(r.view.getProperty("bankEnabled",false));});
        r.cc(1);r.tick();assert(r.e.writes==3);
        juce::var saved;assert(MappingStore::portableSnapshot(home,r.uuid,saved));
        StoreReply read;assert(MappingStore::decode(saved,StoreJob{{},r.uuid,2,{},Registry{},Identities{}},read));
        assert(read.rows.entries().size()==1&&read.rows.entries().front().target.selected);
    }
    // Same physical CC reused across exclusive layers. Pin replacement
    // requires explicit adoption and matching stable parameter identity.
    {
        Rig r(home);r.uuid="abcfefab-1234-4234-8234-abcdefabcdef";r.e.insert=42;r.e.parameterReady=true;r.e.surface=true;r.start();
        auto pin=object();put(pin,"target",r.target("SET_FX_SLOT_BYPASS"));r.cmd("focusFx",pin);
        r.until([&]{return r.view.getProperty("focusedFxLabel","").toString().isNotEmpty()&&!r.target("SET_FX_PARAMETER").isVoid();});
        auto capture=object();put(capture,"target",r.target("SET_FX_PARAMETER"));put(capture,"mode",1);r.cmd("learn",capture);r.until([&]{return r.phase("armed");});
        r.cc(1);r.cc(1);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.now+=200;r.tick();r.cc(1);r.tick();assert(r.e.writes==1);r.e.settleFx();r.tick();
        auto prior=r.e.writes;r.e.insert=43;++r.e.scalar.roster;r.tick();
        r.cc(1);r.tick();assert(r.e.writes==prior);
        assert(r.view.getProperty("focusedFxLabel","").toString().isEmpty());
        put(pin,"target",r.target("SET_FX_SLOT_BYPASS"));r.cmd("focusFx",pin);
        r.until([&]{return r.view.getProperty("focusedFxLabel","").toString().isNotEmpty()&&!r.target("SET_FX_PARAMETER").isVoid();});
        r.cc(1);r.tick();assert(r.e.writes==prior+1);r.e.settleFx();r.tick();
        auto layerCmd=object();put(layerCmd,"channel",token(1));r.cmd("selectChannel",layerCmd);
        r.until([&]{return r.view.getProperty("selectedChannel",{}).toString()=="1";});
        const auto targets=r.view.getProperty("targets",{});juce::var selected;
        for(const auto& t:*targets.getArray()){
            if(bool(t.getProperty("selectedScope",false))&&t.getProperty("operation",{}).toString()=="SET_FADER"&&bool(t.getProperty("admitted",false)))selected=t.getProperty("id",{});
        }
        assert(!selected.isVoid());put(capture,"target",selected);r.cmd("learn",capture);r.until([&]{return r.phase("armed");});
        r.cc(1);r.cc(1);r.until([&]{return r.mappings()==2&&r.phase("idle");});
        r.now+=200;r.tick();r.cc(1);r.tick();assert(r.e.writes==prior+2&&r.e.lastWrite==1);
        put(pin,"target",r.target("SET_FX_SLOT_BYPASS"));r.cmd("focusFx",pin);
        r.until([&]{return r.view.getProperty("focusedFxLabel","").toString().isNotEmpty();});
        r.cc(1);r.tick();assert(r.e.writes==prior+3);
    }
    // A reusable profile is explicitly rebound to an enabled controller;
    // save/load never writes mixer controls or replaces fixed mappings.
    {
        Rig r(home);r.uuid="aaaaaaaa-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.surface=true;r.start();
        auto p=object();put(p,"device",token(deviceBinding(info)));put(p,"name","Eight channel");r.cmd("profileSave",p);
        r.until([&]{return r.view.getProperty("profileNames",{}).isArray()&&r.view.getProperty("profileNames",{}).getArray()->size()==1;});
        assert(r.e.writes==0&&r.acks.back().getProperty("ok",false)==juce::var(true));
    }
    {
        Rig r(home);r.uuid="aaaaaaaa-aaaa-4ccc-8ddd-eeeeeeeeeeee";r.e.surface=true;r.start();
        r.until([&]{return r.view.getProperty("profileNames",{}).isArray()&&r.view.getProperty("profileNames",{}).getArray()->size()==1;});
        auto p=object();put(p,"device",token(deviceBinding(info)));put(p,"name","Eight channel");r.cmd("profileLoad",p);
        r.until([&]{return r.mappings()==1&&bool(r.view.getProperty("bankEnabled",false));});
        assert(r.e.writes==0);r.cc(1);r.tick();assert(r.e.writes==1&&r.e.lastWrite==r.e.channel);
    }
    // MCU edge state survives a context fence, but old actions never replay.
    {
        McuSurface mcu;mcu.attach(1,1,0);
        auto note=[&](uint64_t seq,uint8_t key,uint8_t velocity){
            return mcu.receive(Packet{1,1,seq,0x90,key,velocity});
        };
        auto first=note(1,0x2f,127);assert(first&&first->kind==McuKind::bank);
        mcu.fence(2);
        assert(!note(2,0x2f,127)); // queued repeat
        assert(!note(3,0x2f,127)); // fresh repeat, still held
        mcu.fence(4);
        assert(!note(4,0x2f,0)); // pre-fence release updates level only
        auto next=note(5,0x2f,127);assert(next&&next->kind==McuKind::bank);
        mcu.fence(7);
        assert(!note(6,0x10,127)); // old mute press is never dispatched
        assert(!note(7,0x10,127));
        assert(!note(8,0x10,127)); // held across fence
        assert(!note(9,0x10,0));
        auto mute=note(10,0x10,127);assert(mute&&mute->kind==McuKind::mute);
    }
    // MCU short-message subset with a dedicated input and actual accepted
    // readback. Motor/echo cannot write gain without a touch gesture.
    {
        Rig r(home);r.uuid="abcdefff-1234-4234-8234-abcdefabcdef";r.e.surface=true;r.start();
        r.until([&]{const auto outputs=r.view.getProperty("feedback",{}).getProperty("outputs",{});return outputs.isArray()&&!outputs.getArray()->isEmpty();});
        const auto initial=FakeFeedback::motorWords.load();
        auto p=object();put(p,"enabled",true);put(p,"device",token(deviceBinding(info)));put(p,"output",token(deviceBinding(FakeFeedback::info)));put(p,"protocol","mcu");r.cmd("feedback",p);
        r.until([&]{return bool(r.view.getProperty("feedback",{}).getProperty("ready",false));});
        r.until([&]{return FakeFeedback::motorWords.load()>initial;});
        r.packet(0xe0,0,60);r.tick();assert(r.e.writes==0);
        r.packet(0x90,0x68,127);r.packet(0xe0,0,60);r.tick();assert(r.e.writes==1&&r.e.lastWrite==r.e.channel);
        r.packet(0x90,0x2f,127);r.tick();assert(int(r.view.getProperty("bankPage",0))==1);
        r.packet(0xe0,0,70);r.tick();assert(r.e.writes==1);
        r.packet(0x80,0x68,0);r.packet(0x90,0x68,127);r.packet(0xe0,0,70);r.tick();assert(r.e.writes==2&&r.e.lastWrite==8);
        r.packet(0x80,0x68,0);r.tick();r.packet(0xe0,0,80);r.tick();assert(r.e.writes==2);
        put(p,"enabled",false);r.cmd("feedback",p);r.until([&]{return !bool(r.view.getProperty("feedback",{}).getProperty("active",true));});
        FakeFeedback::sends.store(0);FakeFeedback::last.store(0);
    }
    // Isolated MIDI OUT worker: selection is explicit, actual sends are
    // acknowledged, repeated snapshots are coalesced, removed LED clears.
    {
        FeedbackService<FakeFeedback> feedback;uint64_t now=0;bool on=true,exists=true;
        auto collect=[&](uint64_t binding,uint8_t channel){assert(binding==1&&channel==15);
            return exists?std::vector<uint32_t>{feedbackWord({1,0,48,Family::note},channel,on)}:std::vector<uint32_t>{};};
        auto until=[&](auto pred){for(int i=0;i<2000;++i){now+=10;feedback.tick(now,true,collect);if(pred())return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}assert(false);};
        until([&]{return feedback.outputs().size()==1;});
        assert(feedback.configure(1,deviceBinding(FakeFeedback::info),15,"1")&&feedback.reservedChannel()==15);
        until([&]{return feedback.ready();});assert(feedback.takeCompletion()->second);
        until([&]{return FakeFeedback::sends.load()>=1;});
        assert(FakeFeedback::last.load()==(0x9fu|(48u<<8)|(127u<<16)));
        const auto first=FakeFeedback::sends.load();
        for(int i=0;i<60;++i){now+=10;feedback.tick(now,true,collect);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
        assert(FakeFeedback::sends.load()==first);
        exists=false;until([&]{return FakeFeedback::sends.load()>first;});assert(FakeFeedback::last.load()==(0x9fu|(48u<<8)));
        assert(feedback.disable("2"));until([&]{return feedback.reservedChannel()<0;});
        assert(feedback.takeCompletion()->second&&!feedback.ready());
    }
    {
        Rig r(home);r.uuid="dddddddd-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.mainRole=true;r.start();
        assert(!r.target("SET_FADER").isVoid()&&!r.target("SET_MUTE").isVoid()&&r.target("SET_PAN").isVoid());
        r.learn("SET_MUTE");r.note(127);r.note(0);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.note(127);r.tick();assert(r.e.scalar.mute&&r.e.writes==1&&r.e.mainWrites==1);
        r.note(0);r.tick();
        r.learn("SET_FADER");r.cc(20);r.cc(30);r.until([&]{return r.mappings()==2&&r.phase("idle");});
        assert(r.e.scalar.gain==1&&r.e.mainWrites==1);
        r.now+=200;r.tick();r.cc(80);r.cc(100);r.tick();assert(r.e.scalar.gain==1);
        r.cc(110);r.tick();assert(r.e.scalar.gain>1&&r.e.writes==2&&r.e.mainWrites==2&&r.e.scalar.mute);
        r.e.mainRole=false;++r.e.scalar.roster;r.tick();
        assert(r.target("SET_GLOBAL_FX_BYPASS").isVoid());
    }
    // Explicit isolated FX parameter browser, queued versus accepted
    // readback, generation fence, and durable stable ParamID restoration.
    {
        Rig r(home);r.uuid="eeeeeeee-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.parameterReady=true;r.e.insert=42;r.start();
        assert(r.target("SET_FX_PARAMETER").isVoid());
        auto browse=object();put(browse,"target",r.target("SET_FX_SLOT_BYPASS"));r.cmd("fxBrowse",browse);
        r.until([&]{return !r.target("SET_FX_PARAMETER").isVoid();});
        auto learn=object();put(learn,"target",r.target("SET_FX_PARAMETER"));put(learn,"mode",1);r.cmd("learn",learn);
        r.until([&]{return r.phase("armed");});r.cc(1);r.cc(1);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});r.now+=200;r.tick();
        r.cc(1);r.tick();assert(r.e.fxState.value==.5&&r.e.writes==1);
        r.cc(1);r.tick();assert(std::abs(r.e.fxState.pendingValue-(.5+2./127.))<1e-9);
        r.e.settleFx();r.tick();assert(r.e.fxState.settledOk);
        r.cc(1);r.tick();const auto prior=r.e.fxState.value;
        ++r.workspace;r.tick();r.e.settleFx();assert(!r.e.fxState.settledOk&&r.e.fxState.value==prior);
    }
    {
        Rig r(home);r.uuid="eeeeeeee-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.parameterReady=true;r.e.insert=42;r.start();
        assert(r.mappings()==1&&!r.target("SET_FX_PARAMETER").isVoid());
        r.cc(1);r.tick();assert(r.e.writes==1);
        r.e.settleFx();r.e.insert=43;r.tick();r.cc(1);r.tick();assert(r.e.writes==1);
    }
    // One-shot actions never toggle a mixer scalar or fire on note release.
    {
        Rig r(home);r.uuid="bbbbbbbb-cccc-4ccc-8ddd-eeeeeeeeeeef";
        r.e.mainRole=true;r.actionOptions={{armix::midi::Param::panic,0,"PANIC"}};
        r.start();r.learn("PANIC_MUTE");r.note(127);r.note(0);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.note(127);r.tick();assert(r.fired.size()==1&&r.fired.back()==armix::midi::Param::panic);
        r.note(127);r.tick();assert(r.fired.size()==1);
        r.note(0);r.tick();r.note(127);r.tick();assert(r.fired.size()==2);
    }
    // Native strip PFL can be learned only for the live accepted identity.
    {
        Rig r(home);r.uuid="bbbbbbbb-cccc-4ccc-8ddd-eeeeeeeeeedf";
        r.e.pflReady=true;r.start();
        const auto pfl=snapshot(r.e).getProperty("nativePfl",{});
        assert(midiPflEligible(pfl,r.e.scalar.epoch,r.e.scalar.graph,r.e.channel));
        assert(!midiPflEligible(pfl,r.e.scalar.epoch,r.e.scalar.graph+1,r.e.channel));
        r.learn("SET_PFL");r.note(127);r.note(0);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.note(127);r.tick();assert(r.fired.size()==1&&r.fired.back()==Param::pflToggle);
        r.note(127);r.tick();assert(r.fired.size()==1&&r.e.writes==0);
        r.note(0);r.tick();r.e.pflReady=false;r.tick();r.note(127);r.tick();
        assert(r.fired.size()==1&&r.target("SET_PFL").isVoid());
        juce::var saved;assert(MappingStore::portableSnapshot(home,r.uuid,saved));
        StoreReply read;assert(MappingStore::decode(saved,StoreJob{{},r.uuid,2,{},Registry{},Identities{}},read));
        assert(read.rows.entries().size()==1&&read.rows.entries().front().target.param==Param::pflToggle);
    }
    // Show UUID persists, an unsafe recall is ignored and a renamed or
    // replaced Show never resolves by its display label.
    {
        Rig r(home);r.uuid="bcccccbb-cccc-4ccc-8ddd-eeeeeeeeeeee";r.e.mainRole=true;
        ShowIdentity show{};assert(FxIdentity::assign(show,"12345678-1234-4234-8234-123456789abc"));
        r.actionOptions={{Param::showRecall,0,"Show · Sunday",show},{Param::streamArm,0,"STREAM Arm"},{Param::streamDisarm,0,"STREAM Disarm"}};
        r.start();assert(!r.target("STREAM_ARM").isVoid()&&!r.target("STREAM_DISARM").isVoid());
        r.cmd("showBrowse");assert(r.host.takeShowBrowse());r.tick();
        r.learn("SHOW_RECALL");r.note(127);r.note(0);
        r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.e.outputsOff=false;r.note(127);r.tick();assert(r.fired.empty());
        r.note(0);r.tick();r.e.outputsOff=true;r.note(127);r.tick();assert(r.fired.size()==1&&r.fired.back()==Param::showRecall);
        r.note(0);r.tick();assert(FxIdentity::assign(r.actionOptions[0].show,"12345678-1234-4234-8234-123456789abd"));
        r.tick();r.note(127);r.tick();assert(r.fired.size()==1);
        juce::var saved;assert(MappingStore::portableSnapshot(home,r.uuid,saved));
        StoreReply read;assert(MappingStore::decode(saved,StoreJob{{},r.uuid,2,{},Registry{},Identities{}},read));
        assert(read.rows.entries().size()==1&&read.rows.entries().front().target.show==show);
    }
    // Response configuration is a durable edit, not a physical Learn.
    {
        Rig r(home);r.uuid="bbbbbbbb-cccc-4ccc-8ddd-eeeeeeeeeeee";r.start();
        r.learn("SET_FADER");r.cc(20);r.cc(60);r.until([&]{return r.mappings()==1&&r.phase("idle");});
        r.now+=200;r.tick();
        auto p=object();const auto rows=r.view.getProperty("mappings",{});put(p,"mapping",rows.getArray()->getReference(0).getProperty("id",{}));
        put(p,"mode",1);put(p,"low",20);put(p,"high",80);put(p,"inverted",true);
        r.cmd("configure",p);
        r.until([&]{const auto list=r.view.getProperty("mappings",{});return int(list.getArray()->getReference(0).getProperty("low",0))==20;});
        assert(r.e.writes==0&&bool(r.acks.back().getProperty("ok",false)));
    }
    {
        Rig r(home);r.uuid="bbbbbbbb-cccc-4ccc-8ddd-eeeeeeeeeeee";r.start();
        const auto rows=r.view.getProperty("mappings",{});const auto m=rows.getArray()->getReference(0);
        assert(int(m.getProperty("low",0))==20&&int(m.getProperty("high",0))==80&&bool(m.getProperty("inverted",false)));
    }
    // Portable export/import uses the same strict codec and never overwrites
    // an existing local mapping store or authorizes automatic driver opening.
    {
        juce::var portable;assert(MappingStore::portableSnapshot(home,insertUuid,portable));
        assert(MappingStore::validatePortable(portable,insertUuid));
        assert(!MappingStore::validatePortable(portable,rackUuid));
        const auto other=home.getChildFile("portable-machine");assert(other.createDirectory().wasOk());
        MappingStore store;
        auto seeded=store.execute(StoreJob{other,insertUuid,7,{},Registry{},Identities{},portable});
        assert(seeded.ok&&!seeded.autoReconnect&&seeded.rows.entries().size()==1);
        assert(seeded.rows.entries().front().target.insert==42&&seeded.rows.entries().front().target.session==7);
        auto reloaded=store.execute(StoreJob{other,insertUuid,8,{},Registry{},Identities{}});
        assert(reloaded.ok&&!reloaded.autoReconnect&&reloaded.rows.entries().front().target.session==8);
        auto existing=store.execute(StoreJob{home,insertUuid,9,{},Registry{},Identities{},portable});
        assert(existing.ok&&existing.autoReconnect&&existing.rows.entries().size()==1);
        Rig r(other);r.uuid=insertUuid;r.e.insert=42;r.host.importPortable(insertUuid,portable);
        r.until([&]{const auto devices=r.view.getProperty("devices",{});return r.mappings()==1&&!r.target("SET_FX_SLOT_BYPASS").isVoid()&&devices.getArray()&&devices.getArray()->size()==1;});
        assert(!r.ready()&&!r.host.hasReadyInput());r.enable();r.note(0);r.tick();r.note(127);r.tick();assert(r.e.slotFx);
        r.host.shutdown();assert(!r.host.hasReadyInput());
    }
    assert(home.deleteRecursively());
    std::cout<<"Native MIDI host async endpoint, actual disk persistence, restore and mixer readback PASS\n";
}
