// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/DeEzzerProcessor.h"
#include "../engine/builtin_fx/AutoDuckerProcessor.h"
#include "../engine/core/LiveChannelFxGraph.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include "../src/native_mixer/CanonicalMixerProjection.h"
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

void exercise(const char* capture) {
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
    amount.setValue(.68,juce::sendNotificationSync);
    check(pending!=0&&dsp.readback().settings.amount==.5f,"Edit must wait for PCM ACK");
    control<juce::Button>(*first,"Close de-Ezzer").onClick();
    check(!window.isVisible(),"Shared close should hide editor window");
    window.clearContentComponent();first.reset();
    (void)render(held);
    armix::builtin_fx::de_ezzer::Ack ack{};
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
    auto& depth=control<juce::Slider>(*first,juce::String::fromUTF8("Depth · dB"));
    depth.setValue(20,juce::sendNotificationSync);
    check(dsp.acceptedSettings().dynamics.depthDb==12&&!dsp.stateSnapshotQuiescent(),"Ducker control waits for PCM");
    control<juce::Button>(*first,"Close Auto Ducker").onClick();
    check(!window.isVisible(),"Ducker shared close");
    window.clearContentComponent();first.reset();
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
    check(dsp.pollCompletion(ack)&&ack.applied&&ack.requestId==sequence&&ack.settings.dynamics.depthDb==20,
        "Ducker ACK must settle after editor close");
    for(int i=1;i<30;++i)render(i);
    check(std::abs(left.back())<.1f&&std::abs(right.back())<.2f,"Post-fader source ducks both PCM channels");
    auto reopened=open();
    check(control<juce::Slider>(*reopened,juce::String::fromUTF8("Depth · dB")).getValue()==20,"Ducker close/reopen accepted state");
    control<juce::TextButton>(*reopened,"Auto Ducker rack power").onClick();
    check(graph.insertBypassed(2,0),"Ducker power uses rack bypass");
    for(int i=30;i<38;++i)render(i);
    check(left.back()==.125f&&right.back()==-.25f,"Ducker bypass preserves stereo dry PCM");
    window.clearContentComponent();reopened.reset();
}
}

int main(int argc,char** argv) {
    if(argc!=2&&argc!=3)return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    try {
        if(argc==3&&juce::String(argv[1])=="--ducker")exerciseDucker(argv[2]);
        else if(argc==2)exercise(argv[1]);
        else return 2;
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"PASS: rack lease, PCM ACK after close, bypass/reopen, native render and retained settings\n";
}
