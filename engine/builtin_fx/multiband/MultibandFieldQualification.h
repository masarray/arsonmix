// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../MultibandProcessor.h"
#include "../../core/LiveChannelFxGraph.h"
#include <stdexcept>
#include <memory>
namespace armix::builtin_fx::multiband::qualification {
inline void require(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
// Message thread, private offline FIELD qualification. Same compiled processor,
// editor and retained graph as the product; no device, WebView or Show startup.
inline int run(const juce::File& output,const juce::String& source) {
    if(!output.createDirectory().wasOk())return 2;
    const auto report=output.getChildFile("report.txt");
    if(!report.replaceWithText("RUNNING "+source+"\n"))return 2;
    try {
        auto owner=std::make_unique<MultibandProcessor>();auto& p=*owner;
        p.prepareToPlay(48000,128);require(p.isReady()&&p.getLatencySamples()==0,"prepare");
        armix::mixer::LiveChannelFxGraph::FxInstance slot(std::move(owner),MultibandProcessor::catalogIdentity,"Multiband Dynamics",128);
        require(slot.nativeControl&&slot.continuousBypassProcessing,"retained graph");
        auto destroy=[&](juce::AudioProcessorEditor* ptr){if(ptr){p.editorBeingDeleted(ptr);delete ptr;}};
        std::unique_ptr<juce::AudioProcessorEditor,decltype(destroy)> owned(p.createEditorAndMakeActive(),destroy);
        auto* editor=dynamic_cast<MultibandV41Editor*>(owned.get());
        require(editor&&editor->getWidth()==1040&&editor->getHeight()==560&&editor->assetsValid(),"native faceplate and exact asset sizes");
        editor->bindHostPower([&](bool b){slot.bypassRequested.store(b);return true;},[&]{return slot.bypassRequested.load()?1:0;});
        editor->setHostVisible(true);
        auto find=[&](const juce::String& id)->juce::Component*{
            for(int i=0;i<editor->getNumChildComponents();++i){auto* c=editor->getChildComponent(i);if(c->getComponentID()==id)return c;}return nullptr;
        };
        auto click=[&](const juce::String& id){auto* b=dynamic_cast<juce::Button*>(find(id));require(b&&b->isVisible()&&b->isEnabled()&&bool(b->onClick),"visible button");b->onClick();};
        auto slider=[&](const juce::String& id,double v){auto* s=dynamic_cast<juce::Slider*>(find(id));require(s&&s->isVisible(),"visible slider");s->setValue(v,juce::sendNotificationSync);};
        auto screenshot=[&](const char* name){
            editor->refreshForQualification();
            const auto image=editor->createComponentSnapshot(editor->getLocalBounds(),true,1.f);
            require(image.isValid()&&image.getWidth()==1040&&image.getHeight()==560,"native screenshot");
            const auto file=output.getChildFile(juce::String(name)+".png");file.deleteFile();
            juce::FileOutputStream stream(file);juce::PNGImageFormat png;
            require(stream.openedOk()&&png.writeImageToStream(image,stream),"write native screenshot");
            if(juce::String(name)=="selected"){
                const auto review=output.getChildFile("selected-review.jpg");review.deleteFile();
                juce::FileOutputStream jpegStream(review);juce::JPEGImageFormat jpeg;jpeg.setQuality(.78f);
                require(jpegStream.openedOk()&&jpeg.writeImageToStream(image.rescaled(832,448),jpegStream),"write native review image");
            }
        };
        std::array<float,128> l{},r{};std::uint64_t sample=0;
        auto block=[&](bool bypass){
            for(int i=0;i<128;++i,++sample){l[i]=float(.19*std::sin(sample*.032)+.15*std::sin(sample*.22)+.08*std::sin(sample*.81));r[i]=-.7f*l[i];}
            slot.render(l.data(),r.data(),128,bypass);
            require(!slot.processFaulted(),"graph render");
            for(int i=0;i<128;++i)require(std::isfinite(l[i])&&std::isfinite(r[i]),"finite PCM");
            p.serviceControl();
        };
        auto settle=[&](bool bypass=false){for(int i=0;i<32;++i)block(bypass);require(p.stateSnapshotQuiescent()&&p.accepted()==p.requested(),"actual graph ACK");editor->refreshForQualification();};
        const auto neutral=p.requested();
        click("multiband.band.2");click("multiband.display.2");require(p.requested()==neutral,"navigation audio-neutral");
        slider("multiband.slider.0",.37);slider("multiband.threshold",.60);
        require(p.requested().band[2].compressor.ratio>1.&&std::abs(p.requested().band[2].compressor.threshold+32.)<.001,"canonical mapping");
        settle();screenshot("selected");
        const auto edited=p.requested();click("multiband.link");slider("multiband.slider.0",.45);settle();
        require(p.accepted().band[0].compressor.ratio>1.,"relative link");
        click("multiband.undo");settle();require(p.accepted()==edited,"group undo");
        click("multiband.redo");settle();require(p.accepted().band[0].compressor.ratio>1.,"redo");
        click("multiband.link");click("multiband.all");screenshot("all-bands");click("multiband.all");
        const auto beforeLimiter=p.requested();click("multiband.limiter");require(p.requested()==beforeLimiter,"disclosure audio neutral");click("multiband.stage");
        settle();require(p.accepted().band[2].limiter.enabled,"limiter stage enable");screenshot("limiter");click("multiband.limiter");
        click("multiband.expert");screenshot("expert");click("multiband.expert");
        click("multiband.rms");settle();require(p.accepted().band[2].detector==Detector::rms,"RMS");
        click("multiband.peak");click("multiband.adaptive");settle();require(p.accepted().band[2].detector==Detector::peak&&p.accepted().band[2].adaptive,"Peak adaptive");
        click("multiband.bandBypass.2");settle();require(p.accepted().band[2].bypass,"band bypass");click("multiband.bandBypass.2");settle();
        click("multiband.display.4");screenshot("history");click("multiband.display.3");screenshot("spectral-gr");click("multiband.display.0");
        const auto beforeLearn=p.requested();click("multiband.learn");
        for(int i=0;i<16;++i){for(int j=0;j<20;++j)block(false);editor->refreshForQualification();}
        require(p.requested()==beforeLearn,"learn preview audio neutral");
        auto* apply=find("multiband.learn.apply");require(apply&&apply->isVisible(),"actual spectrum learn proposal");
        screenshot("learn");click("multiband.learn.apply");settle();require(p.accepted().crossover!=beforeLearn.crossover,"learn atomic apply");
        click("multiband.solo.2");settle();require(p.accepted().soloMask!=0,"solo audition");screenshot("solo");
        editor->setHostVisible(false);settle();require(p.accepted().soloMask==0,"hide clears audition");
        editor->setHostVisible(true);
        click("multiband.power");require(slot.bypassRequested.load(),"host bypass");settle(true);screenshot("bypass");
        // Bypass remains dry and editable; no hidden auto-enable.
        slider("multiband.slider.0",.5);settle(true);require(slot.bypassRequested.load(),"edit while bypassed");
        click("multiband.power");require(!slot.bypassRequested.load(),"host enable");settle();
        juce::MemoryBlock saved;p.getStateInformation(saved);require(saved.getSize()==StateCodec::bytes,"accepted state serialization");
        Settings restored;require(StateCodec::decode(saved.getData(),saved.getSize(),48000.,restored)&&restored==p.accepted(),"state roundtrip");
        require(!p.restoreUnpublishedState(saved.getData(),int(saved.getSize())),"sealed state restore guard");
        owned.reset();require(!p.getActiveEditor(),"editor deletion");
        owned.reset(p.createEditorAndMakeActive());editor=dynamic_cast<MultibandV41Editor*>(owned.get());
        require(editor&&editor->assetsValid(),"editor reopen");
        owned.reset();
        return report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_PASS "+source+"\n1040x560 actual editor snapshots; retained PCM, ACK, controls, state, bypass and reopen. Offline synthetic signal only.\n")?0:2;
    }catch(const std::exception& e){report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_FAIL "+source+" "+juce::String(e.what())+"\n");return 1;}
    catch(...){report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_FAIL "+source+" unknown error\n");return 1;}
}
}
