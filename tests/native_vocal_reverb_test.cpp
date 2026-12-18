// SPDX-License-Identifier: AGPL-3.0-only
#if defined(NDEBUG)
#undef NDEBUG
#endif
#include "../engine/builtin_fx/VocalReverbProcessor.h"
#include "../engine/core/LiveChannelFxGraph.h"
#include "../src/NativeBuiltInFx.h"
#include "../engine/core/DynamicAcceptedSession.h"
#include "../engine/core/NativeFxRackTransaction.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>
#include <thread>

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace armix::builtin_fx;
    static_assert(VocalReverbProcessor::stateBytes==68);
    {
        using P=VocalReverbProcessor;
        const auto* old=findNativeBuiltInFx(P::catalogIdentity);
        const auto* entry=findNativeBuiltInFx(P::alosisIdentity);
        assert(old&&entry&&entry->showInPicker);
        auto alosis=entry->prepare(48000.,128,nullptr,0);
        auto previous=old->prepare(48000.,128,nullptr,0);
        auto* p=dynamic_cast<P*>(alosis.get());
        assert(p&&previous&&p->alosisMode()&&p->getName()=="Alosis Reverb"&&p->getLatencySamples()==0);
        assert(p->factoryPresetCount()==15&&p->factoryPreset(4).values[1]==75.f);
        for(int i=0;i<p->factoryPresetCount();++i) {
            const auto state=p->factoryPreset(i);
            assert(state.preset==i&&validVocalReverbSettings(state));
            assert((i==0||i>=5)==(state.sculpt.values!=arverb::AlosisSculpt{}.values));
        }
        juce::MemoryBlock oldState,newState;
        previous->getStateInformation(oldState);
        p->getStateInformation(newState);
        assert(!old->prepare(48000.,128,newState.getData(),static_cast<int>(newState.getSize())));
        assert(!entry->prepare(48000.,128,oldState.getData(),static_cast<int>(oldState.getSize())));
        auto restored=entry->prepare(48000.,128,newState.getData(),static_cast<int>(newState.getSize()));
        assert(restored&&restored->getName()=="Alosis Reverb");
        auto editor=std::unique_ptr<juce::AudioProcessorEditor>(p->createEditor());
        assert(editor&&editor->getWidth()==768&&editor->getHeight()==482);
        // Exercise the real JUCE children, not a duplicate drawing of the layout.
        const auto findControl=[&](const juce::String& id)->juce::Component* {
            for(auto* child:editor->getChildren())
                if(child->getComponentID()=="armix.reverb."+id)return child;
            return nullptr;
        };
        for(const auto* id:{"preset.save","power","close"}) {
            auto* button=findControl(id);
            assert(button&&button->getY()==10&&button->getWidth()==35&&button->getHeight()==29);
        }
        for(const auto* id:{"param.0","param.1","param.2","param.10","sculpt.body","sculpt.air","sculpt.output"}) {
            auto* knob=dynamic_cast<juce::Slider*>(findControl(id));
            assert(knob);
            const juce::String key(id);
            const bool tail=key=="param.2", lower=key=="param.0"||key=="sculpt.output";
            const auto layout=knob->getLookAndFeel().getSliderLayout(*knob);
            assert(layout.sliderBounds.getWidth()==(tail?106:lower?72:78));
            assert(layout.textBoxBounds.getWidth()==(tail?88:76));
            assert(layout.textBoxBounds.getHeight()==(tail?24:22));
            const auto top=layout.textBoxBounds.translated(knob->getX(),knob->getY());
            assert(editor->getLocalBounds().contains(top));
            // Preserve the center PEQ inspector area between bottom displays.
            if(lower)assert(!top.intersects(reverb_ui::AlosisPanel::inspector));
        }
        juce::AudioBuffer<float> pcm(2,128);
        juce::MidiBuffer midi;
        pcm.clear();pcm.setSample(0,0,.5f);pcm.setSample(1,0,-.25f);
        p->processBlock(pcm,midi);
        assert(pcm.getSample(0,0)==.5f&&pcm.getSample(1,0)==-.25f);
        auto desired=p->factoryPreset(4);
        const auto id=p->queueSettings(desired);
        pcm.clear();p->processBlock(pcm,midi);
        assert(id&&p->appliedRequestId()==id);
        p->getStateInformation(newState);
        VocalReverbSettings read;
        assert(P::decodeState(newState.getData(),static_cast<int>(newState.getSize()),read));
        assert(read.values==desired.values&&read.preset==4);
        const auto airBloom=p->factoryPreset(14);
        const auto bloomId=p->queueSettings(airBloom);
        pcm.clear();p->processBlock(pcm,midi);
        assert(bloomId&&p->appliedRequestId()==bloomId);
        p->getStateInformation(newState);
        assert(P::decodeState(newState.getData(),int(newState.getSize()),read));
        assert(read.preset==14&&read.values==airBloom.values&&read.sculpt.values==airBloom.sculpt.values);
        auto* view=dynamic_cast<VocalReverbEditor*>(editor.get());
        assert(view);
        view->bindAlosisScale(.8f,{0,0,1600,900},{});
        assert(editor->getWidth()==614&&editor->getHeight()==386);
        view->bindAlosisScale(1.25f,{0,0,1600,900},{});
        assert(editor->getWidth()==960&&editor->getHeight()==603);
        // Test the exact slider and one editable LCD Q hit region at 125%, without requiring focus.
        const auto wheelEvent=[](juce::Component* target,juce::Point<float> pos){
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pos,
                juce::ModifierKeys{},1.f,0.f,0.f,0.f,0.f,target,target,
                juce::Time::getCurrentTime(),pos,juce::Time::getCurrentTime(),0,false);
        };
        for(const auto* key:{"param.0","param.1","param.2","param.10","sculpt.body","sculpt.air","sculpt.output"}){
            juce::Slider* knob=nullptr;
            for(auto* child:editor->getChildren())
                if(child->getComponentID()=="armix.reverb."+juce::String(key))
                    knob=dynamic_cast<juce::Slider*>(child);
            assert(knob&&knob->isVisible());
            const auto before=knob->getValue();
            juce::MouseWheelDetails scroll{};
            scroll.deltaY=knob->valueToProportionOfLength(before)<.9?.20f:-.20f;
            knob->mouseWheelMove(wheelEvent(knob,{4.f,4.f}),scroll);
            assert(knob->getValue()!=before&&p->settingsPending());
            pcm.clear();p->processBlock(pcm,midi);
        }
        juce::MouseWheelDetails qWheel{};
        qWheel.deltaY=.20f;
        const auto oldQ=p->desiredSettings().sculpt.values[arverb::AlosisSculpt::frequency(2)+2];
        view->mouseWheelMove(wheelEvent(view,{480.f*1.25f,439.f*1.25f}),qWheel);
        pcm.clear();p->processBlock(pcm,midi);
        assert(p->desiredSettings().sculpt.values[arverb::AlosisSculpt::frequency(2)+2]>oldQ);
        assert(reverb_ui::AlosisPanel::wheelQ(8.f,1.f,false)==8.f);
        assert(reverb_ui::AlosisPanel::wheelQ(.25f,-1.f,false)==.25f);
        for(float scale:{.8f,1.f}){
            juce::Image lcd(juce::Image::RGB,int(65.f*scale),int(20.f*scale),true);
            juce::Graphics g(lcd);g.fillAll(juce::Colours::black);
            g.addTransform(juce::AffineTransform::scale(scale));
            reverb_ui::drawAlosisDigits(g,"100%",{0.f,0.f,65.f,20.f},juce::Colour::fromRGB(224,255,176));
            assert(lcd.getPixelAt(0,0)==juce::Colours::black);
            int bright=0;
            for(int y=0;y<lcd.getHeight();++y)for(int x=0;x<lcd.getWidth();++x)
                bright+=lcd.getPixelAt(x,y).getGreen()>180;
            assert(bright>28);
        }

        auto edited=desired;
        edited.sculpt.values[arverb::AlosisSculpt::body]=2.f;
        edited.sculpt.values[arverb::AlosisSculpt::frequency(2)+1]=-6.f;
        edited.preset=-1;
        const auto editedId=p->queueSettings(edited);
        pcm.clear();p->processBlock(pcm,midi);
        assert(editedId&&p->appliedRequestId()==editedId);
        p->getStateInformation(newState);
        assert(newState.getSize()==P::sculptStateBytes);
        assert(P::decodeState(newState.getData(),int(newState.getSize()),read));
        assert(read.sculpt.values==edited.sculpt.values);
        assert(!old->prepare(48000.,128,newState.getData(),int(newState.getSize())));
        auto fromShow=entry->prepare(48000.,128,newState.getData(),int(newState.getSize()));
        assert(fromShow&&dynamic_cast<P*>(fromShow.get())->desiredSettings().sculpt.values==edited.sculpt.values);
        assert(!P::decodeState(newState.getData(),int(newState.getSize())-1,read));
        {
            const auto karaoke=p->factoryPreset(p->factoryPresetCount()-1);
            assert(karaoke.karaoke&&juce::String(p->factoryPresetName(karaoke.preset))=="Karaoke");
            assert(p->queueSettings(karaoke));
            pcm.clear();p->processBlock(pcm,midi);
            juce::MemoryBlock state;
            p->getStateInformation(state);
            assert(state.getSize()==P::karaokeStateBytes);
            assert(P::decodeState(state.getData(),int(state.getSize()),read)&&read.karaoke);
            assert(!old->prepare(48000.,128,state.getData(),int(state.getSize())));
            const auto reopened=entry->prepare(48000.,128,state.getData(),int(state.getSize()));
            auto* karaokeProcessor=dynamic_cast<P*>(reopened.get());
            assert(karaokeProcessor&&karaokeProcessor->desiredSettings().karaoke);
            using armix::builtin_fx::vocal_delay::MusicObservation;
            auto observation=MusicObservation{7,1,1,1000,120.f,.9f,true};
            karaokeProcessor->publishKaraokeMusic(observation,7,50.);
            assert(karaokeProcessor->karaokeBpm()==0.f); // refuses to hear its own strip
            karaokeProcessor->publishKaraokeMusic(observation,6,100.);
            assert(karaokeProcessor->karaokeBpm()==0.f);
            observation.frame+=24000;
            karaokeProcessor->publishKaraokeMusic(observation,6,600.);
            assert(karaokeProcessor->karaokeBpm()==120.f);
            observation.locked=false;
            karaokeProcessor->publishKaraokeMusic(observation,6,900.);
            assert(karaokeProcessor->karaokeBpm()==120.f); // hold last confirmed grid
            std::unique_ptr<juce::AudioProcessorEditor> simple(karaokeProcessor->createEditor());
            assert(simple);
            int visibleDials=0;
            for(auto* child:simple->getChildren())
                if(dynamic_cast<juce::Slider*>(child)&&child->isVisible())++visibleDials;
            assert(visibleDials==2);
            assert(p->queueSettings(edited));
            pcm.clear();p->processBlock(pcm,midi);
        }
        auto malformed=edited;malformed.sculpt.values[3]=std::numeric_limits<float>::quiet_NaN();
        assert(!p->queueSettings(malformed));
        p->requestWetScope();
        for(int j=0;j<16;++j){
            for(int i=0;i<128;++i){pcm.setSample(0,i,.13f);pcm.setSample(1,i,-.13f);}
            p->processBlock(pcm,midi);
        }
        P::StereoScope frame;std::uint64_t seen=0;float rate=0;
        assert(p->copyWetScope(frame,seen,rate)&&seen!=0&&rate==48000.f);
        assert(!p->copyWetScope(frame,seen,rate));

    }
    // Catalog/lease, not preset bytes, owns the wet-only routing authority.
    {
        using Delay=vocal_delay::JuceVocalDelayProcessor;
        const auto* ret=findNativeBuiltInFx(Delay::wetReturnIdentity);
        assert(ret&&ret->showInPicker);
        auto p=ret->prepare(48000.,128,nullptr,0);
        assert(p&&p->getName()=="Vocal Delay Return");
        juce::MemoryBlock state;p->getStateInformation(state);
        assert(state.getSize()==48);
        namespace vd=armix::builtin_fx::vocal_delay;
        vd::State decoded{};
        assert(vd::StateCodec::decode(state.getData(),state.getSize(),decoded));
        assert(vd::sameParameters(decoded.continuous,vd::presetSettings(0)));
        // Smart Live has a 180 Hz high-pass, wet voicing and sustained
        // speech ducking. A constant DC stimulus is not an audible echo
        // qualification. Keep it as a reference-equivalence case; use the
        // same two-second in-band tone as continuousWetAndPower in the
        // portable concert suite for the nonzero wet-energy requirement.
        const auto verify=[&](bool dc){
            auto wet=ret->prepare(48000.,128,state.getData(),static_cast<int>(state.getSize()));
            auto old=findNativeBuiltInFx(Delay::catalogIdentity)->prepare(
                48000.,128,state.getData(),static_cast<int>(state.getSize()));
            assert(wet&&old&&dynamic_cast<Delay*>(wet.get())->bypassToSilence()&&
                !dynamic_cast<Delay*>(old.get())->bypassToSilence());
            armix::mixer::LiveChannelFxGraph::FxInstance lease(
                std::move(wet),ret->id,ret->name,128);
            armix::mixer::LiveChannelFxGraph::FxInstance insert(
                std::move(old),Delay::catalogIdentity,"Vocal Delay",128);
            assert(lease.silenceBypass&&!insert.silenceBypass&&lease.latencySamples==0);
            vd::ContinuousDelayCore reference(true);
            assert(reference.prepare(48000.,decoded.continuous));
            std::array<float,128> dry{},l{},r{},il{},ir{},rl{},rr{};
            const auto render=[&](int block,bool bypass){
                for(int i=0;i<128;++i)
                    dry[i]=dc?.1f:.16f*float(std::sin((block*128+i)*.031));
                l=r=il=ir=rl=rr=dry;
                lease.render(l.data(),r.data(),128,bypass);
                insert.render(il.data(),ir.data(),128,bypass);
                if(!bypass)reference.processStereo(rl.data(),rr.data(),128);
            };
            double energyL=0.,energyR=0.;
            for(int block=0;block<750;++block){
                render(block,false);
                for(int i=0;i<128;++i){
                    assert(std::isfinite(l[i])&&std::isfinite(r[i]));
                    assert(std::abs(l[i]-rl[i])<1e-7f&&std::abs(r[i]-rr[i])<1e-7f);
                    assert(il[i]==dry[i]+l[i]&&ir[i]==dry[i]+r[i]);
                    if(block==0)assert(l[i]==0.f&&r[i]==0.f);
                    energyL+=std::abs(l[i]);energyR+=std::abs(r[i]);
                }
            }
            // Preserve the original left-channel threshold for a genuine
            // signal, and check right independently as well.
            if(!dc)assert(energyL>1.&&energyR>1.);
            for(int i=0;i<12;++i)render(750+i,true);
            assert(std::all_of(l.begin(),l.end(),[](float v){return v==0.f;}));
            assert(std::all_of(r.begin(),r.end(),[](float v){return v==0.f;}));
            assert(il==dry&&ir==dry); // legacy insert still bypasses to dry
            return energyL+energyR;
        };
        const double dcEnergy=verify(true),toneEnergy=verify(false);
        assert(toneEnergy>dcEnergy);
        std::printf("DMX_NATIVE_DELAY_RETURN_PASS DC=%g tone=%g native/core and dry+wet parity, silence bypass\n",dcEnergy,toneEnergy);
    }
    // DMX native production registry -> real lease -> bypass and state.
    {
        const auto* ret=findNativeBuiltInFx(VocalReverbProcessor::wetReturnIdentity);
        assert(ret&&!ret->showInPicker); // legacy restore remains supported
        auto p=ret->prepare(48000.,128,nullptr,0);
        auto* typed=dynamic_cast<VocalReverbProcessor*>(p.get());
        assert(typed&&typed->wetReturnMode()&&typed->bypassToSilence());
        assert(typed->desiredSettings().values[0]==1.f);
        juce::MemoryBlock state;
        p->getStateInformation(state);
        assert(!state.isEmpty());
        auto restored=ret->prepare(48000.,128,state.getData(),static_cast<int>(state.getSize()));
        assert(restored&&restored->getName()=="Reverb-Sis Return");
        auto ordinary=findNativeBuiltInFx(VocalReverbProcessor::catalogIdentity)->prepare(
            48000.,128,state.getData(),static_cast<int>(state.getSize()));
        assert(ordinary&&!dynamic_cast<VocalReverbProcessor*>(ordinary.get())->wetReturnMode());
        armix::mixer::LiveChannelFxGraph::FxInstance lease(
            std::move(p),ret->id,ret->name,128);
        assert(lease.silenceBypass&&lease.latencySamples==0);
        std::array<float,128> l{},r{};
        const auto render=[&](bool bypass){
            l.fill(.2f);r.fill(-.1f);
            lease.render(l.data(),r.data(),128,bypass);
        };
        render(false);assert(l[0]==0.f&&r[0]==0.f);
        assert(typed->queueSettings(vocalReverbFactoryPreset(7)));
        render(false);assert(typed->desiredSettings().values[0]==1.f);
        for(int i=0;i<12;++i)render(true);
        assert(std::all_of(l.begin(),l.end(),[](float v){return v==0.f;}));
        assert(std::all_of(r.begin(),r.end(),[](float v){return v==0.f;}));
        // Explicit slot bypass uses the same silence policy as rack/global.
        lease.bypassRequested.store(true);
        render(false);
        assert(std::all_of(l.begin(),l.end(),[](float v){return v==0.f;}));
        lease.bypassRequested.store(false);
        render(false);
        assert(std::all_of(l.begin(),l.end(),[](float v){return std::isfinite(v);}));
        // Native accepted PCM graph with the REAL prepared lease, not a gain
        // stand-in. Feed one stereo source to dry MAIN and PRE MONITOR, and
        // one wet return to both. First sample and settled bypass must equal
        // the undelayed stereo source, with nonzero wet energy in between.
        using namespace armix::mixer;
        DynamicAcceptedSession session;
        constexpr std::uint64_t ep=7123;
        DynamicGraphRequest req;req.physicalInputs=2;req.maxFrames=128;
        const auto add=[](std::size_t i,ChannelRole role,const char* name){
            ChannelEdit e;e.kind=ChannelEdit::Kind::add;e.position=i;
            e.role=role;e.format=ProcessingFormat::stereo;e.text=name;return e;
        };
        const std::array<ChannelEdit,4> create{add(0,ChannelRole::input,"VOICE"),
            add(1,ChannelRole::fxReturn,"REVERB"),add(2,ChannelRole::main,"MAIN"),
            add(3,ChannelRole::monitor,"MONITOR")};
        auto a=session.edit(0,0,create,req,ep,ep,true);assert(a.ok());
        const auto voice=a.edit.createdIds[0],wet=a.edit.createdIds[1],
            main=a.edit.createdIds[2],monitor=a.edit.createdIds[3];
        const auto out=[](ChannelId from,ChannelId to){
            ChannelEdit e;e.kind=ChannelEdit::Kind::setPrimaryOutput;
            e.id=from;e.target=to;return e;
        };
        const auto send=[](ChannelId from,ChannelId to,float gain){
            ChannelEdit e;e.kind=ChannelEdit::Kind::addSendReference;
            e.id=from;e.target=to;e.value=gain;e.preFader=true;return e;
        };
        const std::array<ChannelEdit,5> links{out(voice,main),out(wet,main),
            send(voice,monitor,1.f),send(voice,wet,1.f),send(wet,monitor,.25f)};
        req.sources={{voice,0,1,true}};
        a=session.edit(1,1,links,req,ep,ep,true);assert(a.ok());
        armix::mixer::LiveChannelFxGraph::FxInstance real(
            std::move(restored),ret->id,ret->name,128);
        std::array<float,128> inputL{},inputR{},ml{},mr{},cl{},cr{};
        const float* pins[]{inputL.data(),inputR.data()};
        int calls=0;double wetEnergy=0.;
        const auto fx=[&](ChannelId id,float* aL,float* aR,int n) noexcept {
            if(id==wet){++calls;real.render(aL,aR,n);}
        };
        for(int block=0;block<120;++block){
            for(int i=0;i<128;++i){
                inputL[i]=.16f*std::cos(float(block*128+i)*.03f);
                inputR[i]=-.12f*std::cos(float(block*128+i)*.05f);
            }
            if(block==100)real.bypassRequested.store(true);
            assert(session.render(ep,pins,2,ml.data(),mr.data(),128,false,fx,cl.data(),cr.data()));
            assert(calls==block+1);
            for(int i=0;i<128;++i){
                const float wl=ml[i]-inputL[i],wr=mr[i]-inputR[i];
                assert(std::abs((cl[i]-inputL[i])-.25f*wl)<2e-6f);
                assert(std::abs((cr[i]-inputR[i])-.25f*wr)<2e-6f);
                if((block==0&&i==0)||block>=110)
                    assert(std::abs(wl)<1e-7f&&std::abs(wr)<1e-7f);
                if(block<100)wetEnergy+=double(wl)*wl+double(wr)*wr;
            }
        }
        assert(wetEnergy>1e-7);
        session.unpublish();session.pollRetirement();
        std::puts("DMX_NATIVE_REVERB_RETURN_LEASE_PASS real DSP once, independent sinks, silence bypass");
        // Actual prepared native bank + roster atomic candidate. Stale token
        // or wrong slot cannot disturb old owner/graph; exact new lease only.
        DynamicChannelRoster prior;
        std::vector<ChannelStripDefinition> rows(3);
        rows[0].id={1};rows[0].role=ChannelRole::input;rows[0].name="VOICE";
        rows[0].format=ProcessingFormat::stereo;
        rows[0].insertCatalogIds={VocalReverbProcessor::catalogIdentity};
        rows[0].sends.push_back({{2},1.f,false,0.f,true,11});
        rows[1].id={2};rows[1].role=ChannelRole::main;rows[1].name="MAIN";
        rows[1].format=ProcessingFormat::stereo;
        rows[2].id={3};rows[2].role=ChannelRole::monitor;rows[2].name="MONITOR";
        rows[2].format=ProcessingFormat::stereo;
        assert(prior.restoreExact(1,rows));
        auto old=std::make_shared<LiveChannelFxGraph::FxInstance>(
            std::move(ordinary),VocalReverbProcessor::catalogIdentity,"Reverb-Sis",128);
        auto newer=std::make_shared<LiveChannelFxGraph::FxInstance>(
            ret->prepare(48000.,128,state.getData(),static_cast<int>(state.getSize())),
            ret->id,ret->name,128);
        DynamicChannelFxLeaseBank inventory;
        DynamicChannelFxLeaseBank::Assignment assignment;
        assignment.id={1};assignment.format=ProcessingFormat::stereo;
        assignment.inserts.push_back(old);
        const std::array<DynamicChannelFxLeaseBank::Assignment,1> assignments{assignment};
        assert(DynamicChannelFxLeaseBank::prepare(ep,1,assignments,inventory)==
               DynamicChannelFxLeaseBank::Fault::none);
        DynamicChannelRoster candidate;DynamicChannelFxLeaseBank candidateBank;ChannelId created{};
        assert(!prepareNativeReverbReturnConversion(ep,1,1,prior,inventory,{1},0,
            "wrong-token",newer,.2f,candidate,candidateBank,created));
        assert(!created.value&&inventory.ownerForControl({1},0)->get()==old.get());
        assert(prepareNativeReverbReturnConversion(ep,1,1,prior,inventory,{1},0,
            old->instanceId,newer,.2f,candidate,candidateBank,created));
        assert(created.value&&candidate.find({1})->insertCatalogIds.empty());
        assert(prior.find({1})->insertCatalogIds.size()==1);
        assert(candidate.find(created)->role==ChannelRole::fxReturn);
        assert(candidate.find(created)->faderLinear==.2f);
        assert(candidateBank.ownerForControl(created,0)->get()==newer.get());
        assert(candidateBank.insertCount({1})==0);
        assert(candidate.find({1})->sends[0].edgeId==11);
        const auto& sends=candidate.find(created)->sends;
        assert(sends.size()==2&&sends[1].destination.value==3&&sends[1].preFader&&sends[1].gain==0.f);
        DynamicChannelRoster denied;DynamicChannelFxLeaseBank deniedBank;
        assert(!prepareNativeFxRackEdit(ep,2,candidate.revision(),candidate,candidateBank,
            created,0,newer->instanceId,{},0,denied,deniedBank));
        assert(!prepareNativeFxRackEdit(ep,2,candidate.revision(),candidate,candidateBank,
            created,0,newer->instanceId,{1},0,denied,deniedBank));
        // RTR full-rack replace/deactivate must obey the same wet-only contract.
        assert(!prepareNativeFxRackReplacement(ep,2,candidate.revision(),candidate,
            candidateBank,created,{},false,denied,deniedBank));
        assert(!prepareNativeFxRackReplacement(ep,2,candidate.revision(),candidate,
            candidateBank,created,{old},false,denied,deniedBank));
        assert(!prepareNativeFxRackReplacement(ep,2,candidate.revision(),candidate,
            candidateBank,{1},{newer},false,denied,deniedBank));
        std::puts("DMX_ATOMIC_RETURN_CONVERSION_PASS stale token, new lease, exact existing edge, guarded removal/replacement");
    }
    // Direct native factory must publish the actual device format even
    // for processors whose prepareToPlay only initializes their own core.
    for(const char* id:{ChannelEqProcessor::catalogIdentity,ChannelCompressorProcessor::catalogIdentity}){
        const auto* factory=findNativeBuiltInFx(id);assert(factory);
        for(double rate:{44100.,96000.}){
            auto processor=factory->prepare(rate,64,nullptr,0);
            assert(processor&&processor->getSampleRate()==rate&&processor->getBlockSize()==64);
        }
    }
    for(int i=0;i<reverbSisPresetCount;++i)assert(validVocalReverbSettings(vocalReverbFactoryPreset(i)));
    static_assert(reverbSisPresetCount==20 && reverbSisCustomItem==21);
    for(int i=0;i<reverbSisPresetCount;++i)assert(vocalReverbFactoryPreset(i).voicing==(i==0?9:((i==1||i==2||i==13||i==15||i==19)?8:(i==12?7:(i>=8&&i<=11?4:5)))));
    const auto mc=vocalReverbFactoryPreset(12);
    assert(juce::String(vocalReverbPresetNames[12])=="Master Ceremony");
    assert(mc.preset==12&&mc.algorithm==static_cast<int>(arverb::Algorithm::Chamber));
    assert(mc.values[static_cast<unsigned>(arverb::Parameter::Mix)]==.115f);
    assert(mc.values[static_cast<unsigned>(arverb::Parameter::DecaySeconds)]==.38f);
    const auto* entry=findNativeBuiltInFx(VocalReverbProcessor::catalogIdentity);
    assert(entry&&entry->showInPicker);
    assert(juce::String(entry->category)=="Reverb");
    assert(!entry->prepare(384000.,128,nullptr,0)); // pinned DSP max=192k
    assert(!entry->prepare(48000.,4,nullptr,0));
    auto created=entry->prepare(48000.,128,nullptr,0);
    assert(created && created->getName()=="Reverb-Sis" && created->hasEditor());
    assert(created->getSampleRate()==48000. && created->getBlockSize()==128);
    // Detached logical editor has NO callback. Save the newest knob/preset
    // packet on CONTROL, prove exact state restore, reject a published lease.
    {
        auto detached=entry->prepare(48000.,256,nullptr,0);
        auto* owner=dynamic_cast<VocalReverbProcessor*>(detached.get());
        assert(owner);
        auto edited=vocalReverbFactoryPreset(11);
        edited.preset=-1;edited.values[0]=.73f;
        assert(owner->queueSettings(vocalReverbFactoryPreset(8))>0);
        const auto final=owner->queueSettings(edited);
        assert(final>0&&owner->settingsPending());
        juce::MemoryBlock bytes;
        detached->getStateInformation(bytes);
        assert(bytes.isEmpty()); // ordinary published capture refuses pending packet
        assert(owner->captureDetachedState(bytes));
        assert(owner->processedBlocks()==0&&owner->appliedRequestId()==final);
        assert(bytes.getSize()==VocalReverbProcessor::albumStateBytes);
        auto restored=entry->prepare(48000.,256,bytes.getData(),
                                     static_cast<int>(bytes.getSize()));
        auto* accepted=dynamic_cast<VocalReverbProcessor*>(restored.get());
        VocalReverbSettings saved{};
        assert(accepted&&accepted->acceptedSettings(saved)&&
               saved.values==edited.values&&saved.algorithm==edited.algorithm&&saved.preset==-1);
        owner->sealForRealtime();
        assert(owner->queueSettings(vocalReverbFactoryPreset(9))>0);
        assert(!owner->captureDetachedState(bytes)&&bytes.isEmpty());
        assert(owner->settingsPending()&&owner->appliedRequestId()==final);
    }
    // Test the real native JUCE faceplate, not a WebView mock or a fake
    // static rendered image. Dimensions and all param IDs are contract.
    // This host builds a private AudioProcessor::createEditor() facade.
    // Reverb's concrete override is public: test the actual native editor,
    // not the inaccessible base-class method.
    // Use an independent display-only native DSP instance. Exercising
    // authentic PCM meter input may not perturb the main test's exact
    // processedBlocks() or session-recovery assertions.
    auto displayInstance=entry->prepare(48000.,128,nullptr,0);
    auto* uiOwner=dynamic_cast<VocalReverbProcessor*>(displayInstance.get());
    assert(uiOwner);
    std::unique_ptr<juce::AudioProcessorEditor> ui(uiOwner->createEditor());
    assert(ui && ui->getWidth()==1120 && ui->getHeight()==430);
    auto* mainDecay=dynamic_cast<juce::Slider*>(
        ui->findChildWithID("armix.reverb.param.2"));
    auto* mainMix=dynamic_cast<juce::Slider*>(
        ui->findChildWithID("armix.reverb.param.0"));
    auto* presetSelect=dynamic_cast<juce::ComboBox*>(
        ui->findChildWithID("armix.reverb.preset"));
    auto* algorithmSelect=dynamic_cast<juce::ComboBox*>(
        ui->findChildWithID("armix.reverb.algorithm"));
    assert(mainDecay&&mainMix&&presetSelect&&algorithmSelect);
    auto* productTitle=dynamic_cast<juce::Label*>(
        ui->findChildWithID("armix.reverb.title"));
    assert(productTitle && productTitle->getText()=="REVERB-SIS");
    // The same embedded Inter typeface must render Windows screenshots and
    // release builds; a host-installed substitute is not sufficient.
    assert(productTitle->getFont().getTypefaceName().containsIgnoreCase("Inter"));
    // Visual status is intentionally hidden. PCM-applied ACK remains on the
    // processor and contextual tooltip, never a permanently printed stamp.
    assert(ui->findChildWithID("armix.reverb.status")==nullptr);
    assert(ui->getLocalBounds().contains(productTitle->getBounds()));
    assert(!productTitle->getBounds().intersects(presetSelect->getBounds()));
    assert(productTitle->getBottom()<mainDecay->getY());
    // Live LCDs show native-realistic physical units and round-trip text
    // edits to the SAME float parameter. No 8-decimal debug readouts.
    assert(mainDecay->getTextFromValue(2.05)=="2.05 s");
    assert(mainMix->getTextFromValue(.18)=="18 %");
    assert(std::fabs(mainMix->getValueFromText("27 %")-.27)<1.e-6);
    assert(std::fabs(mainDecay->getValueFromText("3.25 s")-3.25)<1.e-6);
    assert(mainDecay->isVisible()&&mainMix->isVisible());
    assert(!mainDecay->getBounds().intersects(mainMix->getBounds()));
    assert(presetSelect->getNumItems()==reverbSisCustomItem && algorithmSelect->getNumItems()==4);
    assert(presetSelect->getItemText(12)=="Master Ceremony");
    assert(presetSelect->getItemId(12)==13);
    assert(presetSelect->getItemText(13)=="Album Ready Vocal");
    // Validate every factory identity including appended presets.
    for(int i=0;i<reverbSisPresetCount;++i) {
        assert(presetSelect->getItemId(i)==i+1);
        assert(presetSelect->getItemText(i)==juce::String(vocalReverbPresetNames[static_cast<std::size_t>(i)]));
    }
    assert(presetSelect->getItemText(reverbSisPresetCount)=="Custom / saved");
    // Actual native ComboBox user-preset recall uses the same settings mailbox.
    {
        auto instance=entry->prepare(48000.,128,nullptr,0);
        auto* owner=dynamic_cast<VocalReverbProcessor*>(instance.get());
        std::unique_ptr<juce::AudioProcessorEditor> view(owner->createEditor());
        auto* editor=dynamic_cast<VocalReverbEditor*>(view.get());
        auto* list=dynamic_cast<juce::ComboBox*>(view->findChildWithID("armix.reverb.preset"));
        auto* save=dynamic_cast<juce::TextButton*>(view->findChildWithID("armix.reverb.preset.save"));
        assert(editor&&list&&save&&!save->isEnabled());
        assert(save->getButtonText().isEmpty());
        assert(save->getTitle()=="Save Reverb-Sis user preset");
        assert(save->getTooltip().contains("My Presets"));
        assert(static_cast<bool>(save->onClick));
        // Test the actual LookAndFeel path for enabled/disabled/hover/press,
        // without opening a modal dialog or modifying user preset storage.
        const auto saveIconImage=[&](bool hover,bool down) {
            juce::Image im(juce::Image::RGB,26,26,true);
            juce::Graphics g(im);
            auto& look=save->getLookAndFeel();
            look.drawButtonBackground(g,*save,juce::Colours::black,hover,down);
            look.drawButtonText(g,*save,hover,down);
            return im;
        };
        const auto disabledSave=saveIconImage(false,false);
        const auto inkPixels=[](const juce::Image& im) {
            int count=0;
            for(int y=4;y<20;++y)for(int x=5;x<21;++x) {
                const auto c=im.getPixelAt(x,y);
                if(c.getRed()>140&&c.getGreen()>160&&c.getBlue()>175)++count;
            }
            return count;
        };
        assert(inkPixels(disabledSave)==0);
        auto custom=vocalReverbFactoryPreset(13);custom.preset=-1;custom.values[0]=.137f;
        editor->bindUserPresetService([]{
            return std::vector<VocalReverbEditor::UserPresetEntry>{{"test-id","My Vocal"}};
        },[](const juce::String&){return juce::String{};},
        [&](const juce::String& id){return id=="test-id"&&owner->queueSettings(custom)>0;});
        assert(save->isEnabled()&&list->getItemText(reverbSisCustomItem)=="My Vocal");
        const auto normalSave=saveIconImage(false,false);
        const auto hoveredSave=saveIconImage(true,false);
        const auto pressedSave=saveIconImage(true,true);
        assert(inkPixels(normalSave)>15);
        assert(inkPixels(hoveredSave)>15&&inkPixels(pressedSave)>15);
        assert(normalSave.getPixelAt(3,12)!=hoveredSave.getPixelAt(3,12));
        assert(hoveredSave.getPixelAt(3,12)!=pressedSave.getPixelAt(3,12));
        list->setSelectedId(1000,juce::sendNotificationSync);
        assert(owner->settingsPending()&&owner->desiredSettings().values==custom.values);
        owner->consumeRealtimeEdits();
        VocalReverbSettings accepted{};
        assert(owner->acceptedSettings(accepted)&&accepted.values==custom.values&&accepted.voicing==custom.voicing);
        assert(view->findChildWithID("armix.reverb.album-ready")==nullptr);
        juce::MemoryBlock albumBytes;assert(owner->captureDetachedState(albumBytes));
        assert(albumBytes.getSize()==VocalReverbProcessor::albumStateBytes);
        auto restored=entry->prepare(48000.,128,albumBytes.getData(),static_cast<int>(albumBytes.getSize()));
        auto* restoredOwner=dynamic_cast<VocalReverbProcessor*>(restored.get());
        VocalReverbSettings decoded{};
        assert(restoredOwner&&restoredOwner->acceptedSettings(decoded)&&decoded.voicing==custom.voicing&&decoded.values==custom.values);
        for(int profile:{0,1,2,3,4,5,6,7,8,9}) {
            auto legacy=custom;legacy.voicing=profile;
            assert(owner->queueSettings(legacy)>0);
            assert(owner->captureDetachedState(albumBytes));
            assert(albumBytes.getSize()==(profile?VocalReverbProcessor::albumStateBytes:VocalReverbProcessor::stateBytes));
            auto copy=entry->prepare(48000.,128,albumBytes.getData(),static_cast<int>(albumBytes.getSize()));
            auto* legacyOwner=dynamic_cast<VocalReverbProcessor*>(copy.get());
            assert(legacyOwner&&legacyOwner->acceptedSettings(decoded)&&decoded.voicing==profile&&decoded.values==legacy.values);
        }
        auto invalidProfile=custom;invalidProfile.voicing=10;
        assert(owner->queueSettings(invalidProfile)==0);
        list->setSelectedId(1,juce::sendNotificationSync);
        assert(owner->captureDetachedState(albumBytes));
        assert(owner->acceptedSettings(decoded)&&decoded.voicing==vocalReverbFactoryPreset(0).voicing);
        editor->bindHostBypassReadback([]{return VocalReverbEditor::HostBypassState{};});
        assert(!save->isEnabled());
    }
    // Test actual selection and detached state round-trip independently
    // of the main faceplate/meter fixture.
    {
        auto speech=entry->prepare(48000.,128,nullptr,0);
        auto* owner=dynamic_cast<VocalReverbProcessor*>(speech.get());
        assert(owner);
        std::unique_ptr<juce::AudioProcessorEditor> editor(owner->createEditor());
        auto* select=dynamic_cast<juce::ComboBox*>(editor->findChildWithID("armix.reverb.preset"));
        assert(select);
        select->setSelectedId(13,juce::sendNotificationSync);
        juce::MemoryBlock saved;
        assert(owner->captureDetachedState(saved));
        auto restored=entry->prepare(48000.,128,saved.getData(),static_cast<int>(saved.getSize()));
        auto* decoded=dynamic_cast<VocalReverbProcessor*>(restored.get());
        VocalReverbSettings accepted{};
        assert(decoded&&decoded->acceptedSettings(accepted)&&accepted.preset==12&&
               accepted.values==mc.values&&accepted.algorithm==mc.algorithm);
    }
    // Combo label and down-chevron share EXACT row centre. Test both
    // native ComboBoxes rather than relying on developer screenshot eye.
    for(auto* combo : {presetSelect,algorithmSelect}) {
        assert(combo->getNumChildComponents()>0);
        const auto* text=dynamic_cast<juce::Label*>(combo->getChildComponent(0));
        assert(text);
        assert(std::abs(text->getBounds().getCentreY()-
                        combo->getHeight()/2)<=1);
        assert(text->getRight()<=combo->getWidth()-24);
        assert(text->getFont().getTypefaceName().containsIgnoreCase("Inter"));
    }
    auto* leftChevron=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.preset.previous"));
    auto* rightChevron=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.preset.next"));
    assert(leftChevron&&rightChevron&&
           leftChevron->getButtonText().isEmpty()&&
           rightChevron->getButtonText().isEmpty());
    assert(leftChevron->getBounds().getCentreY()==
           rightChevron->getBounds().getCentreY());
    assert(leftChevron->getBounds().getCentreY()==
           presetSelect->getBounds().getCentreY());
    assert(presetSelect->getBounds().getCentreX()==ui->getWidth()/2);
    assert(presetSelect->getChildComponent(0)->getBounds().getCentreX()==presetSelect->getWidth()/2);
    assert(leftChevron->getX()+rightChevron->getRight()==ui->getWidth());
    assert(mainDecay->getX()+mainMix->getRight()==ui->getWidth());
    const auto* wetLabel=ui->findChildWithID("armix.reverb.label.0");
    const auto* decayLabel=ui->findChildWithID("armix.reverb.label.2");
    assert(wetLabel&&decayLabel);
    assert(algorithmSelect->getBottom()<=wetLabel->getY());
    assert(!algorithmSelect->getBounds().intersects(wetLabel->getBounds()));
    assert(!productTitle->getBounds().intersects(decayLabel->getBounds()));
    assert(algorithmSelect->getBounds().getBottom()<mainMix->getY()+40);
    assert(mainMix->getY()==reverb_ui::FaceplateLayout::heroTop && mainDecay->getY()==reverb_ui::FaceplateLayout::heroTop);
    auto* power=dynamic_cast<juce::TextButton*>(ui->findChildWithID("armix.reverb.power"));
    auto* close=dynamic_cast<armix::ui::FloatingCloseButton*>(ui->findChildWithID("armix.reverb.close"));
    assert(power&&close&&power->isVisible()&&close->isVisible()&&!power->isEnabled());
    assert(power->getWidth()==26&&power->getHeight()==26);
    assert(close->getWidth()==24&&close->getHeight()==24);
    assert(power->getRight()+10==close->getX());
    assert(power->getY()+1==close->getY()&&close->getRight()==ui->getWidth()-25);
    assert(power->getButtonText().isEmpty()&&close->getTitle()=="Close Reverb-Sis");
    assert(power->getProperties().getWithDefault("armixFxState","").toString()=="unknown");
    assert(power->getBounds().getCentreY()==presetSelect->getBounds().getCentreY()-2);
    assert(close->getBounds().getCentreY()==power->getBounds().getCentreY());
    assert(algorithmSelect->getBounds().getCentreX()==983 && algorithmSelect->getWidth()==166);
    assert(close->getBottom()<60);
    assert(!power->getBounds().intersects(presetSelect->getBounds()));
    assert(!close->getBounds().intersects(presetSelect->getBounds()));
    const auto* saveChrome=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.preset.save"));
    assert(saveChrome&&saveChrome->isVisible()&&saveChrome->getButtonText().isEmpty());
    assert(saveChrome->getWidth()==26&&saveChrome->getHeight()==26);
    assert(saveChrome->getBounds().getCentreY()==power->getBounds().getCentreY());
    assert(saveChrome->getX()>rightChevron->getRight()+8);
    assert(saveChrome->getRight()+8==power->getX());
    assert(saveChrome->getBottom()<60);
    assert(!saveChrome->getBounds().intersects(presetSelect->getBounds()));
    assert(!saveChrome->getBounds().intersects(rightChevron->getBounds()));
    for(int i=0;i<6;++i) {
        auto* tab=dynamic_cast<juce::TextButton*>(
            ui->findChildWithID("armix.reverb.tab."+juce::String(i)));
        assert(tab&&tab->isVisible()&&!tab->getBounds().isEmpty());
        assert(ui->getLocalBounds().contains(tab->getBounds()));
    }
    assert(ui->findChildWithID("armix.reverb.tab.0")->getX()+
           ui->findChildWithID("armix.reverb.tab.5")->getRight()==ui->getWidth());
    // Layout-contract QA across ALL six actual JUCE pages, not just the
    // factory MIX screenshot. Text bounds have 7px gutters in each 115px
    // column; previous 120px labels overlapped their neighbours by 5px.
    for(int page=0;page<6;++page) {
        auto* button=dynamic_cast<juce::TextButton*>(
            ui->findChildWithID("armix.reverb.tab."+juce::String(page)));
        assert(button && button->onClick);
        button->onClick();
        std::array<juce::Rectangle<int>,7> occupied{};
        int visibleLabels=0, visibleKnobs=0;
        for(int i=0;i<13;++i) {
            auto* label=ui->findChildWithID(
                "armix.reverb.label."+juce::String(i));
            auto* slider=dynamic_cast<juce::Slider*>(ui->findChildWithID(
                "armix.reverb.param."+juce::String(i)));
            assert(label && slider);
            if(label->isVisible()) {
                assert(visibleLabels<7);
                assert(ui->getLocalBounds().contains(label->getBounds()));
                for(int j=0;j<visibleLabels;++j)
                    assert(!occupied[static_cast<std::size_t>(j)].intersects(
                        label->getBounds()));
                occupied[static_cast<std::size_t>(visibleLabels++)]=label->getBounds();
                if(i!=0&&i!=2) {
                    assert(label->getWidth()<=110);
                    assert(label->getY()==reverb_ui::FaceplateLayout::smallCaptionY && slider->getY()==reverb_ui::FaceplateLayout::smallTop);
                }
            }
            if(slider->isVisible()) {
                ++visibleKnobs;
                using F=reverb_ui::FaceplateLayout;
                const bool hero=i==0||i==2;
                const auto layout=slider->getLookAndFeel().getSliderLayout(*slider);
                const auto dial=layout.sliderBounds.translated(slider->getX(),slider->getY());
                const auto lcd=layout.textBoxBounds.translated(slider->getX(),slider->getY());
                assert(dial.getCentreX()==label->getBounds().getCentreX());
                assert(dial.getCentreY()==(hero?F::heroCentreY:F::smallCentreY));
                assert(dial.getWidth()==(hero?F::heroDial:F::smallDial));
                assert(lcd.getCentreX()==dial.getCentreX()&&lcd.getCentreY()==F::lcdCentreY);
                assert(lcd.getY()>=F::lcdTop&&lcd.getBottom()<=F::lcdBottom);
                // Include LED glow/stroke beyond nominal rotary draw rectangle.
                const float radius=reverb_ui::graphite::DialGeometry{hero}.extent();
                assert(radius<slider->getWidth()*.5f);
                assert(radius<dial.getWidth()*.5f);
                assert(dial.getCentreY()-radius>label->getBottom());
                assert(dial.getCentreY()+radius<lcd.getY());
                bool labelClicks=true,childClicks=true;
                label->getInterceptsMouseClicks(labelClicks,childClicks);
                assert(!labelClicks&&!childClicks);
            }
        }
        assert(visibleLabels==7 && visibleKnobs==7);
        assert(mainDecay->isVisible()&&mainMix->isVisible());
        // Tabs cannot sit on top of the small-control captions.
        for(int i=0;i<6;++i) {
            auto* tab=ui->findChildWithID(
                "armix.reverb.tab."+juce::String(i));
            for(const auto& rect:occupied)
                assert(!tab->getBounds().intersects(rect));
        }
    }
    auto* restoreMix=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.tab.0"));
    assert(restoreMix && restoreMix->onClick);
    restoreMix->onClick();
    auto* firstPage=dynamic_cast<juce::Slider*>(
        ui->findChildWithID("armix.reverb.param.1"));
    auto* motionPage=dynamic_cast<juce::Slider*>(
        ui->findChildWithID("armix.reverb.param.8"));
    assert(firstPage&&firstPage->isVisible()&&motionPage&&!motionPage->isVisible());
    for(int id=0;id<13;++id) {
        auto* knob=dynamic_cast<juce::Slider*>(
            ui->findChildWithID("armix.reverb.param."+juce::String(id)));
        assert(knob);
        assert(knob->getSliderStyle()==juce::Slider::RotaryHorizontalVerticalDrag);
        if(knob->isVisible())assert(ui->getLocalBounds().contains(knob->getBounds()));
    }
    // Real signal, never synthetic animated LED graphics. The separate
    // native JUCE DSP measures four actual L/R in/out block peaks, and the
    // 30 Hz editor timer consumes ONLY those atomics.
    juce::AudioBuffer<float> liveMeterPcm(2,128);
    juce::MidiBuffer liveMeterMidi;
    for(int block=0;block<16;++block) {
        for(int sample=0;sample<128;++sample) {
            const double phase=(block*128+sample)*0.039f;
            liveMeterPcm.setSample(0,sample,
                                  static_cast<float>(.42*std::sin(phase)));
            liveMeterPcm.setSample(1,sample,
                                  static_cast<float>(.31*std::sin(phase*.83)));
        }
        displayInstance->processBlock(liveMeterPcm,liveMeterMidi);
    }
    juce::Thread::sleep(42);
    juce::Timer::callPendingTimersSynchronously();
    static_assert(reverb_ui::FaceplateLayout::tabRuleY==203);
    static_assert(reverb_ui::FaceplateLayout::smallCaptionY==224);
    auto snapshot=ui->createComponentSnapshot(ui->getLocalBounds());
    assert(snapshot.isValid()&&snapshot.getWidth()==1120&&snapshot.getHeight()==430);
    assert(snapshot.getPixelAt(16,16)!=snapshot.getPixelAt(568,353));
    // V6 clean graphite, broad central light and luminous blue LCD.
    const auto sum=[](juce::Colour c){return int(c.getRed())+int(c.getGreen())+int(c.getBlue());};
    const auto metalPixel=snapshot.getPixelAt(30,300);
    const auto lcdPixel=snapshot.getPixelAt(30,376);
    assert(std::abs(int(metalPixel.getBlue())-int(metalPixel.getRed()))<12);
    assert(lcdPixel.getBlue()>lcdPixel.getRed()+20);
    for(float scale:{1.f,1.25f,1.5f,2.f}) {
        const auto face=ui->createComponentSnapshot(ui->getLocalBounds(),true,scale);
        // JUCE 8.0.15 rounds snapshot dimensions and maps to the actual raster.
        assert(face.getWidth()==juce::roundToInt(1120.f*scale)&&
               face.getHeight()==juce::roundToInt(430.f*scale));
        const float sx=face.getWidth()/1120.f,sy=face.getHeight()/430.f;
        for(int x:{30,560,1090})for(int y:{409,414,416}) {
            const auto c=face.getPixelAt(int(x*sx),int(y*sy));
            assert(c.getRed()==23&&c.getGreen()==26&&c.getBlue()==29);
        }
    }
    const auto& skin=reverb_ui::graphite::assets();
    assert(skin.knob.isValid()&&skin.metal.isValid());
    assert(skin.knob.getWidth()==480&&skin.knob.getHeight()==444);
    assert(skin.metal.getWidth()==2240&&skin.metal.getHeight()==860);
    assert(&skin==&reverb_ui::graphite::assets());
    assert(skin.knob.getPixelAt(0,0).getAlpha()==0);
    assert(skin.knob.getPixelAt(240,229).getAlpha()==255);
    assert(sum(skin.metal.getPixelAt(1120,160))>sum(skin.metal.getPixelAt(40,650))+45);
    assert(sum(skin.knob.getPixelAt(240,229))>sum(skin.knob.getPixelAt(240,349))+60);
    using G=reverb_ui::graphite::DialGeometry;
    std::array<int,2> tickWidths{},tickHeights{},pointerWidths{},pointerHeights{};
    for(bool hero:{true,false}) {
        const G d{hero};
        assert(d.count()==(hero?23:11));
        assert(d.length()==9.f&&d.height()==4.f&&d.pointerRadius()==4.1f);
        assert(std::abs(d.bezelGap()-(hero?5.f:5.86546f))<.05f);
        assert(std::abs(d.chordGap()-8.80097f)<.01f);
        assert(std::abs(d.chordGap()-G{true}.chordGap())<.001f);
        // Identical clearance across all adjacent seats, including the
        // full-scale endpoints. A projected rotated seat envelope proves
        // the chord calculation independently of the ring formula.
        const float angle=d.halfStep();
        const auto rightmost=[&](float a) {
            float result=-1000.f;
            for(float u:{-d.seatWidth()*.5f,d.seatWidth()*.5f})
                for(float v:{-d.seatHeight()*.5f,d.seatHeight()*.5f}) {
                    const auto p=juce::Point<float>(u,v).transformedBy(
                        G::tickTransform(a,d.ring()*std::sin(a),-d.ring()*std::cos(a)));
                    result=std::max(result,p.x);
                }
            return result;
        };
        assert(std::abs(-2.f*rightmost(-angle)-d.chordGap())<.001f);
        const auto horizontal=juce::Point<float>(1.f,0.f).transformedBy(G::tickTransform(0.f,0.f,0.f));
        const auto vertical=juce::Point<float>(1.f,0.f).transformedBy(G::tickTransform(juce::MathConstants<float>::halfPi,0.f,0.f));
        assert(std::abs(horizontal.y)<.001f&&std::abs(horizontal.x-1.f)<.001f);
        assert(std::abs(vertical.x)<.001f&&std::abs(vertical.y-1.f)<.001f);
        // Render the production path at 2x; count actual bright LEDs at
        // both endpoints, and measure orientation of the top centre LED.
        const auto knobImage=[&](float value){
            juce::Image im(juce::Image::ARGB,480,480,true);
            juce::Graphics g(im);g.addTransform(juce::AffineTransform::scale(2.f));
            reverb_ui::graphite::drawKnob(g,120.f,120.f,hero,value,
                juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f);
            return im;
        };
        const auto min=knobImage(0.f),max=knobImage(1.f);
        const auto blue=[](juce::Colour c){return c.getAlpha()>180&&c.getBlue()>150&&c.getBlue()>c.getRed()+30;};
        int before=0,after=0;
        for(int y=0;y<480;++y)for(int x=0;x<480;++x) {
            if(blue(min.getPixelAt(x,y)))++before;
            if(blue(max.getPixelAt(x,y)))++after;
        }
        assert(after>before+60);
        const int topY=int(std::lround(240.f-2.f*d.ring()));
        int minX=480,maxX=-1,minY=480,maxY=-1;
        const int halfWindow=11;
        for(int yy=topY-halfWindow;yy<=topY+halfWindow;++yy)
            for(int xx=240-halfWindow;xx<=240+halfWindow;++xx)
                if(blue(max.getPixelAt(xx,yy))) {
                    minX=std::min(minX,xx);maxX=std::max(maxX,xx);
                    minY=std::min(minY,yy);maxY=std::max(maxY,yy);
                }
        assert(maxX>=minX&&maxY>=minY&&maxX-minX>maxY-minY);
        const int k=hero?0:1;
        tickWidths[k]=maxX-minX+1;tickHeights[k]=maxY-minY+1;
        const auto midpoint=knobImage(.5f);
        const int pointerY=int(std::lround(240.f-2.f*d.pointerOrbit()));
        minX=480;maxX=-1;minY=480;maxY=-1;
        for(int yy=pointerY-11;yy<=pointerY+11;++yy)
            for(int xx=229;xx<=251;++xx)
                if(blue(midpoint.getPixelAt(xx,yy))) {
                    minX=std::min(minX,xx);maxX=std::max(maxX,xx);
                    minY=std::min(minY,yy);maxY=std::max(maxY,yy);
                }
        assert(maxX>=minX&&maxY>=minY);
        pointerWidths[k]=maxX-minX+1;pointerHeights[k]=maxY-minY+1;
    }
    assert(std::abs(tickWidths[0]-tickWidths[1])<=2);
    assert(std::abs(tickHeights[0]-tickHeights[1])<=2);
    assert(std::abs(pointerWidths[0]-pointerWidths[1])<=2);
    assert(std::abs(pointerHeights[0]-pointerHeights[1])<=2);
    // Group centred at x560; independent left/right 20px gutters.
    using M=reverb_ui::MeterLayout;
    static_assert(M::firstDotY==97 && M::secondDotY==126 && M::tickY==108);
    static_assert(M::groupLeft+M::groupRight==1120);
    static_assert(M::dotsLeftX-M::leftLabelX-M::leftLabelWidth==20);
    static_assert(M::rightLabelX-M::dotsRightX-19*M::pitch-M::dotSize==20);
    static_assert(M::dotsLeftX+M::dotsRightX+M::bankWidth==1120);
    static_assert(M::leftLabelWidth==M::rightLabelWidth);
    static_assert(M::tickOffset(-60)==3 && M::tickOffset(-24)==113 &&
                  M::tickOffset(-6)==173 && M::tickOffset(0)==193);
    static_assert(M::segmentX(false,0)>M::segmentX(false,19));
    static_assert(M::segmentX(true,0)<M::segmentX(true,19));
    static_assert(M::segmentX(false,0)+M::segmentX(true,0)+M::dotSize==1120);
    static_assert(M::scaleX(false,0)<M::scaleX(false,-24));
    static_assert(M::scaleX(true,0)>M::scaleX(true,-24));
    // Verify scale-label rectangles do not collide with adjacent labels,
    // including the zero-signal origin; independent of paint order.
    std::array<juce::Rectangle<int>,7> scaleLabels{};
    std::size_t labelIndex=0;
    for(bool right:{false,true})
        for(int db:M::scaleMarks)
            scaleLabels[labelIndex++]={M::scaleX(right,db)-M::scaleLabelWidth/2,
                                      M::tickY,M::scaleLabelWidth,11};
    scaleLabels[labelIndex]={560-M::originLabelWidth/2,M::tickY,M::originLabelWidth,11};
    for(std::size_t i=0;i<scaleLabels.size();++i) {
        assert(ui->getLocalBounds().contains(scaleLabels[i]));
        for(std::size_t j=i+1;j<scaleLabels.size();++j)
            assert(!scaleLabels[i].intersects(scaleLabels[j]));
    }
    assert(M::litCount(-80.f)==0 && M::litCount(-60.f)==0);
    assert(M::litCount(-24.f)==12 && M::litCount(-6.f)==18);
    assert(M::litCount(0.f)==20 && M::litCount(6.f)==20);
    assert(juce::String(M::leftLabels[0])=="INPUT L");
    assert(juce::String(M::rightLabels[0])=="INPUT R");
    assert(juce::String(M::leftLabels[1])=="OUTPUT L");
    assert(juce::String(M::rightLabels[1])=="OUTPUT R");
    // Guard incremental live paint: every segment and its glow, not only
    // the pixels that happen to be visible in a full component snapshot.
    for(int x : {M::dotsLeftX,M::dotsRightX})
        for(int y : {M::firstDotY,M::secondDotY})
            for(int segment=0;segment<M::segments;++segment) {
                const juce::Rectangle<int> led(x+segment*M::pitch,y,
                                                M::dotSize,M::dotSize);
                assert(M::dirtyBounds().contains(led.expanded(M::glowMargin)));
            }
    assert(ui->getLocalBounds().contains(M::dirtyBounds()));
    // At least the left input meter has a true bright PCM segment; the
    // outermost dot stays dark because input is safely below 0 dBFS.
    for(bool right:{false,true}) {
        const auto inner=snapshot.getPixelAt(M::segmentX(right,0)+2,M::firstDotY+3);
        const auto outer=snapshot.getPixelAt(M::segmentX(right,19)+2,M::firstDotY+3);
        assert(inner.getBlue()>outer.getBlue()+40);
    }
    // These are snapshots of the ACTUAL JUCE AudioProcessorEditor canvas.
    // No HTML mockup, screenshot reference, or image synthesis involved.
    const auto saveImage=[](const juce::Image& picture,const char* name) {
        const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(name);
        juce::FileOutputStream out(file);
        assert(out.openedOk());
        juce::PNGImageFormat png;
        assert(png.writeImageToStream(picture,out));
        out.flush();
        assert(file.existsAsFile() && file.getSize()>10000);
    };
    saveImage(snapshot,"ArSonMix_Vocal_Reverb_Native_MIX_100.png");
    // The actual editor must show all three accepted host gates, not a
    // local toggle. A missing lease is never reported as BYPASSED.
    auto* reverbEditor=dynamic_cast<VocalReverbEditor*>(ui.get());
    assert(reverbEditor);
    using Overlay=VocalReverbEditor::HostOverlay;
    assert(reverbEditor->hostOverlay()==Overlay::none);
    VocalReverbEditor::HostBypassState host{true,false,false,false};
    int powerRequests=0;
    bool rejectPower=false;
    reverbEditor->bindHostPower([&](bool bypass){
        ++powerRequests;
        if(rejectPower)return false;
        host.slotBypassed=bypass;return true;
    },[&]{return host;});
    assert(power->isEnabled()&&power->getToggleState());
    power->onClick();
    assert(powerRequests==1 && host.slotBypassed && !power->getToggleState());
    assert(power->getProperties().getWithDefault("armixFxState","").toString()=="off");
    power->onClick();
    assert(powerRequests==2 && !host.slotBypassed && power->getToggleState());
    assert(power->getProperties().getWithDefault("armixFxState","").toString()=="on");
    rejectPower=true;
    power->onClick();
    assert(powerRequests==3 && !host.slotBypassed && power->getToggleState());
    rejectPower=false;
    const auto amberPixels=[](const juce::Image& image) {
        int count=0;
        for(int y=164;y<286;++y)for(int x=300;x<820;++x) {
            const auto c=image.getPixelAt(x,y);
            if(c.getRed()>150&&c.getGreen()>60&&
               c.getRed()>c.getGreen()+30&&c.getGreen()>c.getBlue()+35)++count;
        }
        return count;
    };
    for(int gate=0;gate<3;++gate) {
        host={true,gate==0,gate==1,gate==2};
        reverbEditor->synchronizeHostBypass();
        assert(reverbEditor->hostOverlay()==Overlay::bypassed);
        assert(mainMix->isEnabled()); // valid bypassed FX remains editable
        assert(close->isEnabled()&&!power->getToggleState());
        assert(power->isEnabled()==(gate==0));
        assert(power->getProperties().getWithDefault("armixFxState","").toString()==
               (gate==0?"off":"rack-off"));
        if(gate!=0) {
            const int before=powerRequests;
            power->onClick();
            assert(powerRequests==before);
        }
        const auto picture=ui->createComponentSnapshot(ui->getLocalBounds());
        assert(amberPixels(picture)>amberPixels(snapshot)+200);
        if(gate==0)saveImage(picture,"ArSonMix_Vocal_Reverb_Native_BYPASSED_100.png");
    }
    host={false,true,true,true};
    reverbEditor->synchronizeHostBypass();
    assert(reverbEditor->hostOverlay()==Overlay::unavailable&&!mainMix->isEnabled());
    assert(!power->isEnabled()&&close->isEnabled());
    assert(power->getProperties().getWithDefault("armixFxState","").toString()=="unknown");
    host={true,false,false,false};
    reverbEditor->synchronizeHostBypass();
    assert(reverbEditor->hostOverlay()==Overlay::none&&mainMix->isEnabled());
    auto* motion=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.tab.4"));
    assert(motion&&motion->onClick);
    motion->onClick(); // same page handler as a real click, no audio change
    assert(motionPage->isVisible()&&!firstPage->isVisible());
    assert(mainDecay->isVisible()&&mainMix->isVisible());
    auto motionImage=ui->createComponentSnapshot(ui->getLocalBounds(),true,1.5f);
    assert(motionImage.isValid()&&motionImage.getWidth()==1680&&
           motionImage.getHeight()==645);
    saveImage(motionImage,"ArSonMix_Vocal_Reverb_Native_MOTION_150.png");
    auto* duck=dynamic_cast<juce::Slider*>(
        ui->findChildWithID("armix.reverb.param.12"));
    assert(duck && !duck->isVisible()); // MOTION has no duplicate DUCKER
    auto* duckTab=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.tab.5"));
    assert(duckTab && duckTab->onClick);
    duckTab->onClick();
    assert(duck->isVisible() && !motionPage->isVisible());
    assert(mainDecay->isVisible() && mainMix->isVisible());
    auto* nextPreset=dynamic_cast<juce::TextButton*>(
        ui->findChildWithID("armix.reverb.preset.next"));
    assert(nextPreset&&nextPreset->onClick);
    nextPreset->onClick(); // control-side draft update, not an ASIO ACK
    assert(presetSelect->getSelectedId()==2);
    // Close immediately, without a timer tick or PCM ACK. Reopen must show
    // pending intent and the next PCM callback must apply it even when closed.
    assert(uiOwner->settingsPending());
    const auto beforeCloseAck=uiOwner->appliedRequestId();
    ui.reset();
    ui.reset(uiOwner->createEditor());
    auto* reopenedPreset=dynamic_cast<juce::ComboBox*>(
        ui->findChildWithID("armix.reverb.preset"));
    assert(reopenedPreset&&reopenedPreset->getSelectedId()==2);
    ui.reset();
    assert(uiOwner->appliedRequestId()==beforeCloseAck);
    liveMeterPcm.clear();
    displayInstance->processBlock(liveMeterPcm,liveMeterMidi);
    assert(!uiOwner->settingsPending());
    VocalReverbSettings reopenedAccepted{};
    assert(uiOwner->acceptedSettings(reopenedAccepted)&&reopenedAccepted.preset==1);
    // Offline editing and 1000 fast intents: no backlog, no premature ACK,
    // no lost final setting; prepare/restart does not discard the mailbox.
    uiOwner->releaseResources();
    auto offline=vocalReverbFactoryPreset(0);
    offline.preset=-1;
    const auto beforeOffline=uiOwner->appliedRequestId();
    std::uint64_t last=0;
    for(int i=0;i<1000;++i) {
        offline.values[0]=static_cast<float>(i%100)/100.f;
        last=uiOwner->queueSettings(offline);
        assert(last>beforeOffline);
    }
    assert(uiOwner->settingsPending()&&!uiOwner->stateSnapshotQuiescent());
    juce::MemoryBlock blocked;
    uiOwner->getStateInformation(blocked);
    assert(blocked.getSize()==0);
    assert(uiOwner->appliedRequestId()==beforeOffline);
    uiOwner->prepareToPlay(48000.,128);
    assert(uiOwner->isReady()&&uiOwner->settingsPending());
    liveMeterPcm.clear();
    displayInstance->processBlock(liveMeterPcm,liveMeterMidi);
    assert(uiOwner->appliedRequestId()==last&&uiOwner->stateSnapshotQuiescent());
    assert(uiOwner->acceptedSettings(reopenedAccepted)&&
           reopenedAccepted.values[0]==offline.values[0]);

    // Real JUCE Slider pointer down/drag/up handlers, all 13 controls.
    // Each intermediate value must reach the live PCM before mouse-up.
    // Test the shipping editor/adapter at typical low ASIO block sizes.
    for(const auto rate : {44100.,48000.,96000.}) {
        const int frames=rate==44100.?32:rate==48000.?64:128;
        auto gestureInstance=entry->prepare(rate,frames,nullptr,0);
        auto* gestureProcessor=dynamic_cast<VocalReverbProcessor*>(gestureInstance.get());
        assert(gestureProcessor);
        std::unique_ptr<juce::AudioProcessorEditor> gestureUi(gestureProcessor->createEditor());
        gestureUi->setVisible(true); // real component hit-testing needs visible root
        auto reference=entry->prepare(rate,frames,nullptr,0);
        assert(reference);
        juce::AudioBuffer<float> audio(2,frames),referenceAudio(2,frames);
        bool compareMix=true;
        double mixDifference=0.;
        juce::MidiBuffer gestureMidi;
        std::uint64_t sampleIndex=0;
        std::array<float,2> previous{};
        float worstStep=0.f;
        const auto render=[&](int blocks) {
            for(int b=0;b<blocks;++b) {
                for(int j=0;j<frames;++j,++sampleIndex) {
                    const double phase=6.283185307179586*static_cast<double>(sampleIndex)/rate;
                    audio.setSample(0,j,static_cast<float>(.12*std::sin(220.*phase)+.035*std::sin(997.*phase)));
                    audio.setSample(1,j,static_cast<float>(.11*std::sin(224.*phase)+.03*std::sin(883.*phase)));
                }
                if(compareMix)
                    for(int ch=0;ch<2;++ch)
                        referenceAudio.copyFrom(ch,0,audio,ch,0,frames);
                gestureInstance->processBlock(audio,gestureMidi);
                if(compareMix) {
                    reference->processBlock(referenceAudio,gestureMidi);
                    for(int ch=0;ch<2;++ch)for(int j=0;j<frames;++j) {
                        const double delta=audio.getSample(ch,j)-referenceAudio.getSample(ch,j);
                        mixDifference+=delta*delta;
                    }
                }
                for(int ch=0;ch<2;++ch)for(int j=0;j<frames;++j) {
                    const auto y=audio.getSample(ch,j);
                    assert(std::isfinite(y)&&std::abs(y)<1.f);
                    worstStep=std::max(worstStep,std::abs(y-previous[static_cast<std::size_t>(ch)]));
                    previous[static_cast<std::size_t>(ch)]=y;
                }
            }
        };
        render(static_cast<int>(rate*.5/frames)); // warm audible wet history
        assert(mixDifference<1.e-12); // identical control and initial PCM
        constexpr std::array<int,13> pageFor{{0,0,0,1,1,3,0,0,4,4,0,0,5}};
        for(int index=0;index<13;++index) {
            auto* tab=dynamic_cast<juce::TextButton*>(gestureUi->findChildWithID(
                "armix.reverb.tab."+juce::String(pageFor[static_cast<std::size_t>(index)])));
            assert(tab&&tab->onClick);tab->onClick();
            auto* knob=dynamic_cast<juce::Slider*>(gestureUi->findChildWithID(
                "armix.reverb.param."+juce::String(index)));
            assert(knob&&knob->isVisible()&&knob->isEnabled());
            assert(knob->getMouseDragSensitivity()==280);
            const auto origin=juce::Point<float>(knob->getWidth()*.5f,knob->getHeight()*.45f);
            const auto local=origin.roundToInt()+knob->getPosition();
            const auto* hit=gestureUi->getComponentAt(local);
            assert(hit&&(hit==knob||knob->isParentOf(hit)));
            const auto downTime=juce::Time::getCurrentTime();
            const auto source=juce::Desktop::getInstance().getMainMouseSource();
            const auto event=[&](juce::Point<float> pos,bool held,bool moved) {
                return juce::MouseEvent(source,pos,
                    juce::ModifierKeys(held?juce::ModifierKeys::leftButtonModifier:0),
                    1.f,0.f,0.f,0.f,0.f,knob,knob,juce::Time::getCurrentTime(),
                    origin,downTime,1,moved);
            };
            const auto before=knob->getValue();
            const auto normalized=knob->valueToProportionOfLength(before);
            const float direction=normalized<.5?1.f:-1.f;
            const auto beforeId=gestureProcessor->appliedRequestId();
            knob->mouseDown(event(origin,true,false));
            assert(std::abs(knob->getValue()-before)<1.e-5);
            std::uint64_t ack=beforeId;
            for(int step=1;step<=8;++step) {
                const auto pos=origin.translated(0.f,-direction*step*5.f);
                knob->mouseDrag(event(pos,true,true));
                assert(gestureProcessor->settingsPending());
                render(1);
                assert(gestureProcessor->appliedRequestId()>ack);
                ack=gestureProcessor->appliedRequestId();
                VocalReverbSettings readback{};
                assert(gestureProcessor->acceptedSettings(readback));
                assert(std::abs(readback.values[static_cast<std::size_t>(index)]-
                                static_cast<float>(knob->getValue()))<1.e-5f);
                render(3);
            }
            if(index==0) {
                // Real rendered audio must diverge from a fixed-control
                // reference while the mouse is STILL down, not just ACK.
                assert(mixDifference>1.e-8);
                compareMix=false;
            }
            knob->mouseUp(event(origin.translated(0.f,-direction*40.f),false,true));
            assert(gestureProcessor->appliedRequestId()==ack);
            assert(!gestureProcessor->settingsPending());
            assert(std::abs(knob->getValue()-before)>1.e-5);
        }
        // A bounded low-level band-limited source plus wet history should
        // not yield gross discontinuities. This is objective regression,
        // not a subjective "inaudible on all hardware" certification.
        assert(worstStep<.15f);
    }
    // Concurrent single-producer/PCM-consumer stress: every accepted
    // packet must be a coherent complete factory snapshot, never torn.
    auto concurrent=entry->prepare(48000.,32,nullptr,0);
    auto* concurrentReverb=dynamic_cast<VocalReverbProcessor*>(concurrent.get());
    assert(concurrentReverb);
    std::atomic<bool> producerDone{false};
    std::thread pcmConsumer([&] {
        juce::AudioBuffer<float> pcm(2,32);
        juce::MidiBuffer midi;
        std::uint64_t previous=0;
        for(int block=0;block<200000;++block) {
            pcm.clear();
            concurrent->processBlock(pcm,midi);
            const auto id=concurrentReverb->appliedRequestId();
            assert(id>=previous);
            previous=id;
            VocalReverbSettings received{};
            if(concurrentReverb->acceptedSettings(received)) {
                assert(received.preset>=0 && received.preset<reverbSisPresetCount);
                const auto expected=vocalReverbFactoryPreset(received.preset);
                assert(received.values==expected.values &&
                       received.algorithm==expected.algorithm&&received.voicing==expected.voicing);
            }
            if(producerDone.load(std::memory_order_acquire)&&
               !concurrentReverb->settingsPending())return;
            if((block&31)==0)std::this_thread::yield();
        }
        assert(false && "latest intent failed to converge");
    });
    std::uint64_t concurrentLast=0;
    VocalReverbSettings lastSubmitted{};
    for(int i=0;i<5000;++i) {
        lastSubmitted=vocalReverbFactoryPreset(i%reverbSisPresetCount);
        concurrentLast=concurrentReverb->queueSettings(lastSubmitted);
        assert(concurrentLast>0);
        if((i&31)==0)std::this_thread::yield();
    }
    producerDone.store(true,std::memory_order_release);
    pcmConsumer.join();
    assert(concurrentReverb->appliedRequestId()==concurrentLast);
    VocalReverbSettings concurrentAccepted{};
    // Compare the actual submitted intent, independent of catalogue size.
    assert(concurrentReverb->acceptedSettings(concurrentAccepted)&&
           concurrentAccepted.preset==lastSubmitted.preset&&
           concurrentAccepted.algorithm==lastSubmitted.algorithm&&
           concurrentAccepted.voicing==lastSubmitted.voicing&&
           concurrentAccepted.values==lastSubmitted.values);
    assert(!concurrentReverb->settingsPending());
    assert(concurrentReverb->stateSnapshotQuiescent());

    assert(created->getLatencySamples()==0);
    auto* typed=dynamic_cast<VocalReverbProcessor*>(created.get());
    assert(typed&&typed->isReady());
    juce::MemoryBlock state;
    created->getStateInformation(state);
    assert(static_cast<int>(state.getSize())==VocalReverbProcessor::albumStateBytes);
    auto restored=entry->prepare(44100.,64,state.getData(),static_cast<int>(state.getSize()));
    assert(restored);
    auto invalid=state;
    invalid[0]=0;
    assert(!entry->prepare(48000.,128,invalid.getData(),static_cast<int>(invalid.getSize())));
    assert(!entry->prepare(48000.,128,state.getData(),static_cast<int>(state.getSize())-1));
    invalid=state;
    // Reject algorithm outside 4-way native catalog.
    invalid[12]=99;invalid[13]=0;invalid[14]=0;invalid[15]=0;
    assert(!entry->prepare(48000.,128,invalid.getData(),static_cast<int>(invalid.getSize())));
    auto edited=vocalReverbFactoryPreset(5);
    edited.values[static_cast<std::size_t>(arverb::Parameter::Mix)]=0.5f;
    edited.preset=-1;
    const auto request=typed->queueSettings(edited);
    assert(request>0 && !typed->stateSnapshotQuiescent());
    // Shared rack bypass still consumes one edit on audio callback.
    typed->consumeRealtimeEdits();
    assert(typed->appliedRequestId()==request);
    assert(typed->stateSnapshotQuiescent());
    VocalReverbSettings acknowledged{};
    assert(typed->acceptedSettings(acknowledged));
    assert(acknowledged.preset==-1);
    assert(acknowledged.values[0]==.5f);
    created->getStateInformation(state);
    auto copy=entry->prepare(48000.,128,state.getData(),static_cast<int>(state.getSize()));
    assert(copy);
    auto* copyTyped=dynamic_cast<VocalReverbProcessor*>(copy.get());
    assert(copyTyped&&copyTyped->acceptedSettings(acknowledged));
    assert(acknowledged.values[0]==.5f && acknowledged.algorithm==3);
    auto bad=edited;
    bad.values[1]=std::numeric_limits<float>::quiet_NaN();
    assert(typed->queueSettings(bad)==0);
    assert(typed->appliedRequestId()==request);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2,128);
    double tail=0.;
    for(int block=0;block<440;++block) {
        buffer.clear();
        if(block==0) {buffer.setSample(0,0,.65f);buffer.setSample(1,0,.65f);}
        created->processBlock(buffer,midi);
        for(int ch=0;ch<2;++ch)for(int i=0;i<128;++i) {
            const float y=buffer.getSample(ch,i);
            assert(std::isfinite(y) && std::abs(y)<12.f);
            if(block>15)tail+=static_cast<double>(y)*y;
        }
    }
    assert(tail>1.e-8 && typed->processedBlocks()==440);
    // Fail-closed state after seal: an audio-owned FX cannot be mutated by
    // old session bytes while published.
    typed->sealForRealtime();
    assert(!typed->restoreUnpublishedState(state.getData(),static_cast<int>(state.getSize())));
    // Zero added sample latency is distinct from intentionally delayed WET
    // reflections: 0% Mix must pass the very first dry sample unchanged.
    auto zeroMix=vocalReverbFactoryPreset(0);
    zeroMix.values[static_cast<std::size_t>(arverb::Parameter::Mix)]=0.f;
    zeroMix.preset=-1;
    auto drySeed=entry->prepare(48000.,64,nullptr,0);
    auto* drySeedTyped=dynamic_cast<VocalReverbProcessor*>(drySeed.get());
    assert(drySeedTyped);
    assert(drySeedTyped->queueSettings(zeroMix)>0);
    drySeedTyped->consumeRealtimeEdits();
    juce::MemoryBlock dryState;
    drySeed->getStateInformation(dryState);
    auto coldDry=entry->prepare(48000.,64,dryState.getData(),
                                static_cast<int>(dryState.getSize()));
    assert(coldDry && coldDry->getLatencySamples()==0);
    juce::AudioBuffer<float> dryPcm(2,64);
    dryPcm.clear();
    dryPcm.setSample(0,0,.7f);
    dryPcm.setSample(1,0,-.5f);
    coldDry->processBlock(dryPcm,midi);
    assert(std::fabs(dryPcm.getSample(0,0)-.7f)<2.e-6f);
    assert(std::fabs(dryPcm.getSample(1,0)+.5f)<2.e-6f);
    for(int i=1;i<64;++i) {
        assert(std::fabs(dryPcm.getSample(0,i))<1.e-6f);
        assert(std::fabs(dryPcm.getSample(1,i))<1.e-6f);
    }

    // Each singing preset must be an ACTUAL native C++ stereo wet tail.
    // Stage the preset BEFORE prepare() so its first ASIO callback does not
    // need to regenerate expensive reverb coefficients.
    for(int program=0;program<reverbSisPresetCount;++program) {
        auto seed=entry->prepare(48000.,64,nullptr,0);
        auto* seedTyped=dynamic_cast<VocalReverbProcessor*>(seed.get());
        assert(seedTyped);
        auto preset=vocalReverbFactoryPreset(program);
        preset.values[static_cast<std::size_t>(arverb::Parameter::Mix)]=1.f;
        preset.preset=-1;
        assert(seedTyped->queueSettings(preset)>0);
        seedTyped->consumeRealtimeEdits();
        juce::MemoryBlock wetState;
        seed->getStateInformation(wetState);
        auto wet=entry->prepare(48000.,64,wetState.getData(),
                                static_cast<int>(wetState.getSize()));
        assert(wet && wet->getLatencySamples()==0);
        juce::AudioBuffer<float> p(2,128);
        double eLeft=0.,eRight=0.,eFold=0.;
        for(int block=0;block<256;++block) {
            p.clear();
            if(block==0) {p.setSample(0,0,.8f);p.setSample(1,0,.8f);}
            wet->processBlock(p,midi);
            if(block==0) {
                // 100% wet with nonzero pre-delay: no dry first-sample leak.
                assert(std::fabs(p.getSample(0,0))<1.e-6f);
                assert(std::fabs(p.getSample(1,0))<1.e-6f);
            }
            for(int j=0;j<128;++j) {
                const double a=p.getSample(0,j),b=p.getSample(1,j);
                assert(std::isfinite(a)&&std::isfinite(b));
                assert(std::fabs(a)<12. && std::fabs(b)<12.);
                if(block>32) {eLeft+=a*a;eRight+=b*b;eFold+=(a+b)*(a+b)*.25;}
            }
        }
        assert(eLeft>1.e-8 && eRight>1.e-8 && eFold>1.e-9);
        assert(eFold>.08*.5*(eLeft+eRight)); // no predominantly antiphase tail
    }

    // Native rack bypass must NOT freeze an audible room tail. Drain only
    // after the fade finishes, feeding silence into the same FDN, then idle
    // with zero DSP work. No ring-buffer reset spike in the PCM callback.
    const auto beforeDrain=typed->processedBlocks();
    typed->onRealtimeBypass(true,true);
    assert(!typed->canSkipParkedBypass());
    for(int i=0;i<4000;++i) {
        buffer.clear();
        created->processBlock(buffer,midi);
    }
    const auto parked=typed->processedBlocks();
    assert(parked>beforeDrain&&typed->canSkipParkedBypass());
    for(int i=0;i<20;++i) {
        buffer.clear();
        created->processBlock(buffer,midi);
    }
    assert(typed->processedBlocks()==parked);
    // Simulate the SAME FxInstance full-bypass contract: exactly one
    // mailbox edit is ACKed by the host hook per callback, not a hidden
    // second pop from the continuous tail-rendering processBlock().
    auto updateA=vocalReverbFactoryPreset(1),updateB=vocalReverbFactoryPreset(2);
    const auto idA=typed->queueSettings(updateA);
    const auto idB=typed->queueSettings(updateB);
    assert(idA && idB>idA && !typed->stateSnapshotQuiescent());
    typed->consumeRealtimeEdits();
    buffer.clear();
    created->processBlock(buffer,midi);
    // Latest complete intent wins. No stale preset A is rendered first.
    assert(typed->appliedRequestId()==idB);
    assert(typed->stateSnapshotQuiescent());
    typed->consumeRealtimeEdits();
    buffer.clear();
    created->processBlock(buffer,midi);
    assert(typed->appliedRequestId()==idB);
    assert(typed->stateSnapshotQuiescent());
    typed->onRealtimeBypass(false,false);
    assert(!typed->canSkipParkedBypass());
    float worstGhost=0.f;
    for(int i=0;i<40;++i) {
        buffer.clear();
        created->processBlock(buffer,midi);
        for(int sample=0;sample<128;++sample)
            worstGhost=std::max(worstGhost,
                std::max(std::fabs(buffer.getSample(0,sample)),
                         std::fabs(buffer.getSample(1,sample))));
    }
    assert(worstGhost<1.e-3f);

    // Hidden tank regression: dry-only output while bypassed is silent,
    // but the wet network may still contain the last phrase. Do not park
    // just because the post-mix measurement is zero.
    auto* hidden=dynamic_cast<VocalReverbProcessor*>(coldDry.get());
    assert(hidden);
    for(int i=0;i<64;++i) {
        dryPcm.clear();
        dryPcm.setSample(0,0,.6f);
        dryPcm.setSample(1,0,.6f);
        coldDry->processBlock(dryPcm,midi);
    }
    hidden->onRealtimeBypass(true,true);
    for(int i=0;i<800;++i) {
        dryPcm.clear();
        coldDry->processBlock(dryPcm,midi);
    }
    const auto hiddenDraining=hidden->processedBlocks();
    dryPcm.clear();
    coldDry->processBlock(dryPcm,midi);
    assert(hidden->processedBlocks()==hiddenDraining+1); // >1s, still draining
    for(int i=0;i<5000;++i) {
        dryPcm.clear();
        coldDry->processBlock(dryPcm,midi);
    }
    const auto hiddenParked=hidden->processedBlocks();
    dryPcm.clear();
    coldDry->processBlock(dryPcm,midi);
    assert(hidden->processedBlocks()==hiddenParked);

    // True zero-cost bypass before first audio render: initial BYPASS does
    // not start a needless empty 8-line delay network on a live mixer.
    auto coldBypass=entry->prepare(48000.,64,nullptr,0);
    auto* coldTyped=dynamic_cast<VocalReverbProcessor*>(coldBypass.get());
    assert(coldTyped);
    coldTyped->onRealtimeBypass(true,true);
    dryPcm.clear();
    coldBypass->processBlock(dryPcm,midi);
    assert(coldTyped->processedBlocks()==0);
    coldTyped->onRealtimeBypass(false,false);

    // Actual shared host lease: once the existing tail drain completes,
    // the parked path must stop host processBlock and preserve dry PCM.
    {
        auto prepared=entry->prepare(48000.,128,nullptr,0);
        auto* reverb=dynamic_cast<VocalReverbProcessor*>(prepared.get());
        assert(reverb);
        armix::mixer::LiveChannelFxGraph::FxInstance host(
            std::move(prepared),VocalReverbProcessor::catalogIdentity,"Reverb-Sis",128);
        std::array<float,128> left{},right{};
        for(int block=0;block<16;++block){
            left.fill(.125f);right.fill(-.25f);host.render(left.data(),right.data(),128);
        }
        host.bypassRequested.store(true);
        for(int block=0;block<6000&&!host.dspParkedBypassBlocks.load();++block){
            left.fill(.125f);right.fill(-.25f);host.render(left.data(),right.data(),128);
        }
        assert(host.dspParkedBypassBlocks.load()>0&&reverb->canSkipParkedBypass());
        const auto processed=host.dspProcessedBlocks.load();
        const auto parkedCount=host.dspParkedBypassBlocks.load();
        const auto ack=reverb->queueSettings(vocalReverbFactoryPreset(2));
        assert(ack>0);
        for(int block=0;block<32;++block){
            left.fill(.125f);right.fill(-.25f);host.render(left.data(),right.data(),128);
            for(int i=0;i<128;++i)assert(left[i]==.125f&&right[i]==-.25f);
        }
        assert(host.dspProcessedBlocks.load()==processed);
        assert(host.dspParkedBypassBlocks.load()==parkedCount+32);
        assert(reverb->appliedRequestId()==ack);
        host.bypassRequested.store(false);
        left.fill(.125f);right.fill(-.25f);host.render(left.data(),right.data(),128);
        assert(host.dspProcessedBlocks.load()==processed+1);
        assert(!reverb->canSkipParkedBypass());
    }

    // Prepare/automation smoke across common monitoring sample rates;
    // the native FX cannot secretly add a plugin delay or create a second
    // PCM processing pipeline.
    for(const double rate : {44100.,48000.,96000.,192000.}) {
        auto instance=entry->prepare(rate,32,nullptr,0);
        assert(instance && instance->getLatencySamples()==0);
        juce::AudioBuffer<float> small(2,32);
        for(int block=0;block<32;++block) {
            small.clear();
            if(block==0)small.setSample(0,0,.5f);
            instance->processBlock(small,midi);
            for(int ch=0;ch<2;++ch)for(int j=0;j<32;++j)
                assert(std::isfinite(small.getSample(ch,j)));
        }
    }
    return 0;
}
