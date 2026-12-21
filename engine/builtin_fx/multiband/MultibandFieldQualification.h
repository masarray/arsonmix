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
inline int run(const juce::File& output,const juce::String& source,std::unique_ptr<juce::AudioProcessor> owner) {
    if(!output.createDirectory().wasOk())return 2;
    const auto report=output.getChildFile("report.txt");
    if(!report.replaceWithText("RUNNING "+source+"\n"))return 2;
    try {
        auto* prepared=dynamic_cast<MultibandProcessor*>(owner.get());
        require(prepared&&prepared->isReady()&&prepared->getLatencySamples()==0,"actual native registry factory prepare");
        auto& p=*prepared;
        armix::mixer::LiveChannelFxGraph::FxInstance slot(std::move(owner),MultibandProcessor::catalogIdentity,"Multiband Dynamics",128);
        require(slot.nativeControl&&slot.continuousBypassProcessing,"retained graph");
        auto destroy=[&](juce::AudioProcessorEditor* ptr){if(ptr){p.editorBeingDeleted(ptr);delete ptr;}};
        std::unique_ptr<juce::AudioProcessorEditor,decltype(destroy)> owned(p.createEditorAndMakeActive(),destroy);
        auto* editor=dynamic_cast<MultibandV41Editor*>(owned.get());
        require(editor&&editor->getWidth()==1040&&editor->getHeight()==560&&editor->assetsValid(),"native faceplate and exact asset sizes");
        editor->setVisible(true); // getComponentAt requires a visible root, even in offscreen smoke
        // Real component hit-testing, including the owner-reported right header.
        for(auto p: {juce::Point<int>{20,20},{300,20},{558,20},{750,20},{900,20},{960,20},{999,20},{1034,20}})
            require(editor->headerDraggableAt(p),"header background must drag across both sides");
        for(auto p: {juce::Point<int>{323,24},{400,24},{541,24},{600,24},{650,24},{700,24},{985,24},{1013,24},{200,150},{310,365}})
            require(!editor->headerDraggableAt(p),"controls and plot must not drag window");
        {
            // Exercise the actual production editor down/drag/up implementation
            // and JUCE ComponentDragger without moving the CI desktop cursor.
            juce::DocumentWindow window("Multiband drag regression",juce::Colours::black,0,false);
            window.setBounds(100,100,1040,560);
            window.addAndMakeVisible(editor);
            editor->setTopLeftPosition(0,0);
            auto gesture=[&](juce::Point<float> start,juce::Point<int> delta,bool moves){
                const auto before=window.getPosition();
                const auto time=juce::Time::getCurrentTime();
                const auto source=juce::Desktop::getInstance().getMainMouseSource();
                const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
                auto event=[&](juce::Point<float> where,bool dragged,juce::ModifierKeys mods){
                    return juce::MouseEvent(source,where,mods,1.f,0.f,0.f,0.f,0.f,editor,editor,time,start,time,1,dragged);
                };
                editor->mouseDown(event(start,false,left));
                editor->mouseDrag(event(start+delta.toFloat(),true,left));
                editor->mouseUp(event(start,true,juce::ModifierKeys{}));
                require(window.getPosition()==before+(moves?delta:juce::Point<int>{}),"editor titlebar gesture displacement");
                // A new drag event after release may never carry the old lease.
                const auto released=window.getPosition();
                editor->mouseDrag(event(start+delta.toFloat(),true,left));
                require(window.getPosition()==released,"released drag must not move window");
            };
            gesture({40.f,20.f},{25,17},true);
            gesture({800.f,20.f},{-31,13},true);
            gesture({960.f,20.f},{19,-12},true);
            gesture({400.f,24.f},{23,10},false); // preset button
            gesture({985.f,24.f},{23,10},false); // power button
            gesture({1013.f,24.f},{23,10},false); // close button
            window.removeChildComponent(editor);
        }
        editor->bindHostPower([&](bool b){slot.bypassRequested.store(b);return true;},[&]{return slot.bypassRequested.load()?1:0;});
        editor->setHostVisible(true);
        auto find=[&](const juce::String& id)->juce::Component*{
            for(int i=0;i<editor->getNumChildComponents();++i){auto* c=editor->getChildComponent(i);if(c->getComponentID()==id)return c;}return nullptr;
        };
        auto hit=[&](juce::Component* c){require(c&&c->isVisible()&&editor->getComponentAt(c->getBounds().getCentre())==c,"control center reachable by real JUCE hit test");};
        auto click=[&](const juce::String& id){auto* b=dynamic_cast<juce::Button*>(find(id));require(b&&b->isVisible()&&b->isEnabled()&&bool(b->onClick),"visible button");hit(b);b->onClick();};
        auto slider=[&](const juce::String& id,double v){auto* s=dynamic_cast<juce::Slider*>(find(id));require(s&&s->isVisible(),"visible slider");hit(s);s->setValue(v,juce::sendNotificationSync);};
        auto number=[&](const juce::String& id,const juce::String& value){auto* n=dynamic_cast<juce::Label*>(find(id));require(n&&n->isVisible()&&bool(n->onTextChange),"visible numeric edit");hit(n);n->setText(value,juce::dontSendNotification);n->onTextChange();};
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
            return image;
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
        settle();const auto selected=screenshot("selected");
        // Check the actual JUCE paint, not the colour constants. Crop to the rose
        // response; exclude the band tabs, transfer plot, and power button.
        auto roseCore=[](const juce::Image& image){
            int pixels=0;
            for(int y=113;y<219;++y)for(int x=400;x<526;++x){
                const auto c=image.getPixelAt(x,y);
                if(c.getRed()>190&&int(c.getRed())-int(c.getGreen())>83
                   &&int(c.getBlue())-int(c.getGreen())>28)++pixels;
            }
            return pixels;
        };
        click("multiband.bandBypass.2");settle();
        const auto bypassedBand=screenshot("band-bypass");
        require(roseCore(selected)>28&&roseCore(selected)>roseCore(bypassedBand)+24,
                "selected native response is visibly brighter than band bypass");
        click("multiband.bandBypass.2");settle();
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
        // Exercise all six real selected-band sliders plus input/output and
        // typed crossover, mix, expert values and A/B (no synthetic click ACK).
        for(int i=0;i<6;++i)slider("multiband.slider."+juce::String(i),.42);
        slider("multiband.trim.0",.55);slider("multiband.trim.1",.45);
        number("multiband.cross.0","150");number("multiband.mix","85%");
        settle();require(std::abs(p.accepted().mix-.85)<.0001&&p.accepted().crossover[0]==150.,"numeric mapping");
        const auto numeric=p.accepted();number("multiband.mix","invalid");settle();require(p.accepted()==numeric,"invalid numeric input unchanged");
        click("multiband.expert");number("multiband.knee","9 dB");number("multiband.stereoLink","75%");settle();
        require(p.accepted().band[2].compressor.knee==9.&&p.accepted().band[2].stereoLink==.75,"expert controls");
        click("multiband.expert");const auto beforeAB=p.accepted();click("multiband.ab");settle();click("multiband.ab");settle();
        require(p.accepted()==beforeAB,"A/B roundtrip");
        click("multiband.preset.next");settle();require(p.accepted().band[0].compressor.ratio>1.,"preset next");
        click("multiband.preset.prev");settle();require(p.accepted().band[0].compressor.ratio==1.,"preset previous");
        click("multiband.reset");settle();
        // Exercise actual relative mouse dispatch on value label (not onTextChange/setValue).
        {
            auto* n=dynamic_cast<multiband_v41::Number*>(find("multiband.value.0"));hit(n);
            const auto before=p.requested();
            const auto pos=n->getLocalBounds().getCentre().toFloat();const auto time=juce::Time::getCurrentTime();
            const auto source=juce::Desktop::getInstance().getMainMouseSource();
            const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
            auto event=[&](juce::Point<float> where,bool dragged,juce::ModifierKeys mods){return juce::MouseEvent(source,where,mods,1.f,0.f,0.f,0.f,0.f,n,n,time,pos,time,1,dragged);};
            n->mouseDown(event(pos,false,left));n->mouseDrag(event(pos-juce::Point<float>{0.f,20.f},true,left));n->mouseUp(event(pos-juce::Point<float>{0.f,20.f},true,juce::ModifierKeys{}));settle();
            require(p.accepted().band[2].compressor.ratio>before.band[2].compressor.ratio,"relative numeric pointer drag reaches native ACK");
            click("multiband.undo");settle();require(p.accepted()==before,"one gesture undo");
        }
        // Real input/output measurement and an undoable, bounded output trim correction.
        require(p.submit(neutral),"neutral match fixture");settle();
        number("multiband.trim.value.1","-6 dB");settle();const auto beforeMatch=p.accepted();
        click("multiband.gainMatch");
        for(int i=0;i<65;++i){for(int j=0;j<16;++j)block(false);editor->refreshForQualification();}
        settle();require(p.accepted().outputDb>beforeMatch.outputDb+3.&&p.accepted().outputDb<=beforeMatch.outputDb+6.001,"measured bounded gain match");
        click("multiband.undo");settle();require(p.accepted()==beforeMatch,"gain match undo");
        click("multiband.gainMatch");click("multiband.gainMatch");settle();require(p.accepted()==beforeMatch,"gain match cancellation audio neutral");
        click("multiband.env");click("multiband.autoGain");click("multiband.ms");settle();
        require(p.accepted().band[2].detector==Detector::envelope&&p.accepted().band[2].autoMakeup&&p.accepted().midSide,"Env, auto makeup, M/S native ACK");
        click("multiband.stereo");settle();require(!p.accepted().midSide,"Stereo mode native ACK");
        auto selectTrim=[&](int x){const juce::Point<float> pos{float(x),455.f};require(editor->getComponentAt(pos.toInt())==editor,"meter channel selector hit");
            const auto time=juce::Time::getCurrentTime();const auto source=juce::Desktop::getInstance().getMainMouseSource();
            const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
            editor->mouseDown(juce::MouseEvent(source,pos,left,1.f,0.f,0.f,0.f,0.f,editor,editor,time,pos,time,1,false));
            editor->mouseUp(juce::MouseEvent(source,pos,juce::ModifierKeys{},1.f,0.f,0.f,0.f,0.f,editor,editor,time,pos,time,1,false));};
        click("multiband.trim.link.0");number("multiband.trim.value.0","-3 dB");settle();
        selectTrim(902);number("multiband.trim.value.0","-6 dB");settle();
        require(!p.accepted().inputLinked&&p.accepted().inputDb==-3.&&p.accepted().inputRightDb==-6.,"independent LR trim ACK");
        const auto independent=p.accepted();selectTrim(888);require(p.requested()==independent,"channel selection cannot alter trim");
        auto* readout=dynamic_cast<juce::Label*>(find("multiband.trim.value.0"));require(readout&&readout->getText()=="-3.0","left trim readback after selecting right");
        selectTrim(902);require(readout->getText()=="-6.0","right trim readback");
        click("multiband.trim.link.0");settle();require(p.accepted().inputLinked&&p.accepted().inputDb==-4.5,"explicit relink");
        click("multiband.trim.link.1");selectTrim(995);number("multiband.trim.value.1","-9 dB");settle();
        require(!p.accepted().outputLinked&&p.accepted().outputRightDb==-9.,"independent right output ACK");
        selectTrim(982);number("multiband.trim.value.1","-3 dB");settle();require(p.accepted().outputDb==-3.&&p.accepted().outputRightDb==-9.,"left output edit preserves right");
        click("multiband.trim.link.1");settle();require(p.accepted().outputLinked&&p.accepted().outputDb==-6.,"output relink ACK");
        click("multiband.band.remove");settle();require(bandCount(p.accepted().splitMask)==3,"real group merge ACK");
        click("multiband.band.remove");settle();require(bandCount(p.accepted().splitMask)==2,"real second merge ACK");
        click("multiband.band.add");settle();require(bandCount(p.accepted().splitMask)==3,"real split ACK");
        click("multiband.band.add");settle();require(p.accepted().splitMask==7,"four band restoration ACK");
        // The rendered All Bands quick controls and Details must be reachable
        // and alter the same canonical band settings without selecting solo.
        click("multiband.all");number("multiband.quick.1.0","-28 dB");settle();
        require(p.accepted().band[1].compressor.threshold==-28.,"all bands quick edit ACK");
        const auto beforeDetails=p.accepted();click("multiband.details.1");require(p.requested()==beforeDetails,"Details navigation audio neutral");
        // Real editor transfer handle mouse gesture on the currently rendered curve.
        {
            const auto st=p.accepted().band[1].compressor;
            const auto x=651.f+float((st.threshold+60.)/60.*171.);
            const auto y=201.f-float((st.threshold+gainLaw(st.threshold,st)+60.)/60.*105.);
            const juce::Point<float> pos{x,y};require(editor->getComponentAt(pos.toInt())==editor,"transfer plot hit");
            const auto time=juce::Time::getCurrentTime();const auto source=juce::Desktop::getInstance().getMainMouseSource();
            const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
            auto event=[&](juce::Point<float> where,bool dragged,juce::ModifierKeys mods){return juce::MouseEvent(source,where,mods,1.f,0.f,0.f,0.f,0.f,editor,editor,time,pos,time,1,dragged);};
            const auto end=pos+juce::Point<float>{17.f,0.f};
            editor->mouseDown(event(pos,false,left));editor->mouseDrag(event(end,true,left));editor->mouseUp(event(end,true,juce::ModifierKeys{}));settle();
            require(p.accepted().band[1].compressor.threshold>st.threshold+4.,"transfer point pointer drag native ACK");
            click("multiband.undo");settle();require(p.accepted()==beforeDetails,"transfer gesture undo");
        }
        // Audition files are generated exclusively OFFLINE by this smoke command.
        // Original four-second musical surrogate, same input and sample timeline;
        // never presented as a recorded-music listening result.
        Settings program;for(auto& b:program.band){b.compressor.threshold=-30.;b.compressor.ratio=3.;b.compressor.range=-12.;b.compressor.attackMs=15.;b.compressor.releaseMs=120.;}
        require(p.submit(program),"program settings");settle();
        constexpr int count=192000;
        auto makeWave=[&](const char* name){
            const auto file=output.getChildFile(name);file.deleteFile();
            auto out=std::make_unique<juce::FileOutputStream>(file);
            require(out->openedOk(),"audition WAV open");
            require(out->write("RIFF",4)&&out->writeInt(36+count*4)&&out->write("WAVEfmt ",8)&&out->writeInt(16)&&out->writeShort(1)&&out->writeShort(2)&&out->writeInt(48000)&&out->writeInt(192000)&&out->writeShort(4)&&out->writeShort(16)&&out->write("data",4)&&out->writeInt(count*4),"audition WAV header");
            return out;
        };
        auto dry=makeWave("audition-dry.wav"),wet=makeWave("audition-wet.wav");
        auto pcm16=[](float x){return static_cast<short>(std::lround(std::clamp(x,-1.f,1.f)*32767.f));};
        double inEnergy=0.,outEnergy=0.,peak=0.;
        for(int base=0;base<count;base+=128){
            for(int i=0;i<128;++i){
                const double time=double(base+i)/48000.,beat=std::fmod(time,.5),step=std::floor(time*2.);
                const double env=std::min({1.,time*20.,(4.-time)*20.});
                const double bass=.27*std::sin(2.*pi*55.*time)*(.35+.65*std::exp(-beat*5.));
                const double chord=.095*(std::sin(2.*pi*220.*time)+std::sin(2.*pi*277.183*time)+std::sin(2.*pi*329.628*time))*(.45+.55*std::exp(-beat*4.));
                const double note=step<4?440.:523.251;
                const double melody=.11*(std::sin(2.*pi*note*time)+.22*std::sin(4.*pi*note*time))*std::min(1.,beat*80.)*std::exp(-beat*3.);
                const double transient=.08*std::sin(2.*pi*3100.*time)*std::min(1.,beat*600.)*std::exp(-beat*36.);
                l[i]=float(env*(bass+chord+melody+transient));r[i]=float(env*(bass+.75*chord+.84*melody-transient*.65));
                inEnergy+=double(l[i])*l[i]+double(r[i])*r[i];
                require(dry->writeShort(pcm16(l[i]))&&dry->writeShort(pcm16(r[i])),"write dry audition");
            }
            slot.render(l.data(),r.data(),128,false);
            require(!slot.processFaulted(),"audition graph");
            for(int i=0;i<128;++i){require(std::isfinite(l[i])&&std::isfinite(r[i]),"audition finite");
                peak=std::max({peak,std::abs(double(l[i])),std::abs(double(r[i]))});
                outEnergy+=double(l[i])*l[i]+double(r[i])*r[i];
                require(wet->writeShort(pcm16(l[i]))&&wet->writeShort(pcm16(r[i])),"write wet audition");}
            p.serviceControl();
        }
        dry.reset();wet.reset();require(peak<1.&&outEnergy>0.&&outEnergy<inEnergy,"musical surrogate bounded active compression");
        const auto audition=juce::String("Synthetic program 4 s; RMS delta ")+juce::String(10.*std::log10(outEnergy/inEnergy),2)+" dB; wet peak "+juce::String(20.*std::log10(peak),2)+" dBFS. Subjective listening not performed.\n";
        require(output.getChildFile("audition.txt").replaceWithText(audition),"audition receipt");
        owned.reset();require(!p.getActiveEditor(),"editor deletion");
        owned.reset(p.createEditorAndMakeActive());editor=dynamic_cast<MultibandV41Editor*>(owned.get());
        require(editor&&editor->assetsValid(),"editor reopen");
        owned.reset();
        return report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_PASS "+source+"\n1040x560 actual editor snapshots; retained PCM, ACK, controls, state, bypass and reopen. Offline synthetic signal only.\n")?0:2;
    }catch(const std::exception& e){report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_FAIL "+source+" "+juce::String(e.what())+"\n");return 1;}
    catch(...){report.replaceWithText("MULTIBAND_V41_NATIVE_SMOKE_FAIL "+source+" unknown error\n");return 1;}
}
}
