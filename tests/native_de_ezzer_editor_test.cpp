// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/DeEzzerProcessor.h"
#include "../engine/builtin_fx/AutoDuckerProcessor.h"
#include "../engine/core/LiveChannelFxGraph.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include "../src/native_mixer/NativeMixerBank.h"
#include "../src/NativeLogicalMixerWorkspace.h"
#include <iostream>
#include <stdexcept>

namespace {
using armix::builtin_fx::DeEzzerProcessor;
using armix::builtin_fx::de_ezzer::NativeEditor;
using namespace armix::native_mixer;
using namespace armix::mixer;

void check(bool ok,const char* detail) {
    if(!ok)throw std::runtime_error(detail);
}

struct OffscreenEditorWindow final : juce::DocumentWindow {
    OffscreenEditorWindow():DocumentWindow("de-Ezzer",juce::Colours::black,0,false) {}
    void closeButtonPressed() override {setVisible(false);}
};

template<class Component>
Component& control(juce::Component& editor,const juce::String& title) {
    for(auto* child:editor.getChildren()) {
        if(auto* found=dynamic_cast<Component*>(child);found&&found->getTitle()==title)
            return *found;
    }
    throw std::runtime_error("Editor control missing");
}

void captureFace(juce::AudioProcessorEditor& editor,const juce::File& path,int width=640,int height=530) {
    const auto image=editor.createComponentSnapshot(editor.getLocalBounds());
    check(image.isValid()&&image.getWidth()==width&&image.getHeight()==height,"Native visual bounds");
    auto output=path.createOutputStream();
    check(output&&output->setPosition(0)&&output->truncate().wasOk(),"Prepare capture output");
    check(juce::PNGImageFormat().writeImageToStream(image,*output),"Write native capture");
}

int emitterPixels(juce::AudioProcessorEditor& editor,juce::Rectangle<int> area,bool amber){
    const auto image=editor.createComponentSnapshot(editor.getLocalBounds());
    int pixels=0;
    for(int y=area.getY();y<area.getBottom();++y)
        for(int x=area.getX();x<area.getRight();++x){
            const auto c=image.getPixelAt(x,y);
            const int r=c.getRed(),g=c.getGreen(),b=c.getBlue();
            if(amber?(r>170&&r-b>34):(g>145&&g-r>29&&b>105))++pixels;
        }
    return pixels;
}

void exercise(const char* capture) {
    using armix::builtin_fx::de_ezzer::ReductionDisplay;
    ReductionDisplay reduction;
    check(reduction.update(true,true,9.f,100.)&&reduction.tenths()==90&&reduction.lane.lit==9,
          "real De-Ezzer LCD displays the current reduction peak");
    reduction.update(true,true,1.f,100.+armix::ui::meter::holdMs-1.);
    check(reduction.tenths()==90&&reduction.lane.lit==1&&reduction.lane.peak==9,
          "one full LED and the numeric peak stay held while instantaneous reduction falls");
    reduction.update(true,true,0.f,100.+armix::ui::meter::holdMs+armix::ui::meter::releaseStepMs+1.);
    check(reduction.tenths()==80&&reduction.lane.peak==8,
          "held reduction releases one step on the canonical mixer meter timing");
    reduction.update(false,false,0.f,1100.);
    check(reduction.tenths()==0&&reduction.lane.markerRow(ReductionDisplay::cells)==-1,
          "a bypassed/disconnected editor clears the number and held LED immediately");
    constexpr int frames=256;
    constexpr int lane=2;
    constexpr std::uint64_t channelId=3;
    PreparedRenderGraph plan{};
    LiveChannelFxGraph graph(plan,frames,frames);
    auto processor=std::make_unique<DeEzzerProcessor>();
    auto& dsp=*processor;
    dsp.prepareToPlay(48000,frames);
    check(graph.install(lane,std::move(processor),"de-Ezzer",DeEzzerProcessor::catalogIdentity),"Install de-Ezzer");
    const auto token=graph.insertInstanceId(lane);
    const auto identity=dsp.identity();
    MixerProjection projection;
    projection.admitted=true;projection.epoch=4;projection.revision=9;
    auto& channel=projection.channels.emplace_back();
    channel.id=channelId;channel.known=true;channel.role="INPUT";
    channel.effects.push_back({"de-Ezzer",token,false,DeEzzerProcessor::catalogIdentity});
    FxEditorIntent intent;
    OffscreenEditorWindow window;
    std::uint64_t pending=0;
    const auto render=[&](const LiveChannelFxGraph::InstanceLease& held) {
        std::array<float,frames> left,right;
        left.fill(.125f);right.fill(-.25f);
        held->render(left.data(),right.data(),frames);
        return std::pair{left,right};
    };
    const auto open=[&]() {
        const auto request=intent.begin(projection,channelId,0,token,10);
        check(request.getProperty("action",{})==juce::var("routingFxEditor"),"Rack must request native routing editor");
        const auto lease=graph.leaseInsert(lane,static_cast<int>(request.getProperty("slot",{})),
                                         request.getProperty("instanceId",{}).toString());
        check(lease&&lease->processor.get()==&dsp,"Open must lease the existing PCM processor");
        auto editor=armix::ui::createHostedAudioEditor(*lease->processor);
        auto* face=dynamic_cast<NativeEditor*>(editor.get());
        check(face!=nullptr,"de-Ezzer must provide its native factory");
        face->bind([&]{return dsp.identity()==identity;},
            [&](auto settings){pending=dsp.queueNativeEditor(settings);return pending;},
            [&]{return NativeEditor::Power{true,graph.insertBypassed(lane,0),graph.rackBypassed(lane),false};});
        face->bindPresets([]{return std::vector<NativeEditor::UserPreset>{{"factory-test-id","Fixture preset"}};},
            {},[](const juce::String& id)->std::optional<armix::builtin_fx::de_ezzer::Settings>{
                if(id!="factory-test-id")return std::nullopt;
                return armix::builtin_fx::de_ezzer::Settings{.32f,.5f,5.f};
            });
        auto reply=std::make_unique<juce::DynamicObject>();
        reply->setProperty("requestId",request.getProperty("requestId",{}));
        reply->setProperty("instanceId",token);
        reply->setProperty("ok",true);
        check(intent.acceptAck(juce::var(reply.release()))&&intent.status=="FX editor opened","Rack open ACK");
        window.setContentNonOwned(editor.get(),true);
        window.setVisible(true);
        return editor;
    };
    auto held=graph.leaseInsert(lane,0,token);
    auto first=open();
    const juce::File capturePath(capture);
    captureFace(*first,capturePath.getSiblingFile(capturePath.getFileNameWithoutExtension()+"-active.png"));
    auto& amount=control<juce::Slider>(*first,"Amount");
    const auto amountFace=amount.getBounds();
    const auto activeNeedle=emitterPixels(*first,amountFace,true);
    check(activeNeedle>=5,"de-Ezzer approved warm needle has a visible emitter");
    auto& preset=control<juce::ComboBox>(*first,"de-Ezzer preset");
    auto* face=dynamic_cast<NativeEditor*>(first.get());
    check(face!=nullptr,"exercise the real de-Ezzer editor");
    const auto presetBefore=preset.getSelectedId();
    amount.onDragStart();
    amount.setValue(.54,juce::sendNotificationSync);
    const auto firstSequence=pending;
    amount.setValue(.60,juce::sendNotificationSync);
    amount.setValue(.68,juce::sendNotificationSync);
    amount.onDragEnd();
    check(firstSequence!=0&&pending==firstSequence&&dsp.readback().settings.amount==.5f,
          "only the first value can be in flight before the audio receipt");
    check(std::abs(amount.getValue()-.68)<.001&&amount.isEnabled()&&preset.isEnabled()&&preset.getSelectedId()==presetBefore,
          "knob draft and preset chrome survive drag release before receipt");
    (void)render(held);
    armix::builtin_fx::de_ezzer::Ack ack{};
    check(dsp.pollAck(ack)&&ack.sequence==firstSequence&&ack.actual.settings.amount==.54f,"host accepts the earlier edit");
    face->setHostVisible(true);
    check(pending!=firstSequence&&std::abs(amount.getValue()-.68)<.001&&preset.getSelectedId()==presetBefore,
          "earlier receipt cannot rewind the pending value");
    control<juce::Button>(*first,"Close de-Ezzer").onClick();
    check(!window.isVisible(),"Shared close should hide editor window");
    window.clearContentComponent();first.reset();
    (void)render(held);
    check(dsp.pollAck(ack)&&ack.sequence==pending&&ack.actual.settings.amount==.68f,
          "Host must settle audio ACK after editor destruction");
    auto reopened=open();
    check(std::abs(control<juce::Slider>(*reopened,"Amount").getValue()-.68)<.001,"Reopen must read accepted amount");
    auto& power=control<juce::TextButton>(*reopened,"de-Ezzer Power");
    check(power.getToggleState(),"Rack originally on");
    power.onClick();
    check(dsp.readback().settings.enabled&&power.getToggleState(),"DSP power must wait for ACK");
    (void)render(held);
    check(dsp.pollAck(ack)&&ack.sequence==pending&&!ack.actual.settings.enabled,"DSP power ACK");
    check(graph.setInsertBypass(lane,0,token,true),"Rack bypass uses the same instance token");
    for(int i=0;i<6;++i)(void)render(held);
    const auto [left,right]=render(held);
    check(left.back()==.125f&&right.back()==-.25f,"Settled rack bypass must preserve stereo dry PCM");
    control<juce::Button>(*reopened,"Close de-Ezzer").onClick();
    window.clearContentComponent();reopened.reset();
    auto bypassed=open();
    check(!control<juce::TextButton>(*bypassed,"de-Ezzer Power").getToggleState(),"Bypass persists on reopen");
    captureFace(*bypassed,capturePath);
    check(emitterPixels(*bypassed,amountFace,true)<activeNeedle,"de-Ezzer bypass extinguishes the warm emitter");
    control<juce::ComboBox>(*bypassed,"de-Ezzer preset").setSelectedId(10,juce::sendNotificationSync);
    check(dsp.readback().settings.amount==.68f,"Preset recall must wait for the audio owner");
    (void)render(held);
    check(dsp.pollAck(ack)&&ack.sequence==pending&&ack.actual.settings.amount==.32f&&
        !ack.actual.settings.enabled&&graph.insertBypassed(lane,0),
        "Preset ACK edits sound without changing either bypass authority");
    window.clearContentComponent();bypassed.reset();
    juce::MemoryBlock persisted;
    dsp.getStateInformation(persisted);
    auto restored=std::make_unique<DeEzzerProcessor>();
    check(restored->restoreUnpublishedState(persisted.getData(),static_cast<int>(persisted.getSize())),"Restore accepted legacy state");
    restored->prepareToPlay(48000,frames);
    check(restored->readback().settings.amount==.32f&&dsp.identity()==identity,"Persistence and live identity");
}
void exerciseDucker(const char* capture) {
    using armix::builtin_fx::AutoDuckerNativeEditor;
    using armix::builtin_fx::AutoDuckerProcessor;
    constexpr int frames=256;
    constexpr std::uint64_t target=3;
    PreparedRenderGraph plan{};
    LiveChannelFxGraph graph(plan,frames,frames);
    auto processor=std::make_unique<AutoDuckerProcessor>();
    auto& dsp=*processor;
    AutoDuckerProcessor::Settings initial;
    initial.sources[0]=1;initial.count=1;
    check(dsp.setUnpublishedSettings(initial),"Set up the accepted post-fader source");
    dsp.prepareToPlay(48000,frames);
    check(graph.install(2,std::move(processor),"Auto Ducker",dsp.catalogIdentity),"Install Auto Ducker");
    const auto token=graph.insertInstanceId(2);
    auto lease=graph.leaseInsert(2,0,token);
    MixerProjection projection;
    projection.admitted=true;projection.epoch=4;projection.revision=9;
    auto& row=projection.channels.emplace_back();
    row.id=target;row.known=true;row.role="INPUT";
    row.effects.push_back({"Auto Ducker",token,false,dsp.catalogIdentity});
    FxEditorIntent intent;
    OffscreenEditorWindow window;
    std::uint64_t sequence=0;
    const auto open=[&]() {
        const auto request=intent.begin(projection,target,0,token,10);
        check(request.getProperty("action",{})==juce::var("routingFxEditor")&&
              graph.leaseInsert(2,0,request.getProperty("instanceId",{}).toString())==lease,
              "Ducker rack request must resolve the original lease");
        auto editor=armix::ui::createHostedAudioEditor(*lease->processor);
        auto* face=dynamic_cast<AutoDuckerNativeEditor*>(editor.get());
        check(face!=nullptr,"Ducker must have a native factory");
        face->bind([]{return true;},[&](auto settings){return dsp.queueSettings(settings,++sequence);},
            [&]{return AutoDuckerNativeEditor::Power{true,graph.insertBypassed(2,0),false,false};},
            [&](bool bypass){check(graph.setInsertBypass(2,0,token,bypass),"Ducker rack power accepted");},
            []{return std::vector<AutoDuckerNativeEditor::Source>{{1,"Vocal"}};},{},"Music Bed");
        auto ack=std::make_unique<juce::DynamicObject>();
        ack->setProperty("requestId",request.getProperty("requestId",{}));
        ack->setProperty("instanceId",token);ack->setProperty("ok",true);
        check(intent.acceptAck(juce::var(ack.release()))&&intent.status=="FX editor opened","Ducker rack open ACK");
        window.setContentNonOwned(editor.get(),true);
        window.setVisible(true);
        return editor;
    };
    auto first=open();
    captureFace(*first,juce::File(capture),720,377);
    const auto graphite=first->createComponentSnapshot(first->getLocalBounds());
    const auto panel=graphite.getPixelAt(17,246),screen=graphite.getPixelAt(359,116);
    check(std::abs(int(panel.getRed())-int(panel.getBlue()))<=8&&
          std::abs(int(panel.getGreen())-int(panel.getBlue()))<=8,
          "Ducker actually renders a neutral graphite control deck");
    check(panel.getBrightness()>screen.getBrightness()+.045f&&screen.getBrightness()<.14f,
          "the trigger screen reads as recessed against the graphite, not a blue outline");
    auto& depth=control<juce::Slider>(*first,juce::String::fromUTF8("Depth · dB"));
    const auto depthFace=depth.getBounds();
    const auto activeArc=emitterPixels(*first,depthFace,false);
    check(activeArc>=12,"Auto Ducker has the approved mint depth arc");
    auto* face=dynamic_cast<AutoDuckerNativeEditor*>(first.get());
    check(face!=nullptr,"exercise the actual Ducker editor");
    depth.onDragStart();
    depth.setValue(16,juce::sendNotificationSync);
    const auto earlier=sequence;
    depth.setValue(20,juce::sendNotificationSync);
    depth.onDragEnd();
    check(dsp.acceptedSettings().dynamics.depthDb==12&&!dsp.stateSnapshotQuiescent()&&
          depth.isEnabled()&&depth.getValue()==20&&sequence==earlier,"Ducker holds the draft until PCM ACK");
    std::array<float,frames> left{},right{},key{};
    const std::array<AutoDuckerKeyEntry,1> entries{{{1,0,{key.data(),key.data()}}}};
    const auto render=[&](int block) {
        left.fill(.125f);right.fill(-.25f);
        for(std::size_t i=0;i<key.size();++i) {
            const auto sample=static_cast<double>(block*frames)+static_cast<double>(i);
            key[i]=static_cast<float>(.8*std::sin(2*std::numbers::pi*1000*sample/48000));
        }
        AutoDuckerKeyScope keyScope({},target,frames,entries);
        lease->render(left.data(),right.data(),frames);
    };
    render(0);
    AutoDuckerProcessor::Completion ack{};
    check(dsp.pollCompletion(ack)&&ack.applied&&ack.requestId==earlier&&ack.settings.dynamics.depthDb==16,
          "Ducker accepts the earlier drag update first");
    face->setHostVisible(true);
    check(sequence!=earlier&&depth.getValue()==20,"earlier Ducker ACK cannot rewind the knob");
    control<juce::Button>(*first,"Close Auto Ducker").onClick();
    check(!window.isVisible(),"Ducker shared close");
    window.clearContentComponent();first.reset();
    render(1);
    check(dsp.pollCompletion(ack)&&ack.applied&&ack.requestId==sequence&&ack.settings.dynamics.depthDb==20,
        "Ducker ACK must settle after editor close");
    for(int i=2;i<30;++i)render(i);
    check(std::abs(left.back())<.1f&&std::abs(right.back())<.2f,"Post-fader source ducks both PCM channels");
    auto reopened=open();
    check(control<juce::Slider>(*reopened,juce::String::fromUTF8("Depth · dB")).getValue()==20,"Ducker close/reopen accepted state");
    control<juce::TextButton>(*reopened,"Auto Ducker rack power").onClick();
    check(graph.insertBypassed(2,0),"Ducker power uses rack bypass");
    check(emitterPixels(*reopened,depthFace,false)<activeArc,"Ducker bypass extinguishes its arc");
    for(int i=30;i<38;++i)render(i);
    check(left.back()==.125f&&right.back()==-.25f,"Ducker bypass preserves stereo dry PCM");
    window.clearContentComponent();reopened.reset();
}
static void probeOfflineWireDocument(){
    armix::session::NativeLogicalMixerWorkspace document;
    const auto object=[] {return juce::var(new juce::DynamicObject());};
    auto create=object(),payload=object();
    payload.getDynamicObject()->setProperty("name","Saved BUS");
    create.getDynamicObject()->setProperty("operation","CREATE_GROUP");
    create.getDynamicObject()->setProperty("baseRevision",decimalText(document.revision()));
    create.getDynamicObject()->setProperty("workspaceToken",document.workspaceToken());
    create.getDynamicObject()->setProperty("payload",payload);
    const auto created=document.apply(create);
    const auto bus=decimalId(juce::var(created.createdId));
    check(created.accepted&&bus.has_value(),"actual saved workspace creates a BUS");
    const auto snapshot=[&]{
        auto root=juce::JSON::parse(R"({"schemaVersion":6,"workspaceGeneration":"41","graph":{"capabilities":{"callbackOwnsChannelIds":false}}})");
        auto logical=document.snapshot();logical.getDynamicObject()->setProperty("readOnly",false);
        root.getDynamicObject()->setProperty("logicalMixer",logical);
        return root;
    };
    NativeMixerBank bank;bank.setSize(626,866);bank.setVisible(true);
    juce::var request;unsigned intents=0;
    bank.onIntent=[&](auto q){request=std::move(q);++intents;};
    bank.acceptSnapshot(snapshot());
    const auto native=bank.navigatorView(false,1);
    check(native.ready&&!bank.routingReady()&&bank.routingProjection().logicalOnly,
          "document WIRE is available but physical I/O remains unavailable");
    const auto main=bank.routingProjection().main;
    check(bank.routingProjection().find(1)->out==main,"saved workspace starts with its existing OUT");
    auto foreign=native.scope;++foreign.workspace;
    check(!bank.connectNavigatorRoute(foreign,native.revision,native.roster,1,*bus,false)&&intents==0,
          "wrong workspace never stages a saved route");
    const auto commit=[&](const juce::String& operation){
        check(request.getProperty("operation",{})==juce::var(operation)&&
              request.getProperty("workspaceToken",{})==juce::var(document.workspaceToken())&&
              request.getProperty("deviceEpoch",{}).isVoid()&&request.getProperty("channelId",{})==juce::var("1"),
              "exact logical owner, no native audio command");
        const auto done=document.apply(request);
        check(done.accepted,"actual logical document accepts native WIRE edit");
        auto ack=object();
        ack.getDynamicObject()->setProperty("requestId",request.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("revision",decimalText(done.revision));
        ack.getDynamicObject()->setProperty("status","ACCEPTED");
        ack.getDynamicObject()->setProperty("physicalOutputAdmitted",false);
        check(bank.acceptAck(ack)&&!bank.navigatorView(true,1).ready,"document ACK awaits accepted readback");
        bank.acceptSnapshot(snapshot());
        check(bank.navigatorView(true,1).ready&&!bank.routingReady(),"saved edit settles without physical admission");
    };
    check(bank.connectNavigatorRoute(native.scope,native.revision,native.roster,1,*bus,false)&&intents==1,
          "native navigator emits one logical connect");
    check(request.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("op",{})==juce::var("CONNECT"),
          "Parallel Send does not reroute the primary");
    commit("WIRE_TRANSACTION");
    check(bank.routingProjection().find(1)->out==main,"parallel send keeps primary OUT");
    const auto edit=[&](NavigatorRouteEdit op,const juce::String& name,double db=0.0){
        const auto current=bank.navigatorView(true,1);
        auto edge=std::find_if(current.routes.begin(),current.routes.end(),[&](const auto& x){
            return x.source==1&&x.destination==*bus&&!x.primary;
        });
        check(edge!=current.routes.end()&&bank.editNavigatorRoute(current.scope,current.revision,current.roster,*edge,op,db),
              "native navigator edits the exact saved send");
        commit(name);
    };
    edit(NavigatorRouteEdit::tap,"SET_SEND_TAP");
    edit(NavigatorRouteEdit::power,"SET_SEND_ENABLED");
    edit(NavigatorRouteEdit::level,"SET_WIRE_GAIN",-9.0);
    edit(NavigatorRouteEdit::remove,"WIRE_TRANSACTION");
    const auto current=bank.navigatorView(false,1);
    check(bank.connectNavigatorRoute(current.scope,current.revision,current.roster,1,*bus,true),
          "after removal, native selector can choose the primary route");
    check(request.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("op",{})==juce::var("ROUTE_ONLY"),
          "Via Bus Only is saved as a primary route");
    commit("WIRE_TRANSACTION");
    check(bank.routingProjection().find(1)->out==*bus,"saved primary route exactly matches the BUS");
    const auto projected=bank.routingProjection();
    const auto edge=std::find_if(projected.edges.begin(),projected.edges.end(),[&](const auto& x){
        return x.from==1&&x.to==*bus&&x.primary;
    });
    check(edge!=projected.edges.end(),"native projection sees accepted primary edge");
    MixerIntentGate clear;
    auto disconnect=clear.begin(projected,1,"WIRE_CLEAR_PRIMARY",{},100.,edge->id);
    check(disconnect.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("op",{})==juce::var("DISCONNECT")&&
          document.apply(disconnect).accepted,"None clears the saved primary through the document contract");
    bank.acceptSnapshot(snapshot());check(bank.routingProjection().find(1)->out==0,"no primary is saved and no hardware is armed");
}


}

int main(int argc,char** argv) {
    if(argc!=2&&argc!=3)return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    try {
        if(argc==2&&juce::String(argv[1])=="--offline-wire-document"){
            probeOfflineWireDocument();
            std::cout<<"PASS: native logical WIRE uses the real document backend without physical admission\n";
            return 0;
        }
        if(argc==3&&juce::String(argv[1])=="--ducker")exerciseDucker(argv[2]);
        else if(argc==2)exercise(argv[1]);
        else return 2;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"PASS: rack lease, PCM ACK after close, bypass/reopen, native render and retained settings\n";
}
