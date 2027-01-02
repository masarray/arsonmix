// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/NativeHotkeyCommandPlan.h"
#include "native_mixer_probe_peer.h"
#include "NativeMixerPilotWindow.h"
#include "../src/browser/BrowserWorkspaceLayout.h"
#include "../src/ArSonFixedFxFace.h"
#include "../src/NativeBuiltInFxBypassOverlay.h"
#include "NativeAuxiliaryPanels.h"
#include "NativeAuxiliaryWindow.h"
#include "NativeChannelIdentityPanel.h"
#include "NativePlayerPanel.h"
#include "NativePlayerRibbon.h"
#include "NativeMidiPanel.h"
#include "NativeFxShortcutPanel.h"
#include "../src/NativeTrackExport.h"
#include <chrono>
#include <set>
#if JUCE_LINUX
#include <sys/resource.h>
#endif
#include <iostream>
#include <cstdlib>
using namespace armix::native_mixer;
namespace armix::native_mixer {
struct NativeSmartIoToastRenderProbe {
    static void paint(NativeSmartIoToast& toast,juce::Graphics& graphics,juce::uint32 age){
        toast.paintFrame(graphics,age);
    }
    static bool textFitsBubble(NativeSmartIoToast& toast){
        return toast.narrationBounds.contains(toast.narrationTextBounds)&&
            toast.narrationLayout.getHeight()>0.f&&
            toast.narrationLayout.getHeight()<=float(toast.narrationTextBounds.getHeight())&&
            toast.narrationLayout.getWidth()<=float(toast.narrationTextBounds.getWidth())+0.5f;
    }
    static bool containsControl(NativeSmartIoToast& toast,juce::Component& control){
        return toast.narrationBounds.contains(toast.getLocalArea(&control,control.getLocalBounds()));
    }
    static bool compactOffer(NativeSmartIoToast& toast,juce::Component& action){
        const auto shell=toast.narrationBounds,art=toast.artworkBounds();
        const auto actionBounds=toast.getLocalArea(&action,action.getLocalBounds());
        const float textBottom=float(toast.narrationTextBounds.getY())+toast.narrationLayout.getHeight();
        const float tip=toast.bubbleTailY()+2.f;
        return shell.getY()<=4&&shell.getHeight()<toast.getHeight()-30&&
            shell.contains(actionBounds)&&textBottom<=float(actionBounds.getY())&&
            textBottom>=float(actionBounds.getY()-10)&&
            tip>=float(art.getY()+16)&&tip<=float(art.getY()+23)&&
            std::abs((shell.getX()-11)-art.getRight())<=4;
    }
    static juce::Image settledOfferRaster(NativeSmartIoToast& toast){
        toast.started=juce::Time::getMillisecondCounter()-NativeSmartIoToast::speechEntranceMs;
        toast.narrationEntranceSettled=true;
        toast.setBubbleControlAlpha(1.f);
        return toast.createComponentSnapshot(toast.getLocalBounds(),false);
    }
    static bool settledBubbleIsOpaque(NativeSmartIoToast& toast) {
        const auto image=settledOfferRaster(toast);
        const auto box=toast.narrationBounds;
        return image.isValid()&&box.getWidth()>40&&box.getHeight()>26&&
            image.getPixelAt(box.getCentreX(),box.getBottom()-4).getAlpha()==255&&
            image.getPixelAt(0,0).getAlpha()==0;
    }
    static bool bubbleFrameIsOpaque(NativeSmartIoToast& toast,const juce::Image& image,juce::uint32 age){
        const auto box=toast.narrationBounds;
        const auto pose=smartIoBubblePose(age);
        const float x=float(box.getX()),y=toast.bubbleTailY();
        const auto interior=juce::Point<float>{float(box.getCentreX()),float(box.getBottom()-13)}
            .transformedBy(juce::AffineTransform::scale(pose.scaleX,pose.scaleY,x,y).translated(pose.dx,pose.dy));
        const auto at=interior.roundToInt();
        return image.getBounds().contains(at)&&image.getPixelAt(at.x,at.y).getAlpha()==255;
    }
    static bool interfaceHasRoom(NativeSmartIoToast& toast) {
        return toast.artworkBounds().getWidth()>=110;
    }
    static void forceNarrationMotion(NativeSmartIoToast& toast){
        toast.narrationMotionEnabled=true;toast.narrationEntranceSettled=false;
    }
    static void expireMessage(NativeSmartIoToast& toast){
        toast.started=juce::Time::getMillisecondCounter()-toast.life;
        toast.timerCallback();
    }
    static bool expiredSpeechLeavesRobot(NativeSmartIoToast& toast){
        const auto bounds=toast.getBounds();
        expireMessage(toast);
        const auto art=toast.artworkBounds();
        const auto image=toast.createComponentSnapshot(toast.getLocalBounds(),false);
        if(!toast.isShowing()||!toast.isChatBubbleDismissed()||toast.getBounds()!=bounds||
           !toast.grip.hitTest(art.getCentreX(),art.getCentreY())||!image.isValid())return false;
        const auto artClipped=art.getIntersection(image.getBounds());
        for(int y=artClipped.getY();y<artClipped.getBottom();++y)
            for(int x=artClipped.getX();x<artClipped.getRight();++x)
                if(image.getPixelAt(x,y).getAlpha()==255)return true;
        return false;
    }
    static bool lateTickNeedsRepaint(NativeSmartIoToast& toast){
        return toast.needsNarrationEntranceRepaint(NativeSmartIoToast::speechEntranceMs+500u);
    }
};
}
static void check(bool ok,const char* message){if(!ok){std::cerr<<message<<"\n";std::exit(1);}}
static void probeTrackPackage(){
    const auto snapshot=juce::JSON::parse(R"JSON({"graph":{"channels":[
        {"id":"11","name":"Input","role":"INPUT","processingFormat":"MONO",
         "source":{"endpointId":"private-device"},"controls":{"faderDb":-3.0,"faderLinear":0.0,"pan":0.2,"mute":false,"solo":true,"inputGainLinear":1.5,"wireSumGainLinear":0.0,"polarityInverted":true}},
        {"id":"12","name":"MAIN","role":"MAIN","processingFormat":"STEREO",
         "controls":{"faderDb":0,"pan":0,"mute":false}}]},
        "channelAppearance":{"entries":[{"id":"11","name":"Lead Vocal","color":"#1699cd","instrumentIcon":"inst:mic"}]}})JSON");
    using namespace armix::storage;
    const auto manifest=NativeTrackExport::manifest(snapshot,"11");
    const auto track=manifest.getProperty("track",{});
    check(track.getProperty("name",{}).toString()=="Lead Vocal"&&
        double(track.getProperty("controls",{}).getProperty("faderDb",{}))==-3.0,
        "track export uses accepted controls and channel appearance");
    check(!juce::JSON::toString(manifest).contains("private-device")&&
        track.getProperty("controls",{}).getProperty("solo",{}).isVoid()&&
        NativeTrackExport::manifest(snapshot,"12").isVoid(),
        "track export excludes device identity, transient SOLO, and MAIN");
    FxRackFile rack;
    FxState fx;fx.catalogId="builtin-probe";fx.name="Probe";fx.bypass=true;
    const unsigned char state[]{1,2,3,4};
    fx.binary.append(state,sizeof(state));rack.effects.push_back(fx);rack.rackBypassed=true;
    const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("track-export-"+juce::Uuid().toDashedString()+".zip");
    check(NativeTrackExport::save(file,manifest,rack).isEmpty(),"track package write");
    {
        juce::ZipFile package(file);
        check(package.getNumEntries()==2,"track package contains only metadata and rack");
        std::unique_ptr<juce::InputStream> json{package.createStreamForEntry(package.getIndexOfFileName("track.json"))};
        std::unique_ptr<juce::InputStream> binary{package.createStreamForEntry(package.getIndexOfFileName("rack.arfx"))};
        check(bool(json)&&bool(binary),"track package entries are readable");
        check(juce::JSON::parse(json->readEntireStreamAsString()).getProperty("schema",{}).toString()=="arsonmix.track-export.v1",
            "track package JSON version");
        juce::MemoryBlock encoded;binary->readIntoMemoryBlock(encoded);FxRackFile read;
        check(NativeFxRackArchive::decode(encoded,read).isEmpty()&&read.effects.size()==1&&
            read.rackBypassed&&read.effects.front().bypass&&read.effects.front().binary==fx.binary,
            "track package contains an unchanged reusable ARFX rack");
    }
    NativeTrackExport::Contents imported;
    check(NativeTrackExport::load(file,imported).isEmpty()&&imported.name=="Lead Vocal"&&
          imported.role=="INPUT"&&imported.format=="MONO"&&imported.color=="#1699cd"&&imported.icon=="inst:mic"&&
          imported.fader==0.f&&imported.pan==.2f&&!imported.mute&&imported.inputGain==1.5f&&
          imported.wireSumGain==0.f&&imported.polarity==true&&imported.rack.rackBypassed&&
          imported.rack.effects.size()==1&&imported.rack.effects.front().binary==fx.binary,
          "track package round trip restores exact settings and FX state");
    auto legacy=juce::JSON::parse(juce::JSON::toString(manifest));
    auto oldSettings=legacy.getProperty("track",{}).getProperty("controls",{});
    oldSettings.getDynamicObject()->removeProperty("faderLinear");
    NativeTrackExport::Contents old;
    check(NativeTrackExport::decodeManifest(legacy,old)&&std::abs(old.fader-.7079458f)<.00001f,
          "previous v1 archives still decode display dB");
    oldSettings.getDynamicObject()->setProperty("faderLinear",4.01);
    check(!NativeTrackExport::decodeManifest(legacy,old)&&std::abs(old.fader-.7079458f)<.00001f,
          "invalid gain cannot modify the previous accepted decoded package");
    oldSettings.getDynamicObject()->setProperty("faderLinear",juce::var("1"));
    check(!NativeTrackExport::decodeManifest(legacy,old),"string gain is not a control value");
    FxState ducker;
    ducker.catalogId="armix.builtin.auto-ducker.v1";ducker.name="Auto Ducker";
    juce::MemoryOutputStream stateWithKey;
    stateWithKey.writeInt(0x41445543);stateWithKey.writeInt(2);stateWithKey.writeInt(1);
    stateWithKey.writeInt64(0x1122334455667788LL);
    for(float v:{-24.f,12.f,10.f,30.f,250.f,4.f,120.f,6800.f})stateWithKey.writeFloat(v);
    ducker.binary=stateWithKey.getMemoryBlock();
    auto keyed=rack;keyed.effects.push_back(ducker);
    check(NativeTrackExport::save(file,manifest,keyed).isEmpty()&&
          NativeTrackExport::load(file,imported).isEmpty()&&imported.rack.effects.size()==2,
          "Track Package preserves a Ducker insert but not its Show-local key");
    const auto& portableDucker=imported.rack.effects.back().binary;
    check(portableDucker.getSize()==44&&
          std::memcmp(static_cast<const char*>(portableDucker.getData())+12,
              static_cast<const char*>(ducker.binary.getData())+20,32)==0,
          "removing a Show-local sidechain leaves all dynamics settings untouched");
    check(file.replaceWithText("not a ZIP")&&NativeTrackExport::load(file,imported).isNotEmpty()&&
          imported.rack.effects.size()==2,"invalid package does not overwrite decoded state");
    check(file.deleteFile(),"track package fixture cleanup");
}
static void probeNativeSoundPad(const juce::var& snapshot,const char* evidencePath){
    const auto click = [](juce::Component& button,std::function<void()> afterDown={}) {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto position = button.getLocalBounds().getCentre().toFloat();
        const auto time = juce::Time::getCurrentTime();
        const auto event = [&](juce::ModifierKeys mods) {
            return juce::MouseEvent(source, position, mods, 0, 0, 0, 0, 0, &button, &button,
                                    time, position, time, 1, false);
        };
        button.mouseDown(event(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        if(afterDown)afterDown();
        button.mouseUp(event({}));
    };
    {
        juce::Component parent,content;
        parent.setSize(400,300);content.setSize(82,72);
        juce::CallOutBox box(content,{3,48,14,18},&parent);
        box.setSize(118,108);
        juce::Path shape;
        shape.startNewSubPath(18.f,14.f);shape.lineTo(100.f,14.f);shape.lineTo(100.f,91.f);
        shape.lineTo(18.f,91.f);shape.lineTo(18.f,65.f);shape.lineTo(8.f,54.f);
        shape.lineTo(18.f,43.f);shape.closeSubPath();
        SoundPadCalloutLook look;
        juce::Image shadow,frame(juce::Image::ARGB,118,108,true);
        juce::Graphics render(frame);
        look.drawCallOutBoxBackground(box,render,shape,shadow);
        check(shadow.isValid()&&frame.getPixelAt(60,97).getAlpha()>10&&frame.getPixelAt(116,4).getAlpha()==0,
              "anchored callout adds a compact downward shadow");
        check(frame.getPixelAt(60,14).getBlue()>frame.getPixelAt(60,17).getBlue()+40&&
              frame.getPixelAt(17,54)==frame.getPixelAt(19,54),
              "the cyan rim lifts the panel but never strokes the notch joint");
        const auto saved=shadow;
        look.drawCallOutBoxBackground(box,render,shape,shadow);
        check(shadow==saved,"hover repaint reuses the same at-rest callout shadow");
    }
    {
        const auto row=juce::JSON::parse(R"({"label":"Clap","icon":"clap","color":"#00e1bc","gain":0.34})");
        juce::String sent;juce::var effective;int actions=0;
        NativeSoundPadEditPopover panel(row,0,[&](const char* action,const juce::var& value){
            sent=action;effective=value;++actions;
        },[]{});
        const auto button=[&](const char* title){
            for(auto* c:panel.getChildren())if(auto* b=dynamic_cast<juce::Button*>(c);b&&
                 (b->getTitle()==title||b->getButtonText()==title))return b;
            return static_cast<juce::Button*>(nullptr);
        };
        auto* file=button("Choose audio file");auto* record=button("Record sound");
        auto* loop=button("Loop play");auto* latch=button("Latch");auto* pause=button("Pause");
        auto* replay=button("Replay");auto* play=button("Play");auto* stop=button("Stop sample");
        auto* clear=button("Clear pad");auto* clap=button("clap");auto* drum=button("drum");
        auto* cyan=button("Color #00e1bc");auto* reset=button("Default color");
        check(file&&record&&loop&&latch&&pause&&replay&&replay->getToggleState()&&play&&stop&&clear&&clap&&clap->getToggleState()&&drum&&cyan&&cyan->getToggleState()&&reset,
              "One Pad Editor shows source, Loop, selected icon and selected color");
        for(auto* first:panel.getChildren()){
            if(!first->isVisible())continue;
            check(!first->getBounds().isEmpty()&&panel.getLocalBounds().contains(first->getBounds()),
                  "Each visible Pad Settings control fits inside the callout");
            for(auto* second:panel.getChildren())
                if(first!=second&&second->isVisible())
                    check(!first->getBounds().intersects(second->getBounds()),
                          "Visible Pad Settings controls do not collide");
        }
        check(record->getX()-file->getRight()==8&&loop->getX()-play->getRight()==9,
              "Source buttons and the independent Loop have deliberate gutters");
        check(actions==0,"Opening a pad editor does not play or record");
        record->onClick();check(actions==1&&sent=="soundPadRecord","Record targets this pad");
        panel.updateRecording(0,false);check(record->getToggleState()&&!file->isEnabled()&&button("Stop recording"),
              "Live recording uses acknowledged state; file stays protected");
        panel.updateRecording(0,true);check(!record->isEnabled(),"Finalizing cannot start a second take");
        panel.updateRecording(-1,false);
        loop->onClick();check(sent=="soundPadLoop"&&bool(effective),"Loop is a direct intent");
        panel.refreshPlayback(juce::JSON::parse(R"({"loop":true,"playbackStyle":2})"));
        check(loop->getToggleState()&&replay->getToggleState(),"Loop is independent from accepted playback style");
        pause->onClick();check(sent=="soundPadPlaybackStyle"&&int(effective)==1,"Pause segment changes style without playing");
        panel.refreshPlayback(juce::JSON::parse(R"({"loop":false,"playbackStyle":1})"));
        check(!loop->getToggleState()&&pause->getToggleState()&&!replay->getToggleState(),"Segment reads actual bank state");
        const auto a=latch->getBounds(),b=pause->getBounds(),c=replay->getBounds(),d=play->getBounds();
        check(a.getRight()==b.getX()&&b.getRight()==c.getX()&&c.getRight()==d.getX(),
              "Playback styles form one aligned segmented row");

        stop->onClick();check(sent=="soundPadStop","Stop icon stops only this pad");
        drum->onClick();check(sent=="soundPadIcon"&&effective.toString()=="drum","Pick icon directly");
        cyan->onClick();check(sent=="soundPadColor"&&effective.toString()=="#00e1bc","Pick color directly");
        reset->onClick();check(sent=="soundPadColor"&&effective.isString()&&effective.toString().isEmpty(),"Default clears color override only");
        juce::Slider* fader=nullptr;juce::TextEditor* name=nullptr;
        for(auto* c:panel.getChildren()){
            if(auto* slider=dynamic_cast<juce::Slider*>(c))fader=slider;
            if(auto* field=dynamic_cast<juce::TextEditor*>(c))name=field;
        }
        check(fader&&name&&name->getText()=="Clap"&&std::abs(fader->getValue()+9.37)<.1,
              "Editor reads the actual pad name and trim");
        const auto count=actions;
        fader->onDragStart();fader->setValue(6.,juce::dontSendNotification);fader->onValueChange();
        check(actions==count,"No gain command flood during drag");
        fader->onDragEnd();check(sent=="soundPadGain"&&std::abs(double(effective)-1.995)<.002,"+6 dB raises the sample");
        name->setText("  Crowd  ",false);name->onReturnKey();
        check(sent=="soundPadRename"&&effective.toString()=="Crowd","Name commits trimmed text");
        {
            juce::Component host,body;
            host.setSize(900,640);body.setSize(panel.getWidth(),panel.getHeight());
            const juce::Rectangle<int> leftPad{35,282,78,76},rightPad{787,282,78,76};
            SoundPadCalloutLook look;
            juce::CallOutBox bubble(body,leftPad,&host);
            bubble.setLookAndFeel(&look);bubble.setArrowSize(9.f);
            bubble.updatePosition(leftPad,host.getLocalBounds());
            check(host.getLocalBounds().contains(bubble.getBounds())&&bubble.getBounds().getCentreX()>leftPad.getRight(),
                  "Pad callout fits on the right of a left-edge pad");
            bubble.updatePosition(rightPad,host.getLocalBounds());
            check(host.getLocalBounds().contains(bubble.getBounds())&&bubble.getBounds().getCentreX()<rightPad.getX(),
                  "Pad callout flips left at the opposite edge");
            bubble.setLookAndFeel(nullptr);
        }
        if(evidencePath){
            panel.setVisible(true);
            auto filePath=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(evidencePath))
                .getSiblingFile("native-soundpad-editor.png");
            filePath.deleteFile();juce::FileOutputStream out(filePath);
            juce::Image sample(juce::Image::RGB,358,468,true);
            juce::Graphics g(sample);HardwareArtwork::drawPopupChassis(g,sample.getBounds());
            g.drawImageAt(panel.createComponentSnapshot(panel.getLocalBounds(),true),8,8);
            check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(sample,out),"write one-pad editor render");
        }
    }
    {
        HardwareArtwork assets;
        juce::Image panel(juce::Image::RGB,171,112,true);
        {
            juce::Graphics g(panel);
            assets.drawWireMount(g,panel.getBounds(),panel.getBounds().withHeight(36));
        }
        check(panel.getPixelAt(85,27).getRed()>panel.getPixelAt(85,39).getRed()+10,
              "Figma lip lights the top of the wire recess");
        check(panel.getPixelAt(85,39).getRed()<panel.getPixelAt(85,54).getRed(),
              "Figma contact shadow fades into the cable well, not a flat slab");
        NativeSoundPadStrip strip(assets);
        strip.setVisible(true);
        constexpr auto bigId="9007199254740993";
        juce::Array<juce::var> pads;
        for(int id=0;id<20;++id){
            auto* pad=new juce::DynamicObject;
            pad->setProperty("id",id);pad->setProperty("label","Pad "+juce::String(id+1));
            pad->setProperty("generation",juce::String(id+50));
            pad->setProperty("ready",id==10);pad->setProperty("loaded",id==10);
            pads.add(juce::var(pad));
        }
        auto fixture=juce::JSON::parse(R"({"epoch":"7","fader":{"channel":"9007199254740993","deviceEpoch":"8","graphRevision":"9","db":0,"meterValid":true,"peakL":0,"peakR":0,"pflAvailable":true,"pflSettled":true}})");
        fixture.getDynamicObject()->setProperty("pads",juce::var(pads));
        strip.receive(fixture);
        check(strip.getWidth()==172&&strip.getHeight()==876,"approved SoundPad dimensions");
        auto* first=dynamic_cast<juce::Button*>(strip.getChildComponent(0));
        check(first&&first->getTitle()=="Pad 1"&&first->getBounds()==juce::Rectangle<int>(5,28,78,76),"approved two-column mechanical cap geometry");
        juce::var last;
        int dispatches=0;
        strip.dispatch=[&](const juce::var& q){last=q;++dispatches;};
        click(*first);
        check(last.getProperty("action",{}).toString()=="soundPadLoad"&&last.getProperty("pad",{})==juce::var(0),"empty cap loads bank sample without firing");
        strip.changePage(1);check(first->getTitle()=="Pad 11","SoundPad two pages use the same controls");
        const int beforePress=dispatches;
        click(*first,[&]{
            check(dispatches==beforePress+1&&last.getProperty("action",{}).toString()=="soundPadTrigger",
                  "SoundPad plays immediately on primary press, before release");
        });
        check(dispatches==beforePress+1,"SoundPad release does not trigger twice");
        check(last.getProperty("action",{}).toString()=="soundPadTrigger"&&last.getProperty("pad",{})==juce::var(10)&&
              last.getProperty("epoch",{}).toString()=="7"&&last.getProperty("generation",{}).toString()=="60","occupied cap uses canonical prepared generation, not a router");
        const auto standby=first->createComponentSnapshot(first->getLocalBounds(),true,1.f);
        check(!first->getToggleState(),"trigger admission alone must not be shown as playing");
        auto* voice=(*fixture.getProperty("pads",{}).getArray())[10].getDynamicObject();
        voice->setProperty("active",true);strip.receive(fixture);
        const auto playing=first->createComponentSnapshot(first->getLocalBounds(),true,1.f);
        const auto idleFace=standby.getPixelAt(18,32),liveFace=playing.getPixelAt(18,32);
        check(first->getToggleState()&&idleFace.getGreen()>204&&
              idleFace.getRed()-idleFace.getGreen()<36&&
              liveFace.getRed()-liveFace.getGreen()>idleFace.getRed()-idleFace.getGreen()+30&&
              playing.getPixelAt(1,32).getRed()>standby.getPixelAt(1,32).getRed()+25,
              "white tinted idle cap lights its colored face and socket only on active playback");
        if(evidencePath){
            juce::Image pair(juce::Image::RGB,standby.getWidth()*2+12,standby.getHeight(),true);
            juce::Graphics g(pair);g.fillAll(juce::Colour(0xff151b20));
            g.drawImageAt(standby,0,0);g.drawImageAt(playing,standby.getWidth()+12,0);
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(evidencePath))
                .getSiblingFile("native-soundpad-lamp.png");
            file.deleteFile();juce::FileOutputStream out(file);
            check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(pair,out),"write silicone idle/playing evidence");
        }
        voice->setProperty("active",false);strip.receive(fixture);
        const auto done=first->createComponentSnapshot(first->getLocalBounds(),true,1.f);
        check(!first->getToggleState()&&done.getPixelAt(18,32)==idleFace&&
              done.getPixelAt(1,32)==standby.getPixelAt(1,32),
              "EOF or Stop readback restores the exact standby face");
        NativeFaderPanel* fader=nullptr;
        for(auto* child:strip.getChildren())if(auto* f=dynamic_cast<NativeFaderPanel*>(child))fader=f;
        check(fader&&fader->keyPressed(juce::KeyPress(juce::KeyPress::upKey)),"SoundPad fader keyboard uses native taper");
        check(last.getProperty("action",{}).toString()=="soundPadFader"&&last.getProperty("channel",{}).toString()==bigId&&
              last.getProperty("graphRevision",{}).toString()=="9","SoundPad fader preserves exact 64-bit ChannelId and current graph lease");
        // Compare the actual level-deck pixels against a regular stereo
        // channel at equal bounds, level and telemetry, not an approximation.
        NativeFaderPanel regular(assets);
        regular.setSize(171,359);
        FaderProjection standard;
        standard.channel=9007199254740993ULL;standard.meterEpoch=8;standard.meterWorkspace=9;
        standard.stereo=true;standard.available=true;standard.db=0;standard.accent=juce::Colour(0xff50a7bb);
        regular.setAccepted(standard);
        check(fader->getBounds()==juce::Rectangle<int>(0,485,171,359),"SoundPad uses the full ordinary meter and fader deck");
        const auto expect=regular.createComponentSnapshot(regular.getLocalBounds(),true,1.f);
        const auto actual=fader->createComponentSnapshot(fader->getLocalBounds(),true,1.f);
        bool equivalent=true;
        for(int y=0;y<expect.getHeight()&&equivalent;++y)for(int x=0;x<expect.getWidth();++x)
            if(expect.getPixelAt(x,y)!=actual.getPixelAt(x,y)){equivalent=false;break;}
        check(equivalent,"SoundPad meter, scale, fader and display are pixel-identical to ordinary stereo channel");
        strip.changePage(0);
        if(evidencePath){
            auto raster=strip.createComponentSnapshot(strip.getLocalBounds(),true,1.f);
            const auto empty=raster.getPixelAt(25,65);
            check(empty.getGreen()>210&&std::abs(empty.getRed()-empty.getBlue())<18,
                  "empty cap is neutral off-white in the assembled native strip");
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(evidencePath)).getSiblingFile("native-soundpad-strip.png");
            check(!file.exists()||file.deleteFile(),"stale SoundPad render");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"SoundPad silicone strip raster");
        }
        strip.reset();last=juce::var{};click(*first);
        check(last.isVoid(),"closed SoundPad has no stale playback commands");
        juce::Component legacy;
        NativeMixerHostSurface host(legacy,{});
        host.setSize(1024,576);
        // Verify logical visibility and transformed layout without requiring X11 window-manager atoms.
        host.setVisible(true);host.showNative(true);
        auto& dock=host.showSoundPad();
        check(dock.isVisible()&&!legacy.isVisible(),"native SoundPad is visible without WebView");
        auto& bank=host.nativeSurface().routingBank();
        bank.acceptSnapshot(snapshot);
        click(dock);
        check(dock.isVisuallySelected(),"Docked SoundPad can be selected without a playback action");
        const auto verifyTrackSelection=[&]{
            for(auto* child:bank.getChildren())if(auto* track=dynamic_cast<NativeMixerStrip*>(child)){
                // An unused gutter in the key row has no menu of its own:
                // even there, right-click must select this strip.
                const auto point=track->row(Row::keys).getTopLeft().toFloat();
                const auto t=juce::Time::getCurrentTime();
                juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(),point,
                    juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),0,0,0,0,0,track,track,t,point,t,1,false);
                track->mouseDown(event);
                check(track->isVisuallySelected()&&!dock.isVisuallySelected(),"Right-click selects the channel and clears SoundPad selection");
                return true;
            }
            return false;
        };
        check(verifyTrackSelection(),"At least one regular track can receive context selection");
        bank.setFold({true,true,true,ProcessingView::gain},false);
        for(const auto& size:std::array<juce::Point<int>,8>{{{526,572},{628,704},{768,704},{800,480},{1024,576},{1650,930},{1920,1032},{1069,1032}}}){
            host.setSize(size.x,size.y);
            const auto dockBounds=dock.getBoundsInParent();
            const NativeMixerStrip* main=nullptr;
            for(auto* child:bank.getChildren())
                if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);strip&&(!main||strip->getX()>main->getX()))main=strip;
            const auto rendered=host.getLocalArea(&host.nativeSurface(),host.nativeSurface().getLocalBounds());
            check(main&&dock.getParentComponent()==&bank&&rendered.getX()==0&&
                  std::abs(rendered.getWidth()-size.x)<=1,
                  "dock shares the track viewport; transformed mixer spans the shell width");
            const auto& ribbon=bank.mixerRibbonViewport();
            const auto commandLane=host.getLocalArea(&ribbon,ribbon.getLocalBounds());
            check(commandLane.getX()>=0&&commandLane.getRight()<=size.x&&commandLane.getWidth()>size.x-115,
                  "height-only fit never shrinks or scales the command lane");
            check(dockBounds.getY()==main->getY()&&dockBounds.getBottom()==main->getBottom()
                  &&dock.getTransform().isIdentity(),"SoundPad header/footer align with MAIN without raster scaling");
            check(dockBounds.getRight()==main->getX()&&main->getRight()==bank.getWidth()&&
                  std::abs(dockBounds.getWidth()-main->getWidth())<=1,
                  "SoundPad replaces the column immediately left of pinned MAIN");
            for(auto* child:bank.getChildren())
                if(auto* track=dynamic_cast<NativeMixerStrip*>(child);track&&track!=main)
                    check(track->getRight()<=dockBounds.getX()&&
                          std::abs(track->getWidth()-main->getWidth())<=1,
                          "SoundPad never overlaps or stretches existing input columns");
            const NativeFaderPanel *padFader=nullptr,*mainFader=nullptr;
            for(auto* child:dock.getChildren())if(auto* panel=dynamic_cast<NativeFaderPanel*>(child))padFader=panel;
            for(auto* child:main->getChildren())if(auto* panel=dynamic_cast<NativeFaderPanel*>(child))mainFader=panel;
            check(padFader&&mainFader&&padFader->getY()==mainFader->getY()&&
                  padFader->getHeight()==mainFader->getHeight(),"SoundPad shares the ordinary level deck row, even after folding/resizing");
            const std::array<const char*,4> pagerNames{"Previous SoundPad page","Next SoundPad page",
                "Stop all SoundPad samples","Detach SoundPad"};
            for(auto* c:dock.getChildren())if(c->getTitle()=="Close SoundPad")
                check(!c->isVisible()&&c->getBounds().isEmpty(),"Docked channel never exposes a Close hit target");
            juce::Rectangle<int> prior;
            for(auto name:pagerNames){
                auto items=dock.getChildren();
                const auto item=std::find_if(items.begin(),items.end(),[name](auto* o){return o->getTitle()==name;});
                check(item!=items.end(),"SoundPad pager action is present");
                const auto b=(*item)->getBounds();
                check(b.getX()>=prior.getRight()&&dock.getLocalBounds().contains(b),
                      "SoundPad pager hit targets never overlap at real responsive widths");
                check((*item)->isVisible(),"Docked pager action remains visible");
                prior=b;
            }
            const auto firstCap=dock.getChildComponent(0)->getBounds();
            const auto lastCap=dock.getChildComponent(9)->getBounds();
            const auto children=dock.getChildren();
            const auto previous=std::find_if(children.begin(),children.end(),[](auto* c){return c->getTitle()=="Previous SoundPad page";});
            check(previous!=children.end(),"SoundPad actual pager position");
            if(previous!=children.end()){
                const int top=firstCap.getY()-25;
                const int bottom=(*previous)->getY()-4-lastCap.getBottom();
                check(top>=10&&bottom>=10&&std::abs(top-bottom)<=1,
                      "SoundPad pad module has symmetrical header/pager breathing room");
            }
            check(firstCap.getWidth()>0&&firstCap.getWidth()==firstCap.getHeight()&&
                  firstCap.getX()>=10&&dock.getWidth()-lastCap.getRight()>=10&&
                  std::abs(firstCap.getX()-(dock.getWidth()-lastCap.getRight()))<=1,
                  "SoundPad module is square and horizontally centered");
            for(int i=0;i<10;++i){
                const int step=firstCap.getWidth()+6;
                check(dock.getChildComponent(i)->getBounds()==firstCap.translated((i%2)*step,(i/2)*step),
                      "All ten SoundPad caps use square size and equal gutters");
            }
        }
        if(evidencePath){
            auto image=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(evidencePath)).getSiblingFile("native-mixer-docked-soundpad.png");
            check(!file.exists()||file.deleteFile(),"stale docked SoundPad render");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"native docked SoundPad raster");
        }
        // Reproduce the reported 1061px window, half occupied by Browser.
        host.setSize(1061,672);
        host.setBrowserMixerBody({0,host.browserRibbonBottom(),526,590});
        const auto channels=bank.navigatorView();
        check(channels.rows.size()>=2&&channels.rows[0].bank=="Bank 1"&&
              channels.rows[1].bank=="Bank 2","Browser split displaces channel 2 to the next bank");
        const auto visible=[&](std::uint64_t id){
            for(auto* child:bank.getChildren())
                if(auto* track=dynamic_cast<NativeMixerStrip*>(child);track&&track->identity()==id)return true;
            return false;
        };
        check(bank.jumpNavigator(channels.scope,channels.rows[0].id)&&visible(channels.rows[0].id)&&
              !visible(channels.rows[1].id),"first bank contains no clipped second strip");
        check(bank.jumpNavigator(channels.scope,channels.rows[1].id)&&visible(channels.rows[1].id)&&
              !visible(channels.rows[0].id),"the displaced channel remains reachable and fully bound");
        host.hideSoundPad();
        check(visible(channels.rows[0].id)&&visible(channels.rows[1].id),
              "closing SoundPad restores both inputs in the original bank");
        host.setBrowserMixerBody({});
        // Closing resets and detaches the strip; the host deliberately retains
        // ownership so subsequent opens do not allocate another SoundPad.
        const NativeMixerStrip* restoredMain=nullptr;
        for(auto* child:bank.getChildren())
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);strip&&
               (!restoredMain||strip->getX()>restoredMain->getX()))restoredMain=strip;
        check(host.soundPadStrip()==&dock&&!dock.isVisible()&&dock.getParentComponent()==nullptr&&
              restoredMain&&restoredMain->getRight()==bank.getWidth()&&
              std::abs(host.getLocalArea(&host.nativeSurface(),host.nativeSurface().getLocalBounds()).getWidth()-host.getWidth())<=1,
              "closing detaches the cached dock and gives its track width back to the mixer");
        check(&host.showSoundPad()==&dock&&dock.isVisible()&&dock.getParentComponent()==&bank,
              "reopening reuses the SoundPad as a visible bank child");
        host.hideSoundPad();
        host.setVisible(false);

    }
    std::cout << "PASS: SoundPad dock, optical lip, aligned level deck and disjoint pager\n";
}
static juce::var fullMixerFixture(const juce::var& snapshot){
    // Ten-channel fixture for offscreen workload and geometry; NOT field PCM.
    auto full=juce::JSON::parse(juce::JSON::toString(snapshot,false));
    auto rows=full.getProperty("graph",{}).getProperty("channels",{});
    auto* channels=rows.getArray();
    const std::array<juce::String,8> names{"Sound FX","Music Bed","Vocal 1","Vocal 2","Guitar","Keyboard","Playback","Ambience"};
    const std::array<const char*,10> colours{"#2386a8","#a34560","#bc6a26","#ad923c","#38955d","#1c8f80","#227b9d","#2459a8","#743f94","#8f367c"};
    juce::Array<juce::var> styles;
    for(std::size_t i=0;i<names.size();++i){
        auto c=juce::JSON::parse(juce::JSON::toString((*channels)[1],false));
        c.getDynamicObject()->setProperty("id",decimalText(30+i));
        c.getDynamicObject()->setProperty("name",names[i]);
        channels->insert(2+int(i),c);
    }
    for(int i=0;i<10;++i){
        auto a=std::make_unique<juce::DynamicObject>();
        a->setProperty("id",(*channels)[i].getProperty("id",{}));
        a->setProperty("color",colours[std::size_t(i)]);
        a->setProperty("name",(*channels)[i].getProperty("name",{}));styles.add(juce::var(a.release()));
    }
    auto appearance=std::make_unique<juce::DynamicObject>();appearance->setProperty("entries",juce::var(styles));
    full.getDynamicObject()->setProperty("channelAppearance",juce::var(appearance.release()));
    return full;
}
static void probeFullMixerVisual(const juce::var& full,const char* outputDir){
    NativeMixerHostSurface host({});
    host.setSize(1920,1020);host.setVisible(true);host.showNative(true);
    auto* viewport=dynamic_cast<juce::Viewport*>(host.nativeSurface().getChildComponent(0));
    auto* surfaceBank=viewport?dynamic_cast<NativeMixerBank*>(viewport->getViewedComponent()):nullptr;
    check(surfaceBank,"actual full-host mixer viewport");
    surfaceBank->acceptSnapshot(full); // offscreen probe has no native top-level window peer
    check(host.nativeSurface().visibleStrips()==11,"Figma 06 full host: 10 channels plus pinned MAIN");
    NativeMixerStrip* first=nullptr;
    for(auto* child:surfaceBank->getChildren())
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(child)){first=strip;break;}
    check(first&&first->getX()==28&&first->row(Row::effects).getHeight()==290&&
          first->row(Row::fader).getHeight()==353&&first->row(Row::footer).getHeight()==44,
          "actual strip preserves the WebView identity-footer budget at 1020px");
    // The M/ST bezel must be the released 25x15 sprite, not a generic
    // silicone pad. Check both cells through the same renderer as the strip.
    HardwareArtwork utility;
    juce::Image formatKeys(juce::Image::ARGB,50,15,true);
    juce::Graphics keyGraphics(formatKeys);
    utility.drawInputFormat(keyGraphics,{0,0,25,15},false);
    utility.drawInputFormat(keyGraphics,{25,0,25,15},true);
    const auto atlas=juce::ImageFileFormat::loadFrom(NativeMixerArtworkBinary::formathardware25x152x1_png,
        NativeMixerArtworkBinary::formathardware25x152x1_pngSize);
    check(atlas.getWidth()==50&&atlas.getHeight()==15,"original published M/ST atlas");
    for(int y=0;y<15;++y)for(int x=0;x<50;++x)
        check(formatKeys.getPixelAt(x,y)==atlas.getPixelAt(x,y),"exact original M/ST sprite pixel");
    const auto footerRaster=[&]{
        juce::Image pixels(juce::Image::RGB,900,20,true);
        juce::Graphics status(pixels);surfaceBank->drawStatusFooter(status,{0,0,900,20});
        return pixels;
    };
    const auto same=[](const juce::Image& lhs,const juce::Image& rhs){
        for(int y=0;y<lhs.getHeight();++y)for(int x=0;x<lhs.getWidth();++x)
            if(lhs.getPixelAt(x,y)!=rhs.getPixelAt(x,y))return false;
        return true;
    };
    const auto blank=footerRaster();
    auto health=juce::JSON::parse(R"({"footerHealthSequence":1,"connected":true,"directRouteAuthorized":true,"adaptiveClockActive":false,"rate":48000,"driverReportedInputLatencyFrames":48,"driverReportedOutputLatencyFrames":48,"latencySamples":0,"periodUs":1000,"callbackDurationUs":240,"footerProcessCpuPercent":2.1,"footerProcessWorkingSetMiB":119})");
    surfaceBank->setFooterHealth(health);
    check(!same(blank,footerRaster()),"footer paints values only from the 1Hz host sample");
    surfaceBank->setFooterHealth(juce::JSON::parse(R"({"footerHealthSequence":2})"));
    check(same(blank,footerRaster()),"missing samples clear stale telemetry rather than showing fictitious zeros");
    const auto raster=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
    check(raster.getWidth()==1920&&raster.getHeight()==1020,"Figma 06 full host capture dimensions");
    check(raster.getPixelAt(700,1005)==juce::Colour(0xff292b2c),"20px footer is pinned below the viewport");
    // Both comparison files must use the production host, same state,
    // same WIRE fold and same dimensions as the owner reference. Never
    // publish a cropped bank-only diagnostic under the full-mixer name.
    host.setSize(1920,1032);
    auto visual=juce::JSON::parse(juce::JSON::toString(full,false));
    auto* visualChannels=visual.getProperty("graph",{}).getProperty("channels",{}).getArray();
    auto* faces=visual.getProperty("channelAppearance",{}).getProperty("entries",{}).getArray();
    for(int i=0;i<visualChannels->size();++i){
        auto& strip=visualChannels->getReference(i);
        const bool main=i==visualChannels->size()-1;
        const auto label=main?juce::String("MAIN"):juce::String("CH ")+juce::String(i+1).paddedLeft('0',2);
        strip.getDynamicObject()->setProperty("name",label);
        if(!main){
            auto* face=faces->getReference(i).getDynamicObject();
            face->setProperty("name",label);
            face->setProperty("icon",armix::appearance::Store::icons().front());
            auto controls=strip.getProperty("controls",{});
            controls.getDynamicObject()->setProperty("inputGainDb",i==0?-14.8:0.);
            controls.getDynamicObject()->setProperty("faderDb",i==0?-13.8:i==1?-17.8:0.);
            strip.getDynamicObject()->setProperty("source",juce::var{});
        }else{
            auto face=std::make_unique<juce::DynamicObject>();
            face->setProperty("id",strip.getProperty("id",{}));
            face->setProperty("name",label);
            face->setProperty("color","#9c6276");
            face->setProperty("icon",armix::appearance::Store::icons()[10]);
            faces->add(juce::var(face.release()));
            strip.getDynamicObject()->setProperty("inserts",juce::JSON::parse(R"JSON([
                {"name":"Enhancer","id":"probe-main-enhancer","catalogId":"probe.enhancer","bypassed":false},
                {"name":"Limiter","id":"probe-main-limiter","catalogId":"probe.limiter","bypassed":false},
                {"name":"ImmerSIB","id":"probe-main-immersib","catalogId":"probe.immersib","bypassed":false}
            ])JSON"));
        }
    }
    // Start a distinct fixture workspace. Removing telemetry alone leaves
    // the previous workspace's peak-hold visible, unlike a fresh WebView.
    visual.getDynamicObject()->setProperty("workspaceGeneration","5");
    visual.getDynamicObject()->setProperty("telemetry",juce::var{});
    const auto style=visual.getProperty("channelAppearance",{});
    style.getDynamicObject()->setProperty("schema","arsonmix.native.channel-appearance.v1");
    style.getDynamicObject()->setProperty("revision","1");
    style.getDynamicObject()->setProperty("readOnly",false);
    surfaceBank->acceptSnapshot(visual);
    const auto visualInput=decimalId(visualChannels->getReference(0).getProperty("id",{}));
    const auto visualMain=decimalId(visualChannels->getLast().getProperty("id",{}));
    check(visualInput&&visualMain,"fixture uses exact native channel IDs");
    const auto face=surfaceBank->acceptedIdentity(*visualInput), mainFace=surfaceBank->acceptedIdentity(*visualMain);
    check(face&&face->badge=="CH 01"&&mainFace&&mainFace->badge=="MASTER",
          "display ordinal is separate from native ChannelId");
    NativeMixerStrip* inputStrip=nullptr;
    for(auto* child:surfaceBank->getChildren())
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);strip&&strip->identity()==*visualInput){inputStrip=strip;break;}
    check(inputStrip&&bool(inputStrip->onVisualSelect),"fixture selection strip");
    inputStrip->onVisualSelect(*visualInput);
    const auto evidence=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(outputDir));
    check(evidence.getChildFile("native-mixer-fixture.json").replaceWithText(juce::JSON::toString(visual,false)),
          "store approved input state beside compared rasters");
    host.nativeSurface().setHostStatus(juce::String::fromUTF8("CI VISUAL FIXTURE \xC2\xB7 NO AUDIO"));
    auto writeHostFrame=[&](ProcessingView view,const char* name,int width=1920,bool expandedWire=true){
        host.setSize(width,1032);
        surfaceBank->setFold({true,true,expandedWire,view},false);
        NativeWireLayer* wireLayer=nullptr;
        for(auto* child:surfaceBank->getChildren())
            if(auto* item=dynamic_cast<NativeWireLayer*>(child)){wireLayer=item;break;}
        check(wireLayer&&wireLayer->visibleCount()==(expandedWire?1u:0u)&&
              wireLayer->visualFor(9223372036854775808ull).has_value()==expandedWire,
              "only expanded WIRE displays the accepted cable without arming an output");
        if(auto* ribbon=&surfaceBank->mixerRibbonViewport();ribbon->isVisible()){
            int disclosures=0;
            for(auto* child:ribbon->getViewedComponent()->getChildren())
                if(auto* b=dynamic_cast<juce::Button*>(child);
                   b&&bool(b->getProperties().getWithDefault("armixOwnedDisclosureSvg",false))){
                    ++disclosures;
                    check(NativePanelLook::desktopKind(*b)==(width>=1050?armix::ribbon_glass::DesktopKey::figmaDropdown:
                                                                                 armix::ribbon_glass::DesktopKey::dropdown),
                          "actual ribbon dropdown follows Figma desktop or approved WebView compact");
                }
            check(disclosures==2,"bank and filter retain one shared disclosure each");
        }else check(false,"production mixer ribbon available");
        int racks=0;
        for(auto* child:surfaceBank->getChildren())
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
                for(auto* widget:strip->getChildren())
                    if(dynamic_cast<RackPowerKey*>(widget)&&widget->isVisible())++racks;
        check(racks==(view==ProcessingView::gain?1:host.nativeSurface().visibleStrips()),"MAIN retains its FX Rack in INPUT GAIN");
        if(width==1453){
            check(host.nativeSurface().visibleStrips()==9,"Windows reference: eight bank channels plus MAIN");
            check(inputStrip->jack(true).x+18.f==inputStrip->jack(false).x,
                  "folded WIRE preserves WebView OUT-then-IN order without moving expanded jacks");
            NativeFaderPanel* panel=nullptr;
            for(auto* child:inputStrip->getChildren())
                if(auto* typed=dynamic_cast<NativeFaderPanel*>(child)){panel=typed;break;}
            check(panel&&panel->travel().getX()==80.f&&panel->travel().getWidth()==32.f,
                  "live fader geometry tracks the WebView field reference");
        }
        const auto rendered=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
        const auto stripY=inputStrip->row(Row::footer).getY();
        const auto probe=inputStrip->localPointToGlobal(juce::Point<int>{20,stripY+16})-host.localPointToGlobal(juce::Point<int>{});
        check(rendered.getPixelAt(probe.x,probe.y)==juce::Colour(0xff344850),
              "selected footer uses approved full-height slate without a second selection border");
        check(rendered.getWidth()==width&&rendered.getHeight()==1032,"same full host dimensions as visual reference");
        const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(outputDir)).getChildFile(name);
        check(!file.exists()||file.deleteFile(),"stale full host raster");
        juce::FileOutputStream stream(file);
        check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(rendered,stream),"production host parity capture");
    };
    writeHostFrame(ProcessingView::effects,"native-mixer-full-fx.png");
    writeHostFrame(ProcessingView::gain,"native-mixer-full-gain.png");
    // Match the public screenshot fold/view state before comparing shape
    // or contour; expanded WIRE deliberately redistributes row height.
    writeHostFrame(ProcessingView::effects,"native-parity-1920-fx-110.png",1920,false);
    writeHostFrame(ProcessingView::gain,"native-parity-1920-gain-110.png",1920,false);
    writeHostFrame(ProcessingView::effects,"native-parity-1453-fx.png",1453,false);
    writeHostFrame(ProcessingView::effects,"native-parity-815-fx-110.png",815,false);
    writeHostFrame(ProcessingView::gain,"native-parity-815-gain-110.png",815,false);
    writeHostFrame(ProcessingView::effects,"native-mixer-compact-fx.png",628);
    check(host.nativeSurface().visibleStrips()==4,"compact capture shows three channels and pinned MAIN");
    auto signal=juce::JSON::parse(juce::JSON::toString(visual,false));
    auto activeMeters=std::make_unique<juce::DynamicObject>();
    auto values=std::make_unique<juce::DynamicObject>();
    values->setProperty(juce::Identifier(decimalText(*visualInput)),juce::JSON::parse(R"({"peakL":1.02,"peakR":0.25})"));
    activeMeters->setProperty("channelMeterRmsPeak",juce::var(values.release()));
    activeMeters->setProperty("channelMeterGraphRevision","24");
    signal.getDynamicObject()->setProperty("telemetry",juce::var(activeMeters.release()));
    NativeFaderPanel* fixtureFader=nullptr;
    for(auto* widget:inputStrip->getChildren())
        if(auto* fader=dynamic_cast<NativeFaderPanel*>(widget)){fixtureFader=fader;break;}
    auto* clip=fixtureFader?dynamic_cast<juce::Button*>(fixtureFader->findChildWithID("mixer.fader.clip-reset")):nullptr;
    check(clip&&!clip->getToggleState(),"fresh channel has no latched warning");
    surfaceBank->acceptSnapshot(signal);
    check(!clip->getToggleState(),"stale graph telemetry cannot light the clip lamp");
    signal.getProperty("telemetry",{}).getDynamicObject()->setProperty("channelMeterGraphRevision",
        signal.getProperty("graph",{}).getProperty("revision",{}));
    surfaceBank->acceptSnapshot(signal);
    check(clip->getToggleState(),"accepted live PCM peak reaches the native clip face");
    const auto active=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
    const auto f=evidence.getChildFile("native-mixer-compact-clip-synthetic.png");
    check(!f.exists()||f.deleteFile(),"stale active raster");
    juce::FileOutputStream stream(f);
    check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(active,stream),"active compact clip raster");
    surfaceBank->acceptSnapshot(visual);
    host.setSize(1920,1032);
    surfaceBank->setFold({true,true,false,ProcessingView::effects},false);
    host.showSoundPad();
    check(host.nativeSurface().visibleStrips()==10,"wide dock reserves one of ten channels, keeps MAIN");
    host.setSize(1067,1032);
    check(host.nativeSurface().visibleStrips()==5,"narrow dock keeps four channels plus MAIN");
    host.setSize(628,704);
    check(host.nativeSurface().visibleStrips()==3,"minimum-width bank shows two inputs, SoundPad and pinned MAIN");
    const auto narrowBanks=surfaceBank->navigatorView();
    check(narrowBanks.rows.size()>=3&&narrowBanks.rows[1].bank=="Bank 1"&&
          narrowBanks.rows[2].bank=="Bank 2","SoundPad paging preserves the displaced third input");
    host.hideSoundPad();host.setSize(1920,1020);
    check(host.nativeSurface().visibleStrips()==11,"restore width and close pad restores ten channels plus MAIN");
}

static void probePrismPlayer(const char* outputDir=nullptr){
    HardwareArtwork artwork;
        NativePlayerPanel player(artwork);player.setSize(410,760);
        player.receive("arMixPlayerState",juce::JSON::parse(R"JSON({"schema":"arsonmix.player.v1","selected":0,"activeSetlist":0,"tracks":[{"id":0,"title":"Fixture"}],"transport":{"state":"STOPPED","durationSeconds":120,"currentSeconds":2,"volumePercent":50}})JSON"));
        const auto playerFace=player.createComponentSnapshot(player.getLocalBounds());
        juce::Image bezel(juce::Image::ARGB,452,684,true);
        juce::Graphics prismGlass(bezel);NativePlayerPanel::paintPrismWindowEdge(prismGlass,bezel.getBounds());
        check(bezel.getPixelAt(226,340).getAlpha()==0,"Player crystal edge does not shade the controls or content");
        check(bezel.getPixelAt(226,680).getAlpha()>bezel.getPixelAt(226,661).getAlpha(),
              "Player lower lip has visible directional refraction");

        {
            juce::Image pane(juce::Image::ARGB,452,684,true);
            juce::Graphics glass(pane);
            NativePlayerPanel::paintPrismWindowSurface(glass,pane.getBounds(),true);
            const auto center=pane.getPixelAt(226,340);
            // Owner field correction: smoked glass must not reveal mixer labels.
            check(pane.getPixelAt(0,0).getAlpha()==0&&center.getAlpha()>=232&&center.getAlpha()<=242,
                  "Player pane has clear rounded corners and dense 91-95 percent interior alpha");
            const auto renderAgainst=[&](juce::Colour backing) {
                juce::Image image(juce::Image::RGB,452,684,true);
                juce::Graphics g(image);g.fillAll(backing);g.drawImageAt(pane,0,0);
                return image.getPixelAt(226,340);
            };
            const int transmitted=int(renderAgainst(juce::Colours::white).getRed())-
                                  int(renderAgainst(juce::Colours::black).getRed());
            check(transmitted>=12&&transmitted<=24,
                  "Smoked glass transmits a restrained backdrop signal, neither invisible nor opaque");
            NativePlayerPanel windowContent(artwork);windowContent.setSize(452,640);
            windowContent.setPrismWindowBacked();
            const auto liveFace=windowContent.createComponentSnapshot(windowContent.getLocalBounds());
            check(!windowContent.isOpaque()&&liveFace.getPixelAt(4,70).getAlpha()==0,
                  "content and caption do not paint a second opaque glass pane");
        }
        check(playerFace.isValid(),"native Player raster");
        check(playerFace.getPixelAt(4,70).getBlue()>playerFace.getPixelAt(4,600).getBlue()+10,
              "Player optics retain a lit upper plane and darker collection, not utility metal");
        const auto button=[&](const char* title)->juce::Button*{
            for(auto* n:player.getChildren())if(auto* b=dynamic_cast<juce::Button*>(n);b&&b->isVisible()&&(b->getTitle()==title||b->getButtonText()==title))return b;
            return nullptr;
        };
        auto* playButton=button("Play");auto* controls=button("Playback controls");
        check(playButton&&controls&&playButton->getBounds()==juce::Rectangle<int>(178,218,54,54),
              "Figma optical play button placement");
        std::vector<juce::String> playerRequests;player.dispatch=[&](const auto& v){playerRequests.push_back(v.getProperty("action",{}).toString());};
        playButton->onClick();
        check(button("Key down")&&button("Reset key and tempo"),"optical symbols retain named keyboard actions");
        player.receive("arMixPlayerState",juce::JSON::parse(R"JSON({"schema":"arsonmix.player.v1","activeSetlist":0,"transport":{"state":"PLAYING","durationSeconds":120,"currentSeconds":2}})JSON"));
        check(playButton==button("Pause")&&playButton->isEnabled(),"accepted playback swaps Play face and accessible action");
        playButton->onClick();
        check(playerRequests==std::vector<juce::String>{"playerPlay","playerPause"},"one canonical command per transport action");
        for(int h:{760,516}){
            player.setSize(410,h);
            controls->onClick();
            check(button("Set IN")&&button("Set IN")->isVisible(),"advanced cue remains reachable");
            for(auto* n:player.getChildren())if(n->isVisible())
                check(player.getLocalBounds().contains(n->getBounds())&&!n->getBounds().isEmpty(),"Player advanced control inside portrait viewport");
            controls->onClick();
        }
        player.setSize(410,760);
        player.receive("arMixPlayerState",juce::JSON::parse(R"JSON({"schema":"arsonmix.player.v1","activeSetlist":0,"selected":1,"tracks":[{"id":11,"title":"First"},{"id":12,"title":"Second"}],"transport":{"state":"STOPPED"}})JSON"));
        auto* filter=static_cast<juce::TextEditor*>(nullptr);
        auto* collection=static_cast<juce::ListBox*>(nullptr);
        for(auto* n:player.getChildren()){
            if(n->getTitle()=="Search music")filter=dynamic_cast<juce::TextEditor*>(n);
            if(auto* list=dynamic_cast<juce::ListBox*>(n))collection=list;
        }
        check(filter&&collection&&collection->getModel(),"real Player search and collection controls");
        auto request=juce::var{};player.dispatch=[&](const auto& v){request=v;};
        filter->setText("second",false);filter->onTextChange();
        check(collection->getModel()->getNumRows()==1,"search only shows matching track");
        int compactTransitions=0;
        player.onCompactChanged=[&](bool compact){
            ++compactTransitions;
            player.setSize(410,compact?NativePlayerPanel::opticalCompactHeight-NativePlayerPanel::opticalTitleHeight:760);
        };
        check(button("Compact Player")!=nullptr,"compact action is visible");
        button("Compact Player")->onClick();
        check(player.isCompact()&&button("Show library")&&!collection->isVisible()&&!filter->isVisible()&&
                  button("Play")==playButton,"compact keeps the same live transport, without the library");
        check(request.isVoid(),"changing Player presentation sends no engine command");
        for(auto* n:player.getChildren())if(n->isVisible())
            check(player.getLocalBounds().contains(n->getBounds())&&!n->getBounds().isEmpty(),"compact Player control inside viewport");
        check(player.createComponentSnapshot(player.getLocalBounds()).isValid(),"compact Player raster");
        button("Show library")->onClick();
        check(!player.isCompact()&&compactTransitions==2&&collection->isVisible()&&filter->isVisible()&&
                  filter->getText()=="second"&&collection->getModel()->getNumRows()==1,
              "restore shows the same library view, retaining filter and list");

        {
            const auto time=juce::Time::getCurrentTime();const juce::Point<float> pt{1,1};
            const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(),pt,{},0,0,0,0,0,collection,collection,time,pt,time,2,false);
            collection->getModel()->listBoxItemDoubleClicked(0,event);
        }
        check(request.getProperty("action",{})==juce::var("playerPlayNow")&&int(request.getProperty("value",{}))==1,
              "first filtered row still plays exact canonical track");
        player.setSize(NativePlayerPanel::opticalWindowWidth,
                       NativePlayerPanel::opticalWindowHeight-NativePlayerPanel::opticalTitleHeight);
        check(playButton->getBounds()==juce::Rectangle<int>(199,243,54,54),"expanded live Play uses exact Figma position");
        check(button("Setlist")->getBounds()==juce::Rectangle<int>(33,444,81,30),"expanded shelf keeps Figma tab");
        check(collection->getHeight()>=84&&player.getLocalBounds().contains(collection->getBounds()),"compact window retains scrollable three-row library");
        controls->onClick();
        check(button("Set IN")&&button("Set IN")->isVisible(),"expanded approved geometry keeps cue");
        for(auto* c:player.getChildren())if(c->isVisible())
            check(player.getLocalBounds().contains(c->getBounds())&&!c->getBounds().isEmpty(),"expanded controls stay inside approved bounds");
        controls->onClick();
        filter->setText("",false);filter->onTextChange();
        if(outputDir){
            const auto image=player.createComponentSnapshot(player.getLocalBounds(),true,1.f);
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(outputDir)).getChildFile("native-player-prism-content.png");
            check(!file.exists()||file.deleteFile(),"stale Prism content frame");
            juce::FileOutputStream stream(file);
            check(image.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"render actual Prism panel");
        }
}

static void probeNativeFxRackGesture(const juce::var& snapshot){
    // Exercise the actual NativeMixerStrip pointer entry point; synthetic
    // PCM/dashboard state is not used as a substitute for MOVE_INSERT.
    MixerProbeWindow window;window.setSize(626,866);
    NativeMixerBank dragBank;dragBank.setBounds(window.getLocalBounds());window.addAndMakeVisible(dragBank);
    window.addToDesktop(juce::ComponentPeer::windowIsTemporary);window.setVisible(true);
    dragBank.acceptSnapshot(snapshot);
    NativeMixerStrip *from=nullptr,*to=nullptr;
    for(auto* child:dragBank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child)){
        if(strip->identity()==9007199254740993ULL)from=strip;
        if(strip->identity()==12)to=strip;
    }
    check(from&&to&&dragBank.isShowing(),"native desktop rack gesture fixture");
    std::vector<juce::var> sent;
    dragBank.onIntent=[&](juce::var command){sent.push_back(command);};
    const auto start=from->fxSlotBounds(0).getCentre().toFloat();
    const auto dest=from->getLocalPoint(to,to->fxSlotBounds(0).getCentre()).toFloat();
    const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
    const auto time=juce::Time::getCurrentTime();
    const auto event=[&](juce::Point<float> p,bool down,bool moved){
        const auto mods=down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
        return juce::MouseEvent(mouse,p,mods,0,0,0,0,0,from,from,time,start,time,1,moved);
    };
    from->mouseDown(event(start,true,false));
    from->mouseDrag(event(start.translated(3,0),true,false));
    check(sent.empty(),"FX press and sub-threshold drag do not open editor or move");
    from->mouseDrag(event(dest,true,true));
    check(from->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)),"Escape cancels armed rack drag");
    from->mouseUp(event(dest,false,true));
    check(sent.empty(),"cancelled FX movement sends no command");
    from->mouseDown(event(start,true,false));
    from->mouseDrag(event(dest,true,true));
    check(sent.empty(),"drag preview never submits an FX edit");
    from->mouseUp(event(dest,false,true));
    check(sent.size()==1&&sent[0].getProperty("operation",{})==juce::var("MOVE_INSERT"),"cross-rack drop issues one native command");
    const auto payload=sent.front().getProperty("payload",{});
    check(payload.getProperty("instanceId",{})==juce::var("exact-test-lease")&&
          payload.getProperty("toChannelId",{})==juce::var("12")&&
          int(payload.getProperty("toSlot",{}))==0,"exact lease and insertion slot for empty target");
    auto stale=juce::JSON::parse(R"({"requestId":"foreign","status":"ACCEPTED","deviceEpoch":"91","graphRevision":"26","rosterRevision":"9"})");
    check(!dragBank.acceptAck(stale),"wrong receipt cannot acknowledge the FX move");
    const auto stillInstalled=[&]{const auto* ch=dragBank.routingProjection().find(from->identity());
        return ch&&!ch->effects.empty()&&ch->effects[0].instance=="exact-test-lease";};
    check(stillInstalled(),"pointer gesture did not optimistically remove slot");
    stale.getDynamicObject()->setProperty("requestId",sent.front().getProperty("requestId",{}));
    check(dragBank.acceptAck(stale)&&stillInstalled(),"ack alone does not replace accepted FX Rack");
    auto fresh=snapshot.clone();const auto graph=fresh.getProperty("graph",{});
    const auto channels=graph.getProperty("channels",{});
    const auto moved=channels[0].getProperty("inserts",{}).clone();
    channels[0].getDynamicObject()->setProperty("inserts",juce::var(juce::Array<juce::var>{}));
    channels[1].getDynamicObject()->setProperty("inserts",moved);
    graph.getDynamicObject()->setProperty("revision","26");
    dragBank.acceptSnapshot(fresh);
    const auto* destRow=dragBank.routingProjection().find(to->identity());
    check(!stillInstalled()&&destRow&&destRow->effects.size()==1&&destRow->effects.front().instance=="exact-test-lease",
          "accepted revision alone moves the instance to its exact destination");
    window.removeFromDesktop();
}

static void probeFxPowerUiStability(const juce::var& source){
    for(const bool offline:{false,true}){
        auto state=source.clone();
        auto graph=state.getProperty("graph",{});
        auto caps=graph.getProperty("capabilities",{});
        auto* ops=caps.getProperty("supportedOps",{}).getArray();
        ops->addIfNotAlreadyThere("SET_PROCESSING_FORMAT");
        ops->addIfNotAlreadyThere("SET_FADER");
        ops->addIfNotAlreadyThere("SET_MUTE");
        ops->addIfNotAlreadyThere("SET_SOLO");
        ops->addIfNotAlreadyThere("SET_FX_SLOT_BYPASS");
        ops->addIfNotAlreadyThere("SET_FX_RACK_BYPASS");
        auto* row=graph.getProperty("channels",{}).getArray()->getReference(0).getDynamicObject();
        row->setProperty("rackFxBypassed",false);
        row->setProperty("processingFormat","STEREO");
        juce::DynamicObject* session=nullptr;
        juce::DynamicObject* cue=nullptr;
        if(offline){
            auto logical=std::make_unique<juce::DynamicObject>();
            logical->setProperty("schema","arsonmix.native.logical-mixer.v1");
            logical->setProperty("authority","LOGICAL_ONLY");
            logical->setProperty("physicalOutputAdmitted",false);
            logical->setProperty("outputArmed",false);
            logical->setProperty("readOnly",false);
            logical->setProperty("workspaceToken",juce::Uuid().toDashedString().toLowerCase());
            logical->setProperty("revision",graph.getProperty("revision",{}));
            caps.getDynamicObject()->setProperty("callbackOwnsChannelIds",false);
            auto* edges=graph.getProperty("edges",{}).getArray();
            for(auto& edge:*edges)edge.getDynamicObject()->setProperty("tapStage",edge.getProperty("tap",{}));
            logical->setProperty("graph",graph);
            state.getDynamicObject()->setProperty("logicalMixer",juce::var(logical.release()));
        }else{
            auto live=std::make_unique<juce::DynamicObject>();
            live->setProperty("authority","CHANNEL_ID");
            live->setProperty("deviceEpoch",state.getProperty("device",{}).getProperty("epoch",{}));
            live->setProperty("routeRevision",graph.getProperty("revision",{}));
            live->setProperty("rosterRevision",graph.getProperty("rosterRevision",{}));
            session=live.get();
            state.getDynamicObject()->setProperty("mixerSession",juce::var(live.release()));
            auto pfl=juce::JSON::parse(R"({"available":true,"deviceEpoch":"91","graphRevision":"25","settled":true,"eligible":["9007199254740993"],"requested":"9007199254740993","applied":"9007199254740993"})");
            cue=pfl.getDynamicObject();
            state.getDynamicObject()->setProperty("nativePfl",pfl);
            state.getDynamicObject()->setProperty("physicalBusOutputObserved",true);
            state.getDynamicObject()->setProperty("physicalMainOutputs",juce::JSON::parse("[0,1]"));
            state.getDynamicObject()->setProperty("physicalMonitorOutputs",juce::JSON::parse("[2,3]"));
            auto* device=state.getProperty("device",{}).getDynamicObject();
            device->setProperty("outputArmed",true);
            device->setProperty("enabledOutputs",juce::JSON::parse("[0,1,2,3]"));
        }
        MixerProbeWindow window;window.setBounds(0,0,626,866);
        window.addToDesktop(juce::ComponentPeer::windowIsTemporary);window.setVisible(true);
        NativeMixerBank bank;bank.setBounds(window.getLocalBounds());window.addAndMakeVisible(bank);
        std::vector<juce::var> commands;bank.onIntent=[&](auto command){commands.push_back(std::move(command));};
        bank.acceptSnapshot(state);
        NativeMixerStrip* strip=nullptr;
        for(auto* c:bank.getChildren())
            if(auto* ch=dynamic_cast<NativeMixerStrip*>(c);ch&&ch->identity()==9007199254740993ULL){strip=ch;break;}
        check(strip!=nullptr,"FX stability renders real native strip");
        strip->onVisualSelect(strip->identity());
        auto* mode=dynamic_cast<juce::Button*>(strip->findChildWithID("processing-format"));
        check(mode&&mode->isEnabled()&&mode->getToggleState(),"accepted ST is initially ready");
        if(!offline){
            auto* projected=bank.routingProjection().find(strip->identity());
            check(projected&&bank.routingProjection().allows(*projected,"SET_PFL")&&
                  bank.routingProjection().pflApplied==strip->identity(),"fixture has genuinely armed PFL");
            using Plan=armix::hotkey::NativeHotkeyCommandPlan;
            armix::hotkey::Mapping hotkey;
            hotkey.id="pfl-fixture";hotkey.scope="SESSION";
            hotkey.sessionId=juce::Uuid().toDashedString().toLowerCase();
            hotkey.channelId=decimalText(strip->identity());hotkey.operation="SET_PFL";hotkey.vk=0x50;hotkey.modifiers=2;
            check(armix::hotkey::Registry::valid(hotkey)&&
                  Plan::registrationError(armix::hotkey::Registry::encode(hotkey),state).isEmpty(),
                  "PFL supports durable native session shortcut registration");
            auto fired=Plan::dispatch(hotkey,state,hotkey.sessionId,true,1);
            check(fired.kind==Plan::Kind::action&&fired.request.getProperty("action",{})==juce::var("routingNativePfl")&&
                  fired.request.getProperty("channelId",{})==juce::var(hotkey.channelId)&&
                  fired.request.getProperty("deviceEpoch",{})==juce::var("91")&&
                  fired.request.getProperty("graphRevision",{})==juce::var("25")&&
                  fired.request.getProperty("enabled",{})==juce::var(false),
                  "PFL key toggles the already requested channel off via the GUI transport");
            auto idle=juce::JSON::parse(juce::JSON::toString(state));
            auto* cueIdle=idle.getProperty("nativePfl",{}).getDynamicObject();
            cueIdle->setProperty("requested","");cueIdle->setProperty("applied","");
            auto next=Plan::dispatch(hotkey,idle,hotkey.sessionId,true,2);
            check(next.kind==Plan::Kind::action&&next.request.getProperty("enabled",{})==juce::var(true),
                  "PFL key selects an eligible channel when the cue is idle");
            cueIdle->setProperty("graphRevision","24");
            check(Plan::dispatch(hotkey,idle,hotkey.sessionId,true,3).kind==Plan::Kind::ignore&&
                  Plan::dispatch(hotkey,state,"other-show",true,4).kind==Plan::Kind::ignore,
                  "PFL key cannot act on stale cue or another session");

        }
        const auto take=[&](){return strip->createComponentSnapshot(strip->getLocalBounds(),true,1.f);};
        const auto same=[](const juce::Image& a,const juce::Image& b,juce::Rectangle<int> r){
            for(int y=r.getY();y<r.getBottom();++y)for(int x=r.getX();x<r.getRight();++x)
                if(a.getPixelAt(x,y)!=b.getPixelAt(x,y))return false;
            return true;
        };
        const auto stableControls=[&](const juce::Image& a,const juce::Image& b){
            return same(a,b,mode->getBounds())&&same(a,b,strip->row(Row::keys))&&
                same(a,b,strip->row(Row::fader).withHeight(42));
        };
        const auto before=take();
        const auto slot=strip->fxSlotBounds(0);
        check(!slot.isEmpty(),"FX slot has actual hitbox");
        const auto pos=juce::Point<float>(slot.getX()+11.f,float(slot.getCentreY()));
        const auto time=juce::Time::getCurrentTime();
        strip->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pos,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,strip,strip,time,pos,time,1,false));
        check(commands.size()==1,"a single native FX power request");
        check(stableControls(before,take())&&same(before,take(),slot),"pending FX does not dim ST or twitch switches/readout");
        mode->onClick();
        check(commands.size()==1,"busy FX still serializes graph edits");
        juce::Button* mute=nullptr;
        if(!offline){
            for(auto* child:strip->getChildren())
                if(auto* key=dynamic_cast<juce::Button*>(child);key&&key->getName()=="Mute"){mute=key;break;}
            check(mute&&mute->isEnabled()&&!mute->getToggleState(),"live MUTE remains usable while FX is pending");
            mute->onClick();
            check(commands.size()==1&&!mute->getToggleState(),"MUTE waits against the current graph without optimistic flicker");
        }
        auto ack=std::make_unique<juce::DynamicObject>();
        ack->setProperty("requestId",commands.front().getProperty("requestId",{}));
        ack->setProperty("channelId",commands.front().getProperty("channelId",{}));
        ack->setProperty("bypassed",true);
        ack->setProperty("ok",true);
        ack->setProperty("status","ACCEPTED");
        ack->setProperty("revision","26");
        ack->setProperty("physicalOutputAdmitted",false);
        auto receipt=juce::var(ack.release());
        check(bank.acceptAck(receipt),"FX receipt correlates");
        bank.acceptSnapshot(state);
        check(stableControls(before,take())&&same(before,take(),slot),"stale readback does not change control faces");
        if(offline)state.getProperty("logicalMixer",{}).getDynamicObject()->setProperty("revision","26");
        if(session)session->setProperty("routeRevision","26");
        if(cue)cue->setProperty("graphRevision","26");
        graph.getDynamicObject()->setProperty("revision","26");
        row->getProperty("inserts").getArray()->getReference(0).getDynamicObject()->setProperty("bypassed",true);
        bank.acceptSnapshot(state);
        const auto accepted=take();
        check(stableControls(before,accepted)&&!same(before,accepted,slot),"accepted FX changes the rack but not ST, switch deck or dB readout");
        if(!offline){
            check(commands.size()==2&&commands.back().getProperty("operation",{})==juce::var("SET_MUTE")&&
                  commands.back().getProperty("payload",{}).getProperty("value",{})==juce::var(true)&&!mute->getToggleState(),
                  "queued MUTE is sent once after accepted FX readback, not dropped or drawn early");
            cue->setProperty("selectable",true);
            cue->setProperty("available",false);
            cue->setProperty("settled",false);
            cue->setProperty("requested",juce::String{});
            cue->setProperty("applied",juce::String{});
            bank.acceptSnapshot(state);
            juce::Button* pfl=nullptr;
            for(auto* child:strip->getChildren())
                if(auto* key=dynamic_cast<juce::Button*>(child);key&&key->getName()=="PFL"){pfl=key;break;}
            check(pfl&&pfl->isEnabled()&&!pfl->getToggleState(),"PFL is selectable without MON and does not claim audible state");
            pfl->onClick();
            pfl->onClick();
            check(commands.size()==4&&commands[2].getProperty("action",{})==juce::var("routingNativePfl")&&
                  commands[3].getProperty("action",{})==juce::var("routingNativePfl")&&
                  commands[2].getProperty("enabled",{})==juce::var(true)&&
                  commands[3].getProperty("enabled",{})==juce::var(false)&&!pfl->getToggleState(),
                  "PFL ON then OFF can supersede pending intent without waiting for MUTE or MON");

        }
        window.removeFromDesktop();
    }
}

static void probeNativeWireSnap(const juce::var& snapshot,const char* output){
    MixerProbeWindow window;
    window.setBounds(0,0,626,866);
    window.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    window.setVisible(true);
    NativeMixerBank wireBank;
    wireBank.setBounds(window.getLocalBounds());
    window.addAndMakeVisible(wireBank);
    auto view=snapshot.clone();
    auto* graph=view.getProperty("graph",{}).getDynamicObject();
    // Remove the existing parallel send in this isolated fixture. The
    // pointer test must create exactly one real canonical transaction.
    graph->setProperty("edges",juce::var(juce::Array<juce::var>{}));
    std::vector<juce::var> sent;
    wireBank.onIntent=[&](juce::var command){sent.push_back(command);};
    wireBank.acceptSnapshot(view);
    auto fold=wireBank.foldState();fold.wire=true;
    // Capture the opened tray, not a transient frame of the folding rail.
    wireBank.setFold(fold,false);
    NativeMixerStrip *from=nullptr,*to=nullptr;
    NativeWireLayer* layer=nullptr;
    for(auto* child:wireBank.getChildren()){
        if(auto* strip=dynamic_cast<NativeMixerStrip*>(child)){
            if(strip->identity()==9007199254740993ULL)from=strip;
            if(strip->identity()==12)to=strip;
        }
        if(auto* w=dynamic_cast<NativeWireLayer*>(child))layer=w;
    }
    check(from&&to&&layer&&wireBank.foldState().wire,"native desktop wire gesture fixture");
    const auto start=from->jack(true),dest=from->getLocalPoint(to,to->jack(false));
    const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
    const auto time=juce::Time::getCurrentTime();
    const auto event=[&](juce::Point<float> p,bool down,bool moved){
        const auto mods=down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
        return juce::MouseEvent(mouse,p,mods,0,0,0,0,0,from,from,time,start,time,1,moved);
    };
    const auto pin=start.roundToInt();
    const auto idle=from->createComponentSnapshot(from->getLocalBounds(),true);
    const auto sourceAt=layer->getLocalPoint(from,start).roundToInt();
    check(!layer->hitTest(sourceAt.x,sourceAt.y),"wire overlay lets the OUT node receive pointer events");
    from->mouseMove(event(start,false,false));
    const auto lit=from->createComponentSnapshot(from->getLocalBounds(),true);
    check(lit.getPixelAt(pin.x,pin.y)!=idle.getPixelAt(pin.x,pin.y)&&
          lit.getPixelAt(pin.x,pin.y+8)!=idle.getPixelAt(pin.x,pin.y+8)&&sent.empty(),
          "OUT hover lights the pin and adds soft glow without a route request");
    from->mouseExit(event(start,false,false));
    const auto unlit=from->createComponentSnapshot(from->getLocalBounds(),true);
    check(unlit.getPixelAt(pin.x,pin.y)==idle.getPixelAt(pin.x,pin.y)&&
          unlit.getPixelAt(pin.x,pin.y+8)==idle.getPixelAt(pin.x,pin.y+8),"OUT glow clears on exit");
    from->mouseDown(event(start,true,false));
    from->mouseDrag(event(start.translated(3,0),true,true));
    check(!layer->draftVisible()&&sent.empty(),"WIRE below 5px does not arm");
    from->mouseDrag(event(dest.translated(21,0),true,true));
    const auto socket=layer->getLocalPoint(to,to->jack(false));
    const WirePoint socketPoint{socket.x,socket.y};
    check(layer->draftDocked()&&layer->draftTip()==socketPoint&&sent.empty(),
          "22px magnet seats the rendered head in the IN centre before release");
    const auto outFile=output?juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(output)):juce::File{};
    if(output){
        const auto shot=wireBank.createComponentSnapshot(layer->getBounds(),true,1.f);
        check(shot.getPixelAt(juce::roundToInt(socket.x),juce::roundToInt(socket.y)).getGreen()>110,
              "real JUCE paint shows seated cable at IN");
        const auto f=outFile.getChildFile("native-wire-snap-docked.png");
        check(!f.exists()||f.deleteFile(),"stale WIRE dock raster");
        juce::FileOutputStream out(f);
        check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(shot,out),"save WIRE catch on hold");
    }
    from->mouseDrag(event(dest.translated(23,0),true,true));
    check(layer->draftDocked()&&layer->draftTip()==socketPoint&&sent.empty(),"24px release hysteresis holds exact socket");
    from->mouseDrag(event(dest.translated(25,0),true,true));
    check(layer->draftVisible()&&!layer->draftDocked()&&layer->draftTip()!=socketPoint,
          "outside 24px the visible connector follows the cursor again");
    if(output){
        const auto shot=wireBank.createComponentSnapshot(layer->getBounds(),true,1.f);
        const auto f=outFile.getChildFile("native-wire-snap-free.png");
        check(!f.exists()||f.deleteFile(),"stale WIRE free raster");
        juce::FileOutputStream out(f);
        check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(shot,out),"save free connector");
    }
    from->mouseUp(event(dest.translated(25,0),false,true));
    check(!layer->draftVisible()&&sent.empty(),"off-socket release clears preview without patching");
    from->mouseDown(event(start,true,false));
    from->mouseDrag(event(dest.translated(21,0),true,true));
    from->mouseUp(event(dest.translated(23,0),false,true));
    check(sent.size()==1&&sent.front().getProperty("operation",{})==juce::var("APPLY_WIRE_TRANSACTION"),
          "retained socket produces one canonical patch on release");
    const auto q=sent.front().getProperty("payload",{}).getProperty("changes",{})[0];
    check(q.getProperty("op",{})==juce::var("CONNECT")&&q.getProperty("to",{})==juce::var("12"),
          "wire patch retains exact destination identity");
    const auto ackAndProject=[&](const juce::String& revision,juce::var edges){
        juce::var ack(new juce::DynamicObject());
        auto* fields=ack.getDynamicObject();
        fields->setProperty("requestId",sent.back().getProperty("requestId",{}));
        fields->setProperty("status","ACCEPTED");
        fields->setProperty("deviceEpoch","91");
        fields->setProperty("graphRevision",revision);
        fields->setProperty("rosterRevision","9");
        check(wireBank.acceptAck(ack),"canonical wire edit ACK matched");
        graph->setProperty("revision",revision);
        graph->setProperty("edges",edges);
        wireBank.acceptSnapshot(view);
    };
    ackAndProject("26",snapshot.getProperty("graph",{}).getProperty("edges",{}));
    const auto unplugStart=layer->getLocalPoint(to,to->jack(false));
    const auto unplugEnd=unplugStart.translated(0.f,60.f);
    const auto unplugEvent=[&](juce::Point<float> pos,bool down,bool moved){
        const auto mods=down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
        return juce::MouseEvent(mouse,pos,mods,0,0,0,0,0,layer,layer,time,unplugStart,time,1,moved);
    };
    layer->mouseDown(unplugEvent(unplugStart,true,false));
    layer->mouseDrag(unplugEvent(unplugEnd,true,true));
    layer->mouseUp(unplugEvent(unplugEnd,false,true));
    check(sent.size()==2&&sent.back().getProperty("payload",{}).getProperty("changes",{})[0]
          .getProperty("op",{})==juce::var("REMOVE"),"unplug sends one remove through the real layer");
    ackAndProject("27",juce::var(juce::Array<juce::var>{}));
    const auto reverseStart=to->jack(true),reverseEnd=to->getLocalPoint(from,from->jack(false));
    const auto reverseEvent=[&](juce::Point<float> pos,bool down,bool moved){
        const auto mods=down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
        return juce::MouseEvent(mouse,pos,mods,0,0,0,0,0,to,to,time,reverseStart,time,1,moved);
    };
    const auto reverseOut=layer->getLocalPoint(to,reverseStart).roundToInt();
    check(!layer->hitTest(reverseOut.x,reverseOut.y),"retracting cable does not capture the other OUT");
    to->mouseDown(reverseEvent(reverseStart,true,false));
    to->mouseDrag(reverseEvent(reverseEnd,true,true));
    check(layer->draftDocked(),"reverse path snaps to CH 1 after accepted remove");
    to->mouseUp(reverseEvent(reverseEnd,false,true));
    check(sent.size()==3&&sent.back().getProperty("baseGraphRevision",{})==juce::var("27")&&
          sent.back().getProperty("targetChannelId",{})==juce::var("12")&&
          sent.back().getProperty("payload",{}).getProperty("changes",{})[0].getProperty("to",{})==juce::var("9007199254740993"),
          "the reverse patch uses the exact updated graph and channel identities");
    // A real engine rejection is distinct from a missing UI gesture.
    const auto beforeFeedback=wireBank.createComponentSnapshot(wireBank.getLocalBounds().removeFromBottom(20),true);
    juce::var rejection(new juce::DynamicObject());
    rejection.getDynamicObject()->setProperty("requestId",sent.back().getProperty("requestId",{}));
    rejection.getDynamicObject()->setProperty("status","REJECTED");
    rejection.getDynamicObject()->setProperty("errorCode","NATIVE_WIRE_FEEDBACK_CYCLE");
    check(wireBank.acceptAck(rejection)&&layer->visibleCount()==0&&sent.size()==3,
          "feedback rejection does not paint an unaccepted cable, retry, or patch another route");
    const auto afterFeedback=wireBank.createComponentSnapshot(wireBank.getLocalBounds().removeFromBottom(20),true);
    bool footerChanged=false;
    for(int y=1;y<19;++y)for(int x=20;x<300;++x)
        footerChanged=footerChanged||beforeFeedback.getPixelAt(x,y)!=afterFeedback.getPixelAt(x,y);
    check(footerChanged,"feedback rejection promptly changes the nonmodal status footer");
    std::cout<<"PASS: OUT hover, reverse WIRE after unplug and nonmodal feedback receipt\n";
    window.removeFromDesktop();
}

static void probeReceiverWireLevel(const char* evidence){
    HardwareArtwork art;
    NativePanelLook look;
    struct Edit { std::uint64_t id; juce::String op; double db; bool final; };
    std::vector<Edit> edits;int selected=0;
    NativeMixerStrip strip(art,[&](auto id,const auto& op,auto value,auto edge,bool final){
        check(edge==0,"LVL controls receiving SUM, not an individual SEND");
        edits.push_back({id,op,double(value),final});
    },[&](auto){++selected;},look);
    MixerProjection p;p.admitted=true;p.main=99;p.ops.add("SET_WIRE_SUM_GAIN");
    ChannelView c;c.id=12;c.role="INPUT";c.name="Receiver";c.color="#e62c76";c.known=true;c.wireGain=-12.;
    p.channels.push_back(c);
    FoldState f;f.wire=true;const auto layout=solveLayout(920,f);
    strip.setBounds(0,0,170,920);strip.setLayout(layout,f);strip.setVisible(true);
    const juce::Point<float> centre(170.f*.76f,float(std::round(layout.top(Row::wire)))+17.f);
    auto raster=[&](auto path){
        const auto viewport=juce::Rectangle<int>(0,int(centre.y)-17,170,36);
        auto image=strip.createComponentSnapshot(viewport,true);
        if(path){
            auto png=juce::File::getCurrentWorkingDirectory().getChildFile(path);
            png.deleteFile();juce::FileOutputStream out(png);
            check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,out),"write LVL evidence");
        }
        return image.getPixelAt(juce::roundToInt(centre.x)-3,17);
    };
    strip.bind(p,c,false,false,0);
    const auto neutral=raster(static_cast<const char*>(nullptr));
    check(!strip.reservesWirePointer(centre.roundToInt()),"empty receiver does not mask a cable");
    p.edges.push_back({45,8,c.id,1.,false,true,true,"POST_FADER"});
    strip.bind(p,c,false,false,0);
    const auto active=raster(evidence);
    check(active.getRed()>neutral.getRed()+90&&active.getRed()>active.getBlue(),
          "exact silhouette filled with receiving channel color");
    NativeWireLayer overlay;overlay.setBounds(0,0,170,112);
    const auto at=juce::Point<int>(juce::roundToInt(centre.x),17);
    const auto endpoint=juce::Point<int>(80,17);
    std::array edges{WireVisual{45,8,12,false,{{30.,17.},{double(at.x),17.},72.},juce::Colours::red},
                     WireVisual{46,7,12,false,{{120.,17.},{double(endpoint.x),17.},72.},juce::Colours::red}};
    check(overlay.setProjection(edges,12,true)&&overlay.hitTest(at.x,at.y),"control area overlapped by a selectable cable");
    overlay.reservesControl=[&](auto local){return strip.reservesWirePointer(local+juce::Point<int>{0,int(centre.y)-17});};
    check(!overlay.hitTest(at.x,at.y)&&overlay.hitTest(endpoint.x,endpoint.y),
          "cable passes pointer through to LVL but retains IN hit testing");
    const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
    const auto time=juce::Time::getCurrentTime();
    const auto event=[&](juce::Point<float> pos,int mods,int clicks,bool dragged){
        return juce::MouseEvent(mouse,pos,juce::ModifierKeys(mods),0,0,0,0,0,&strip,&strip,
                                time,centre,time,clicks,dragged);
    };
    constexpr int left=juce::ModifierKeys::leftButtonModifier;
    strip.mouseDown(event(centre,left,1,false));
    strip.mouseDrag(event(centre.translated(15,0),left,1,true));
    strip.mouseUp(event(centre.translated(15,0),0,1,true));
    check(edits.size()==2&&edits[0].db==-7.&&!edits[0].final&&edits[1].db==-7.&&edits[1].final&&
          edits[1].id==12&&edits[1].op=="SET_WIRE_SUM_GAIN"&&selected==0,
          "real pointer routes WIRE receiver LVL with horizontal WebView gesture and preserves WIRE focus");
    strip.mouseDoubleClick(event(centre,left,2,false));
    check(edits.back().final&&edits.back().db==0.,"double-click resets unity");
    strip.mouseDown(event(centre,left,1,false));
    strip.mouseDrag(event(centre.translated(14,0),left|juce::ModifierKeys::shiftModifier,1,true));
    check(edits.back().db==-11.&&!edits.back().final,"Shift fine adjustment");
    p.edges.clear();strip.bind(p,c,false,false,0);
    const auto calls=edits.size();strip.mouseUp(event(centre,0,1,true));
    check(edits.size()==calls,"disconnected receiver cancels pending pointer drag");
    p.admitted=false;p.logicalOnly=true;p.logicalToken="edit-session";
    p.edges.push_back({45,8,c.id,1.,false,true,true,"POST_FADER"});
    strip.bind(p,c,false,false,0);
    check(strip.reservesWirePointer(centre.roundToInt()),"existing logical workspace edits LVL without opening a device");
    std::cout<<"PASS: WIRE LVL fill, received SUM gain, cable hit priority, fine drag, reset and offline editing\n";
}

int runBankProbe(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    const auto snapshot=juce::JSON::parse(R"JSON({"schemaVersion":6,"workspaceGeneration":"4","globalFxBypassed":false,"device":{"epoch":"91"},"graph":{"revision":"25","rosterRevision":"9","mainChannelId":"18446744073709551615","capabilities":{"callbackOwnsChannelIds":true,"supportedOps":["SET_FADER","SET_MUTE","SET_SOLO","SET_PAN","SET_INPUT_GAIN","SET_WIRE_GAIN","APPLY_WIRE_TRANSACTION","SET_SEND_ENABLED","LOAD_INSERT","MOVE_INSERT","REMOVE_INSERT"]},"channels":[{"id":"9007199254740993","name":"Host","role":"INPUT","processingFormat":"MONO","primaryOutId":"18446744073709551615","source":{"label":"Input 1"},"controls":{"faderDb":0,"pan":0,"mute":false,"solo":false,"inputGainDb":0},"fxRackBypassed":false,"inserts":[{"name":"Parametric EQ","id":"exact-test-lease","catalogId":"armix.eq","bypassed":false}]},{"id":"12","name":"Music","role":"INPUT","processingFormat":"STEREO","primaryOutId":"18446744073709551615","controls":{"faderDb":-6,"pan":0,"mute":false,"solo":false},"fxRackBypassed":false,"inserts":[]},{"id":"18446744073709551615","name":"Master","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":false,"solo":false},"fxRackBypassed":false,"inserts":[]}],"edges":[{"edgeId":"9223372036854775808","from":"9007199254740993","to":"12","gainLinear":1,"enabled":true,"sendEnabled":true,"tap":"POST_FADER","primaryOutput":false}]},"telemetry":{"channelMeterGraphRevision":"25","channelMeterRmsPeak":{"9007199254740993":{"peakL":0.5,"peakR":0.5}}}})JSON");
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--gain-well"){
        // Both metal tones receive exactly the same neutral optical layer.
        // A synthetic swatch is only a material contract; the actual strip
        // below renders using the installed skin and full GAIN controls.
        for(const auto tone:{juce::Colour(0xff303336),juce::Colour(0xff828487)}){
            juce::Image plate(juce::Image::RGB,124,112,true);
            juce::Graphics g(plate);g.fillAll(tone);
            const juce::Rectangle<int> b{4,4,116,104};
            HardwareArtwork::drawGainWell(g,b);
            const auto c=plate.getPixelAt(30,40);
            check(c.getRed()<tone.getRed()&&c.getGreen()<tone.getGreen()&&
                  c.getBlue()<tone.getBlue(),"neutral inset floor is slightly darker than underlying material");
            check(plate.getPixelAt(30,4).getRed()+12<c.getRed()&&
                  plate.getPixelAt(4,40).getRed()+10<c.getRed()&&
                  plate.getPixelAt(30,107).getRed()>c.getRed()&&
                  plate.getPixelAt(119,40).getRed()>c.getRed(),
                  "directional contact shadows oppose restrained grazing lip highlights");
            check(plate.getPixelAt(3,40)==tone&&plate.getPixelAt(30,3)==tone,
                  "GAIN relief does not touch adjacent hardware rows");
        }
        NativeMixerBank gainBank;
        gainBank.setViewportSize(740,920,0,4);gainBank.setVisible(true);
        gainBank.acceptSnapshot(snapshot);
        gainBank.setFold({true,true,true,ProcessingView::gain},false);
        const auto measure=[&](auto& view,bool silver){
            // The skin-enabled ArSonLink integration can exercise both real
            // materials through the same test, without a second painter.
            if constexpr(requires { view.setSilverSkin(silver); }) {
                (void)view.setSilverSkin(silver);
            } else if(silver)return;
            NativeMixerStrip* voice=nullptr;
            for(auto* child:view.getChildren())
                if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);
                   strip&&strip->identity()==9007199254740993ULL){voice=strip;break;}
            check(voice,"actual native GAIN strip exists");
            auto b=voice->row(Row::effects).reduced(4,3);
            b.removeFromTop(27);
            const auto image=voice->createComponentSnapshot(voice->getLocalBounds(),true,1.f);
            const auto x=b.getX()+12,middle=b.getCentreY();
            const auto red=[&](int u,int v){return int(image.getPixelAt(u,v).getRed());};
            check(red(x,b.getY())+8<red(x,b.getY()+10)&&
                  red(b.getX(),middle)+8<red(x,middle)&&
                  red(x,b.getBottom()-1)>red(x,b.getBottom()-5)+2,
                  "actual strip GAIN panel has directional depth without a bright border");
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2]))
                        .getChildFile(silver?"native-gain-recess-silver.png":"native-gain-recess-dark.png");
            check(!file.exists()||file.deleteFile(),"replace existing GAIN raster");
            const auto rendered=view.createComponentSnapshot(view.getLocalBounds(),true,1.f);
            juce::FileOutputStream stream(file);
            check(rendered.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(rendered,stream),
                  "actual GAIN mixer raster saved");
        };
        measure(gainBank,false);
        measure(gainBank,true);
        std::cout<<"PASS: GAIN directional recessed metal, shared neutral optical layer, actual strip raster\n";
        return 0;
    }
    if(argc>1 && juce::String::fromUTF8(argv[1])=="--input-polarity"){
        NativeMixerBank bank;bank.setSize(1453,968);
        auto model=snapshot.clone();
        const auto graph=model.getProperty("graph",{});
        auto ops=graph.getProperty("capabilities",{}).getProperty("supportedOps",{});
        ops.getArray()->add("SET_INPUT_POLARITY");
        const auto channels=graph.getProperty("channels",{});
        const auto voice=channels[0].getProperty("controls",{});
        voice.getDynamicObject()->setProperty("polarityInverted",false);
        bank.acceptSnapshot(model);
        juce::Button *phase=nullptr,*mainPhase=nullptr;
        for(auto* component:bank.getChildren()){
            auto* strip=dynamic_cast<NativeMixerStrip*>(component);
            if(!strip)continue;
            auto* key=dynamic_cast<juce::Button*>(strip->findChildWithID("strip-input-polarity"));
            if(strip->identity()==9007199254740993ULL)phase=key;
            if(strip->identity()==18446744073709551615ULL)mainPhase=key;
        }
        check(phase&&phase->isEnabled()&&!phase->getToggleState()&&mainPhase&&!mainPhase->isEnabled(),
              "live Phase key only available for admitted inputs");
        juce::var request;bank.onIntent=[&](juce::var command){request=command;};
        phase->onClick();
        check(request.getProperty("operation",{})==juce::var("SET_INPUT_POLARITY")&&
              request.getProperty("targetChannelId",{})==juce::var("9007199254740993")&&
              request.getProperty("payload",{}).getProperty("value",{})==juce::var(true)&&
              !phase->getToggleState(),"Phase click dispatches exact channel and waits for readback");
        juce::var ack(new juce::DynamicObject());
        auto* a=ack.getDynamicObject();
        a->setProperty("requestId",request.getProperty("requestId",{}));
        a->setProperty("status","ACCEPTED");a->setProperty("deviceEpoch","91");
        a->setProperty("graphRevision","25");a->setProperty("rosterRevision","9");
        check(bank.acceptAck(ack)&&!phase->getToggleState(),"ACK alone does not light the Phase key");
        voice.getDynamicObject()->setProperty("polarityInverted",true);
        bank.acceptSnapshot(model);
        check(phase->getToggleState(),"Phase key lights from verified value");
        phase->onClick();
        check(request.getProperty("payload",{}).getProperty("value",{})==juce::var(false),
              "next click returns the same channel to normal polarity");
        std::cout<<"PASS: Phase control bound to exact ChannelId, ACK and authoritative readback\n";
        return 0;
    }
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--send-face-stability"){
        // Exact owner regression: existing ON/POST must not dim the
        // routing ribbon or the physical MUTE/SOLO/PFL key row.
        {
            NativeMixerBank sendBank;
            sendBank.setViewportSize(555,1032,0,3);sendBank.setVisible(true);
            std::vector<juce::var> commands;bool trackAvailable=false;
            sendBank.onIntent=[&](juce::var q){commands.push_back(std::move(q));};
            sendBank.onRoutingState=[&](bool track,bool,bool){trackAvailable=track;};
            auto state=juce::JSON::parse(juce::JSON::toString(snapshot,true));
            state.getDynamicObject()->setProperty("mixerSession",juce::JSON::parse(R"({"authority":"CHANNEL_ID","deviceEpoch":"91","routeRevision":"25","rosterRevision":"9"})"));
            auto* ops=state.getProperty("graph",{}).getProperty("capabilities",{}).getProperty("supportedOps",{}).getArray();
            ops->add("CREATE_CHANNEL");ops->add("CREATE_GROUP");
            auto graph=state.getProperty("graph",{});
            auto* sendEdge=graph.getProperty("edges",{}).getArray()->getReference(0).getDynamicObject();
            const auto cue=juce::JSON::parse(R"({"deviceEpoch":"91","graphRevision":"25","requested":"","applied":"","settled":true,"selectable":true,"available":false,"eligible":["9007199254740993","12"]})");
            state.getDynamicObject()->setProperty("nativePfl",cue);
            sendBank.acceptSnapshot(state);
            for(auto* child:sendBank.getChildren())if(auto* wire=dynamic_cast<NativeWireLayer*>(child))
                if(wire->onSelect)wire->onSelect(9223372036854775808ull);
            sendBank.toggleSendsOnFaders(nullptr);
            NativeMixerStrip* source=nullptr;
            for(auto* child:sendBank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
                if(strip->identity()==9007199254740993ull)source=strip;
            check(source,"SOF source strip remains visible");
            auto* on=dynamic_cast<juce::Button*>(source->findChildWithID("mixer.sof.send"));
            auto* post=dynamic_cast<juce::Button*>(source->findChildWithID("mixer.sof.tap"));
            juce::Button *mute=nullptr,*solo=nullptr,*pfl=nullptr;
            for(auto* child:source->getChildren())if(auto* key=dynamic_cast<juce::Button*>(child)){
                if(key->getName()=="Mute")mute=key;
                if(key->getName()=="Solo")solo=key;
                if(key->getName()=="PFL")pfl=key;
            }
            check(on&&post&&mute&&solo&&pfl&&trackAvailable&&on->isEnabled()&&post->isEnabled()&&
                  mute->isEnabled()&&solo->isEnabled()&&pfl->isEnabled(),"all resting send/roster/key capabilities ready");
            const auto keyRaster=[&]{return source->createComponentSnapshot(source->row(Row::keys),true,1.f);};
            const auto before=keyRaster();
            const auto sameKeys=[&]{
                const auto after=keyRaster();
                if(before.getBounds()!=after.getBounds())return false;
                for(int y=0;y<before.getHeight();++y)for(int x=0;x<before.getWidth();++x)
                    if(before.getPixelAt(x,y)!=after.getPixelAt(x,y))return false;
                return true;
            };
            const auto stable=[&]{return trackAvailable&&mute->isEnabled()&&solo->isEnabled()&&pfl->isEnabled()&&sameKeys();};
            auto ack=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"25","rosterRevision":"9"})");
            on->onClick();
            check(commands.size()==1&&commands.back().getProperty("operation",{})==juce::var("SET_SEND_ENABLED")&&stable(),
                  "ON pending keeps Add Track and all unrelated key pixels stable");
            ack.getDynamicObject()->setProperty("requestId",commands.back().getProperty("requestId",{}));
            check(sendBank.acceptAck(ack)&&stable(),"ON ACK alone leaves resting faces stable");
            sendEdge->setProperty("sendEnabled",false);
            sendBank.acceptSnapshot(state);
            check(on->getButtonText()=="OFF"&&stable(),"ON readback changes only its accepted send");
            post->onClick();
            check(commands.size()==2&&commands.back().getProperty("operation",{})==juce::var("APPLY_WIRE_TRANSACTION")&&stable(),
                  "POST pending keeps Add Track and keys stable");
            // Simulate an independently arriving graph/cue receipt. No
            // new PFL command may use a missing cue, but its resting paint
            // must not flash for this same authorized send transaction.
            state.getDynamicObject()->removeProperty("nativePfl");
            sendBank.acceptSnapshot(state);
            check(trackAvailable&&mute->isEnabled()&&solo->isEnabled()&&!pfl->isEnabled()&&sameKeys(),
                  "temporary missing PFL receipt preserves neutral appearance, not action authority");
            pfl->onClick();
            check(commands.size()==2,"no stale PFL action admitted");
            ack.getDynamicObject()->setProperty("requestId",commands.back().getProperty("requestId",{}));
            ack.getDynamicObject()->setProperty("graphRevision","26");
            check(sendBank.acceptAck(ack),"POST ACK is matched");
            graph.getDynamicObject()->setProperty("revision","26");
            state.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","26");
            cue.getDynamicObject()->setProperty("graphRevision","26");
            state.getDynamicObject()->setProperty("nativePfl",cue);
            sendEdge->setProperty("tap","PRE_FADER");
            sendBank.acceptSnapshot(state);
            check(post->getButtonText()=="PRE"&&stable(),"accepted tap readback changes only affected send");
            post->onClick();
            check(commands.size()==3&&stable(),"second send tap remains responsive");
            sendBank.createWorkflowStrip(MixerStripKind::audio);
            check(commands.size()==3&&trackAvailable,"Add Track clicks defer rather than dim during send edit");
            ack.getDynamicObject()->setProperty("requestId",commands.back().getProperty("requestId",{}));
            ack.getDynamicObject()->setProperty("graphRevision","27");
            check(sendBank.acceptAck(ack),"second send ACK");
            graph.getDynamicObject()->setProperty("revision","27");
            state.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","27");
            cue.getDynamicObject()->setProperty("graphRevision","27");
            sendEdge->setProperty("tap","POST_FADER");
            sendBank.acceptSnapshot(state);
            check(commands.size()==4&&commands.back().getProperty("action",{})==juce::var("routingNativeTrackCreate"),
                  "deferred Add Track uses fresh accepted graph exactly once");
        }
        std::cout<<"NATIVE_SOF_SEND_FACE_STABILITY_PASS\n";return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--player-prism"){
        probePrismPlayer(argv[2]);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--fx-power-stability"){
        probeFxPowerUiStability(snapshot);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--wire-level"){
        probeReceiverWireLevel(argv[2]);return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--wire-snap"){
        probeNativeWireSnap(snapshot,argv[2]);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--mixer-visual"){
        probeFullMixerVisual(fullMixerFixture(snapshot),argv[2]);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--soundpad"){
        probeNativeSoundPad(snapshot,argv[2]);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--fx-rack-gesture"){
        probeNativeFxRackGesture(snapshot);
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--wire-bus-gesture"){
        MixerProbeWindow window;window.setSize(626,866);
        NativeMixerBank bank;bank.setBounds(window.getLocalBounds());window.addAndMakeVisible(bank);
        window.addToDesktop(juce::ComponentPeer::windowIsTemporary);window.setVisible(true);
        auto fold=bank.foldState();fold.wire=true;bank.setFold(fold,false);
        auto view=snapshot.clone();
        const auto graph=view.getProperty("graph",{});
        graph.getDynamicObject()->setProperty("edges",juce::var(juce::Array<juce::var>{}));
        const auto rows=graph.getProperty("channels",{});
        rows[1].getDynamicObject()->setProperty("role","GROUP");
        rows[1].getDynamicObject()->setProperty("name","Music BUS");
        std::vector<juce::var> commands;
        bank.onIntent=[&](juce::var command){commands.push_back(command);};
        bank.acceptSnapshot(view);
        NativeMixerStrip *from=nullptr,*bus=nullptr,*main=nullptr;
        NativeWireBusChoice* panel=nullptr;
        for(auto* child:bank.getChildren()){
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(child)){
                if(strip->identity()==9007199254740993ULL)from=strip;
                if(strip->identity()==12)bus=strip;
                if(strip->identity()==bank.routingProjection().main)main=strip;
            }
            if(auto* choice=dynamic_cast<NativeWireBusChoice*>(child))panel=choice;
        }
        check(from&&bus&&main&&panel,"native WIRE BUS gesture fixture");
        check(bank.routingReady(),"BUS gesture needs current admitted graph");
        const auto links=bank.navigatorLinks(from->identity());
        check(links.contains(12)&&links.at(12)==NavigatorLink::choice,"BUS is eligible for choice");
        check(bank.foldState().wire&&from->isShowing()&&bus->isShowing(),"WIRE sockets visible");
        juce::Button *via=nullptr,*parallel=nullptr;
        for(auto* c:panel->getChildren()){
            if(c->getComponentID()=="wire.bus.via")via=dynamic_cast<juce::Button*>(c);
            if(c->getComponentID()=="wire.bus.parallel")parallel=dynamic_cast<juce::Button*>(c);
        }
        check(via&&parallel,"explicit BUS route choices");
        const auto drag=[&](NativeMixerStrip* target){
            const auto start=from->jack(true),dest=from->getLocalPoint(target,target->jack(false));
            const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
            const auto time=juce::Time::getCurrentTime();
            const auto event=[&](juce::Point<float> p,bool down,bool moved){
                const auto mods=down?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
                return juce::MouseEvent(mouse,p,mods,0,0,0,0,0,from,from,time,start,time,1,moved);
            };
            from->mouseDown(event(start,true,false));from->mouseDrag(event(dest,true,true));
            if(target==bus){
                NativeWireLayer* layer=nullptr;
                for(auto* c:bank.getChildren())if(auto* w=dynamic_cast<NativeWireLayer*>(c))layer=w;
                check(layer&&layer->draftVisible(),"physical pointer reaches WIRE layer before drop");
            }
            from->mouseUp(event(dest,false,true));
        };
        drag(bus);check(panel->isVisible()&&commands.empty(),"snapped BUS drop is only a proposal");
        const auto picture=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("native-wire-bus-choice.png");
        check(!picture.existsAsFile()||picture.deleteFile(),"replace native BUS choice image");
        {
            const auto frame=panel->createComponentSnapshot(panel->getLocalBounds(),true,1.f);
            juce::FileOutputStream stream(picture);
            check(frame.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(frame,stream),"capture native BUS choice");
        }
        check(panel->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))&&!panel->isVisible()&&commands.empty(),"Escape sends no route change");
        drag(bus);check(panel->isVisible(),"BUS can be proposed again");
        graph.getDynamicObject()->setProperty("revision","26");
        bank.acceptSnapshot(view);
        check(!panel->isVisible()&&commands.empty(),"canonical revision closes stale BUS decision");
        parallel->onClick();check(commands.empty(),"stale button cannot dispatch");
        drag(bus);check(panel->isVisible(),"fresh BUS choice after revision");
        via->onClick();
        auto q=commands.empty()?juce::var{}:commands.back().getProperty("payload",{}).getProperty("changes",{})[0];
        check(commands.size()==1&&!panel->isVisible()&&q.getProperty("op",{})==juce::var("ROUTE_ONLY")&&
            q.getProperty("to",{})==juce::var("12"),"Via Bus Only dispatches one exact primary route command");
        auto ack=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"27","rosterRevision":"9"})");
        ack.getDynamicObject()->setProperty("requestId",commands.front().getProperty("requestId",{}));
        check(bank.acceptAck(ack),"BUS route completes only on matching ACK and readback");
        rows[0].getDynamicObject()->setProperty("primaryOutId","12");
        graph.getDynamicObject()->setProperty("edges",juce::JSON::parse(
            R"([{"edgeId":"9223372036854775809","from":"9007199254740993","to":"12","gainLinear":1,"enabled":true,"sendEnabled":true,"tap":"POST_FADER","primaryOutput":true}])"));
        graph.getDynamicObject()->setProperty("revision","27");
        bank.acceptSnapshot(view);
        drag(main);check(commands.size()==1&&!panel->isVisible(),"dropping on MAIN never replaces an existing BUS output");
        graph.getDynamicObject()->setProperty("revision","28");
        rows[0].getDynamicObject()->setProperty("primaryOutId","18446744073709551615");
        graph.getDynamicObject()->setProperty("edges",juce::var(juce::Array<juce::var>{}));
        bank.acceptSnapshot(view);
        drag(bus);check(panel->isVisible(),"restored MAIN route permits new BUS choice");
        parallel->onClick();
        q=commands.back().getProperty("payload",{}).getProperty("changes",{})[0];
        check(commands.size()==2&&q.getProperty("op",{})==juce::var("CONNECT")&&
            q.getProperty("to",{})==juce::var("12"),"Parallel Send dispatches one exact send, not a primary reroute");
        window.removeFromDesktop();
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--audio-io"){
        {
            int presented=0,reads=0,mutations=0;
            MixerProbeWindow window;window.setSize(960,780);
            NativeMixerHostSurface host([&](juce::var q){
                if(q.getProperty("action",{})==juce::var("nativeAudioIoInventory"))++reads;
                else ++mutations;
            });
            window.addAndMakeVisible(host);host.setBounds(window.getLocalBounds());
            window.addToDesktop(juce::ComponentPeer::windowIsTemporary);
            window.setVisible(true);host.showNative(true);
            host.onAudioIoPresented=[&]{++presented;};
            juce::Button* mixerTab=nullptr;
            NativeAudioIoPanel* visibleSetup=nullptr;
            for(auto* child:host.getChildren()){
                if(auto* b=dynamic_cast<juce::Button*>(child);b&&b->getButtonText().equalsIgnoreCase("Mixer"))mixerTab=b;
                if(auto* a=dynamic_cast<NativeAudioIoPanel*>(child))visibleSetup=a;
            }
            check(mixerTab&&mixerTab->getToggleState()&&visibleSetup&&!visibleSetup->isVisible(),"native starts on Mixer without showing fault assistance");
            host.presentAudioIoRecovery();host.presentAudioIoRecovery();
            check(presented==1&&reads==1&&mutations==0&&mixerTab->getToggleState()&&visibleSetup->isVisible(),
                  "the non-modal recovery overlay uses one receipt and one inventory read, not a tab switch or a device mutation");
            auto* popup=visibleSetup->findParentComponentOfClass<juce::DocumentWindow>();
            check(popup&&popup->getContentComponent()==visibleSetup&&popup->isShowing(),
                  "Audio I/O is a modeless desktop popup, not a mixer overlay");
            popup->closeButtonPressed();
            check(!visibleSetup->isVisible()&&mixerTab->getToggleState(),"dismissing recovery leaves Mixer selected");
        }
        HardwareArtwork artwork;NativeMixerBank bank;
        NativeAudioIoPanel panel;panel.setArtwork(&artwork);panel.bindInputs(bank);
        panel.setSize(744,740);panel.setVisible(true);
        const auto inventory=juce::JSON::parse(R"JSON({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"open":true,"deviceGeneration":4,"readbackRouteEpoch":8,"backend":"ASIO","captureDevice":"A","playbackDevice":"A","rate":48000,"buffer":128,"inputNames":["Mic"],"outputNames":["Left","Right"],"enabledInputs":[0],"enabledOutputs":[0,1]},"types":[{"name":"ASIO","separate":false,"inputs":["A"],"outputs":["A"]}]})JSON");
        auto initial=inventory.clone();
        initial.getDynamicObject()->setProperty("firstSetup",true);
        initial.getDynamicObject()->setProperty("starterInputsAllowed",true);
        initial.getProperty("active",{}).getDynamicObject()->setProperty("inputNames",juce::Array<juce::var>{"Mic"});
        check(firstSetupAsioCandidate(initial).isEmpty(),
            "a uniquely listed duplex ASIO device is not physical evidence");
        initial.getDynamicObject()->setProperty("verifiedFirstRunAsio","Not offered");
        check(firstSetupAsioCandidate(initial).isEmpty(),"proof outside current ASIO inventory is not offered");
        initial.getDynamicObject()->setProperty("verifiedFirstRunAsio","A");
        auto saved=initial.clone();
        saved.getDynamicObject()->setProperty("firstSetup",false);
        auto staleSuggestion=initial.clone();
        staleSuggestion.getDynamicObject()->setProperty("driverReadbackStale",true);
        check(firstSetupAsioCandidate(initial)=="A"&&firstSetupAsioCandidate(saved).isEmpty()&&
            firstSetupAsioCandidate(staleSuggestion).isEmpty(),
            "only fresh first use with physical proof preselects a duplex ASIO device");
        const auto outputRecoveryInventory=juce::JSON::parse(R"({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"backend":"Windows Audio","deviceGeneration":0},"types":[{"name":"Windows Audio","separate":true,"inputs":[],"outputs":["Virtual Cable","Speakers"]}],"recoveryOutputSuggestion":{"name":"Speakers","endpointId":"realtek-id"}})");
        const auto options=assistantStartupChoices(outputRecoveryInventory);
        const auto suggestedOutput=assistantRecommendedDevice(outputRecoveryInventory,options);
        check(suggestedOutput&&suggestedOutput->endpoints.playback=="Speakers"&&
              suggestedOutput->endpointId=="realtek-id"&&suggestedOutput->endpoints.capture.isEmpty(),
              "Assistant highlights verified physical playback, not the first inventory row");
        auto noProof=outputRecoveryInventory.clone();noProof.getDynamicObject()->removeProperty("recoveryOutputSuggestion");
        check(!assistantRecommendedDevice(noProof,assistantStartupChoices(noProof)),
              "Assistant does not highlight an arbitrary device without control-plane proof");
        auto duplicate=outputRecoveryInventory.clone();
        duplicate.getProperty("types",{})[0].getDynamicObject()->setProperty("outputs",
            juce::Array<juce::var>{"Virtual Cable","Speakers","Speakers"});
        check(!assistantRecommendedDevice(duplicate,assistantStartupChoices(duplicate)),
              "Assistant never highlights a duplicate friendly-name endpoint");
        const auto config=[&](const juce::var& fixture,bool seed){
            return nativeDeviceRequest(fixture,"ASIO","A","A",48000,128,"native-io-fixture",seed).getProperty("config",{});
        };
        check(config(initial,true).getProperty("seedStarterInputs",{})==juce::var(true)&&
            config(initial,true).getProperty("enabledInputs",{}).size()==1,
            "first Setup with one physical input requests only one starter pin");
        initial.getProperty("active",{}).getDynamicObject()->setProperty("inputNames",juce::Array<juce::var>{"Mic","Line","Loopback"});
        check(config(initial,true).getProperty("enabledInputs",{}).size()==3&&
            config(initial,false).getProperty("seedStarterInputs",{}).isVoid()&&
            config(inventory,true).getProperty("seedStarterInputs",{}).isVoid(),
            "all inspected hardware pins are enabled without reseeding an existing mixer or opt-out");
        auto latency=juce::JSON::parse(R"({"driverReadbackStale":false,"open":true,"authorized":true,"rate":48000,"buffer":128,"latencyClockScope":"SINGLE_CLOCK_DRIVER_HINTS","driverInputLatencyFrames":96,"driverOutputLatencyFrames":48,"hostFxLatencyFrames":0,"hostFxLatestLatencyFrames":48})");
        check(nativeDeviceLatencyLabel(latency,true)==juce::String::fromUTF8(
            "MAIN round-trip (estimated) 3.00 ms–4.00 ms · Device 3.00 ms · FX/PDC 0.00 ms–1.00 ms"),
            "Audio I/O estimates actual readback without adding callback buffer twice");
        latency.getDynamicObject()->setProperty("latencyClockScope","INDEPENDENT_CLOCKS_NO_DIRECT_ROUNDTRIP_ESTIMATE");
        check(nativeDeviceLatencyLabel(latency,true)==juce::String::fromUTF8(
            "MAIN round-trip (estimated) — · Device — · FX/PDC 0.00 ms"),
            "Independent clocks do not imply measurable round trip");
        latency.getDynamicObject()->setProperty("driverReadbackStale",true);
        check(nativeDeviceLatencyLabel(latency,true).contains("Apply device first"),"stale driver hints not shown as active");
        // Recovery may change the catalog/generation while the operator selects
        // a different endpoint. Keep the choice, but no old device capabilities.
        auto choices=inventory.clone();
        auto* asIo=choices.getProperty("types",{}).getArray()->getFirst().getDynamicObject();
        asIo->setProperty("inputs",juce::var(juce::Array<juce::var>{"A","B"}));
        asIo->setProperty("outputs",juce::var(juce::Array<juce::var>{"A","B"}));
        panel.acceptInventory(inventory);
        check(panel.verifiedDeviceLabel()=="Last verified: ASIO / A","Audio I/O shows only accepted driver readback");
        const auto combo=[&](juce::StringRef id)->juce::ComboBox*{
            for(auto* child:panel.getChildren())
                if(auto* viewport=dynamic_cast<juce::Viewport*>(child))
                    for(auto* field:viewport->getViewedComponent()->getChildren())
                        if(field->getComponentID()==id)return dynamic_cast<juce::ComboBox*>(field);
            return nullptr;
        };
        panel.acceptInventory(choices);
        auto* output=combo("audio.io.playback");
        auto* input=combo("audio.io.capture");
        check(output&&input&&output->getNumItems()==2,"Audio I/O has two actual offered ASIO endpoints");
        output->setSelectedItemIndex(1,juce::sendNotificationSync);
        check(input->getText()=="B","choosing an ASIO output stages its matching capture endpoint");
        int recoveredApplyCalls=0;
        panel.onApply=[&](auto){++recoveredApplyCalls;};
        auto newCatalog=choices.clone();
        newCatalog.getProperty("active",{}).getDynamicObject()->setProperty("deviceGeneration",5);
        newCatalog.getProperty("active",{}).getDynamicObject()->setProperty("readbackRouteEpoch",10);
        panel.rejectInventory("Device operation finishing.");
        panel.acceptInventory(newCatalog);
        check(input->getText()=="B"&&output->getText()=="B"&&combo("audio.io.rate")->getText()=="Auto"&&
            combo("audio.io.buffer")->getText()=="Auto"&&recoveredApplyCalls==0&&
            panel.verifiedDeviceLabel()=="Last verified: ASIO / A",
            "recovery keeps a still-offered endpoint as unsubmitted intent with no inherited settings");
        panel.acceptInventory(inventory);
        check(input->getText()=="A"&&output->getText()=="A"&&recoveredApplyCalls==0,
            "disappearing draft endpoint returns to verified choices without opening any device");
        panel.onApply={};
        auto* rate=combo("audio.io.rate");
        auto* buffer=combo("audio.io.buffer");
        check(rate&&buffer&&rate->getText()==juce::String::fromUTF8("48000 Hz · current")&&
            buffer->getText()==juce::String::fromUTF8("128 samples · 2.67 ms · current"),
            "Audio Device presents the installed format with WebView units");
        juce::Button* applyButton=nullptr;juce::Button* closeButton=nullptr;
        for(auto* child:panel.getChildren())if(auto* b=dynamic_cast<juce::Button*>(child)){
            if(b->getComponentID()=="audio.io.apply")applyButton=b;
            if(dynamic_cast<armix::ui::FloatingCloseButton*>(b)!=nullptr)closeButton=b;
        }
        check(applyButton&&closeButton,"Audio I/O actions present");
        panel.acceptInventory(choices);
        output->setSelectedItemIndex(1,juce::sendNotificationSync);
        auto healthyRestart=juce::JSON::parse(R"({"schemaVersion":6,"driverReadbackStale":false,"audioDeviceGeneration":5,"device":{"epoch":"10"}})");
        panel.observeDeviceSnapshot(healthyRestart);
        check(!applyButton->isEnabled()&&output->getText()=="B"&&input->getText()=="B",
              "healthy device restart invalidates only stale Apply authority while retaining endpoint draft");
        panel.acceptInventory(newCatalog);
        check(applyButton->isEnabled()&&output->getText()=="B"&&input->getText()=="B",
              "fresh current generation/route epoch restores Apply without replacing user selection");
        panel.acceptInventory(inventory);
        {
            NativeAudioIoPanel repairPanel;
            repairPanel.setSize(744,740);repairPanel.setVisible(true);
            const auto incomplete=juce::JSON::parse(R"JSON({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"open":true,"deviceGeneration":43,"backend":"Windows Audio","captureDevice":"","playbackDevice":"Test speakers","rate":48000,"buffer":128,"audioPathCode":"OUTPUT_PINS_MISSING","inputNames":[],"outputNames":["Left","Right"],"enabledInputs":[],"enabledOutputs":[0]},"types":[{"name":"Windows Audio","separate":true,"inputs":[],"outputs":["Test speakers"]}]})JSON");
            repairPanel.acceptInventory(incomplete);
            juce::Button* repairButton=nullptr;
            for(auto* child:repairPanel.getChildren())
                if(child->getComponentID()=="audio.io.apply")repairButton=dynamic_cast<juce::Button*>(child);
            juce::var repairSent;repairPanel.onApply=[&](auto v){repairSent=std::move(v);};
            check(repairButton&&repairButton->isEnabled(),"Apply available for inspected stereo device with missing active pin");
            repairButton->onClick();
            check(repairPanel.busy()&&repairSent.getProperty("config",{}).getProperty("useStereoPlayback",{})==juce::var(true)&&
                repairSent.getProperty("config",{}).getProperty("playbackDevice",{})==juce::var("Test speakers"),
                "actual Apply click reaches canonical same-endpoint stereo recovery");
            auto rejection=juce::JSON::parse(R"({"ok":false,"state":"RECOVERY_REQUIRED","error":"Driver did not open"})");
            rejection.getDynamicObject()->setProperty("requestId",repairSent.getProperty("requestId",{}));
            check(repairPanel.acceptAck(rejection)&&!repairPanel.busy()&&repairPanel.isVisible(),
                "failed driver readback unlocks device setup without hiding or claiming accepted");
        }
        panel.acceptInventory(initial);
        check(applyButton->getButtonText()=="Use this interface"&&input->getText()=="A"&&output->getText()=="A",
              "verified first use offers one named-interface action with both endpoints selected");
        panel.acceptInventory(inventory);
        check(applyButton->getButtonText()=="Apply device","saved profiles retain normal device controls");
        {
            NativeAudioIoPanel quickSetup;
            quickSetup.setSize(531,530);quickSetup.setVisible(true);
            juce::var sentSetup;
            quickSetup.onApply=[&](juce::var request){sentSetup=std::move(request);};
            quickSetup.acceptInventory(initial);
            const auto choices=firstSetupDeviceChoices(initial);
            check(choices.size()==1&&choices.front()==NativeDeviceEndpoints{"ASIO","A","A"}&&
                firstSetupDeviceChoices(staleSuggestion).empty()&&firstSetupDeviceChoices(saved).empty(),
                "first setup lists actual endpoints only while evidence is fresh");
            check(!quickSetup.applyFirstSetupDevice(choices.front(),juce::var(3))&&sentSetup.isVoid(),
                "a stale first-setup menu cannot send Apply");
            check(quickSetup.applyFirstSetupDevice(choices.front(),juce::var(4))&&
                sentSetup.getProperty("config",{}).getProperty("captureDevice",{}).toString()=="A"&&
                sentSetup.getProperty("config",{}).getProperty("playbackDevice",{}).toString()=="A",
                "choosing a device dispatches one canonical Apply with no second click");
            check(!quickSetup.applyFirstSetupDevice(choices.front(),juce::var(4)),
                "the same menu cannot queue another device Apply while pending");
        }
        panel.rejectInventory("Device operation finishing.");
        check(rate->isEnabled()&&buffer->isEnabled()&&!applyButton->isEnabled(),
              "Transient device read keeps choices editable but cannot authorize Apply");
        buffer->setSelectedId(1,juce::dontSendNotification);
        panel.acceptInventory(inventory);
        check(buffer->getSelectedId()==1&&applyButton->isEnabled(),
              "Same catalog refresh re-enables Apply without replacing the selected format");
        buffer->setSelectedItemIndex(1,juce::dontSendNotification);
        check(closeButton->getBounds()==juce::Rectangle<int>{701,14,24,24},"Beta.2 narrow header close geometry");
        auto* perfTab=static_cast<juce::Button*>(nullptr);
        juce::Button* perfOpen=nullptr;juce::Button* report=nullptr;
        for(auto* child:panel.getChildren()){
            if(auto* b=dynamic_cast<juce::Button*>(child);b&&b->getButtonText()=="Performance")perfTab=b;
            if(auto* vp=dynamic_cast<juce::Viewport*>(child))for(auto* d:vp->getViewedComponent()->getChildren())
                if(auto* b=dynamic_cast<juce::Button*>(d)){
                    if(b->getComponentID()=="audio.io.performance.open")perfOpen=b;
                    if(b->getButtonText()=="Copy Audio Report"&&b->isVisible())report=b;
                }
        }
        check(perfTab&&perfOpen&&report,"real Audio I/O actions present");
        int performanceCalls=0,reportCalls=0;
        panel.onPerformance=[&]{++performanceCalls;};panel.onReport=[&]{++reportCalls;};
        report->onClick();check(reportCalls==1,"report follows existing control port");
        perfTab->onClick();check(perfOpen->isVisible()&&!applyButton->isVisible(),"Performance is a real separate page");
        perfOpen->onClick();check(performanceCalls==1,"Performance opens via existing native dispatcher");
        for(auto* child:panel.getChildren())
            if(auto* b=dynamic_cast<juce::Button*>(child);b&&b->getButtonText()=="Audio Device")b->onClick();
        check(applyButton->isVisible(),"return to Audio Device");
        const auto save=[&](const char* name){
            const auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2]));
            auto f=dir.getChildFile(name);check(!f.exists()||f.deleteFile(),"replace Audio I/O raster");
            auto img=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
            juce::FileOutputStream stream(f);
            check(img.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(img,stream),"Audio I/O raster saved");
        };
        save("native-audio-io-744.png");
        panel.setSize(1050,740);
        save("native-audio-io-1050.png");
        check(closeButton->getBounds()==juce::Rectangle<int>{1007,14,24,24},"Beta.2 wide header close geometry");
        panel.setSize(531,530);
        std::vector<std::pair<int,int>> compactTabs;
        for(auto* child:panel.getChildren())if(auto* b=dynamic_cast<juce::Button*>(child);b&&b->getY()==52)
            compactTabs.emplace_back(b->getX(),b->getRight());
        std::sort(compactTabs.begin(),compactTabs.end());
        check(compactTabs.size()==7,"compact rail reserves room for all Audio I/O tabs");
        for(size_t i=1;i<compactTabs.size();++i)
            check(compactTabs[i].first>=compactTabs[i-1].second,"compact tab rail does not overlap");
        panel.setSize(744,740);
        juce::var sent;panel.onApply=[&](auto v){sent=std::move(v);};
        applyButton->onClick();
        const auto deviceConfig=sent.getProperty("config",{});
        check(panel.busy()&&sent.getProperty("expectedDeviceGeneration",{})==juce::var(4)&&
            double(deviceConfig.getProperty("sampleRate",{}))==48000.&&
            int(deviceConfig.getProperty("bufferSize",{}))==128,
            "Audio I/O submits canonical numeric values, independent of display labels");
        check(!applyButton->isEnabled()&&closeButton->isEnabled(),"Pending apply is single-flight but never traps operator");
        closeButton->onClick();check(!panel.isVisible()&&panel.busy(),"Closing panel does not cancel device request");
        auto ack=juce::JSON::parse(R"JSON({"requestId":"foreign","ok":false,"state":"REJECTED","error":"Invalid endpoint","active":{"driverReadbackStale":true,"open":true,"backend":"OTHER","playbackDevice":"Unverified"}})JSON");
        check(!panel.acceptAck(ack)&&panel.busy(),"Foreign device reply cannot update hidden panel");
        ack.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
        check(panel.acceptAck(ack)&&!panel.busy()&&panel.verifiedDeviceLabel()=="Last verified: ASIO / A","Rejected stale readback cannot replace verified device");
        panel.open();
        check(panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f).isValid(),"Native Audio I/O paints after reopening");
        panel.acceptInventory(inventory);sent=juce::var{};
        applyButton->onClick();
        const auto timedOutId=sent.getProperty("requestId",{}).toString();
        check(panel.busy()&&timedOutId.isNotEmpty()&&!panel.expireApplyReceipt("foreign"),
              "Only the exact pending device receipt may expire");
        check(panel.expireApplyReceipt(timedOutId)&&!panel.busy()&&!applyButton->isEnabled()&&
              panel.verifiedDeviceLabel()=="Last verified: ASIO / A",
              "Missing device receipt releases presentation but requires fresh inventory");
        ack.getDynamicObject()->setProperty("requestId",timedOutId);
        check(!panel.acceptAck(ack)&&!panel.busy(),"Late device receipt cannot rebind the panel");
        panel.acceptInventory(inventory);
        check(applyButton->isEnabled(),"Fresh inventory permits explicit retry after a missing receipt");
        int driverRefreshCalls=0;
        panel.onInventory=[&]{++driverRefreshCalls;};
        applyButton->onClick();
        auto stale=juce::JSON::parse(R"({"ok":false,"state":"REJECTED","refreshInventory":true})");
        stale.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
        check(panel.acceptAck(stale)&&!panel.busy()&&driverRefreshCalls==0&&!applyButton->isEnabled()&&
              panel.verifiedDeviceLabel()=="Last verified: ASIO / A",
              "Stale device request unlocks panel and defers driver refresh without invalidating verified readback");
        check(!panel.acceptAck(stale),"Duplicate stale ACK cannot schedule another inventory refresh");
        panel.onInventory={};
        panel.acceptInventory(inventory);
        check(applyButton->isEnabled(),"Only fresh inventory re-enables Apply after generation change");
        applyButton->onClick();
        auto recovery=juce::JSON::parse(R"({"ok":false,"state":"RECOVERY_REQUIRED","error":"FX_PREPARE_FAILED: Saved FLUX state rejected","active":{"open":true,"driverReadbackStale":false}})");
        recovery.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
        check(panel.acceptAck(recovery)&&!panel.busy(),"Failed session restore terminates device presentation request");
        panel.acceptInventory(inventory);
        check(driverRefreshCalls==0&&applyButton->isEnabled(),"Fresh inventory unlocks after session restore failure without reapplying");
        check(panel.isVisible(),"A failed Apply leaves Setup open");
        applyButton->onClick();
        auto deviceApplyAck=juce::JSON::parse(R"({"ok":true,"state":"ACCEPTED_LIVE"})");
        deviceApplyAck.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
        check(panel.acceptAck(deviceApplyAck)&&!panel.busy()&&!panel.isVisible(),
            "Only a matching successful device Apply closes Audio I/O");
        panel.open();
        auto pins=juce::JSON::parse(R"({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"open":true,"authorized":true,"deviceGeneration":4,"readbackRouteEpoch":8,"backend":"ASIO","captureDevice":"A","playbackDevice":"A","rate":48000,"buffer":128,"inputNames":["Mic 1","Mic 1"],"outputNames":["Out","Out","Out","Out"],"enabledInputs":[0],"enabledOutputs":[0,1]},"types":[{"name":"ASIO","separate":false,"inputs":["A"],"outputs":["A"]}]})");
        const auto find=[&](auto&& self,juce::Component& target,const juce::String& name)->juce::Button*{
            if(auto* b=dynamic_cast<juce::Button*>(&target);b&&(b->getButtonText()==name||b->getComponentID()==name))return b;
            for(auto* c:target.getChildren())if(auto* b=self(self,*c,name))return b;
            return nullptr;
        };
        auto* diagnostics=find(find,panel,"Diagnostics");check(diagnostics,"Diagnostics tab exists");
        diagnostics->onClick();
        auto* testMain=find(find,panel,"audio.io.diagnostics.main");
        auto* refreshHealth=find(find,panel,"audio.io.diagnostics.refresh");
        auto* mark=find(find,panel,"audio.io.diagnostics.mark");
        check(testMain&&refreshHealth&&mark&&!testMain->isEnabled()&&!applyButton->isVisible(),
            "Diagnostics does not inherit device Apply, and tone requires verified readiness");
        int refreshCalls=0,markCalls=0;
        panel.onInventory=[&]{++refreshCalls;};panel.onCrackle=[&]{++markCalls;};
        refreshHealth->onClick();mark->onClick();
        check(refreshCalls==1&&markCalls==1,"Diagnostics separates readback from explicit crackle marker");
        auto diagnostic=juce::JSON::parse(R"({"schemaVersion":6,"device":{"epoch":"91"},"nativeAudioMainToneAvailable":true,"nativeAudioMainToneActive":false})");
        panel.observeDeviceSnapshot(diagnostic);sent=juce::var{};
        check(testMain->isEnabled(),"verified device can show the actionable MAIN test");
        testMain->onClick();check(sent.isVoid(),"first test action only shows local confirmation");
        diagnostic.getProperty("device",{}).getDynamicObject()->setProperty("epoch","92");
        panel.observeDeviceSnapshot(diagnostic);
        testMain->onClick();check(sent.isVoid(),"device change cancels the previous tone confirmation");
        testMain->onClick();check(sent.getProperty("action",{})==juce::var("nativeAudioMainTone")&&
            sent.getProperty("deviceEpoch",{})==juce::var("92")&&sent.getProperty("start",{})==juce::var(true),
            "explicit confirmation is bound to the new device");
        diagnostic.getDynamicObject()->setProperty("nativeAudioMainToneActive",true);
        panel.observeDeviceSnapshot(diagnostic);
        testMain->onClick();check(sent.getProperty("start",{})==juce::var(false),"stopping the tone does not require another confirmation");
        diagnostic.getDynamicObject()->setProperty("nativeAudioMainToneActive",false);
        panel.observeDeviceSnapshot(diagnostic);save("native-audio-io-diagnostics-744.png");
        panel.acceptInventory(pins);auto* pinTab=find(find,panel,"Hardware Pins");check(pinTab,"Hardware Pins tab exists");
        pinTab->onClick();auto* out0=find(find,panel,"audio.pin.out.0"),*out2=find(find,panel,"audio.pin.out.2");
        check(out0&&out2&&!out2->getBounds().isEmpty()&&out0->getToggleState()&&!out2->getToggleState()&&!applyButton->isEnabled(),
              "duplicate labels preserve distinct physical indices and unchanged mask cannot apply");
        save("native-audio-io-pins-744.png");
        sent=juce::var{};
        out0->setToggleState(false,juce::dontSendNotification);out0->onClick();
        check(!applyButton->isEnabled()&&!sent.isObject(),"insufficient playback pins cannot apply and checkboxes never dispatch");
        out2->setToggleState(true,juce::dontSendNotification);out2->onClick();
        check(applyButton->isEnabled()&&!sent.isObject(),"valid changed mask awaits explicit Apply");
        panel.rejectInventory("Device operation finishing.");
        check(out2->isEnabled()&&out2->getToggleState()&&!applyButton->isEnabled(),
              "Transient read keeps pending edits on Hardware Pins without permitting a stale commit");
        panel.acceptInventory(pins.clone());
        check(out2->getToggleState()&&!out0->getToggleState()&&applyButton->isEnabled(),
              "Same catalog restores commit authority without replacing the staged pin mask");
        applyButton->onClick();
        const auto cfg=sent.getProperty("config",{});
        const auto id=sent.getProperty("requestId",{});
        check(panel.busy()&&closeButton->isEnabled()&&sent.getProperty("action",{})==juce::var("nativeAudioPinsApply")&&
            sent.getProperty("expectedDeviceGeneration",{})==juce::var(4)&&
            cfg.getProperty("enabledInputs",{})==juce::JSON::parse("[0]")&&
            cfg.getProperty("enabledOutputs",{})==juce::JSON::parse("[1,2]")&&
            !cfg.hasProperty("assignSelectedPlaybackPinsToMain"),"pin Apply sends explicit masks and cannot auto-patch MAIN");
        auto pinAck=juce::JSON::parse(R"({"requestId":"foreign","ok":true,"state":"ACCEPTED_MUTED","active":{"driverReadbackStale":false,"open":true,"authorized":true,"deviceGeneration":5,"readbackRouteEpoch":10,"backend":"ASIO","captureDevice":"A","playbackDevice":"A","rate":48000,"buffer":128,"enabledInputs":[0],"enabledOutputs":[2,1]}})");
        check(!panel.acceptAck(pinAck)&&panel.busy(),"foreign pin ACK cannot settle transaction");
        pinAck.getDynamicObject()->setProperty("requestId",id);
        check(panel.acceptAck(pinAck)&&panel.busy(),"exact ACK awaits independent canonical snapshot");
        auto pinSnapshot=juce::JSON::parse(R"({"schemaVersion":6,"driverReadbackStale":false,"audioDeviceGeneration":4,"device":{"epoch":"8","backend":"ASIO","captureDevice":"A","playbackDevice":"A","sampleRate":48000,"bufferFrames":128,"enabledInputs":[0],"enabledOutputs":[1,2]}})");
        panel.observeDeviceSnapshot(pinSnapshot);check(panel.busy(),"old epoch cannot verify installed pins");
        auto* device=pinSnapshot.getProperty("device",{}).getDynamicObject();device->setProperty("epoch","10");
        pinSnapshot.getDynamicObject()->setProperty("audioDeviceGeneration",5);
        device->setProperty("enabledOutputs",juce::JSON::parse("[0,1]"));
        panel.observeDeviceSnapshot(pinSnapshot);check(panel.busy(),"different installed mask cannot verify");
        device->setProperty("enabledOutputs",juce::JSON::parse("[1,2]"));
        panel.observeDeviceSnapshot(pinSnapshot);
        check(!panel.busy()&&!applyButton->isEnabled()&&out2->getToggleState()&&out2->isEnabled(),
            "matching distinct START generation and START+STOP route epoch verify exact pins");
        panel.open();
        panel.acceptInventory(pins.clone());
        out0=find(find,panel,"audio.pin.out.0");out2=find(find,panel,"audio.pin.out.2");
        check(out0&&out2&&out0->getToggleState()&&!out2->getToggleState(),
              "fresh pin catalog reacquires current controls for second Apply");
        out0->setToggleState(false,juce::dontSendNotification);out0->onClick();
        out2->setToggleState(true,juce::dontSendNotification);out2->onClick();
        applyButton->onClick();
        pinAck.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
        check(panel.acceptAck(pinAck)&&panel.busy(),"second exact ACK awaits independent readback");
        pinSnapshot.getDynamicObject()->setProperty("audioDeviceGeneration",6);
        device->setProperty("epoch","12");
        panel.observeDeviceSnapshot(pinSnapshot);
        check(!panel.busy()&&panel.isVisible()&&!applyButton->isEnabled(),
              "newer device generation cannot falsely settle an older pin ACK even when masks match");
        pins.getProperty("active",{}).getDynamicObject()->setProperty("enabledInputs",juce::JSON::parse("[0,0]"));
        check(!AudioPinDraft::read(pins),"duplicate enabled pins do not authorize a new draft");
        auto state=snapshot.clone();
        state.getDynamicObject()->setProperty("mixerSession",juce::JSON::parse(
            R"({"authority":"CHANNEL_ID","deviceEpoch":"91","routeRevision":"25","rosterRevision":"9"})"));
        state.getDynamicObject()->setProperty("device",juce::JSON::parse(
            R"({"epoch":"91","backend":"ASIO","inputEndpoints":[{"port":0,"label":"Mic","active":true},{"port":1,"label":"Line","active":true}],"enabledInputs":[0,1]})"));
        auto rows=state.getProperty("graph",{}).getProperty("channels",{});
        rows[0].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"Mic","sourceFormat":"MONO","portId":"in:0"})"));
        const auto srcBefore=juce::JSON::toString(rows[1].getProperty("source",{}),true);
        bank.setVisible(true);bank.setSize(744,620);
        juce::var inputRequest;
        bank.onIntent=[&](auto q){inputRequest=std::move(q);};
        bank.acceptSnapshot(state);
        {
            check(bank.routingReady()&&bank.routingProjection().epoch==91&&
                  bank.routingProjection().find(9007199254740993ULL),
                  "quick input fixture has the same admitted route and dispatcher as the live mixer");
            NativeAudioIoPanel quickPin;quickPin.bindInputs(bank);
            quickPin.setSize(744,740);quickPin.setVisible(true);
            const auto reopened=juce::JSON::parse(R"({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"open":true,"authorized":true,"deviceGeneration":47,"readbackRouteEpoch":91,"backend":"ASIO","captureDevice":"A","playbackDevice":"A","rate":48000,"buffer":128,"inputNames":["Mic","Line"],"outputNames":["Left","Right"],"enabledInputs":[0],"enabledOutputs":[0,1]},"types":[{"name":"ASIO","separate":false,"inputs":["A"],"outputs":["A"]}]})");
            quickPin.acceptInventory(reopened);
            juce::var q;quickPin.onApply=[&](auto v){q=std::move(v);};
            auto stale=reopened.clone();
            stale.getProperty("active",{}).getDynamicObject()->setProperty("readbackRouteEpoch",90);
            quickPin.acceptInventory(stale);
            quickPin.activateInput(9007199254740993ULL,1,"Line");
            check(q.isVoid()&&!quickPin.busy(),"stale route epoch cannot address physical input pins");
            quickPin.acceptInventory(reopened);
            quickPin.activateInput(9007199254740993ULL,1,"Line");
            check(q.getProperty("expectedDeviceGeneration",{})==juce::var(47)&&
                  q.getProperty("config",{}).getProperty("enabledInputs",{})==juce::JSON::parse("[0,1]"),
                  "quick input dispatches correct driver generation despite different graph route epoch");
            check(quickPin.expireApplyReceipt(q.getProperty("requestId",{}).toString()),"quick pin test releases pending receipt");
        }
        check(inputRequest.isVoid(),"quick input only opens selected hardware pin before verified routing");
        NativeAudioInputMatrix inputMatrix(bank);inputMatrix.setVisible(true);inputMatrix.setSize(702,586);inputMatrix.refresh();
        const auto saveMatrix=[&]{
            auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2]));
            auto f=dir.getChildFile("native-audio-io-input-matrix.png");check(!f.exists()||f.deleteFile(),"replace Inputs raster");
            auto img=inputMatrix.createComponentSnapshot(inputMatrix.getLocalBounds(),true,1.f);
            juce::FileOutputStream stream(f);
            check(img.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(img,stream),"Inputs raster saved");
        };
        saveMatrix();
        auto* outputs=find(find,panel,"Outputs");check(outputs&&outputs->isVisible(),"verified Audio I/O exposes Outputs beside Inputs");
        outputs->onClick();
        check(inputRequest.isVoid()&&!applyButton->isVisible(),"entering Outputs without endpoint readback neither arms nor routes audio");
        auto* d=state.getProperty("device",{}).getDynamicObject();
        d->setProperty("enabledOutputs",juce::JSON::parse("[0,1,2,3]"));
        d->setProperty("outputEndpoints",juce::JSON::parse(
            R"([{"port":0,"label":"Playback 1","active":true},{"port":1,"label":"Playback 2","active":true},{"port":2,"label":"Playback 3","active":true},{"port":3,"label":"Playback 4","active":true}])"));
        d->setProperty("outputArmed",false);
        state.getDynamicObject()->setProperty("physicalMainOutputs",juce::JSON::parse("[0,1]"));
        state.getDynamicObject()->setProperty("physicalMonitorOutputs",juce::JSON::parse("[]"));
        state.getDynamicObject()->setProperty("externalOutputs",juce::JSON::parse("[]"));
        bank.acceptSnapshot(state);panel.observeDeviceSnapshot(state);
        save("native-audio-io-outputs-744.png");
        check(inputRequest.isVoid(),"painting assigned MAIN while disarmed does not arm or send a patch");
        NativeSecondaryOutputPanel secondary;
        auto stream=juce::JSON::parse(R"({"device":{"epoch":"91"},"workspaceGeneration":"4","nativeSecondaryAvailable":true})");
        secondary.observe(stream);
        std::vector<juce::var> streamRequests;secondary.dispatch=[&](auto q){streamRequests.push_back(std::move(q));};
        auto* enable=find(find,secondary,"audio.io.secondary.enable");
        juce::ComboBox* endpoint=nullptr;
        for(auto* c:secondary.getChildren())if(c->getComponentID()=="audio.io.secondary.endpoint")endpoint=dynamic_cast<juce::ComboBox*>(c);
        check(endpoint&&enable&&!enable->isEnabled(),"secondary output requires canonical inventory and explicit selection");
        secondary.read();
        check(streamRequests.size()==1&&streamRequests[0].getProperty("action",{})==juce::var("secondaryOutputInventory"),"output inventory is read-only");
        auto reply=juce::JSON::parse(R"({"requestId":"old","outputs":["Cable Input","Cable Input","Studio Headphones"],"sharedDlmsOutputs":["Cable Input"]})");
        secondary.inventory(reply);check(endpoint->getNumItems()==0,"unmatched endpoint inventory ignored");
        reply.getDynamicObject()->setProperty("requestId",streamRequests[0].getProperty("requestId",{}));
        secondary.inventory(reply);check(endpoint->getNumItems()==2&&!enable->isEnabled(),"deduplicated verified endpoints never auto-activate");
        endpoint->setSelectedId(1,juce::dontSendNotification);endpoint->onChange();
        check(enable->isEnabled()&&streamRequests.size()==1&&endpoint->getText()=="Cable Input  |  VIA DLMS",
              "the accepted DLMS choice is labelled without touching MAIN or MON");
        enable->onClick();
        const auto q=streamRequests.back();
        check(streamRequests.size()==2&&q.getProperty("expectedScope",{})==juce::var("91/4")&&
            q.getProperty("inventoryId",{})==streamRequests[0].getProperty("requestId",{})&&q.getProperty("value",{})==juce::var("Cable Input")&&
            q.getProperty("allowExtSum",{})==juce::var(true)&&!enable->isEnabled(),
              "MON explicitly requests the protected endpoint using the native inventory token");
        auto streamAck=juce::JSON::parse(R"({"requestId":"old","action":"secondaryOutputEnable","ok":true})");
        streamAck.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));
        secondary.ack(streamAck);
        auto* disconnect=find(find,secondary,"Disconnect");
        check(disconnect&&!disconnect->isEnabled(),"an ACK is insufficient to paint an active endpoint");
        auto* accepted=stream.getDynamicObject();accepted->setProperty("secondaryMainReady",true);
        accepted->setProperty("physicalBusSecondaryArmed",true);accepted->setProperty("secondaryOutputName","Cable Input");
        secondary.observe(stream);
        check(disconnect->isEnabled()&&!enable->isEnabled(),"only accepted engine snapshot settles MON selection");
        disconnect->onClick();
        check(streamRequests.size()==3&&streamRequests.back().getProperty("action",{})==juce::var("secondaryOutputStop"),"explicit Disconnect uses the canonical secondary action");
        NativeSecondaryOutputPanel prepared;
        prepared.dispatch=[&](auto q){streamRequests.push_back(std::move(q));};
        accepted->setProperty("physicalBusSecondaryArmed",false);
        prepared.observe(stream);
        auto* rearm=find(find,prepared,"audio.io.secondary.enable");
        check(rearm&&rearm->isEnabled()&&streamRequests.size()==3,"prepared saved output is muted until explicit rearm");
        rearm->onClick();
        check(streamRequests.back().getProperty("action",{})==juce::var("secondaryOutputArm")&&
            streamRequests.back().getProperty("value",{})==juce::var(true)&&
            streamRequests.back().getProperty("expectedEndpoint",{})==juce::var("Cable Input"),
            "rearm sends only exact installed endpoint, never a silent reassignment");



        constexpr std::uint64_t ch=9007199254740993ull;
        auto sparse=state.clone();
        auto* sparseDevice=sparse.getProperty("device",{}).getDynamicObject();
        sparseDevice->setProperty("enabledInputs",juce::JSON::parse("[0,6,15]"));
        sparseDevice->setProperty("inputEndpoints",juce::JSON::parse(R"([{"port":0,"label":"Mic","active":true},{"port":6,"label":"Line A","active":true},{"port":15,"label":"Line B","active":true}])"));
        const auto& view=bank.routingProjection();
        const auto custom=customStereoInputChoice(view,sparse,ch,15,6);
        check(custom&&custom->left==15&&custom->right==6&&!customStereoInputChoice(view,sparse,ch,6,6)&&
            !customStereoInputChoice(view,sparse,ch,0,1),"custom stereo honors exact ordered enabled pins, rejects same or missing pins");
        PhysicalPatchIntent customIntent;
        auto forged=*custom;forged.label="Changed physical name";
        check(customIntent.begin(view,sparse,ch,false,forged,1.).isVoid(),"custom stereo cannot bypass verified pin metadata");
        auto stereo=customIntent.begin(view,sparse,ch,false,*custom,2.);
        check(stereo.getProperty("action",{})==juce::var("routingNativeSourcePatch")&&
            stereo.getProperty("mode",{})==juce::var("STEREO")&&stereo.getProperty("left",{})==juce::var(15)&&
            stereo.getProperty("right",{})==juce::var(6)&&
            !customIntent.begin(view,sparse,ch,false,*custom,3.).isObject(),"custom pair uses the same single physical patch owner");

        check(!bank.commitMatrixInput(ch,0,90,4,25,9)&&!bank.commitMatrixInput(ch,12,91,4,25,9)&&inputRequest.isVoid(),
            "stale replay and non-enabled physical pin rejected");
        check(bank.commitMatrixInput(ch,0,91,4,25,9)&&bank.inputMatrixPending(ch)&&!bank.inputMatrixPending(12),
            "Inputs click uses the one canonical patch owner and flags only this row");
        check(inputRequest.getProperty("channelId",{})==juce::var("9007199254740993")&&
              inputRequest.getProperty("action",{})==juce::var("routingNativeSourcePatch")&&
              inputRequest.getProperty("mode",{})==juce::var("NONE"),
              "clicking installed mono source performs explicit Unassign on exact long ChannelId");
        check(rows[0].getProperty("source",{}).getProperty("portId",{})==juce::var("in:0")&&
              juce::JSON::toString(rows[1].getProperty("source",{}),true)==srcBefore,"matrix never rewrites either accepted route optimistically");
        check(!bank.commitMatrixInput(ch,1,91,4,25,9),"same canonical lease blocks a duplicate in-flight edit");
        auto receipt=std::make_unique<juce::DynamicObject>();
        receipt->setProperty("requestId",inputRequest.getProperty("requestId",{}));
        receipt->setProperty("channelId","9007199254740993");receipt->setProperty("ok",true);
        check(bank.acceptAck(juce::var(receipt.release()))&&bank.inputMatrixPending(ch),"input ACK does not settle before source snapshot");
        rows[0].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"None","sourceFormat":"NONE"})"));
        bank.acceptSnapshot(state);
        check(!bank.inputMatrixPending(ch)&&juce::JSON::toString(rows[1].getProperty("source",{}),true)==srcBefore,
              "matching snapshot settles this input without mutating another input");
        check(bank.commitMatrixInput(ch,1,91,4,25,9)&&inputRequest.getProperty("mode",{})==juce::var("MONO")&&
            inputRequest.getProperty("left",{})==juce::var(1),"enabled Line pin dispatches Mono by accepted physical index");



        // Hardware patch: a single column represents one physical pin,
        // not the processing width or an inferred adjacent stereo pair.
        receipt=std::make_unique<juce::DynamicObject>();
        receipt->setProperty("requestId",inputRequest.getProperty("requestId",{}));
        receipt->setProperty("channelId","9007199254740993");receipt->setProperty("ok",true);
        check(bank.acceptAck(juce::var(receipt.release())),"settle first physical input request");
        rows[0].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"Line","sourceFormat":"MONO","portId":"in:1"})"));
        rows[1].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"None","sourceFormat":"NONE"})"));
        d->setProperty("enabledInputs",juce::JSON::parse("[0,1,2]"));
        d->setProperty("inputEndpoints",juce::JSON::parse(R"([{"port":0,"label":"Mic","active":true},{"port":1,"label":"Line","active":true},{"port":2,"label":"Line 2","active":true}])"));
        bank.acceptSnapshot(state);
        check(!bank.inputMatrixPending(ch)&&bank.routingProjection().find(12)->stereo,
              "second strip is stereo processing, first strip already uses Line");
        check(bank.commitMatrixInput(12,1,91,4,25,9,true)&&
            inputRequest.getProperty("channelId",{})==juce::var("12")&&
            inputRequest.getProperty("mode",{})==juce::var("MONO")&&
            inputRequest.getProperty("left",{})==juce::var(1)&&
            inputRequest.getProperty("right",{})==juce::var(-1)&&!bank.inputMatrixPending(ch),
            "Hardware Patch CH2 assigns same physical pin as CH1 directly, despite ambiguous adjacent stereo pairs");
        receipt=std::make_unique<juce::DynamicObject>();
        receipt->setProperty("requestId",inputRequest.getProperty("requestId",{}));
        receipt->setProperty("channelId","12");receipt->setProperty("ok",true);
        check(bank.acceptAck(juce::var(receipt.release())),"settle second direct input request");
        rows[1].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"Line","sourceFormat":"MONO","portId":"in:1"})"));
        bank.acceptSnapshot(state);
        const auto grid=pinRows(bank.routingProjection(),state,false,{0,1,2},true);
        check(grid[0].cells[1].face=="M"&&grid[1].cells[1].face=="M",
              "accepted hardware pin is shown on both distinct strips");
        check(bank.commitMatrixInput(12,1,91,4,25,9,true)&&
              inputRequest.getProperty("mode",{})==juce::var("NONE")&&
              rows[0].getProperty("source",{}).getProperty("portId",{})==juce::var("in:1"),
              "clicking assigned pin removes only that strip, not the shared physical source");
        receipt=std::make_unique<juce::DynamicObject>();
        receipt->setProperty("requestId",inputRequest.getProperty("requestId",{}));
        receipt->setProperty("channelId","12");receipt->setProperty("ok",true);
        check(bank.acceptAck(juce::var(receipt.release())),"settle CH2 unassign");
        rows[1].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"None","sourceFormat":"NONE"})"));
        bank.acceptSnapshot(state);
        check(!bank.inputMatrixPending(12),"NONE readback settles direct unassignment");
        rows[1].getDynamicObject()->setProperty("source",juce::JSON::parse(R"({"label":"Music Player","sourceFormat":"PLAYER","playerDeckId":"1"})"));
        bank.acceptSnapshot(state);
        {
            // Exercise the actual Hardware Patch click entry with a real
            // visible JUCE peer; a former PLAYER source must not open a menu.
            MixerProbeWindow window;window.setSize(744,620);
            juce::TextButton anchor{"Line 2"};
            window.addAndMakeVisible(bank);bank.setBounds(window.getLocalBounds());
            window.addAndMakeVisible(anchor);anchor.setBounds(0,0,84,32);
            window.addToDesktop(juce::ComponentPeer::windowIsTemporary);
            window.setVisible(true);
            check(bank.isShowing()&&anchor.isShowing(),"hardware crosspoint has a real JUCE peer");
            inputRequest=juce::var{};
            bank.openPinCrosspoint(12,false,2,{},anchor,91,4,25,9);
            check(inputRequest.getProperty("channelId",{})==juce::var("12")&&
                  inputRequest.getProperty("mode",{})==juce::var("MONO")&&
                  inputRequest.getProperty("left",{})==juce::var(2)&&
                  inputRequest.getProperty("right",{})==juce::var(-1)&&
                  bank.inputMatrixPending(12),
                  "actual Hardware Patch click replaces PLAYER with exact physical pin without a popup");
            window.removeChildComponent(&anchor);window.removeChildComponent(&bank);
            window.removeFromDesktop();
        }
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--player-ribbon"){
        NativePlayerRibbon ribbon;
        ribbon.setSize(728,42);ribbon.setActive(true);
        std::vector<juce::var> messages;
        ribbon.dispatch=[&](juce::var q){messages.push_back(std::move(q));};
        auto* viewport=dynamic_cast<juce::Viewport*>(ribbon.getChildComponent(0));
        check(viewport&&viewport->getViewedComponent(),"player has a real ribbon viewport");
        auto* content=viewport->getViewedComponent();
        const auto find=[&](const char* n)->juce::Button*{
            for(auto* c:content->getChildren())
                if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()==juce::String::fromUTF8(n))return b;
            return nullptr;
        };
        auto* play=find("Play"),*previous=find("Previous song"),*next=find("Next song"),
            *stop=find("Stop Player"),*loop=find("Loop A–B"),*mode=find("Playback mode"),*queue=find("Queue"),
            *add=find("Open audio files"),*open=find("Open Player"),*pad=find("SoundPad");
        for(auto* n:{"Play","Previous song","Next song","Stop Player","Loop A–B","Playback mode",
                     "Queue","Open audio files","Open Player","SoundPad"}){
            if(!find(n)){std::cerr<<"Missing Player command: "<<n<<"\n";return 1;}
        }
        check(!play->isEnabled()&&!stop->isEnabled()&&open->isEnabled(),"no fake transport before accepted readback");
        auto fixture=juce::JSON::parse(R"json({"schema":"arsonmix.player.v1","trackCount":3,"current":1,"selected":1,"pending":-1,
           "transport":{"state":"PLAYING","title":"Track 1","currentSeconds":102,"durationSeconds":240,"generation":"11","volumePercent":50}})json");
        const auto t=fixture.getProperty("transport",{}).getDynamicObject();
        ribbon.receive(fixture);
        check(play->isEnabled()&&play->getTitle()=="Pause","Play state is accepted, not optimistic");
        const auto click=[&](juce::Button& b,const char* expected){
            const auto before=messages.size();
            check(b.isEnabled(),"control must be currently allowed");
            b.onClick();
            check(messages.size()==before+1&&messages.back().getProperty("action",{})==juce::var(expected),"one canonical player action per click");
        };
        click(*previous,"playerPlayNow");
        check(int(messages.back().getProperty("value",-1))==0,"previous keeps actual track index");
        click(*play,"playerPause");check(play->getTitle()=="Pause","wait for playback readback");
        t->setProperty("state","PAUSED");ribbon.receive(fixture);
        check(play->getTitle()=="Play","accepted pause clears playing presentation");click(*play,"playerPlay");
        click(*next,"playerNext");click(*stop,"playerStop");click(*loop,"playerLoopToggle");click(*mode,"playerPlaybackMode");
        check(!loop->getToggleState(),"loop reflects accepted readback only");
        fixture.getDynamicObject()->setProperty("loopAB",true);ribbon.receive(fixture);
        check(loop->getToggleState(),"accepted A/B state visible");
        click(*loop,"playerLoopToggle");check(messages.back().getProperty("value",{})==juce::var(false),"loop request asks inverse of accepted state");
        juce::Slider* seek=nullptr;juce::Slider* volume=nullptr;
        for(auto* c:content->getChildren())if(auto* slider=dynamic_cast<juce::Slider*>(c)){
            if(slider->getTitle()=="Seek through song")seek=slider;
            if(slider->getTitle()=="Player level before channel effects")volume=slider;
        }
        check(seek&&volume&&seek->isVisible()&&!volume->isVisible(),"compact seek visible; extra controls kept in Player window");
        const auto before=messages.size();seek->onDragStart();seek->setValue(130,juce::dontSendNotification);
        t->setProperty("generation","12");ribbon.receive(fixture);seek->onDragEnd();
        check(messages.size()==before&&seek->getValue()==102,"stale seek does not touch a replacement track");
        seek->onDragStart();seek->setValue(110,juce::dontSendNotification);seek->onDragEnd();
        check(messages.size()==before+1&&messages.back().getProperty("action",{})==juce::var("playerSeek")
               &&double(messages.back().getProperty("value",0.))==110.,"one seek after same-track release");
        t->setProperty("crossfading",true);ribbon.receive(fixture);
        check(!previous->isEnabled()&&!next->isEnabled()&&!seek->isEnabled()&&stop->isEnabled(),"crossfade cannot admit stale seek but leaves Stop available");
        t->setProperty("crossfading",false);t->setProperty("state","PLAYING");ribbon.receive(fixture);
        const auto save=[&](const char* n){
            const auto image=ribbon.createComponentSnapshot(ribbon.getLocalBounds(),true,1.f);
            const auto dest=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile(n);
            check(!dest.exists()||dest.deleteFile(),"discard stale Player capture");
            juce::FileOutputStream stream(dest);
            check(image.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"raster actual Player ribbon");
        };
        save("native-player-ribbon-728.png");
        ribbon.setSize(515,42);
        auto previousX=viewport->getViewPositionX();
        static_cast<juce::Component&>(*pad).focusGained(juce::Component::focusChangedByTabKey);
        check(viewport->getViewPositionX()>previousX&&viewport->getViewArea().contains(pad->getBounds()),"narrow Player focus reveals SoundPad");
        click(*open,"nativeAuxPlayer");click(*pad,"nativeAuxSoundPad");
        ribbon.setSize(1880,42);check(queue->isVisible()&&add->isVisible()&&volume->isVisible(),"desktop exposes full ribbon controls");
        click(*queue,"nativeAuxPlayerQueue");click(*add,"playerAdd");volume->setValue(65,juce::sendNotificationSync);
        check(messages.back().getProperty("action",{})==juce::var("playerVolume"),"volume uses canonical pre-FX command");
        save("native-player-ribbon-1880.png");
        const auto sent=messages.size();seek->onDragStart();ribbon.setActive(false);seek->onDragEnd();
        check(sent==messages.size(),"leaving Player cancels seek and dispatches nothing");
        return 0;
    }
    if(argc>2&&juce::String::fromUTF8(argv[1])=="--monitor-strip"){
        std::vector<juce::var> requests;
        MixerProbeWindow window;window.setSize(628,1032);
        NativeMixerHostSurface host([&](juce::var q){requests.push_back(std::move(q));});
        window.addAndMakeVisible(host);host.setBounds(window.getLocalBounds());
        window.addToDesktop(0);window.setVisible(true);host.showNative(true);
        check(host.nativeActive(),"test peer admits presentation without Windows hardware");
        auto* viewport=dynamic_cast<juce::Viewport*>(host.nativeSurface().getChildComponent(0));
        auto* bank=viewport?dynamic_cast<NativeMixerBank*>(viewport->getViewedComponent()):nullptr;
        check(bank,"native host contains actual mixer bank");
        auto live=snapshot.clone();
        auto* lv=live.getDynamicObject();
        lv->setProperty("secondaryMainEndpoint","Studio Headphones");
        lv->setProperty("secondaryOutputName","Studio Headphones");
        lv->setProperty("secondaryMainReady",true);
        lv->setProperty("physicalBusSecondaryArmed",true);
        bank->acceptSnapshot(live);
        const auto p=MixerProjection::read(live);
        check(p&&p->admitted,"accepted routing fixture");
        const auto strip=[&](std::uint64_t id){
            for(auto* c:bank->getChildren())
                if(auto* q=dynamic_cast<NativeMixerStrip*>(c);q&&q->identity()==id)return q;
            return static_cast<NativeMixerStrip*>(nullptr);
        };
        auto* input=strip(p->channels.front().id);auto* main=strip(p->main);
        check(input&&main,"both input and pinned MAIN visible at minimum bank");
        const auto hit=[&](NativeMixerStrip& lane,const char* id)->juce::Button*{
            auto* b=dynamic_cast<juce::Button*>(lane.findChildWithID(id));
            check(b&&b->isVisible()&&b->getWantsKeyboardFocus(),"visible keyboard-accessible routing field");
            check(host.getComponentAt(host.getLocalPoint(b,b->getLocalBounds().getCentre()))==b,"actual routing hit target");
            return b;
        };
        hit(*input,"strip-route-in");hit(*input,"strip-route-out");hit(*input,"strip-route-ext");
        hit(*main,"strip-route-out");
        auto* mon=hit(*main,"strip-route-mon");
        check(!main->findChildWithID("strip-route-ext")&&mon->getTitle().contains("Studio Headphones"),
              "MAIN identifies accepted MON endpoint, never EXT");
        bank->setFold({false,true,false},false);check(!mon->isVisible(),"fold hides MON with its I/O row");
        bank->setFold({true,true,false},false);check(hit(*main,"strip-route-mon")==mon,"stays reachable after reopening I/O");
        check(requests.empty(),"opening or folding a route section dispatches no mutations");
        mon->onClick();
        check(requests.size()==1&&requests.front().getProperty("action",{})==juce::var("secondaryOutputInventory")&&
              requests.front().getProperty("value",{}).isVoid(),"MAIN MON opens inventory only; no driver apply or audio stop");
        check(host.nativeSurface().isVisible()&&bank->routingProjection().main==p->main&&
              bank->routingProjection().revision==p->revision,"MON opens over same accepted mixer route");
        using Workspace=NativeMixerHostSurface::BodyWorkspace;
        auto workspace=Workspace::mixer;
        int browserCommand=-1;
        juce::String shortcutUrl;
        host.onBodyWorkspace=[&](Workspace next){workspace=next;};
        host.onBrowser=[&](int command){browserCommand=command;};
        host.onBrowserShortcut=[&](const char* url){shortcutUrl=juce::String::fromUTF8(url);};
        host.setSize(host.getWidth()+1,host.getHeight()); // layout with the browser available
        juce::Button* dlms=nullptr;
        juce::Button* youtube=nullptr;
        for(auto* child:host.getChildren())if(auto* button=dynamic_cast<juce::Button*>(child)){
            if(button->getButtonText()=="DLMS")dlms=button;
            if(button->getButtonText()=="YouTube")youtube=button;
        }
        check(dlms&&youtube&&youtube->isVisible(),"DLMS tab and optional Browser shortcut are distinct");
        dlms->onClick();
        check(dlms->getToggleState()&&workspace==Workspace::dlms,"DLMS selects the shared body workspace");
        youtube->onClick();
        check(!dlms->getToggleState()&&workspace==Workspace::mixer&&
              shortcutUrl=="https://www.youtube.com/@sonkupik"&&browserCommand==-1&&requests.size()==1,
              "YouTube opens the SonKuPik channel in the Mixer ribbon without transport or audio I/O commands");
        std::cout<<"PASS: native strip IN/OUT/EXT hit targets and MAIN MON settings with read-only inventory\n";
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--compact-host"){
        using Power=armix::ui::FxCaptionPower;
        using Face=armix::ui::FxCaptionPowerFace;
        const auto powerRaster=[](Power state,Face face){
            juce::Image img(juce::Image::ARGB,24,24,true);
            juce::Graphics g(img);
            armix::ui::paintFxCaptionPower(g,img.getBounds().toFloat(),state,false,false,false,face);
            return img;
        };
        const auto on=powerRaster(Power::active,Face::graphite),off=powerRaster(Power::bypassed,Face::graphite);
        int green=0,orange=0;
        for(int y=0;y<24;++y)for(int x=0;x<24;++x){
            const auto a=on.getPixelAt(x,y),b=off.getPixelAt(x,y);
            green+=a.getGreen()>190&&int(a.getGreen())-int(a.getRed())>45;
            orange+=b.getRed()>195&&int(b.getRed())-int(b.getGreen())>42;
        }
        check(green>=6&&orange>=6,"shared FX caption renders vivid green ON and orange bypass");
        for(const auto variant:{Face::geq31Figma,Face::limiterGreen,Face::alosisMachined}){
            const auto legacyOn=powerRaster(Power::active,variant),legacyOff=powerRaster(Power::bypassed,variant);
            for(int y=0;y<24;++y)for(int x=0;x<24;++x)
                check(legacyOn.getPixelAt(x,y)==on.getPixelAt(x,y)&&legacyOff.getPixelAt(x,y)==off.getPixelAt(x,y),
                      "FX legacy face variants render the identical caption");
        }
        armix::ui::FloatingCloseButton closeFixture;
        closeFixture.setSize(24,24);
        const auto closeRaster=[&](bool hover,bool pressed){
            juce::Image img(juce::Image::ARGB,24,24,true);
            juce::Graphics g(img);
            closeFixture.paintButton(g,hover,pressed);
            return img;
        };
        const auto idleClose=closeRaster(false,false),hoverClose=closeRaster(true,false),pressClose=closeRaster(true,true);
        const auto quiet=idleClose.getPixelAt(12,6),hoverRed=hoverClose.getPixelAt(12,6),pressRed=pressClose.getPixelAt(12,6);
        check(hoverRed.getRed()>quiet.getRed()&&pressRed.getRed()>hoverRed.getRed()+75&&
              pressRed.getRed()>pressRed.getGreen()+75,"Close hover is dark red and a press is bright red");
        closeFixture.useGeq31Lens();closeFixture.useMachinedLens();
        const auto legacyClose=closeRaster(true,true);
        for(int y=0;y<24;++y)for(int x=0;x<24;++x)
            check(legacyClose.getPixelAt(x,y)==pressClose.getPixelAt(x,y),
                  "legacy Close face variants render the same red press");
        int dispatched=0,stops=0;
        juce::var lastRequest;
        NativeMixerHostSurface host([&](juce::var q){++dispatched;lastRequest=std::move(q);});
        host.onResumeAudio=[&]{++stops;};
        int changes=0;host.onModeChanged=[&](bool){++changes;};
        host.setVisible(true);host.setSize(768,1032);
        check(host.nativeSurface().isVisible(),"native-only host starts without even a compatibility Component");
        {
            auto* toast=dynamic_cast<NativeSmartIoToast*>(host.findChildWithID("mixer.smartIo.toast"));
            auto* dismiss=toast?dynamic_cast<juce::Button*>(toast->findChildWithID("mixer.smartIo.dismiss")):nullptr;
            check(toast&&toast->isVisible()&&toast->caption()=="Here to help"&&
                  toast->getTitle()!="Audio interface connected"&&dispatched==0,
                  "cold shell shows idle Smart I/O Assist without inventing a connection receipt");
            host.showFirstPlaybackDevice("Verified Windows output");
            check(toast->isVisible()&&dismiss&&!dismiss->isVisible()&&
                  toast->getDescription().contains("Verified Windows output")&&
                  host.getLocalBounds().contains(toast->getBounds()),
                  "connection-only startup keeps the robot without a bubble");
            host.showFirstPlaybackDevice("Verified Windows output",true);
            check(dismiss->isVisible()&&toast->getDescription().contains("Your mixer is running"),
                  "verified running status has a Close target");
            const auto applyDescription=toast->getDescription();
            bool capturesSelf=true,capturesChild=true;
            toast->getInterceptsMouseClicks(capturesSelf,capturesChild);
            check(!capturesSelf&&capturesChild&&dismiss&&dismiss->isVisible()&&
                  toast->getComponentAt(20,30)==toast->findChildWithID("mixer.smartIo.grip")&&
                  toast->hitTest(20,30)&&!toast->hitTest(2,2)&&
                  !dismiss->hitTest(0,0)&&dismiss->hitTest(12,12),
                  "idle and informational toast share a draggable body and transparent corners");
            host.deviceApplyAck(juce::JSON::parse(R"({"requestId":"foreign","ok":true,"state":"ACCEPTED_LIVE"})"));
            check(toast->getDescription()==applyDescription,"unrelated apply receipt cannot update toast");
            dismiss->onClick();
            check(toast->isVisible()&&!dismiss->isVisible()&&dispatched==0,
                  "closing a bubble keeps the robot and dispatches no audio command");
            host.showFirstPlaybackDevice("Another verified output");
            check(toast->isVisible()&&!dismiss->isVisible()&&dispatched==0,
                  "a connection-only receipt does not reopen a dismissed bubble");
        }
        host.showNative(false);
        check(host.nativeSurface().isVisible()&&changes==0,"native-only host cannot enter an absent browser adapter");
        auto admitted=juce::JSON::parse(juce::JSON::toString(snapshot,true));
        admitted.getDynamicObject()->setProperty("mixerSession",juce::JSON::parse(
            R"({"authority":"CHANNEL_ID","deviceEpoch":"91","routeRevision":"25","rosterRevision":"9"})"));
        // The host intentionally drops snapshots with no desktop peer. Probe
        // the actual mounted projection owner directly in this headless lane.
        const auto locateBank=[](auto&& self,juce::Component& root)->NativeMixerBank*{
            if(auto* bank=dynamic_cast<NativeMixerBank*>(&root))return bank;
            for(auto* c:root.getChildren())if(auto* bank=self(self,*c))return bank;
            return nullptr;
        };
        auto* bank=locateBank(locateBank,host.nativeSurface());
        check(bank!=nullptr,"mounted native mixer owns the shared command latch");
        {
            using namespace armix::browser;
            // Same viewport as the regression screenshot. Drive the actual
            // native host with the production Browser dock geometry, not a mock ribbon.
            host.setSize(1333,1032);
            auto& lane=bank->mixerRibbonViewport();
            const auto fullLane=host.getLocalArea(&lane,lane.getLocalBounds());
            auto* content=lane.getViewedComponent();
            const auto available=lane.getViewArea();
            check(fullLane.getRight()>1200&&available.contains(content->getChildComponent(11)->getBounds()),
                  "the full-width Mixer ribbon fits its final SoundPad control");
            auto* const soundPad=content->getChildComponent(11);
            BrowserWorkspaceLayout split;
            for(const auto side:{DockSide::right,DockSide::left}){
                split.dock(side);
                const auto g=belowMixerRibbon(split.geometry(host.getWidth(),host.getHeight()),host.browserRibbonBottom());
                check(g.browser.y==host.browserRibbonBottom()&&g.splitter.y==host.browserRibbonBottom(),
                      "Browser and splitter begin below the full-width ribbon");
                host.setBrowserMixerBody({g.mixer.x,g.mixer.y,g.mixer.w,g.mixer.h});
                const auto soundPadPoint=host.getLocalPoint(soundPad,soundPad->getLocalBounds().getCentre());
                check(host.nativeSurface().getWidth()==g.mixer.w&&
                      host.getLocalArea(&lane,lane.getLocalBounds())==fullLane&&
                      host.getComponentAt(soundPadPoint)==soundPad,
                      "docking narrows only the strip bank; the same last ribbon button remains clickable");
            }
            host.setBrowserMixerBody({});
            check(host.getLocalArea(&lane,lane.getLocalBounds())==fullLane&&host.nativeSurface().getWidth()==host.getWidth(),
                  "closing Browser restores width only to the strip bank");
            host.setSize(768,1032);
        }
        {
            using namespace armix::browser;
            NativeMixerHostSurface fitHost([](juce::var){});
            fitHost.setVisible(true);
            fitHost.setSize(1130,887);
            auto* fitBank=locateBank(locateBank,fitHost.nativeSurface());
            check(fitBank!=nullptr,"adaptive mixer bank is mounted");
            auto* deckViewport=fitBank->findParentComponentOfClass<juce::Viewport>();
            check(deckViewport&&deckViewport->getViewedComponent()==fitBank,"hosted channel bank viewport");
            fitBank->acceptSnapshot(admitted);
            BrowserWorkspaceLayout split;
            split.dock(DockSide::right);
            for(const int height:{450,591,709,887,1032}){
                fitHost.setSize(1130,height);
                const auto g=belowMixerRibbon(split.geometry(fitHost.getWidth(),height),fitHost.browserRibbonBottom());
                fitHost.setBrowserMixerBody({g.mixer.x,g.mixer.y,g.mixer.w,g.mixer.h});
                for(const bool wire:{false,true}){
                    fitBank->setFold({true,true,wire,ProcessingView::effects},false);
                    check(fitBank->getLocalBounds()==deckViewport->getViewArea()&&
                          !deckViewport->getVerticalScrollBar().isVisible(),
                          "docked mixer deck fits without vertical scrolling");
                    for(auto* child:fitBank->getChildren())
                        if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
                            check(strip->getBottom()<=deckViewport->getViewArea().getBottom(),
                                  "channel nameplates remain inside the mixer body");
                }
            }
        }
        auto* recovery=dynamic_cast<juce::TextButton*>(bank->findChildWithID("mixer.workspace.audioIo"));
        check(recovery&&recovery->isVisible()&&recovery->getButtonText()=="Audio I/O"&&dispatched==0,
              "blank startup offers native recovery without starting an operation");
        for(const int width:{555,1920}){
            host.setSize(width,900);
            const auto bounds=bank->getLocalArea(recovery,recovery->getLocalBounds());
            const auto viewportArea=host.getLocalArea(recovery,recovery->getLocalBounds());
            check(!bounds.isEmpty()&&bank->getLocalBounds().contains(bounds)&&host.getLocalBounds().contains(viewportArea),
                  "recovery is reachable without scrolling at compact and wide sizes");
        }
        const auto recoveryRaster=bank->createComponentSnapshot(juce::Rectangle<int>(0,0,555,238),true,1.f);
        const auto path=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("native-workspace-recovery.png");
        if(path.existsAsFile())path.deleteFile();
        {juce::FileOutputStream out(path);
         check(recoveryRaster.isValid()&&out.openedOk()&&juce::PNGImageFormat().writeImageToStream(recoveryRaster,out),"blank recovery native raster");}
        recovery->onClick();
        check(dispatched==0,"recovery cannot dispatch from a host without any desktop peer");
        host.setSize(768,1032);
        auto* routeOps=admitted.getProperty("graph",{}).getProperty("capabilities",{}).getProperty("supportedOps",{}).getArray();
        routeOps->add("CREATE_CHANNEL");routeOps->add("CREATE_GROUP");
        {
            const auto projection=MixerProjection::read(admitted);
            MixerIntentGate create;
            check(projection&&projection->liveRosterVerified,"routing workflow uses admitted roster");
            const auto q=create.beginCreateStrip(*projection,MixerStripKind::aux,100);
            check(q.getProperty("action",{})==juce::var("routingNativeBusCreate")&&
                  q.getProperty("purpose",{})==juce::var("AUX")&&q.getProperty("selection",{}).isVoid(),"AUX uses its existing owner without grouping");
            check(!create.beginCreateStrip(*projection,MixerStripKind::group,101).isObject(),"cross-button create cannot overlap");
            auto ack=juce::JSON::parse(R"({"ok":true,"createdId":"27","graphRevision":"26"})");
            ack.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));
            check(create.acceptAck(ack)&&create.pending,"creation requires accepted roster, not ACK alone");
            auto next=*projection;next.revision=26;++next.roster;
            ChannelView auxiliary;auxiliary.id=27;auxiliary.known=true;auxiliary.role="GROUP";auxiliary.out=next.main;
            next.channels.push_back(auxiliary);
            create.observe(next,102);
            check(create.pending.has_value(),"AUX must not settle as routed to MAIN");
            next.channels.back().out=0;
            create.observe(next,103);
            check(!create.pending&&create.status=="Accepted","AUX settles only disconnected");
            auto offline=*projection;offline.logicalOnly=true;offline.liveRosterVerified=false;offline.logicalToken="logical-test";
            const auto logical=create.beginCreateStrip(offline,MixerStripKind::aux,104);
            auto payload=logical.getProperty("payload",{});
            check(logical.getProperty("operation",{})==juce::var("CREATE_GROUP")&&
                  payload.getProperty("purpose",{})==juce::var("AUX")&&payload.getProperty("connectMain",{})==juce::var(false),
                  "logical AUX stays unconnected without any physical command");
            create.invalidate();
            const auto fx=create.beginCreateStrip(offline,MixerStripKind::fxReturn,105);
            payload=fx.getProperty("payload",{});
            check(payload.getProperty("purpose",{})==juce::var("FX")&&payload.getProperty("connectMain",{})==juce::var(true),
                  "FX Return uses the existing special return route");
            create.invalidate();
            offline.logicalToken.clear();
            check(!create.beginCreateStrip(offline,MixerStripKind::group,106).isObject(),"no workspace authority never creates a strip");
        }
        bank->acceptSnapshot(admitted);
        check(!recovery->isVisible(),"accepted mixer hides the blank recovery action");
        recovery->onClick();check(dispatched==0,"stale recovery gesture does not reopen Audio I/O");
        {
            const auto p=MixerProjection::read(admitted);
            check(p&&p->liveRosterVerified,"plugin manager requires accepted channel identities");
            const auto target=FxManagerTarget::pin(*p,9007199254740993ull);
            check(target&&target->slot==1&&target->canAppend(*p),"selected channel pins next empty insert");
            const auto fallback=FxManagerTarget::pin(*p,0);
            check(fallback&&fallback->channel==target->channel,"F8 without selection shows the first available channel");
            check(!FxManagerTarget::pin(*p,999),"unrecognized explicit channel is never replaced");
            MixerIntentGate gate;
            const auto q=gate.begin(*p,target->channel,"LOAD_INSERT","armix.comp",100,target->slot);
            check(q.getProperty("targetChannelId",{}).toString()=="9007199254740993"&&
                  q.getProperty("payload",{}).getProperty("slot",{})==juce::var(1),
                  "manager shares canonical typed target, slot, and insert gate");
            check(!gate.begin(*p,target->channel,"LOAD_INSERT","armix.comp",101,target->slot).isObject(),
                  "repeated requests do not duplicate insert");
            auto reject=juce::var(new juce::DynamicObject());
            reject.getDynamicObject()->setProperty("requestId",q.getProperty("requestId",{}));
            reject.getDynamicObject()->setProperty("status","REJECTED");
            check(gate.acceptAck(reject)&&!gate.pending&&target->canAppend(*p),"rejected insert never fills or advances slot");
            auto changed=*p;auto next=changed.find(target->channel)->effects.front();next.instance="new-instance";
            for(auto& row:changed.channels)if(row.id==target->channel)row.effects.push_back(next);
            check(!target->canAppend(changed),"occupied target is not overwritten or advanced");
            const auto loadAgain=gate.begin(*p,target->channel,"LOAD_INSERT","armix.comp",110,target->slot);
            auto accept=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"26","rosterRevision":"9"})");
            accept.getDynamicObject()->setProperty("requestId",loadAgain.getProperty("requestId",{}));
            check(gate.acceptAck(accept)&&gate.pending,"accepted ACK alone does not settle");
            gate.observe(*p,111);
            check(gate.pending.has_value(),"old snapshot cannot settle accepted append");
            changed.revision=26;
            for(auto& row:changed.channels)if(row.id==target->channel)row.effects.back().catalog="armix.comp";
            gate.observe(changed,112);
            check(!gate.pending&&gate.status=="Accepted"&&!target->canAppend(changed),"committed readback settles once and leaves slot pinned");
            changed=*p;++changed.workspace;
            check(!target->canAppend(changed),"target from an old workspace is rejected");
            changed=*p;++changed.revision;
            check(target->canAppend(changed),"unrelated graph revision does not move the explicit target");
            changed=*p;changed.liveRosterVerified=false;
            check(!target->canAppend(changed),"lost device authority never loads a plugin");
            HardwareArtwork art;NativeFxManager manager(art);
            manager.setVisible(true);
            juce::String requestedKey;
            manager.setLoadHandler([&](juce::String key){requestedKey=std::move(key);});
            manager.setSize(1000,574);
            manager.accept(juce::JSON::parse(R"({"builtIns":[{"id":"armix.comp","name":"Compressor","showInPicker":true}],"items":[]})"));
            auto* load=dynamic_cast<juce::TextButton*>(manager.findChildWithID("fx.manager.load"));
            auto* list=dynamic_cast<juce::ListBox*>(manager.findChildWithID("fx.manager.inventory"));
            check(load&&list&&load->isVisible()&&!load->isEnabled(),"load is explicit and unavailable before target");
            check(list->getListBoxModel()->getNumRows()==1,"verified manager catalogue fixture listed");
            list->selectRow(0);
            check(list->getSelectedRow()==0,"existing FX catalogue row selected");
            const auto destination=juce::String::fromUTF8("Host \xc2\xb7 Insert 2");
            manager.setInsertTarget(destination,true,"");
            check(load->getTooltip()=="Load into "+destination,
                  "verified insertion target is available on Load without a titlebar subtitle");
            check(load->isEnabled(),"selected row and admitted insert enable Load");
            load->onClick();
            check(requestedKey=="armix.comp","selected built-in is forwarded by catalogue key");
            requestedKey.clear();manager.setInsertTarget(destination,false,"Waiting for mixer readback");
            load->onClick();
            check(!load->isEnabled()&&requestedKey.isEmpty(),"waiting refuses second panel dispatch");
            const auto image=manager.createComponentSnapshot(manager.getLocalBounds(),true,1.f);
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("native-manager-insert-1000.png");
            if(file.existsAsFile())file.deleteFile();
            juce::FileOutputStream stream(file);
            check(image.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"visible JUCE manager load raster");
        }
        {
            NativeMixerBank navBank;
            navBank.setViewportSize(555,1032,0,3);
            navBank.setVisible(true);
            int edits=0;bool hasSof=false;juce::var wireRequest;
            navBank.onIntent=[&](juce::var q){wireRequest=std::move(q);++edits;};
            navBank.onRoutingState=[&](bool,bool,bool sof){hasSof=sof;};
            auto view=juce::JSON::parse(juce::JSON::toString(admitted,true));
            auto* rows=view.getProperty("graph",{}).getProperty("channels",{}).getArray();
            for(int id=20;id<27;++id){
                auto extra=juce::JSON::parse(juce::JSON::toString(rows->getReference(1),true));
                extra.getDynamicObject()->setProperty("id",juce::String(id));
                extra.getDynamicObject()->setProperty("name","Bus discovery "+juce::String(id));
                if(id==26)extra.getDynamicObject()->setProperty("role","GROUP");
                rows->add(std::move(extra));
            }
            auto* ops=view.getProperty("graph",{}).getProperty("capabilities",{}).getProperty("supportedOps",{}).getArray();
            ops->add("SET_SEND_ENABLED");
            auto* edges=view.getProperty("graph",{}).getProperty("edges",{}).getArray();
            auto primary=juce::JSON::parse(juce::JSON::toString(edges->getReference(0),true));
            primary.getDynamicObject()->setProperty("edgeId","9223372036854775809");
            primary.getDynamicObject()->setProperty("to","18446744073709551615");
            primary.getDynamicObject()->setProperty("primaryOutput",true);edges->add(primary);
            navBank.acceptSnapshot(view);
            check(hasSof&&edits==0,"SOF can discover an accepted Bus before selecting any wire");
            {
                NativeMixerBank emptyAuxBank;
                emptyAuxBank.setViewportSize(555,1032,0,3);
                emptyAuxBank.setVisible(true);
                bool available=false;int writes=0;
                emptyAuxBank.onRoutingState=[&](bool,bool,bool sof){available=sof;};
                emptyAuxBank.onIntent=[&](juce::var){++writes;};
                auto auxView=juce::JSON::parse(juce::JSON::toString(view,true));
                auto graph=auxView.getProperty("graph",{});
                auto* auxRows=graph.getProperty("channels",{}).getArray();
                for(auto& row:*auxRows)if(row.getProperty("id",{}).toString()=="26")
                    row.getDynamicObject()->setProperty("role","FX_RETURN");
                graph.getDynamicObject()->setProperty("edges",juce::Array<juce::var>{});
                emptyAuxBank.acceptSnapshot(auxView);
                check(available&&writes==0,"SOF discovers AUX without any send and does not change routing");
            }
            auto model=navBank.navigatorView();
            check(model.rows.size()==9&&model.rows.back().id==26&&model.rows.back().bank=="Bank 3",
                  "Find sees stable accepted IDs across real banks");
            check(filterRoutingNavigator(model,"CH02").size()==1&&filterRoutingNavigator(model,"BUS 26").size()==1&&
                  filterRoutingNavigator(model,"not a channel").empty(),"Find filters ordinal, name, role and id");
            for(auto* child:navBank.getChildren())if(auto* wire=dynamic_cast<NativeWireLayer*>(child))
                if(wire->onSelect)wire->onSelect(9223372036854775808ull);
            check(hasSof,"existing accepted edge is selected before navigation");
            navBank.toggleSendsOnFaders(nullptr); // existing accepted EdgeId supplies target
            const auto sendButtonCount=[&]{
                int visible=0;
                for(auto* child:navBank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
                    if(auto* button=strip->findChildWithID("mixer.sof.send");button&&button->isVisible())++visible;
                return visible;
            };
            check(sendButtonCount()>0&&edits==0,"entering SOF swaps the real bank processing faces without editing routing");
            const auto image=navBank.createComponentSnapshot(navBank.getLocalBounds(),true,1.f);
            auto output=juce::File::getCurrentWorkingDirectory().getChildFile("native-sof-send-mix.png");
            output.deleteFile();
            juce::FileOutputStream sofStream(output);
            check(image.isValid()&&sofStream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,sofStream),
                  "compact native SOF bank raster");
            navBank.toggleSendsOnFaders(nullptr);
            check(sendButtonCount()==0&&edits==0,"leaving SOF restores the real bank faces without editing MAIN");
            for(auto* child:navBank.getChildren())if(auto* wire=dynamic_cast<NativeWireLayer*>(child))
                if(wire->onSelect)wire->onSelect(9223372036854775808ull);
            for(auto* child:navBank.getChildren())if(auto* wire=dynamic_cast<NativeWireLayer*>(child))
                check(wire->selectedWire()==9223372036854775808ull,"Selected parallel cable retains exact visual EdgeId");
            HardwareArtwork artwork;NativeRoutingNavigator routes(artwork);
            routes.setVisible(true);routes.accept(model);
            routes.onJump=[&](const auto& scope,auto id){return navBank.jumpNavigator(scope,id);};
            auto* search=dynamic_cast<juce::TextEditor*>(routes.findChildWithID("routes.search"));
            auto* table=dynamic_cast<juce::TableListBox*>(routes.findChildWithID("routes.results"));
            check(search&&table,"native Routes panel uses a real search and virtual result view");
            search->setText("Bus 26",false);search->onTextChange();search->onReturnKey();
            bool visible=false;
            for(auto* child:navBank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
                visible|=strip->identity()==26;
            check(visible&&hasSof&&edits==0,"Enter jumps bank without touching selected edge or dispatching audio");
            auto stale=model.scope;++stale.workspace;
            check(!navBank.jumpNavigator(stale,20)&&!navBank.jumpNavigator(model.scope,799),
                  "old workspace and removed channel do not retarget the view");
            search->setText("missing",false);search->onTextChange();search->onReturnKey();
            check(edits==0,"zero matches never becomes a route action");
            bool dismissed=false;routes.onClose=[&]{dismissed=true;};search->onEscapeKey();
            check(dismissed,"Escape goes to the same modeless close owner");
            const auto art=routes.createComponentSnapshot(routes.getLocalBounds(),true,1.f);
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("routing-navigator-headless.png");
            if(file.existsAsFile())file.deleteFile();
            juce::FileOutputStream stream(file);
            check(art.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(art,stream),"native Routes panel renders");
            routes.setSize(470,280);
            routes.onModeChange=[&]{routes.accept(navBank.navigatorView(routes.showingRoutes()));};
            routes.onEdit=[&](const auto& scope,auto rev,auto roster,const auto& row,auto action,auto db){
                const auto ok=navBank.editNavigatorRoute(scope,rev,roster,row,action,db);
                routes.accept(navBank.navigatorView(true));return ok;
            };
            auto* mode=dynamic_cast<juce::TextButton*>(routes.findChildWithID("routes.mode"));
            auto* gain=dynamic_cast<juce::Slider*>(routes.findChildWithID("routes.level"));
            auto* power=dynamic_cast<juce::TextButton*>(routes.findChildWithID("routes.power"));
            auto* tap=dynamic_cast<juce::TextButton*>(routes.findChildWithID("routes.tap"));
            auto* disconnect=dynamic_cast<juce::TextButton*>(routes.findChildWithID("routes.remove"));
            check(mode&&gain&&power&&tap&&disconnect,"native inspector has concrete widgets");
            mode->onClick();
            auto accepted=navBank.navigatorView(true);
            check(accepted.routes.size()==2&&accepted.routes.front().edge==9223372036854775808ull&&accepted.routes.back().primary,
                  "accepted send and primary remain distinct by EdgeId");
            search->setText("PRIMARY",false);search->onTextChange();search->onReturnKey();
            check(!gain->isVisible()&&!power->isVisible()&&!disconnect->isVisible()&&edits==0,"PRIMARY inspector is read-only");
            search->setText("WIRE",false);search->onTextChange();search->onReturnKey();
            check(gain->isVisible()&&power->isEnabled()&&power->getButtonText()=="Send ON","WIRE shows accepted state");
            gain->onDragStart();gain->setValue(-11.,juce::sendNotificationSync);
            check(edits==0,"gain drag does not dispatch before release");
            view.getProperty("graph",{}).getDynamicObject()->setProperty("revision","26");
            view.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","26");
            navBank.acceptSnapshot(view);routes.accept(navBank.navigatorView(true));gain->onDragEnd();
            check(edits==0,"drag cannot retarget after its observed revision changes");
            power->onClick();tap->onClick();
            check(edits==1&&wireRequest.getProperty("operation",{})==juce::var("SET_SEND_ENABLED")&&
                  wireRequest.getProperty("payload",{}).getProperty("edgeId",{})==juce::var("9223372036854775808")&&
                  !power->isEnabled()&&power->getButtonText()=="Send ON","one pending edit holds accepted ON face");
            auto ack=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"26","rosterRevision":"9"})");
            ack.getDynamicObject()->setProperty("requestId",wireRequest.getProperty("requestId",{}));
            check(navBank.acceptAck(ack),"edge ACK is correlated");
            edges->getReference(0).getDynamicObject()->setProperty("sendEnabled",false);
            navBank.acceptSnapshot(view);routes.accept(navBank.navigatorView(true));
            check(power->isEnabled()&&power->getButtonText()=="Send OFF","accepted send state is painted only after readback");
            tap->onClick();
            check(edits==2&&wireRequest.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("tap",{})==juce::var("PRE_FADER")&&
                tap->getButtonText()=="POST","tap sends its canonical value while retaining accepted POST face");
            ack.getDynamicObject()->setProperty("requestId",wireRequest.getProperty("requestId",{}));
            ack.getDynamicObject()->setProperty("graphRevision","27");
            check(navBank.acceptAck(ack),"tap receipt belongs to the pending edge");
            view.getProperty("graph",{}).getDynamicObject()->setProperty("revision","27");
            view.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","27");
            edges->getReference(0).getDynamicObject()->setProperty("tap","PRE_FADER");
            navBank.acceptSnapshot(view);routes.accept(navBank.navigatorView(true));
            check(tap->isEnabled()&&tap->getButtonText()=="PRE","only readback moves the tap face");
            gain->onDragStart();gain->setValue(-11.,juce::sendNotificationSync);gain->onDragEnd();
            check(edits==3&&wireRequest.getProperty("operation",{})==juce::var("SET_WIRE_GAIN")&&
                std::abs(double(wireRequest.getProperty("payload",{}).getProperty("gainLinear",{}))-std::pow(10.,-11./20.))<.0001,
                "level release submits canonical linear gain exactly once");
            ack.getDynamicObject()->setProperty("requestId",wireRequest.getProperty("requestId",{}));
            check(navBank.acceptAck(ack),"level receipt correlated");
            edges->getReference(0).getDynamicObject()->setProperty("gainLinear",std::pow(10.,-11./20.));
            navBank.acceptSnapshot(view);routes.accept(navBank.navigatorView(true));
            check(std::abs(gain->getValue()+11.)<.01,"accepted gain updates the level");
            disconnect->onClick();check(edits==3&&disconnect->getButtonText()=="Confirm remove","first Disconnect is confirmation only");
            disconnect->onClick();
            check(edits==4&&wireRequest.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("op",{})==juce::var("REMOVE"),
                  "confirmed removal uses canonical WIRE topology operation");
            const auto inspector=routes.createComponentSnapshot(routes.getLocalBounds(),true,1.f);
            const auto imageFile=file.getSiblingFile("routing-navigator-inspector-accepted-fixture.png");
            if(imageFile.existsAsFile())imageFile.deleteFile();
            juce::FileOutputStream inspectorStream(imageFile);
            check(inspector.isValid()&&inspectorStream.openedOk()&&juce::PNGImageFormat().writeImageToStream(inspector,inspectorStream),"native inspector renders its pending state");

        }
        {
            NativeMixerBank owner;owner.setViewportSize(555,1032,0,3);owner.setVisible(true);
            constexpr std::uint64_t source=9007199254740993ull;
            juce::var last;int sent=0;
            owner.onIntent=[&](juce::var q){last=std::move(q);++sent;};
            auto native=juce::JSON::parse(juce::JSON::toString(admitted,true));
            auto graph=native.getProperty("graph",{});
            auto* rows=graph.getProperty("channels",{}).getArray();
            for(int id:{25,26,27}){
                auto clone=juce::JSON::parse(juce::JSON::toString(rows->getReference(1),true));
                clone.getDynamicObject()->setProperty("id",juce::String(id));
                clone.getDynamicObject()->setProperty("name","Music BUS "+juce::String(id));
                clone.getDynamicObject()->setProperty("role","GROUP");rows->add(clone);
            }
            auto* edges=graph.getProperty("edges",{}).getArray();
            auto back=juce::JSON::parse(juce::JSON::toString(edges->getReference(0),true));
            back.getDynamicObject()->setProperty("edgeId","9223372036854775809");
            back.getDynamicObject()->setProperty("from","25");
            back.getDynamicObject()->setProperty("to","9007199254740993");edges->add(back);
            owner.acceptSnapshot(native);
            HardwareArtwork art;NativeRoutingNavigator panel(art);panel.setVisible(true);panel.setSize(470,280);
            auto sync=[&]{panel.accept(owner.navigatorView(panel.showingRoutes(),panel.fromChannel(),panel.toBus()));};
            panel.onModeChange=sync;panel.onConnect=[&](const auto& scope,auto rev,auto roster,auto from,auto to,bool primary){
                const auto ok=owner.connectNavigatorRoute(scope,rev,roster,from,to,primary);sync();return ok;
            };
            sync();const auto scope=owner.navigatorView().scope;
            check(!panel.chooseConnectTarget(scope,26)&&sent==0,"no Connect without explicit source");
            check(panel.chooseSource(scope,source)&&sent==0,"choosing FROM never patches audio");
            check(!panel.chooseConnectTarget(scope,source)&&!panel.chooseConnectTarget(scope,12)&&
                  !panel.chooseConnectTarget(scope,25)&&!panel.chooseConnectTarget(scope,999)&&sent==0,
                  "self, existing, feedback, and missing destinations are not offered");
            auto* parallel=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.parallel"));
            auto* via=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.via"));
            auto* cancel=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.cancelLink"));
            check(parallel&&via&&cancel&&!parallel->isVisible(),"bus decision initially closed");
            check(panel.chooseConnectTarget(scope,26)&&parallel->isVisible()&&sent==0,"opening Bus choice changes no route");
            cancel->onClick();check(!parallel->isVisible()&&sent==0,"Cancel never submits or retargets");
            auto* toBus=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.toBus"));
            auto* find=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.find"));
            check(toBus&&find&&panel.chooseSource(scope,12),"keep a different FROM selected");
            toBus->onClick();
            check(!panel.chooseBusSource(scope,source)&&!panel.chooseBus(scope,12)&&panel.chooseBus(scope,25)
                  &&!panel.chooseBusSource(scope,source)&&sent==0,"TO BUS requires a valid receiving Group and excludes downstream feedback");
            check(panel.chooseBus(scope,26)&&panel.chooseBusSource(scope,source)&&parallel->isVisible()&&sent==0,
                  "TO BUS proposes the clicked source, not the selected FROM, without touching audio");
            cancel->onClick();
            const auto* fromCaption=dynamic_cast<juce::TextButton*>(panel.findChildWithID("routes.from"));
            check(panel.fromChannel()==12&&panel.toBus()==26&&sent==0&&fromCaption&&
                  fromCaption->getButtonText()==juce::String::fromUTF8("FROM · Music"),
                  "cancel preserves both navigator selections and the FROM caption");
            const auto face=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
            const auto facePath=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("routing-tobus-before-choice.png");
            if(facePath.existsAsFile())facePath.deleteFile();
            {juce::FileOutputStream out(facePath);
             check(face.isValid()&&out.openedOk()&&juce::PNGImageFormat().writeImageToStream(face,out),"TO BUS destination and source list render before confirmation");}

            check(panel.chooseBusSource(scope,source),"the TO BUS source can be proposed again");
            graph.getDynamicObject()->setProperty("revision","26");
            native.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","26");
            owner.acceptSnapshot(native);sync();
            parallel->onClick();check(sent==0&&!parallel->isVisible(),"graph revision invalidates the old TO BUS choice");
            check(panel.chooseBusSource(scope,source),"refreshed graph permits a new explicit TO BUS choice");
            parallel->onClick();auto changes=last.getProperty("payload",{}).getProperty("changes",{});
            check(sent==1&&changes[0].getProperty("op",{})==juce::var("CONNECT")&&
                  changes[0].getProperty("from",{})==juce::var("9007199254740993")&&
                  changes[0].getProperty("to",{})==juce::var("26")&&
                  panel.fromChannel()==12&&!panel.chooseBusSource(scope,source),
                  "TO BUS dispatch is exact once, independent of FROM and blocked from duplicate sends while pending");
            auto ack=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"27","rosterRevision":"9"})");
            ack.getDynamicObject()->setProperty("requestId",last.getProperty("requestId",{}));check(owner.acceptAck(ack),"parallel receipt correlated");
            auto send=juce::JSON::parse(juce::JSON::toString(edges->getReference(0),true));
            send.getDynamicObject()->setProperty("edgeId","9223372036854775810");
            send.getDynamicObject()->setProperty("to","26");send.getDynamicObject()->setProperty("gainLinear",1.);
            edges->add(send);graph.getDynamicObject()->setProperty("revision","27");
            native.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","27");
            owner.acceptSnapshot(native);sync();
            check(!panel.chooseBusSource(scope,source)&&panel.inspectBusSource(scope,source)&&sent==1&&
                  owner.routingProjection().find(source)->out==owner.routingProjection().main,
                  "accepted parallel link exposes the existing inspector, not another Send or OUT change");
            const auto raster=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
            const auto picture=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile("routing-tobus-headless.png");
            if(picture.existsAsFile())picture.deleteFile();
            juce::FileOutputStream stream(picture);
            check(raster.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"TO BUS renders with accepted route inspector");
            check(panel.chooseBus(scope,27)&&panel.chooseBusSource(scope,source),"second bus opens a fresh proposal");
            via->onClick();changes=last.getProperty("payload",{}).getProperty("changes",{});
            check(sent==2&&changes[0].getProperty("op",{})==juce::var("ROUTE_ONLY")&&changes[0].getProperty("to",{})==juce::var("27"),
                  "Via Bus Only uses the canonical primary routing command");
            auto stale=scope;++stale.workspace;
            check(!panel.chooseBus(stale,26)&&!panel.chooseBusSource(stale,source),"old workspace cannot retarget TO BUS");
            find->onClick();
            check(panel.toBus()==0&&panel.fromChannel()==12,"returning to Find keeps the previous FROM");
        }
        {
            NativeMixerBank group;group.setViewportSize(555,1032,0,3);group.setVisible(true);
            constexpr std::uint64_t first=9007199254740993ull, second=47;
            juce::var sent;int calls=0;bool hasSof=false,busFacesEnabled=false;std::size_t picked=0;
            group.onIntent=[&](juce::var q){sent=std::move(q);++calls;};
            group.onRoutingState=[&](bool,bool available,bool sof){busFacesEnabled=available;hasSof=sof;};
            group.onGroupSelectionState=[&](std::size_t count,bool){picked=count;};
            auto view=juce::JSON::parse(juce::JSON::toString(admitted,true));
            auto graph=view.getProperty("graph",{});
            auto* rows=graph.getProperty("channels",{}).getArray();
            for(int id:{44,45,46,47}){
                auto row=juce::JSON::parse(juce::JSON::toString(rows->getReference(1),true));
                row.getDynamicObject()->setProperty("id",juce::String(id));
                row.getDynamicObject()->setProperty("name","Selected target "+juce::String(id));rows->add(row);
            }
            group.acceptSnapshot(view);
            const auto accepted=group.routingProjection();
            MixerIntentGate dry;
            check(!dry.beginCreateStrip(accepted,MixerStripKind::group,100,{first}).isObject()&&
                  !dry.beginCreateStrip(accepted,MixerStripKind::group,100,{first,first}).isObject()&&
                  !dry.beginCreateStrip(accepted,MixerStripKind::group,100,{first,accepted.main}).isObject()&&
                  !dry.beginCreateStrip(accepted,MixerStripKind::group,100,{first,10099}).isObject(),"single, duplicate, MAIN and missing group members reject");
            auto offline=accepted;offline.logicalOnly=true;offline.liveRosterVerified=false;offline.logicalToken="workspace-group-test";
            const auto offlineReq=dry.beginCreateStrip(offline,MixerStripKind::group,101,{first,second});
            check(offlineReq.getProperty("operation",{})==juce::var("CREATE_GROUP")&&
                  offlineReq.getProperty("payload",{}).getProperty("selection",{}).getArray()->size()==2&&
                  offlineReq.getProperty("action",{}).isVoid(),"offline selected group creates one logical-only operation");
            check(!group.groupSelection()&&calls==0,"empty selection never creates an empty Group");
            for(auto* c:group.getChildren())if(auto* layer=dynamic_cast<NativeWireLayer*>(c))
                if(layer->onSelect)layer->onSelect(9223372036854775808ull);
            const auto clickMember=[&](std::uint64_t id){
                for(auto* c:group.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(c);strip&&strip->identity()==id){
                    auto mouse=juce::Desktop::getInstance().getMainMouseSource();
                    const auto pt=strip->row(Row::footer).getCentre().toFloat();
                    const auto time=juce::Time::getCurrentTime();
                    strip->mouseDown(juce::MouseEvent(mouse,pt,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier|juce::ModifierKeys::ctrlModifier),
                        0.f,0.f,0.f,0.f,0.f,strip,strip,time,pt,time,1,false));return true;
                }
                return false;
            };
            check(hasSof&&clickMember(first)&&picked==1&&!group.groupSelection(),"Ctrl-click selects a group member without retargeting existing WIRE");
            const auto nav=group.navigatorView();
            check(group.jumpNavigator(nav.scope,second)&&clickMember(second)&&picked==2&&hasSof&&calls==0,
                  "member identity and WIRE focus persist across banks with no engine request");
            const auto review=group.groupSelection();
            check(review&&review->ids==std::vector<std::uint64_t>{first,second}&&review->labels.size()==2,
                  "confirmation contains exactly the indicated ChannelIds");
            HardwareArtwork art;NativeGroupConfirmation dialog(art);dialog.setSize(470,244);
            std::optional<GroupSelectionIntent> confirmed;
            dialog.onChoice=[&](auto c){confirmed=std::move(c);};
            auto* confirm=dynamic_cast<juce::TextButton*>(dialog.findChildWithID("group.confirm"));
            auto* cancel=dynamic_cast<juce::TextButton*>(dialog.findChildWithID("group.cancel"));
            auto* memberText=dynamic_cast<juce::TextEditor*>(dialog.findChildWithID("group.members"));
            dialog.open(*review);
            check(memberText&&memberText->getText().contains("Selected target 47")&&calls==0,"dialog visibly lists members before commit");
            cancel->onClick();check(!confirmed&&calls==0,"Cancel never sends");
            dialog.open(*review);confirm->onClick();
            check(confirmed&&*confirmed==*review&&calls==0,"confirmation returns intent before actual bank commit");
            graph.getDynamicObject()->setProperty("revision","26");
            view.getProperty("mixerSession",{}).getDynamicObject()->setProperty("routeRevision","26");
            group.acceptSnapshot(view);
            check(!group.createSelectedGroup(*confirmed)&&calls==0,"stale confirmed topology cannot route a different set");
            const auto current=group.groupSelection();
            check(current&&group.createSelectedGroup(*current)&&!group.createSelectedGroup(*current)&&calls==1,
                  "one fresh confirmed grouping dispatches through existing gate");
            check(busFacesEnabled,"pending Group leaves sibling AUX and FX Return faces stable");
            const auto members=sent.getProperty("selection",{});
            check(sent.getProperty("action",{})==juce::var("routingNativeBusCreate")&&
                  sent.getProperty("purpose",{})==juce::var("GROUP")&&members.getArray()->size()==2&&
                  members[0]==juce::var("9007199254740993")&&members[1]==juce::var("47"),"exact canonical GROUP member payload");
            auto ack=juce::JSON::parse(R"({"ok":true,"createdId":"80","graphRevision":"27"})");
            ack.getDynamicObject()->setProperty("requestId",sent.getProperty("requestId",{}));
            check(group.acceptAck(ack)&&picked==2,"ACK alone keeps existing group state");
            auto dest=juce::JSON::parse(juce::JSON::toString(rows->getReference(1),true));
            dest.getDynamicObject()->setProperty("id","80");dest.getDynamicObject()->setProperty("role","GROUP");rows->add(dest);
            graph.getDynamicObject()->setProperty("revision","27");
            graph.getDynamicObject()->setProperty("rosterRevision","10");
            auto session=view.getProperty("mixerSession",{});
            session.getDynamicObject()->setProperty("routeRevision","27");session.getDynamicObject()->setProperty("rosterRevision","10");
            group.acceptSnapshot(view);
            check(picked==2&&!group.groupSelection(),"new row without accepted member routing is not completion");
            for(auto& row:*rows){auto id=row.getProperty("id",{}).toString();
                if(id=="9007199254740993"||id=="47")row.getDynamicObject()->setProperty("primaryOutId","80");}
            group.acceptSnapshot(view);
            check(picked==0&&hasSof&&calls==1,"only complete accepted membership settles and preserves WIRE selection");
        }
        const auto selectTab=[&](const juce::String& label){
            for(auto* c:host.getChildren())
                if(auto* t=dynamic_cast<NativeWorkflowTab*>(c);t&&t->getButtonText()==label){t->onClick();return;}
        };
        const auto find=[&](auto&& self,juce::Component& parent,const juce::String& name)->juce::Button*{
            for(auto* c:parent.getChildren()){
                if(!c->isVisible())continue;
                if(auto* b=dynamic_cast<juce::Button*>(c);b&&(b->getButtonText()==name||b->getComponentID()==name)&&b->isVisible()
                   &&!(name=="SoundPad"&&b->getProperties().contains("armixIconOnly")))return b;
                if(auto* b=self(self,*c,name))return b;
            }
            return nullptr;
        };
        auto raster=[&](const juce::String& name){
            const auto image=host.createComponentSnapshot(host.getLocalBounds(),true,1.f);
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile(name);
            check(image.isValid()&&image.getWidth()==host.getWidth()&&image.getHeight()==host.getHeight(),"real host capture dimensions");
            check(!file.exists()||file.deleteFile(),"stale actual host raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"whole-window raster");
        };
        host.setOutputState(false,false,false,true);
        for(const int width:{555,768,1050,1920}){
            host.setSize(width,1032);
            const bool wide=width>=1050;
            for(const char* label:{"Mixer","Audio I/O","Effects","Routing","Scenes","Browser"}){
                juce::Button* tab=nullptr;
                for(auto* c:host.getChildren())
                    if(auto* t=dynamic_cast<NativeWorkflowTab*>(c);t&&t->getButtonText()==label)tab=t;
                const bool expected=wide||juce::String(label)=="Mixer"||juce::String(label)=="Audio I/O"||juce::String(label)=="Browser";
                check(tab!=nullptr&&tab->isVisible()==expected,"workflow tab visibility matches compact/wide layout");
                if(!expected)continue;
                const auto point=host.getLocalPoint(tab,tab->getLocalBounds().getCentre());
                check(host.getComponentAt(point)==tab,"host workflow tab centre receives hit");
                tab->onClick();
                check(tab->getToggleState()&&changes==0&&host.nativeSurface().isVisible(),"native commands do not switch the renderer");
                auto* stop=find(find,host,"Resume audio");
                check(stop!=nullptr,"Resume audio appears in every workflow during a hold");
                check(host.getComponentAt(host.getLocalPoint(stop,stop->getLocalBounds().getCentre()))==stop,
                      "Resume audio is independently reachable");
                if(width==768||width==1920)
                    raster("native-host-"+juce::String(width)+"-"+juce::String(label).replaceCharacter('/','-')+".png");
                if(juce::String(label)=="Scenes"){
                    auto* save=find(find,host,"Save Show");
                    auto* browse=find(find,host,"Browse Shows");
                    check(save&&browse&&!save->isEnabled()&&
                          host.getComponentAt(host.getLocalPoint(browse,browse->getLocalBounds().getCentre()))==browse,
                          "Scenes commands visible with fresh output policy and no native prompt on tab switch");
                }
                if(juce::String(label)=="Audio I/O"){
                    auto* pad=find(find,host,"Headphones");
                    auto* lane=pad?pad->findParentComponentOfClass<juce::Viewport>():nullptr;
                    check(lane&&find(find,host,"Audio I/O"),"Audio I/O actions belong to bounded ribbon viewport");
                    lane->setViewPosition(10000,0);
                    const auto clip=host.getLocalArea(lane,lane->getLocalBounds());
                    const auto rect=host.getLocalArea(pad,pad->getLocalBounds());
                    check(clip.contains(rect)&&host.getComponentAt(rect.getCentre())==pad&&
                          clip.getRight()+4<=host.getLocalArea(stop,stop->getLocalBounds()).getX(),
                          "Audio I/O Headphones reachable after scrolling and does not collide with Resume audio");
                    lane->setViewPosition(0,0);
                }
                if(juce::String(label)=="Routing"){
                    auto* pad=find(find,host,"SoundPad");
                    auto* lane=pad?pad->findParentComponentOfClass<juce::Viewport>():nullptr;
                    check(lane&&find(find,host,"+ AUX")&&find(find,host,"+ FX Return")&&find(find,host,"+ Group BUS"),"actual routing commands share an overflow lane");
                    const auto clip=host.getLocalArea(lane,lane->getLocalBounds());
                    lane->setViewPosition(10000,0);
                    const auto box=host.getLocalArea(pad,pad->getLocalBounds());
                    check(clip.contains(box)&&host.getComponentAt(box.getCentre())==pad&&
                          clip.getRight()+4<=host.getLocalArea(stop,stop->getLocalBounds()).getX(),
                          "compact Routing SoundPad is reachable after scrolling and cannot overlap Resume audio");
                    lane->setViewPosition(0,0);
                }
                if(juce::String(label)=="Effects"){
                    for(const auto& caption:juce::StringArray{"mixer.workflow.fx.power","mixer.workflow.fx.plugins","Performance"}){
                        auto* button=find(find,host,caption);
                        check(button&&host.getComponentAt(host.getLocalPoint(button,button->getLocalBounds().getCentre()))==button,
                              "each FX workflow control receives pointer without overlap");
                    }
                }
                if(juce::String(label)=="Mixer"){
                    if(auto* pad=find(find,host,"SoundPad")){
                        auto* viewport=pad->findParentComponentOfClass<juce::Viewport>();
                        check(viewport!=nullptr,"SoundPad belongs to the actual ribbon scroll lane");
                        const auto clip=host.getLocalArea(viewport,viewport->getLocalBounds());
                        const auto visible=host.getLocalArea(pad,pad->getLocalBounds()).getIntersection(clip);
                        const auto stopBox=host.getLocalArea(stop,stop->getLocalBounds());
                        check(clip.getRight()+4<=stopBox.getX(),"ribbon lane leaves a reserved gap before Resume audio");
                        if(!visible.isEmpty())
                            check(host.getComponentAt(visible.getCentre())==pad,"visible SoundPad region receives only SoundPad");
                        const auto previous=viewport->getViewPosition();
                        viewport->setViewPosition(10000,0);
                        const auto revealed=host.getLocalArea(pad,pad->getLocalBounds());
                        check(clip.contains(revealed)&&!revealed.intersects(stopBox)
                              &&host.getComponentAt(revealed.getCentre())==pad,
                              "last part of compact SoundPad remains fully reachable after scroll");
                        viewport->setViewPosition(previous);
                    }
                }
            }
        }
        {
            auto input=juce::JSON::parse(R"({"schemaVersion":6,"driverReadbackStale":false,"device":{"backend":"ASIO","playbackDevice":"Studio output","sampleRate":44100,"bufferFrames":128,"enabledOutputs":["out:1","out:2"]}})");
            const auto expected=NativeAudioRibbonReadback::Values{"ASIO","Studio output","44.1 kHz","128 samples"};
            check(NativeAudioRibbonReadback::read(input)==expected,"Audio I/O face projects verified snapshot without querying hardware");
            input.getDynamicObject()->setProperty("driverReadbackStale",true);
            check(NativeAudioRibbonReadback::read(input)[0]=="No device","stale device does not read as current");
            input.getDynamicObject()->setProperty("driverReadbackStale",false);
            input.getProperty("device",{}).getDynamicObject()->setProperty("bufferFrames",0);
            check(NativeAudioRibbonReadback::read(input)[3]!=expected[3],"missing buffer never guesses last known value");
            HardwareArtwork art;
            juce::TextButton saveFace("Save Show");NativeShowPanel panel(art);
            juce::var request;int sent=0;
            panel.dispatch=[&](juce::var q){request=std::move(q);++sent;};
            panel.setRibbonSaveFace(saveFace);
            panel.saveFromRibbon();
            check(sent==0&&!saveFace.isEnabled(),"unknown output does not permit Show capture");
            panel.observe(juce::JSON::parse(R"({"nativeShowBusy":false,"nativeShowOutputsDisarmed":false})"));
            panel.saveFromRibbon();check(sent==0&&!saveFace.isEnabled(),"live output remains unaffected by Save Show");
            panel.observe(juce::JSON::parse(R"({"nativeShowBusy":false,"nativeShowOutputsDisarmed":true})"));
            check(saveFace.isEnabled(),"new Show needs only fresh disarmed state, not a pre-existing archive row");
            panel.setSize(540,228);panel.saveFromRibbon();panel.saveFromRibbon();
            check(sent==1&&!saveFace.isEnabled()&&request.getProperty("action",{})==juce::var("routingDryShowSave")&&
                  request.getProperty("value",{}).isVoid(),"ribbon drives one new Show capture, not browsing, restoring or arming");
            panel.hide();
            juce::var ack(new juce::DynamicObject());
            ack.getDynamicObject()->setProperty("ok",true);
            ack.getDynamicObject()->setProperty("requestId",request.getProperty("requestId",{}));
            check(panel.receive("arMixNativeShowSaveAck",ack)&&sent==1,"closing never cancels, replays or refuses the correlated receipt");
        }
        check(stops==0,"workflow navigation must not submit audio recovery");
        check(dispatched==0,"mixer workflows do not dispatch audio or file commands");
        selectTab("Effects");
        auto* ribbonPower=find(find,host,"mixer.workflow.fx.power");
        auto* performance=find(find,host,"Performance");
        check(performance!=nullptr,"Effects exposes Performance, not a duplicate SoundPad shortcut");
        check(ribbonPower&&ribbonPower->getToggleState()&&ribbonPower->isEnabled(),"accepted live FX starts enabled");
        ribbonPower->onClick();
        check(dispatched==1&&lastRequest.getProperty("action",{})==juce::var("routingGlobalFxBypass")
              &&lastRequest.getProperty("value",{})==juce::var(true),"one canonical global bypass command");
        check(!ribbonPower->isEnabled()&&ribbonPower->getToggleState(),"pending never paints a false bypass");
        selectTab("Mixer");
        auto* mixerPower=find(find,host,"mixer.bank.fx.power");
        check(mixerPower&&mixerPower!=ribbonPower&&!mixerPower->isEnabled(),"both faces observe the same pending request");
        mixerPower->onClick();
        check(dispatched==1,"no duplicate dispatch from second face");
        auto ack=juce::var(new juce::DynamicObject());
        ack.getDynamicObject()->setProperty("requestId",lastRequest.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("ok",true);
        ack.getDynamicObject()->setProperty("bypassed",true);
        check(host.nativeSurface().ack(ack)&&!ribbonPower->isEnabled()&&ribbonPower->getToggleState(),"ACK is not readback");
        admitted.getDynamicObject()->setProperty("globalFxBypassed",true);
        bank->acceptSnapshot(admitted);
        check(ribbonPower->isEnabled()&&!ribbonPower->getToggleState()&&!mixerPower->getToggleState(),
              "accepted readback updates both faces");
        selectTab("Effects");ribbonPower->onClick();
        check(dispatched==2&&lastRequest.getProperty("value",{})==juce::var(false),"restore requests the accepted inverse");
        ack.getDynamicObject()->setProperty("requestId",lastRequest.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("ok",false);
        check(host.nativeSurface().ack(ack)&&ribbonPower->isEnabled()&&!ribbonPower->getToggleState(),"rejected restore preserves bypass");
        ribbonPower->onClick();
        ack.getDynamicObject()->setProperty("requestId",lastRequest.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("ok",true);
        ack.getDynamicObject()->setProperty("bypassed",false);
        check(host.nativeSurface().ack(ack),"restore can be accepted");
        admitted.getDynamicObject()->setProperty("globalFxBypassed",false);
        bank->acceptSnapshot(admitted);
        check(ribbonPower->isEnabled()&&ribbonPower->getToggleState()&&mixerPower->getToggleState(),"accepted restore lights both");
        performance->onClick();
        check(dispatched==3,"headless Performance cannot dispatch without a native peer");
        bank->acceptSnapshot(snapshot);
        check(!ribbonPower->isEnabled()&&!mixerPower->isEnabled(),"no verified physical session means no global command");
        selectTab("Routing");
        auto* aux=find(find,host,"+ AUX");auto* group=find(find,host,"+ Group BUS");
        check(aux&&group&&!aux->isEnabled()&&!group->isEnabled(),"unadmitted Routing cannot create buses");
        aux->onClick();check(dispatched==3,"unadmitted request does not dispatch");
        bank->acceptSnapshot(admitted);check(aux->isEnabled()&&group->isEnabled(),"accepted roster enables creation");
        aux->onClick();
        check(dispatched==4&&lastRequest.getProperty("purpose",{})==juce::var("AUX"),
              "Routing sends one canonical create");
        check(aux->isEnabled()&&group->isEnabled(),"transient topology work does not flicker sibling faces");
        group->onClick();aux->onClick();
        check(dispatched==4&&lastRequest.getProperty("purpose",{})==juce::var("AUX"),
              "another bus click cannot bypass the pending topology transaction");
        std::cout<<"PASS: whole native host workflow hit targets, recovery button clearance and rasters\n";
        return 0;
    }
    if(argc>2 && juce::String::fromUTF8(argv[1])=="--compact-ribbon"){
        NativeMixerBank bank;
        bank.setSize(768,1032);
        bank.setVisible(true);
        int submitted=0;
        juce::var last;
        bank.onIntent=[&](juce::var q){++submitted;last=std::move(q);};
        auto compact=juce::JSON::parse(juce::JSON::toString(snapshot,true));
        compact.getDynamicObject()->setProperty("mixerSession",juce::JSON::parse(
            R"({"authority":"CHANNEL_ID","deviceEpoch":"91","routeRevision":"25","rosterRevision":"9"})"));
        auto* operations=compact.getProperty("graph",{}).getProperty("capabilities",{}).getProperty("supportedOps",{}).getArray();
        check(operations!=nullptr,"compact test projection action roster");
        operations->add("CREATE_CHANNEL");
        bank.acceptSnapshot(compact);
        const auto initialStrips=bank.visibleStrips();
        auto* v=dynamic_cast<juce::Viewport*>(bank.findChildWithID("mixer-ribbon"));
        check(v&&v->getViewedComponent(),"real ribbon viewport");
        auto* content=v->getViewedComponent();
        auto button=[&](const juce::String& text)->juce::Button* {
            for(auto* child:content->getChildren())
                if(auto* b=dynamic_cast<juce::Button*>(child);b&&b->getButtonText()==text)return b;
            return nullptr;
        };
        auto* add=button("+ Audio");auto* pad=button("SoundPad");
        auto* midi=button("MIDI");
        auto* gainTab=button("GAIN");auto* fxTab=button("FX RACK");
        check(gainTab&&fxTab&&!gainTab->getToggleState()&&fxTab->getToggleState(),"initial FX Rack face");
        gainTab->onClick();
        check(gainTab->getToggleState()&&!fxTab->getToggleState(),"Gain highlight changes without another audio snapshot");
        fxTab->onClick();
        check(!gainTab->getToggleState()&&fxTab->getToggleState(),"FX Rack highlight returns without another audio snapshot");
        check(add&&midi&&pad&&add->isEnabled()&&pad->getWantsKeyboardFocus(),"trailing real actions are retained and focusable");
        auto& bar=v->getHorizontalScrollBar();
        check(bar.isVisible()&&v->getViewPositionX()==0&&v->getViewArea().contains(add->getBounds())&&v->getViewArea().getRight()<pad->getRight(),
              "compact ribbon overflows into its scrollbar");
        auto raster=[&](const char* name){
            const auto image=bank.createComponentSnapshot(bank.getLocalBounds(),true,1.f);
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[2])).getChildFile(name);
            check(image.isValid()&&image.getWidth()==bank.getWidth()&&image.getHeight()==bank.getHeight(),
                  "actual ribbon component rendered");
            check(!file.exists()||file.deleteFile(),"stale ribbon raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"ribbon evidence saved");
        };
        raster("native-ribbon-768-start.png");
        const auto midiLed=[&](juce::Colour colour){
            auto shot=midi->createComponentSnapshot(midi->getLocalBounds(),true,1.f);
            int matches=0;
            for(int y=midi->getHeight()/2-3;y<=midi->getHeight()/2+2;++y)
                for(int x=0;x<midi->getWidth()/2;++x)
                    matches+=shot.getPixelAt(x,y)==colour;
            return matches>=3;
        };
        // Detect the disc itself; its old fixed x=8 no longer follows the
        // centred icon/caption group after the horizontal inset changed.
        check(midiLed(juce::Colour(0xff74848c))&&!midiLed(juce::Colour(0xff70c99a)),
              "MIDI indicator is neutral without a ready endpoint");
        bank.setMidiIndicatorReady(true);
        check(midiLed(juce::Colour(0xff70c99a)),"only accepted ready input lights MIDI");
        bank.setMidiIndicatorReady(false);
        check(midiLed(juce::Colour(0xff74848c))&&!midiLed(juce::Colour(0xff70c99a)),
              "device removal restores neutral MIDI without user action");
        const auto t=juce::Time::getCurrentTime();
        const auto m=juce::Desktop::getInstance().getMainMouseSource();
        const auto p=midi->getLocalBounds().getCentre().toFloat();
        juce::MouseWheelDetails wheel{};
        wheel.deltaY=-1.0f;
        midi->mouseWheelMove(juce::MouseEvent(m,p,{},0,0,0,0,0,midi,midi,t,p,t,0,false),wheel);
        check(v->getViewPositionX()>0&&v->getViewPositionY()==0,"wheel bubbles from button and scrolls ribbon alone");
        v->setViewPosition(0,0);
        static_cast<juce::Component&>(*pad).focusGained(juce::Component::focusChangedByTabKey);
        check(v->getViewArea().contains(pad->getBounds()),"Tab focus callback fully reveals trailing control");
        const auto visiblePoint=v->getLocalPoint(pad,pad->getLocalBounds().getCentre());
        check(v->getComponentAt(visiblePoint)==pad,"revealed trailing control receives real JUCE hit test");
        raster("native-ribbon-768-end.png");
        bank.setSize(815,1032);
        bank.setMixerRibbonTrailingInset(40); // fixed STOP in the actual native host
        v->setViewPosition(0,0);
        check(v->getViewArea().contains(pad->getBounds())&&
              v->getComponentAt(v->getLocalPoint(pad,pad->getLocalBounds().getCentre()))==pad,
              "815px compact exposes the complete SoundPad face before STOP");
        check(!v->getViewArea().contains(midi->getBounds())&&
              pad->getExplicitFocusOrder()<midi->getExplicitFocusOrder(),
              "compact MIDI remains after SoundPad in visual and Tab order");
        static_cast<juce::Component&>(*midi).focusGained(juce::Component::focusChangedByTabKey);
        check(v->getViewArea().contains(midi->getBounds()),"Tab reveals MIDI without moving the channel bank");
        bank.setMixerRibbonTrailingInset(0);
        bank.setSize(768,1032);
        v->setViewPosition(0,0);
        bar.setCurrentRangeStart(bar.getRangeLimit().getEnd(),juce::sendNotificationSync);
        check(v->getViewArea().contains(pad->getBounds()),"scrollbar notification reveals trailing control");
        bank.setSize(1920,1032);
        check(!bar.isVisible()&&v->getViewPositionX()==0,"desktop hides scrollbar and restores leading edge");
        raster("native-ribbon-1920.png");
        check(submitted==0&&bank.visibleStrips()==initialStrips,"ribbon navigation sends no command or bank change");
        NativeMixerStrip* first=nullptr;
        for(auto* c:bank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(c);strip&&strip->identity()==9007199254740993ULL)first=strip;
        check(first,"verified channel for ribbon scalar isolation");
        const auto key=[&](const char* name)->juce::Button*{
            for(auto* c:first->getChildren())if(auto* b=dynamic_cast<juce::Button*>(c);b&&b->getButtonText()==name)return b;
            return nullptr;
        };
        auto* mute=key("Mute");auto* solo=key("Solo");add=button("+ Audio Track");
        check(mute&&solo&&add&&add->isEnabled(),"Mute, Solo and Add Audio Track are real controls");
        const auto face=add->createComponentSnapshot(add->getLocalBounds(),true,1.f);
        const auto faceUnchanged=[&]{
            const auto frame=add->createComponentSnapshot(add->getLocalBounds(),true,1.f);
            if(!add->isEnabled()||frame.getBounds()!=face.getBounds())return false;
            for(int y=0;y<face.getHeight();++y)for(int x=0;x<face.getWidth();++x)
                if(face.getPixelAt(x,y)!=frame.getPixelAt(x,y))return false;
            return true;
        };
        const auto reflect=[&](const char* control){
            auto ack=juce::JSON::parse(R"({"status":"ACCEPTED","deviceEpoch":"91","graphRevision":"25","rosterRevision":"9"})");
            ack.getDynamicObject()->setProperty("requestId",last.getProperty("requestId",{}));
            check(bank.acceptAck(ack)&&faceUnchanged(),"scalar ACK does not change the Add Track face");
            compact.getProperty("graph",{}).getProperty("channels",{})[0].getProperty("controls",{}).getDynamicObject()->setProperty(control,true);
            bank.acceptSnapshot(compact);
        };
        mute->onClick();
        check(submitted==1&&last.getProperty("operation",{})==juce::var("SET_MUTE")&&faceUnchanged(),
              "Mute in flight keeps Add Track pixel-identical");
        reflect("mute");
        check(faceUnchanged(),"Mute readback keeps Add Track pixel-identical");
        solo->onClick();
        check(submitted==2&&last.getProperty("operation",{})==juce::var("SET_SOLO")&&faceUnchanged(),
              "Solo in flight keeps Add Track pixel-identical");
        add->onClick();
        check(submitted==2&&faceUnchanged(),"Add Track click waits behind Solo without dimming");
        reflect("solo");
        check(submitted==3&&last.getProperty("action",{})==juce::var("routingNativeTrackCreate")&&!add->isEnabled(),
              "queued Add Track dispatches exactly once when scalar readback settles");
        std::cout<<"PASS: compact native ribbon wheel, Tab focus callback, scrollbar, hit-testing and raster\n";
        return 0;
    }
    {
        using namespace armix::ui;
        using State=BuiltInFxBypass;
        static_assert(builtInFxBypass(false,true,true,true)==State::none);
        static_assert(builtInFxBypass(true,true,false,false)==State::insert);
        static_assert(builtInFxBypass(true,true,true,false)==State::rack);
        static_assert(builtInFxBypass(true,true,true,true)==State::global);
        for(const int w:{260,540}){
            juce::Image probe(juce::Image::RGB,w,240,true);
            juce::Graphics g(probe);g.fillAll(juce::Colour(0xff62676b));
            const auto original=probe.getPixelAt(5,160);
            paintBuiltInFxBypass(g,probe.getBounds(),43,State::none);
            check(probe.getPixelAt(5,160)==original,"inactive FX overlay paints nothing");
            paintBuiltInFxBypass(g,probe.getBounds(),43,State::insert);
            check(probe.getPixelAt(5,10)==original,"bypass does not dim titlebar or power");
            check(probe.getPixelAt(5,160).getRed()<35,"bypass veil dims lower face");
            int labelPixels=0;
            for(int y=60;y<200;++y)for(int x=16;x<w-16;++x){
                const auto c=probe.getPixelAt(x,y);
                labelPixels+=c.getRed()>200&&c.getGreen()>100&&c.getBlue()<100;
            }
            check(labelPixels>100,"large amber BYPASSED label survives compact layout");
        }
    }
    {
        int saves=0;
        for(int insert=0;insert<2;++insert){
            NativeFxShortcutPanel editor("Test FX "+juce::String(insert),0x76,6,
                [&](int vk,int modifiers,bool remove){
                    check(vk==0x76&&modifiers==6&&!remove,"Save submits the same Ctrl+Shift+F7 chord for each FX");
                    ++saves;return juce::String{};
                });
            auto* shortcutX=dynamic_cast<armix::ui::FloatingCloseButton*>(editor.findChildWithID("fx.shortcut.close"));
            check(shortcutX&&shortcutX->getWidth()==24&&shortcutX->getHeight()==24&&shortcutX->getWantsKeyboardFocus(),
                  "FX shortcut popup uses the shared keyboard-reachable 24px Close");
            shortcutX->onClick();check(saves==insert,"shortcut Close submits no setting");
            juce::TextButton* save=nullptr;
            for(auto* child:editor.getChildren())
                if(auto* button=dynamic_cast<juce::TextButton*>(child);button&&button->getButtonText()=="Save")save=button;
            check(save&&save->isEnabled(),"existing chord stays editable");
            save->onClick();
        }
        check(saves==2,"native Save does not reject a chord used by another FX");
    }
    {
        HardwareArtwork art;
        NativeProjectPanel panel(art);
        panel.setSize(420,176);
        MixerProjection view;view.admitted=true;view.epoch=9007199254740993ull;
        view.revision=51;view.roster=0;view.workspace=9;
        const auto usable=juce::JSON::parse(R"({"liveNewSessionAvailable":true,"offlineNewSessionAvailable":true,"offlineResetIoAvailable":true,"ioDefaults":{"revision":"5","readOnly":false,"inputs":2,"outputs":0}})");
        auto live=ProjectIntent::read(ProjectAction::empty,view,usable);
        const auto liveDefaults=ProjectIntent::read(ProjectAction::defaults,view,usable);
        check(live&&liveDefaults&&liveDefaults->live&&!ProjectIntent::read(ProjectAction::resetIo,view,usable),
              "live project accepts Empty and saved Defaults; Reset I/O remains offline");
        check(!ProjectIntent::read(ProjectAction::defaults,view,juce::JSON::parse(R"({"liveNewSessionAvailable":true})")),
              "live Defaults requires an actual saved layout");
        const auto defaultRequest=liveDefaults->confirmedRequest();
        check(defaultRequest.getProperty("action",{})==juce::var("nativeMixerNewLive")&&
              defaultRequest.getProperty("mode",{})==juce::var("DEFAULT")&&
              defaultRequest.getProperty("defaultsRevision",{})==juce::var("5"),
              "live Defaults uses the live commit with an exact defaults revision");
        check(!ProjectIntent::read(ProjectAction::empty,view,juce::JSON::parse(R"({"liveNewSessionAvailable":"true"})")),"no bool coercion at project boundary");
        auto submit=juce::var{};int cancelled=0,confirmed=0;
        panel.onChoice=[&](auto choice){if(choice){++confirmed;submit=choice->confirmedRequest();}else ++cancelled;};
        panel.open(*live);
        auto click=[&](const char* id){
            auto* button=dynamic_cast<juce::Button*>(panel.findChildWithID(id));
            check(button&&button->isVisible()&&panel.getLocalBounds().contains(button->getBounds()),"project confirmation action reachable");
            button->onClick();
        };
        auto* close=dynamic_cast<armix::ui::FloatingCloseButton*>(panel.findChildWithID("project.cancel.close"));
        check(close&&close->getWidth()==24,"project confirmation uses canonical X");
        click("project.cancel.close");
        check(cancelled==1&&submit.isVoid()&&!panel.isVisible(),"X cancels project without dispatch");
        panel.open(*live);click("project.cancel");
        check(cancelled==2&&submit.isVoid(),"Cancel never creates a mixer");
        panel.open(*live);
        check(panel.createComponentSnapshot(panel.getLocalBounds()).isValid(),"confirmed project dialog renders native hardware");
        click("project.confirm");click("project.confirm"); // no saved pending intent on repeat
        check(confirmed==1&&submit.getProperty("action",{})==juce::var("nativeMixerNewLive")&&
            submit.getProperty("deviceEpoch",{})==juce::var("9007199254740993")&&
            submit.getProperty("confirmed",{})==juce::var(true),"confirm sends exact live project identity");
        ++view.workspace;
        check(ProjectIntent::read(ProjectAction::empty,view,usable)!=live,"workspace change invalidates old confirmation");
        view.admitted=false;view.logicalOnly=true;view.logicalToken="11223344-1234-4abc-8123-010203040506";
        for(const auto action:{ProjectAction::empty,ProjectAction::defaults,ProjectAction::resetIo,ProjectAction::archive}){
            const auto intent=ProjectIntent::read(action,view,usable);
            check(intent&&!intent->live,"offline project uses logical authority only");
            const auto req=intent->confirmedRequest();
            check(req.getProperty("workspaceToken",{})==juce::var(view.logicalToken)&&
                req.getProperty("baseRevision",{})==juce::var("51")&&req.getProperty("deviceEpoch",{}).isVoid(),
                "offline receipt retains token and revision without physical identity");
            if(action==ProjectAction::archive)check(req.getProperty("action",{})==juce::var("nativeMixerOpenArchive"),"archive uses existing dispatcher");
        }
        auto updated=usable.clone();
        updated.getProperty("ioDefaults",{}).getDynamicObject()->setProperty("revision","6");
        check(ProjectIntent::read(ProjectAction::defaults,view,usable)!=ProjectIntent::read(ProjectAction::defaults,view,updated),
            "a different I/O defaults revision requires another confirmation");
        check(!ProjectIntent::read(ProjectAction::resetIo,view,juce::JSON::parse(R"({"offlineNewSessionAvailable":true})")),
            "reset requires explicit offline reset eligibility");
    }
    {
        HardwareArtwork art;NativeShowPanel panel(art);panel.setSize(540,228);
        juce::var dispatched;
        int sends=0;
        panel.dispatch=[&](juce::var req){dispatched=std::move(req);++sends;};
        panel.observe(juce::JSON::parse(R"({"nativeShowBusy":false,"nativeShowOutputsDisarmed":false})"));
        panel.open();
        check(sends==1&&dispatched.getProperty("action",{})==juce::var("routingDryShowList"),"native Show open reads real library");
        const auto click=[&](const char* id){
            auto* b=dynamic_cast<juce::Button*>(panel.findChildWithID(id));
            check(b&&panel.getLocalBounds().contains(b->getBounds()),"native Show action inside panel");
            b->onClick();return b;
        };
        auto list=juce::JSON::parse(R"({"ok":true,"requestId":"foreign","items":[
            {"id":"11223344-1234-4abc-8123-010203040506","name":"Ready"},
            {"id":"22334455-1234-4abc-8123-010203040506","name":"Recovery","needsRecovery":true,"hasPrevious":true},
            {"id":"bogus","name":"Invalid"}]})");
        check(!panel.receive("arMixNativeShowListAck",list),"foreign Show receipt ignored");
        const auto ack=[&](const char* event,juce::var data){
            data.getDynamicObject()->setProperty("requestId",dispatched.getProperty("requestId",{}));
            return panel.receive(event,data);
        };
        check(ack("arMixNativeShowListAck",list),"correlated list accepted");
        auto* rows=dynamic_cast<juce::ComboBox*>(panel.findChildWithID("show.choices"));
        check(rows&&rows->getNumItems()==2,"Show rows are bounded and require valid UUID");
        rows->setSelectedId(1,juce::dontSendNotification);rows->onChange();
        click("show.recall");click("show.save");
        check(sends==1,"armed physical outputs prevent native save or recall");
        panel.observe(juce::JSON::parse(R"({"nativeShowBusy":false,"nativeShowOutputsDisarmed":true})"));
        click("show.version");
        check(sends==2&&dispatched.getProperty("action",{})==juce::var("routingDryShowSave")&&
            dispatched.getProperty("value",{})==juce::var("11223344-1234-4abc-8123-010203040506"),
            "new version uses the canonical UUID and existing dispatcher");
        click("show.close");check(sends==2&&!panel.isVisible(),"close neither cancels nor repeats the worker");
        check(!ack("arMixNativeShowRecallAck",juce::JSON::parse(R"({"ok":true})"))&&
            ack("arMixNativeShowSaveAck",juce::JSON::parse(R"({"ok":true})")),"hidden pane accepts only the matching worker receipt");
        panel.open();click("show.recall");check(sends==2,"after save, refresh before using old inventory");
        click("show.browse");check(ack("arMixNativeShowListAck",list),"refresh lists current versions");
        rows->setSelectedId(2,juce::dontSendNotification);rows->onChange();
        click("show.recall");check(sends==3,"damaged Show cannot recall");
        click("show.recover");check(sends==4&&dispatched.getProperty("action",{})==juce::var("routingDryShowRecover"),"Recover requests disk repair only");
        check(ack("arMixNativeShowRecoverAck",juce::JSON::parse(R"({"ok":true})"))&&sends==4,"recovery ACK never recalls or arms output");
        click("show.browse");check(ack("arMixNativeShowListAck",list),"explicit refresh after recovery");
        rows->setSelectedId(1,juce::dontSendNotification);rows->onChange();click("show.recall");
        check(sends==6&&dispatched.getProperty("action",{})==juce::var("routingDryShowRecall")&&
            ack("arMixNativeShowRecallAck",juce::JSON::parse(R"({"ok":true})"))&&sends==6,"only explicit recall dispatches recall");
        check(panel.createComponentSnapshot(panel.getLocalBounds()).isValid(),"native Show panel raster");
    }
    {
        MixerProjection accepted;
        accepted.admitted=true;accepted.epoch=9;accepted.revision=11;
        ChannelView c;c.id=9007199254740993ull;c.stereo=true;
        c.effects.push_back({"Graphic EQ 31","geq-instance",false,"armix.builtin.graphic-eq31.v1"});
        accepted.channels.push_back(c);
        const auto view=juce::JSON::parse(R"JSON({"telemetry":{"channelMeterGraphRevision":"11",
            "channelMeterRmsPeak":{"9007199254740993":{"peakL":0.8,"peakR":0.06}}}})JSON");
        const auto read=[&](const juce::var& s){return nativeFxStereoMeter(accepted,s,9,c.id,0,"geq-instance");};
        check(read(view)==std::array<int,2>{6,3},"GEQ31 stereo meter has independent PCM sides");
        check(nativeFxStereoMeter(accepted,view,7,c.id,0,"geq-instance")==std::array<int,2>{},"wrong GEQ device cannot light meter");
        check(nativeFxStereoMeter(accepted,view,9,c.id,0,"replaced-instance")==std::array<int,2>{},"replaced GEQ insert cannot light meter");
        auto oneSide=juce::JSON::parse(R"JSON({"telemetry":{"channelMeterGraphRevision":"11",
            "channelMeterRmsPeak":{"9007199254740993":{"peakL":0.8}}}})JSON");
        check(read(oneSide)==std::array<int,2>{6,0},"absent stereo right stays dark");
        accepted.channels[0].stereo=false;
        check(read(oneSide)==std::array<int,2>{6,6},"explicit mono mirrors measured left");
        ++accepted.revision;
        check(read(view)==std::array<int,2>{},"stale graph snapshot does not light meter");
        --accepted.revision;accepted.logicalOnly=true;
        check(read(view)==std::array<int,2>{},"offline editor never simulates PCM meter");
    }
    {
        juce::Component editor;editor.setSize(1430,305);
        juce::TextButton control{"existing EQ control"};editor.addAndMakeVisible(control);control.setBounds(120,28,40,24);
        int clicks=0;control.onClick=[&]{++clicks;};
        armix::ui::FixedFxFace face(editor);
        juce::DocumentWindow host("GEQ fixture",juce::Colours::black,0,false);
        host.setUsingNativeTitleBar(false);host.setTitleBarHeight(0);host.setResizable(false,false);
        host.setContentNonOwned(&face,true);
        const auto frame=juce::Point<int>{host.getWidth()-face.getWidth(),host.getHeight()-face.getHeight()};
        check(face.fit(100,{768,500})==50&&face.fit(100,{1200,500})==75&&face.fit(100,{1600,900})==100,
              "GEQ chooses an exact mode fitting the current monitor");
        check(!face.apply(62)&&face.getWidth()==1430,"invalid GEQ mode does not change geometry");
        for(const auto ratio:{50,75,100,50}){
            check(face.apply(ratio),"verified GEQ size mode");
            const auto extent=face.extentFor(ratio);
            check(face.getWidth()==extent.x&&face.getHeight()==extent.y&&!face.isTransformed(),
                  "host-facing holder stays untransformed and contains the full scaled face");
            check(host.getWidth()==extent.x+frame.x&&host.getHeight()==extent.y+frame.y,
                  "same DocumentWindow follows the scaled content");
            check(editor.getLocalBounds()==juce::Rectangle<int>(0,0,1430,305)&&control.getBounds()==juce::Rectangle<int>(120,28,40,24),
                  "S M L never reflows the authored faceplate");
            const auto centre=face.getLocalPoint(&control,control.getLocalBounds().getCentre());
            check(face.getComponentAt(centre)==&control,"transformed hit target is still the original control");
            control.onClick();
        }
        check(clicks==4&&host.getContentComponent()==&face,"size changes preserve the control and content identities");
        check(armix::ui::FixedFxFace::clampOrigin({700,480},{715,153},{0,0,768,500})==juce::Point<int>(53,347),
              "clamp resized popup fully into the display work area");
        host.clearContentComponent();
    }
    {
        using armix::ui::FloatingCloseButton;
        class CaptionProbe final : public juce::DocumentWindow {
        public:
            CaptionProbe() : DocumentWindow("Close probe",juce::Colour(0xff303539),closeButton,false) {
                setUsingNativeTitleBar(false);setLookAndFeel(&look);
                setTitleBarButtonsRequired(closeButton,false);
                setTitleBarHeight(32);setBounds(0,0,320,100);resized();
            }
            ~CaptionProbe() override {setLookAndFeel(nullptr);}
            void closeButtonPressed() override {++closed;}
            armix::ui::FloatingCaptionLookAndFeel look;
            int closed=0;
        } window;
        auto* b=dynamic_cast<FloatingCloseButton*>(window.getCloseButton());
        check(b&&b->getWidth()==24&&b->getHeight()==24,"single 24px canonical caption close");
        check(b->getTitle()=="Close","caption close accessible label");
        check(b->getBounds().getCentreX()>280,"caption close right aligned");
        // JUCE disables every caption button of an inactive window. This
        // offscreen fixture deliberately has no active desktop peer; exercise
        // the enabled state explicitly before checking keyboard/raster.
        check(!b->isEnabled(),"inactive offscreen caption follows JUCE lifecycle");
        b->setEnabled(true);
        check(b->getWantsKeyboardFocus(),"enabled caption close is keyboard focusable");
        static_cast<juce::Component&>(window).userTriedToCloseWindow();
        check(window.closed==1,"native window close routes to its existing callback");
        // Coordinate transform at DPR=1 and 2: the SVG stays centered and
        // state transitions recolor the face but never change the glyph.
        juce::Image combined(juce::Image::RGB,144,48,true);
        for(int state=0;state<3;++state) {
            juce::Image raster(juce::Image::RGB,48,48,true);
            juce::Graphics g(raster);g.addTransform(juce::AffineTransform::scale(2.f));
            b->paintButton(g,state>0,state==2);
            check(raster.getPixelAt(24,24)==juce::Colour(0xfff4f8fa),"exact canonical X ink and centre");
            auto face=raster.getPixelAt(10,24);
            check(state==0?face.getBlue()>face.getRed():face.getRed()>face.getBlue(),"caption state palette");
            juce::Graphics panel(combined);panel.drawImageAt(raster,state*48,0);
        }
        if(argc>1){
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-floating-close-states.png");
            check(!file.exists()||file.deleteFile(),"remove prior close state raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(combined,stream),"save close state raster");
        }
    }
    {
        HardwareArtwork artwork;NativePerformancePanel perf(artwork);perf.setSize(850,410);
        juce::var command;perf.dispatch=[&](const auto& q){command=q;};
        perf.start(true);const auto id=perf.requestId();
        check(perf.busy()&&command.getProperty("action",{})==juce::var("performanceBenchmark"),"native performance benchmark command");
        check(!perf.receive(juce::JSON::parse(R"JSON({"requestId":"other","state":"COMPLETE"})JSON"))&&perf.busy(),"foreign performance receipt ignored");
        auto receipt=juce::JSON::parse(R"JSON({"state":"COMPLETE","data":{"rows":[],"callback":{"calls":100}}})JSON");
        receipt.getDynamicObject()->setProperty("requestId",id);
        check(perf.receive(receipt)&&!perf.busy()&&perf.hasReport(),"native performance qualified completion");
        perf.start(false);receipt.getDynamicObject()->setProperty("requestId",perf.requestId());receipt.getDynamicObject()->setProperty("state","DEVICE_CHANGED");
        check(perf.receive(receipt)&&perf.hasReport(),"interrupted measurement preserves previous report");
        perf.reset();check(!perf.busy()&&!perf.hasReport(),"performance close clears observation state");
        constexpr auto midiSmall=midiWindowGeometry(false,760,600,780,625);
        constexpr auto midiWide=midiWindowGeometry(false,1600,900,1920,1080);
        constexpr auto midiQuick=midiWindowGeometry(true,760,600,780,625);
        static_assert(midiSmall.width==680&&midiSmall.height==455&&midiSmall.maxWidth==756);
        static_assert(midiWide.width==1024&&midiWide.height==630);
        static_assert(midiQuick.width==384&&midiQuick.height==202);
        NativeMidiPanel midi(artwork);midi.setSize(760,480);
        auto projection=juce::JSON::parse(R"JSON({"schema":"arsonmix.midi-projection.v1","session":"9007199254740993","context":"9","revision":"7","phase":"idle"})JSON");
        auto lease=midiAuxRequest(projection,"learn","12");check(lease.getProperty("expectedSessionId",{})==juce::var("9007199254740993")&&lease.getProperty("expectedMappingRevision",{})==juce::var("7"),"native MIDI exact lease");
        check(!midiAuxRequest(juce::var{},"learn","12").isObject()&&midiAuxRequest(juce::var{},"list","13").isObject(),"MIDI commands require accepted projection");
        const auto compact=juce::JSON::parse(R"({"channelId":"12","operation":"SET_FADER","insertId":""})");
        midi.setQuickLearnTarget(compact);midi.setSize(midiQuick.width,midiQuick.height-36);
        for(auto* child:midi.getChildren()){
            if(auto* button=dynamic_cast<juce::TextButton*>(child);button&&button->isVisible())
                check(button->getHeight()==UtilityMetrics::action&&midi.getLocalBounds().contains(button->getBounds()),
                      "compact MIDI Learn keeps full-height actions within the content area");
            if(auto* selector=dynamic_cast<juce::ComboBox*>(child);selector&&selector->isVisible())
                check(selector->getHeight()==UtilityMetrics::field&&midi.getLocalBounds().contains(selector->getBounds()),
                      "compact MIDI selector remains full height");
        }
        auto model=juce::JSON::parse(R"({"schema":"arsonmix.midi-projection.v1","session":"8","context":"9","revision":"7","phase":"idle","devices":[{"id":"offline","label":"Offline","connected":false,"enabled":false},{"id":"usb","label":"USB","connected":true,"enabled":true}],"targets":[{"id":"other","label":"Other","channelId":"11","operation":"SET_FADER","admitted":true},{"id":"fader","label":"Music Fader","channelId":"12","operation":"SET_FADER","admitted":true}]})");
        midi.receive(model);
        juce::var sent;
        midi.dispatch=[&](const juce::var& req){sent=req;};
        juce::Button* learnButton=nullptr;
        for(auto* c:midi.getChildren()){
            if(auto* table=dynamic_cast<juce::TableListBox*>(c))check(!table->isVisible(),"quick MIDI hides the advanced manager");
            if(auto* button=dynamic_cast<juce::Button*>(c);button&&button->getButtonText()=="LEARN")learnButton=button;
        }
        check(learnButton&&learnButton->isVisible()&&learnButton->isEnabled(),"quick MIDI chooses the connected controller");
        learnButton->onClick();
        check(sent.getProperty("action",{})==juce::var("learn")&&
              sent.getProperty("payload",{}).getProperty("device",{})==juce::var("usb")&&
              sent.getProperty("payload",{}).getProperty("target",{})==juce::var("fader"),
              "quick MIDI requests only the clicked accepted target");
        midi.ack(juce::JSON::parse(R"({"requestId":")"+sent.getProperty("requestId",{}).toString()+R"(","ok":true})"));
        model.getProperty("targets",{}).getArray()->remove(1);
        midi.receive(model);
        check(!learnButton->isEnabled(),"lost quick target never falls back to another fader");
        midi.setQuickLearnTarget({});midi.setSize(760,480);
        for(auto* c:midi.getChildren())
            if(auto* table=dynamic_cast<juce::TableListBox*>(c))check(table->isVisible(),"MIDI ribbon retains the full manager");

        midi.receive(projection);check(midi.createComponentSnapshot(midi.getLocalBounds()).isValid(),"native MIDI raster");
        probePrismPlayer();
        NativeSoundPadPanel pad(artwork);pad.setSize(460,450);
        auto state=juce::JSON::parse(R"JSON({"epoch":"9007199254740993","pads":[{"id":0,"generation":"9007199254740995","ready":true,"loaded":true}]})JSON");
        const auto trigger=soundPadTriggerRequest(state,0);
        check(trigger.isObject()&&trigger.getProperty("epoch",{})==juce::var("9007199254740993")&&trigger.getProperty("generation",{})==juce::var("9007199254740995"),"soundpad exact epoch and generation");
        state.getProperty("pads",{})[0].getDynamicObject()->setProperty("ready",false);
        check(!soundPadTriggerRequest(state,0).isObject()&&!soundPadTriggerRequest(state,20).isObject(),"unready or invalid pad cannot trigger");
        juce::Array<juce::var> pads;for(int i=0;i<20;++i){auto v=juce::var(new juce::DynamicObject());auto* o=v.getDynamicObject();o->setProperty("id",i);o->setProperty("generation","2");o->setProperty("label","Pad "+juce::String(i+1));o->setProperty("loaded",i<4);o->setProperty("ready",i<4);pads.add(v);}
        state.getDynamicObject()->setProperty("pads",juce::var(pads));pad.receive(state);
        {
            SoundPadGlyphAtlas atlas;for(const auto& glyph:soundPadGlyphSources)check(atlas.find(glyph.id)!=nullptr,"original SoundPad SVG glyph parses");
            check(atlas.find("unknown")==nullptr,"unknown SoundPad glyph rejected");
            for(const int h:{420,450,480,620}){
                pad.setSize(460,h);int count=0;
                for(auto* child:pad.getChildren()){
                    check(!child->getBounds().isEmpty()&&pad.getLocalBounds().contains(child->getBounds()),"SoundPad compact control geometry");
                    check(!child->getBounds().intersects(pad.statusBounds()),"SoundPad status isolated from controls");
                    if(auto* button=dynamic_cast<NativeSoundPadButton*>(child)){++count;check(button->hasGlyph(),"SoundPad icon available");}
                }
                check(count==20,"SoundPad 20 native icon pads");
            }
            pad.setSize(460,450);
        }
        perf.start(false);receipt.getDynamicObject()->setProperty("requestId",perf.requestId());receipt.getDynamicObject()->setProperty("state","COMPLETE");check(perf.receive(receipt),"performance raster receipt");
        const auto capture=[&](juce::Component& c,const char* name){
            for(auto* child:c.getChildren())if(child->isVisible())check(!child->getBounds().isEmpty()&&c.getLocalBounds().contains(child->getBounds()),"visible auxiliary control bounds");
            auto raster=c.createComponentSnapshot(c.getLocalBounds(),true,1.f);check(raster.isValid(),"auxiliary native raster");
            if(argc>1){auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile(name);check(!file.exists()||file.deleteFile(),"stale auxiliary raster");juce::FileOutputStream stream(file);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"auxiliary raster saved");}
        };
        NativePlayerPanel player(artwork);player.setSize(452,640);
        capture(perf,"native-aux-performance.png");capture(pad,"native-aux-soundpad.png");capture(player,"native-aux-player.png");player.setSize(410,516);capture(player,"native-aux-player-compact.png");capture(midi,"native-aux-midi.png");
    }
    {
        auto active=juce::JSON::parse(R"JSON({"driverReadbackStale":false,"open":true,"authorized":true,"deviceGeneration":42,"backend":"ASIO","captureDevice":"A","playbackDevice":"A"})JSON");
        auto library=juce::JSON::parse(R"JSON({"revision":7,"readOnly":false,"entries":[]})JSON");
        auto q=namedPresetRequest(active,library,true,"audioNamedProfileFile","OPEN",{});
        check(q.isObject()&&q.getProperty("side",{})==juce::var("output")&&q.getProperty("revision",{})==juce::var(7)&&q.getProperty("deviceGeneration",{})==juce::var(42)&&q.getProperty("requestId",{}).toString().startsWith("io-file-"),"named profile exact native lease");
        active.getDynamicObject()->setProperty("authorized",false);
        check(!namedPresetRequest(active,library,false,"audioNamedPatchEdit","SAVE",{}).isObject(),"named preset unauthorized rejected");
        active.getDynamicObject()->setProperty("authorized",true);
        library.getDynamicObject()->setProperty("readOnly",true);
        check(!namedPresetRequest(active,library,false,"audioNamedPatchEdit","SAVE",{}).isObject(),"named preset read-only preserved");
        HardwareArtwork presetArtwork;NativePanelLook presetLook;NativeNamedPresetPanel panel;panel.setArtwork(&presetArtwork);panel.setLookAndFeel(&presetLook);panel.setSize(572,313);panel.setVisible(true);
        juce::var request;panel.dispatch=[&](auto v){request=v;};panel.read();
        check(panel.busy()&&request.getProperty("action",{})==juce::var("audioNamedPatchRead"),"native named read dispatch");
        check(!panel.receive("arMixNamedPatchReadback",juce::JSON::parse(R"JSON({"requestId":"foreign"})JSON"))&&panel.busy(),"foreign receipt ignored");
        auto receipt=juce::var(new juce::DynamicObject());receipt.getDynamicObject()->setProperty("requestId",request.getProperty("requestId",{}));
        receipt.getDynamicObject()->setProperty("active",active);receipt.getDynamicObject()->setProperty("namedPatches",library);
        check(panel.receive("arMixNamedPatchReadback",receipt)&&!panel.busy(),"correlated named library readback");
        for(auto* child:panel.getChildren())check(!child->getBounds().isEmpty()&&panel.getLocalBounds().contains(child->getBounds()),"named preset controls fit panel");
        auto raster=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
        check(raster.isValid()&&raster.getWidth()==572&&raster.getHeight()==313,"named preset native raster");
        if(argc>1){
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-mixer-named-presets.png");
            check(!file.exists()||file.deleteFile(),"stale named preset raster");
            juce::FileOutputStream stream(file);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"named preset raster saved");
        }
    }
    auto p=MixerProjection::read(snapshot);check(p.has_value(),"canonical fixture");
    {
        auto offline=juce::JSON::parse(R"JSON({"schemaVersion":6,"workspaceGeneration":"4","graph":{"capabilities":{"callbackOwnsChannelIds":false}},"logicalMixer":{"schema":"arsonmix.native.logical-mixer.v1","authority":"LOGICAL_ONLY","physicalOutputAdmitted":false,"outputArmed":false,"readOnly":false,"graph":{"revision":"2","rosterRevision":"2","mainChannelId":"15","capabilities":{"callbackOwnsChannelIds":false,"supportedOps":["SET_FADER"]},"channels":[{"id":"1","name":"Saved Vocal","role":"INPUT","processingFormat":"MONO","primaryOutId":"15","controls":{"faderDb":-3,"pan":0,"mute":false,"solo":false},"inserts":[]},{"id":"15","name":"Main","role":"MAIN","processingFormat":"STEREO","controls":{"faderDb":0,"pan":0,"mute":true,"solo":false},"inserts":[]}],"edges":[{"edgeId":"1","from":"1","to":"15","gainLinear":1,"enabled":true,"sendEnabled":true,"primaryOutput":true,"tap":"SPLIT_PRE","tapStage":"PRE_FADER"}]}}})JSON");
        auto q=MixerProjection::read(offline);
        check(q&&q->logicalOnly&&!q->admitted&&q->channels.size()==2&&!q->allows(*q->find(1),"SET_FADER"),"actual logical schema read-only projection");
        check(q->find(1)->peakL==-60&&q->edges.front().tap=="PRE_FADER","offline never invents PCM or legacy PRE tap");
        NativeMixerBank bank;bank.setVisible(true);bank.setSize(626,866);bank.acceptSnapshot(offline);
        check(bank.visibleStrips()==2&&bank.logicalOnly(),"offline workspace rendered as native strips");
        {
            // Exercise the parent hit route used when a JUCE button is
            // disabled. No host graph mutation should occur on right-click.
            struct ContextWindow final:juce::Component{} window;
            window.setSize(626,866);
            NativeMixerBank offlineBank;offlineBank.setBounds(window.getLocalBounds());
            window.addAndMakeVisible(offlineBank);
            window.addToDesktop(juce::ComponentPeer::windowIsTemporary);
            window.setVisible(true);offlineBank.acceptSnapshot(offline);
            NativeMixerStrip* strip=nullptr;
            for(auto* child:offlineBank.getChildren())
                if(auto* c=dynamic_cast<NativeMixerStrip*>(child);c&&c->identity()==1)strip=c;
            check(strip&&offlineBank.isShowing(),"offline context peer");
            std::vector<juce::String> hits;
            strip->onControlMenu=[&](std::uint64_t id,juce::String op,juce::Point<int>){
                check(id==1,"context retains stable strip identity");hits.push_back(op);
            };
            const auto keyRow=strip->row(Row::keys).reduced(5,5);
            const int w=(keyRow.getWidth()-8)/3;
            const auto effect=strip->row(Row::effects).reduced(7,4).removeFromTop(24).removeFromRight(24);
            for(const auto point:{strip->row(Row::fader).getCentre(),
                                  juce::Point<int>{keyRow.getX()+w/2,keyRow.getCentreY()},
                                  juce::Point<int>{keyRow.getX()+w+4+w/2,keyRow.getCentreY()},
                                  juce::Point<int>{keyRow.getRight()-w/2,keyRow.getCentreY()},
                                  effect.getCentre()}){
                const auto pos=point.toFloat();
                const auto time=juce::Time::getCurrentTime();
                const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
                strip->mouseDown(juce::MouseEvent(mouse,pos,juce::ModifierKeys::rightButtonModifier,
                    0,0,0,0,0,strip,strip,time,pos,time,1,false));
            }
            check(hits==std::vector<juce::String>{"SET_FADER","SET_MUTE","SET_SOLO","SET_PFL","SET_FX_RACK_BYPASS"},
                  "offline parent context hit routes all five controls once");
            window.removeFromDesktop();
        }

        auto* logical=offline.getProperty("logicalMixer",{}).getDynamicObject();
        auto* capabilities=logical->getProperty("graph").getProperty("capabilities",{}).getDynamicObject();
        capabilities->setProperty("supportedOps",juce::var(juce::Array<juce::var>{"SET_FADER","SET_PROCESSING_FORMAT"}));
        const auto token=juce::Uuid().toDashedString().toLowerCase();
        logical->setProperty("workspaceToken",token);logical->setProperty("revision","2");
        q=MixerProjection::read(offline);
        check(q&&q->logicalOnly&&!q->admitted&&q->allows(*q->find(1),"SET_FADER"),"valid logical authority enables offline fader");
        MixerIntentGate edit;
        auto request=edit.begin(*q,1,"SET_FADER",-6.,10.);
        check(request.isObject()&&request.getProperty("workspaceToken",{})==juce::var(token)&&request.getProperty("operation",{}).toString()=="SET_FADER"&&request.getProperty("deviceEpoch",{}).isVoid(),"logical request not physical");
        auto ack=juce::var(new juce::DynamicObject());
        ack.getDynamicObject()->setProperty("requestId",request.getProperty("requestId",{}));
        ack.getDynamicObject()->setProperty("revision","3");ack.getDynamicObject()->setProperty("status","ACCEPTED");ack.getDynamicObject()->setProperty("physicalOutputAdmitted",false);
        check(edit.acceptAck(ack),"logical ACK correlated");
        edit.observe(*q,20.);check(edit.pending.has_value(),"old logical readback does not complete");
        auto changed=*q;changed.revision=3;changed.roster=3;
        for(auto& c:changed.channels)if(c.id==1)c.db=-6.;
        edit.observe(changed,30.);check(!edit.pending&&edit.status=="Accepted","logical commit waits for matching readback");
        request=edit.begin(changed,1,"SET_FADER",-8.,40.);
        changed.logicalToken=juce::Uuid().toDashedString().toLowerCase();
        edit.observe(changed,50.);check(!edit.pending&&edit.status!="Accepted","workspace switch invalidates logical edit");
        juce::var submitted;
        bank.onIntent=[&](auto value){submitted=std::move(value);};
        bank.acceptSnapshot(offline);
        NativeMixerStrip* inputStrip=nullptr;
        for(auto* child:bank.getChildren())
            if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);strip&&strip->identity()==1)inputStrip=strip;
        auto* key=inputStrip?dynamic_cast<juce::TextButton*>(inputStrip->findChildWithID("processing-format")):nullptr;
        check(key&&key->isVisible()&&key->isEnabled()&&key->getButtonText()=="M","native logical M/ST is a real accessible input key");
        key->onClick();
        check(submitted.getProperty("operation",{})==juce::var("SET_PROCESSING_FORMAT")&&
              key->getButtonText()=="M"&&!key->isEnabled(),"M/ST sends one real request without an optimistic face");
        auto receipt=juce::var(new juce::DynamicObject());
        receipt.getDynamicObject()->setProperty("requestId",submitted.getProperty("requestId",{}));
        receipt.getDynamicObject()->setProperty("status","ACCEPTED");
        receipt.getDynamicObject()->setProperty("revision","3");
        receipt.getDynamicObject()->setProperty("physicalOutputAdmitted",false);
        check(bank.acceptAck(receipt)&&key->getButtonText()=="M","ACK does not paint ST");
        logical->setProperty("revision","3");
        const auto graph=logical->getProperty("graph");
        graph.getDynamicObject()->setProperty("revision","3");
        graph.getProperty("channels",{}).getArray()->getReference(0).getDynamicObject()->setProperty("processingFormat","STEREO");
        bank.acceptSnapshot(offline);
        check(key->getButtonText()=="ST"&&key->isEnabled(),"real accepted format readback updates the native key");
        offline.getProperty("logicalMixer",{}).getDynamicObject()->setProperty("outputArmed",true);
        check(!MixerProjection::read(offline),"reject forged logical output authority");
    }
    {
        // Same primary host component as the Windows FIELD, no fake browser
        // state and no extra engine: exercise exclusive renderer visibility.
        juce::Component compatibility;
        NativeMixerHostSurface host(compatibility,[](auto){});
        host.setSize(1440,900);host.setVisible(true);
        check(!compatibility.isVisible()&&!host.nativeSurface().isVisible(),"no compatibility surface before native selection");
        host.showNative(true);
        check(!compatibility.isVisible()&&host.nativeSurface().isVisible(),"native primary exclusive");
        // Render the real footer at the same widths used by the responsive
        // host. A fixture explicitly supplies example identities; the actual
        // application passes its compiled stamp. The right lane must render
        // the complete glyph raster even when status text is long.
        for(const auto& stamp:juce::StringArray{"v0.5.0-beta.13","v0.5.0-dev+g01234567"}){
            for(int width:{555,720,960,1440,1920}){
                const int height=NativeMixerBank::statusHeight;
                juce::Image painted(juce::Image::RGB,width,height,true),
                            expected(juce::Image::RGB,width,height,true);
                juce::Graphics actual(painted),ref(expected);
                host.nativeSurface().routingBank().drawStatusFooter(actual,{0,0,width,height},stamp);
                const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f,false,true);
                const int laneWidth=juce::GlyphArrangement::getStringWidthInt(font,stamp)+12;
                const auto lane=juce::Rectangle<int>{0,0,width,height}.reduced(11,0).removeFromRight(laneWidth);
                ref.setColour(juce::Colour(0xff292b2c));ref.fillRect(lane);
                ref.setFont(font);ref.setColour(juce::Colour(0xffc1d6dc));
                ref.drawText(stamp,lane,juce::Justification::centredRight,false);
                int lit=0;
                for(int y=lane.getY()+1;y<lane.getBottom();++y)
                    for(int x=lane.getX();x<lane.getRight();++x){
                        const auto pixel=painted.getPixelAt(x,y);
                        check(pixel==expected.getPixelAt(x,y),"native build identity complete, disjoint footer raster");
                        if(pixel.getRed()>100)++lit;
                    }
                check(lit>12,"native build identity is visible at compact and desktop widths");
            }
        }
        const auto findButton=[&](const juce::String& label)->juce::Button*{
            const auto find=[&](const auto& self,juce::Component& node)->juce::Button*{
                for(auto* c:node.getChildren()){
                    if(auto* b=dynamic_cast<juce::Button*>(c);b&&(b->getButtonText()==label||b->getComponentID()==label))return b;
                    if(auto* b=self(self,*c))return b;
                }
                return nullptr;
            };
            return find(find,host);
        };
        auto* mode=findButton("RETURN TO NATIVE MIXER");
        auto* resume=findButton("Resume audio");
        check(mode&&!mode->isVisible()&&resume&&!resume->isVisible()&&!findButton("!"),
              "normal mixer has no global stop button and no recovery prompt");
        int resumed=0;host.onResumeAudio=[&]{++resumed;};
        const auto source=juce::Desktop::getInstance().getMainMouseSource();
        const auto time=juce::Time::getCurrentTime();
        resume->onClick();check(resumed==0,"no recovery command in normal playback");
        host.setOutputState(false,false,false,true);
        check(resume->isVisible()&&resume->isEnabled(),"explicit hold exposes recovery");
        const auto position=resume->getLocalBounds().getCentre().toFloat();
        const auto event=[&](juce::ModifierKeys mods){return juce::MouseEvent(source,position,mods,0,0,0,0,0,resume,resume,time,position,time,1,false);};
        auto& resumeComponent=static_cast<juce::Component&>(*resume);
        resumeComponent.mouseDown(event(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        resumeComponent.mouseUp(event({}));
        check(resumed==1&&resume->isVisible(),"one explicit resume; stays available pending real readback");
        host.setOutputState(true,false,false,false);
        host.showNative(false);
        check(compatibility.isVisible()&&!host.nativeSurface().isVisible()&&!resume->isVisible(),"explicit compatibility; no stranded recovery button");
        host.showNative(true);
        check(!compatibility.isVisible()&&host.nativeSurface().isVisible()&&!resume->isVisible(),"verified MAIN hides recovery");
        int browserCommand=-1;
        juce::String browserShortcut;
        bool browserOpen=false;
        host.onBrowser=[&](int action){browserCommand=action;};
        host.onBrowserShortcut=[&](const char* url){browserShortcut=url;};
        host.browserVisible=[&]{return browserOpen;};
        for(int w:{555,680,720,960,1049,1050,1440,1680,1920}){
            host.setSize(w,900);
            const auto mixer=host.nativeSurface().getBounds();
            check(mixer.getY()==34,"one compact title row at every supported width");
            const auto& bank=host.nativeSurface().routingBank();
            const auto firstRow=host.getLocalArea(&bank,juce::Rectangle<int>(0,bank.stripDeckTop(),1,1));
            check(firstRow.getY()>=host.browserRibbonBottom()&&firstRow.getY()<=host.browserRibbonBottom()+1,
                "scaled channel deck starts immediately below the unscaled ribbon");
            std::vector<juce::Rectangle<int>> controls;
            for(auto* child:host.getChildren())if(auto* b=dynamic_cast<juce::Button*>(child))if(b->isVisible()&&b->getY()<mixer.getY()){
                const auto bounds=b->getBounds();
                check(!bounds.isEmpty()&&host.getLocalBounds().contains(bounds)&&bounds.getBottom()<=mixer.getY(),"header controls remain inside native header");
                check(bounds.getCentreY()==mixer.getY()/2,"all titlebar controls share the visual centre axis");
                for(const auto& prev:controls)check(!prev.intersects(bounds),"header controls never overlap");
                controls.push_back(bounds);
            }
            const auto available=w-129-3*(w<=1000?30:34)-3*28-NativeWorkflowTab::overlap;
            const bool wide=showWideWorkflows(available),compactRecord=showCompactRecordTab(available);
            const auto total=wide?9u:compactRecord?5u:4u;
            check(controls.size()==total+7u,"responsive tabs, app menu, captions and all three header shortcuts");
            std::vector<juce::Rectangle<int>> lenses;
            std::vector<std::pair<int,juce::String>> ordered;
            for(auto* child:host.getChildren())if(auto* tab=dynamic_cast<NativeWorkflowTab*>(child);tab&&tab->isVisible()){
                lenses.push_back(tab->faceBounds());ordered.emplace_back(tab->getX(),tab->getButtonText());
            }
            std::sort(ordered.begin(),ordered.end());
            juce::StringArray names;
            for(const auto& item:ordered)names.add(item.second);
            const auto expected=wide?juce::StringArray{"Mixer","Browser","Audio I/O","Effects","Routing","Scenes","Player","Record","DLMS"}:
                compactRecord?juce::StringArray{"Mixer","Browser","Audio I/O","Record","DLMS"}:
                juce::StringArray{"Mixer","Browser","Audio I/O","DLMS"};
            check(names==expected,"exact responsive workflow display order and captions");
            std::sort(lenses.begin(),lenses.end(),[](const auto& a,const auto& b){return a.getX()<b.getX();});
            check(lenses.size()==total,"desktop or compact workflow lenses match the available header");
            for(std::size_t i=1;i<lenses.size();++i){
                check(lenses[i-1].getRight()-lenses[i].getX()==22,"tab lenses overlap by 22px; hit boxes remain disjoint");
                if(w==1920)check(lenses[i].getWidth()==126&&lenses[i].getX()-lenses[i-1].getX()==104,"WebView desktop lens pitch");
            }
        }
        auto* tab=dynamic_cast<NativeWorkflowTab*>(findButton("Browser"));
        auto* open=findButton("Show Browser");
        auto* playerShortcut=findButton("Player");
        auto* matrixButton=findButton("Matrix");
        auto* mixerTab=findButton("Mixer");
        auto* rackTab=findButton("Effects");
        auto* fxManagerRibbon=findButton("mixer.workflow.fx.plugins");
        check(tab&&open&&playerShortcut&&matrixButton&&mixerTab&&rackTab&&fxManagerRibbon,"canonical workflow labels");
        int requestedMoves=0;
        host.onWindow=[&](NativeMixerHostSurface::WindowCommand command){
            check(command==NativeMixerHostSurface::WindowCommand::beginMove,"tab drag requests a window move only");
            ++requestedMoves;
        };
        const auto tabOrigin=tab->getLocalBounds().getCentre().toFloat();
        const auto tabMouse=[&](float dx,bool held){
            const auto modifiers=held?juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier):juce::ModifierKeys{};
            return juce::MouseEvent(source,tabOrigin.translated(dx,0.f),modifiers,0,0,0,0,0,
                                    tab,tab,time,tabOrigin,time,1,dx>=5.f);
        };
        tab->mouseDown(tabMouse(0.f,true));
        tab->mouseDrag(tabMouse(4.f,true));
        check(requestedMoves==0,"sub-threshold movement does not start a window drag");
        tab->mouseDrag(tabMouse(5.f,true));
        tab->mouseDrag(tabMouse(10.f,true));
        tab->mouseUp(tabMouse(10.f,false));
        check(requestedMoves==1&&mixerTab->getToggleState()&&!tab->getToggleState(),
              "dragging an inactive tab moves once and never changes the workflow");
        tab->mouseDown(tabMouse(0.f,true));
        tab->mouseUp(tabMouse(0.f,false));
        check(tab->getToggleState()&&requestedMoves==1,"a plain click after drag still selects the tab");
        mixerTab->onClick();
        auto* filter=findButton("All");
        auto* add=findButton("+ Audio Track");
        auto* global=findButton("FX");
        check(filter&&add&&global,"desktop filter, + Audio Track and global FX are real ribbon controls");
        check(global->getBounds()==juce::Rectangle<int>(342,5,58,28)&&
              filter->getBounds()==juce::Rectangle<int>(482,5,89,28)&&
              add->getBounds()==juce::Rectangle<int>(579,5,105,28),"approved desktop ribbon anchors and compact button height");
        auto* bankPrev=findButton("<");
        auto* bankNext=findButton(">");
        check(bankPrev&&bankNext&&bankPrev->getBounds()==juce::Rectangle<int>(13,5,28,28)&&
              bankNext->getBounds()==juce::Rectangle<int>(164,5,28,28),
              "bank chevrons retain centred square bounds instead of stretching to tab height");
        // A nested child can keep its own visible flag even when its
        // workflow parent is hidden. Judge the complete host ancestry.
        const auto shownInHost=[&](const juce::Component* c){
            for(;c&&c!=&host;c=c->getParentComponent())if(!c->isVisible())return false;
            return c==&host;
        };
        check(mixerTab->getToggleState()&&filter->isVisible()&&!shownInHost(open)&&!shownInHost(matrixButton),"default native Mixer workflow only");
        tab->onClick();
        check(tab->getToggleState()&&shownInHost(open)&&!filter->isVisible()&&!shownInHost(matrixButton)&&!mixerTab->getToggleState()
            &&!compatibility.isVisible()&&host.nativeSurface().isVisible(),"Browser tools leave the SVG mixer body visible");
        check(browserCommand<0&&browserShortcut.isEmpty(),"selecting Browser never navigates or starts audio");
        open->onClick();check(browserCommand==0,"Show Browser restores the retained page");
        browserOpen=true;host.refreshBrowserRibbon();
        check(open->getButtonText()=="Hide Browser"&&open->getToggleState(),"lit toggle follows actual Browser visibility");
        browserCommand=-1;
        open->onClick();check(browserCommand==0,"Hide Browser requests only visibility toggle, not stop or presentation mute");
        browserOpen=false;host.refreshBrowserRibbon();
        check(open->getButtonText()=="Show Browser"&&!open->getToggleState(),
              "Hidden Browser clears the light without dispatching a playback action");
        auto* browserTransport=findButton("Play / Pause");
        check(browserTransport&&shownInHost(browserTransport)&&browserTransport->isEnabled(),
              "Browser transport stays reachable while the Browser surface is hidden");
        check(browserTransport->getWidth()==browserTransport->getHeight()&&
              dynamic_cast<prism::OpticalKey*>(browserTransport),"Browser Play/Pause uses a square optical key");
        browserCommand=-1;
        browserTransport->onClick();
        check(browserCommand==4&&!browserOpen&&open->getButtonText()=="Show Browser",
              "hidden Browser Play/Pause dispatches media only, without showing the Browser");
        host.setBrowserTransportFeedback("Browser paused");
        check(browserTransport->getTooltip()=="Browser paused",
              "Browser readback is accessible even with no visible Browser viewport");
        host.setBrowserTransportFeedback({});
        findButton("Spotify")->onClick();
        check(browserShortcut=="https://open.spotify.com/","music shortcut uses the existing Browser workspace");
        auto* suno=findButton("Suno");
        check(suno&&shownInHost(suno),"Suno is in the Browser ribbon");
        const int previousBrowserCommand=browserCommand;
        suno->onClick();
        check(browserShortcut=="https://suno.com/"&&browserCommand==previousBrowserCommand,
              "Suno opens in the same workspace without issuing a playback or visibility command");
        auto* recordTab=findButton("Record");
        auto body=NativeMixerHostSurface::BodyWorkspace::mixer;
        host.onBodyWorkspace=[&](auto next){body=next;};
        check(recordTab&&shownInHost(recordTab),"Record is a real tab at desktop width");
        host.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        host.setVisible(true);
        check(host.nativeActive(),"Record interaction uses an active native window");
        recordTab->onClick();
        check(body==NativeMixerHostSurface::BodyWorkspace::record&&recordTab->getToggleState(),
              "Record selects the existing Audio Editor workspace");
        host.recordClosed();
        check(mixerTab->getToggleState()&&!recordTab->getToggleState(),
              "Closing Record returns the selected tab to Mixer");
        host.removeFromDesktop();
        rackTab->onClick();
        check(rackTab->getToggleState()&&!shownInHost(open)&&fxManagerRibbon->isVisible()&&shownInHost(playerShortcut),
            "Effects tools replace Browser tools while Player remains available from titlebar");
        findButton("Routing")->onClick();
        check(shownInHost(matrixButton)&&!fxManagerRibbon->isVisible(),"Routing only shows routing tools");
        {
            juce::DocumentWindow owner("Routing desktop fixture",juce::Colour(0xff292c2f),0,true);
            NativeMixerSurface surface;
            owner.setContentNonOwned(&surface,false);
            const auto area=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
            owner.setBounds(area.withSizeKeepingCentre(420,350));
            owner.setVisible(true);
            const auto lookup=[](const juce::String& title)->juce::DocumentWindow*{
                auto& desktop=juce::Desktop::getInstance();
                for(int i=0;i<desktop.getNumComponents();++i)
                    if(auto* w=dynamic_cast<juce::DocumentWindow*>(desktop.getComponent(i));w&&w->getName()==title)return w;
                return nullptr;
            };
            surface.openRouting();
            auto* matrix=lookup("Routing Matrix");
            check(matrix&&matrix->isShowing()&&matrix->isOnDesktop()&&matrix->getPeer()!=owner.getPeer()
                  &&dynamic_cast<NativeRoutingMatrix*>(matrix->getContentComponent()),"routing opens a distinct desktop peer");
            matrix->setTopLeftPosition(owner.getRight()+12,area.getY()+12);
            const auto placement=matrix->getBounds();
            check(matrix->getX()>owner.getRight(),"routing can occupy screen space outside the mixer");
            surface.openLogical();
            auto* logical=lookup("Logical I/O");
            check(logical&&logical->isShowing()&&logical->isOnDesktop()&&logical->getPeer()!=owner.getPeer()
                  &&dynamic_cast<NativeLogicalIoPanel*>(logical->getContentComponent())&&!matrix->isVisible(),
                  "logical ports open their own modeless peer");
            logical->setTopLeftPosition(owner.getRight()+12,area.getY()+45);
            check(logical->getX()>owner.getRight(),"logical ports can move beyond mixer");
            logical->closeButtonPressed();
            surface.openRouting();
            check(matrix->isVisible()&&matrix->getBounds()==placement,"same routing peer restores reachable placement after close");
            surface.closeRouting();owner.clearContentComponent();
        }
        auto* scenes=findButton("Scenes");
        auto* showLibrary=findButton("Browse Shows");
        check(scenes&&showLibrary&&!showLibrary->isVisible(),"native Show Library has a dedicated Scenes command");
        scenes->onClick();
        check(showLibrary->isVisible()&&!compatibility.isVisible()&&!shownInHost(matrixButton),
            "Scenes exposes the native Show Library and no Compatibility WebView");
        mixerTab->onClick();
        check(mixerTab->getToggleState()&&!shownInHost(matrixButton),"Mixer ribbon restored");
        if(argc>1){
            const auto root=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getParentDirectory();
            for(auto w:{768,1440}){
                host.setSize(w,320);
                const auto raster=host.createComponentSnapshot({0,0,w,116},true,1.f);
                const auto selectedTab=raster.getPixelAt(mixerTab->getX()+9,mixerTab->getY()+8);
                const auto cyanRail=raster.getPixelAt(w/2,33);
                check(selectedTab.getBlue()>160&&selectedTab.getRed()<100&&cyanRail==juce::Colour(0xff2fa9c8),
                    "shipped WebView cyan active tab and continuous titlebar rail");
                const auto file=root.getChildFile("native-workflow-header-"+juce::String(w)+".png");
                check(!file.exists()||file.deleteFile(),"old workflow raster");
                juce::FileOutputStream stream(file);
                check(raster.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"actual compact/desktop workflow raster");
            }
        }
    }
    {
        MixerProjection projection;
        const auto monitor=juce::JSON::parse(R"JSON({"secondaryMainReady":true,"secondaryMainEndpoint":"Test MON","physicalBusSecondaryArmed":true})JSON");
        check(mixerMainMonitorLabel(projection,monitor)=="None","unadmitted workspace cannot show active MON");
        projection.admitted=true;
        check(mixerMainMonitorLabel(projection,monitor)=="Test MON","MON label reads admitted endpoint");
        monitor.getDynamicObject()->setProperty("physicalBusSecondaryArmed",false);
        check(mixerMainMonitorLabel(projection,monitor).startsWith("Test MON")&&
              mixerMainMonitorLabel(projection,monitor).endsWith("muted"),"prepared MON never paints active");
        monitor.getDynamicObject()->setProperty("secondaryOutputFault",true);
        check(mixerMainMonitorLabel(projection,monitor)=="Needs attention","verified MON failure is local to its field");
    }
    {
        const auto inventory=juce::JSON::parse(R"JSON({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"deviceGeneration":42,"open":true,"backend":"ASIO","captureDevice":"A","playbackDevice":"A","inputNames":["Mic","Line","Mic","Loopback"],"outputNames":["Out 1","Out 2","Out 3","Out 4"],"enabledInputs":[0,3],"enabledOutputs":[2,3]},"types":[{"name":"ASIO","separate":false,"inputs":["A","B"],"outputs":["A","B"]}]})JSON");
        const auto same=nativeDeviceRequest(inventory,"ASIO","A","A",48000,256,"native-io-test");
        check(same.isObject()&&same.getProperty("expectedDeviceGeneration",{})==juce::var(42),"native I/O exact generation");
        const auto config=same.getProperty("config",{});
        check(config.getProperty("enabledInputs",{}).size()==4&&config.getProperty("enabledOutputs",{}).size()==4&&config.getProperty("enableAllDevicePins",{})==juce::var(true),"native I/O requests all inspected pins, including duplicate names");
        check(!nativeDeviceRequest(inventory,"ASIO","A","B",48000,256,"bad").isObject(),"duplex mismatch rejected");
        const auto next=nativeDeviceRequest(inventory,"ASIO","B","B",48000,256,"new");
        check(next.isObject()&&next.getProperty("config",{}).getProperty("sampleRate",{})==juce::var(0.)&&next.getProperty("config",{}).getProperty("enabledOutputs",{}).getArray()->isEmpty(),"new endpoint discovers its own pins without reusing the previous endpoint indices");
        {
            const juce::String driver("Asio4All v2");
            auto aggregate=inventory.clone();
            auto* active=aggregate.getProperty("active",{}).getDynamicObject();
            active->setProperty("captureDevice",driver);
            active->setProperty("playbackDevice",driver);
            const auto types=juce::JSON::parse(R"JSON([{"name":"ASIO","separate":false,
                "inputs":["A","Asio4All v2"],"outputs":["A","Asio4All v2"]}])JSON");
            aggregate.getDynamicObject()->setProperty("types",types);
            const auto existing=nativeDeviceRequest(aggregate,"ASIO",driver,driver,48000,512,"asio4all-format");
            const auto existingConfig=existing.getProperty("config",{});
            check(existing.isObject()&&existingConfig.getProperty("enableAllDevicePins",{})==juce::var(false)&&
                existingConfig.getProperty("enabledInputs",{})==active->getProperty("enabledInputs")&&
                existingConfig.getProperty("enabledOutputs",{})==active->getProperty("enabledOutputs")&&
                existingConfig.getProperty("bufferSize",{})==juce::var(512),
                "ASIO4ALL format Apply carries exact accepted noncontiguous pins without expanding endpoints");
            active->setProperty("enabledInputs",juce::var(juce::Array<juce::var>{}));
            const auto noCapture=nativeDeviceRequest(aggregate,"ASIO",driver,driver,48000,512,"asio4all-no-capture");
            check(noCapture.isObject()&&noCapture.getProperty("config",{}).getProperty("enabledInputs",{}).size()==0,
                "ASIO4ALL format Apply preserves intentionally inactive inputs");
            active->setProperty("enabledOutputs",juce::var(juce::Array<juce::var>{2}));
            const auto repair=nativeDeviceRequest(aggregate,"ASIO",driver,driver,48000,512,"asio4all-recover");
            const auto repairConfig=repair.getProperty("config",{});
            check(repair.isObject()&&repairConfig.getProperty("recoverDefaultOutputPins",{})==juce::var(true)&&
                repairConfig.getProperty("enabledInputs",{}).isArray()&&repairConfig.getProperty("enabledInputs",{}).size()==0&&
                repairConfig.getProperty("enabledOutputs",{}).isVoid()&&repairConfig.getProperty("enableAllDevicePins",{})==juce::var(false),
                "ASIO4ALL partial output Apply is dispatched for same-driver default recovery, preserving inactive capture");
            active->setProperty("open",false);
            const auto first=nativeDeviceRequest(aggregate,"ASIO",driver,driver,48000,512,"asio4all-new");
            const auto firstConfig=first.getProperty("config",{});
            check(first.isObject()&&firstConfig.getProperty("enableAllDevicePins",{})==juce::var(false)&&
                firstConfig.getProperty("enabledOutputs",{}).size()==0&&firstConfig.getProperty("bufferSize",{})==juce::var(0),
                "first ASIO4ALL open uses driver defaults without an all-pins reopen");
        }
        const auto modes=juce::JSON::parse(R"JSON([{"name":"Windows Audio","separate":true,
            "inputs":["Virtual Cable","Logi Mic"],"outputs":["Virtual Cable","Logi Speakers"]},
            {"name":"Windows Audio (Low Latency Mode)","separate":true,
            "inputs":["Logi Mic"],"outputs":["Logi Speakers"]}])JSON");
        const auto shared=carryWindowsAudioEndpoints(modes,"Windows Audio",true,"Logi Mic","Logi Speakers");
        check(shared&&shared->capture=="Logi Mic"&&shared->playback=="Logi Speakers",
            "changing WASAPI mode keeps both matching device choices, not first-listed Virtual Cable or None");
        const auto lowLatency=carryWindowsAudioEndpoints(modes,"Windows Audio (Low Latency Mode)",true,juce::String{},"Logi Speakers");
        check(lowLatency&&lowLatency->capture.isEmpty()&&lowLatency->playback=="Logi Speakers",
            "intentional output-only choice stays output-only across Windows Audio modes");
        const auto modeInventory=inventory.clone();
        modeInventory.getDynamicObject()->setProperty("types",modes);
        auto pickerInventory=modeInventory.clone();
        auto* pickerActive=pickerInventory.getProperty("active",{}).getDynamicObject();
        pickerActive->setProperty("backend","Windows Audio");
        pickerActive->setProperty("captureDevice","Logi Mic");
        pickerActive->setProperty("playbackDevice","Logi Speakers");
        const auto picker=quickMainOutputChoices(pickerInventory);
        check(picker.size()==2&&picker[0].capture=="Logi Mic"&&picker[1].capture=="Logi Mic",
            "MAIN OUT picker changes playback without silently changing the microphone");
        pickerActive->setProperty("captureDevice","Unavailable mic");
        check(quickMainOutputChoices(pickerInventory).empty(),
            "MAIN OUT picker does not silently replace a selected missing microphone");
        const auto retained=mainOutputIdentity(pickerInventory.getProperty("active",{}));
        const auto pinned=pinnedMainOutput(retained,quickMainOutputChoices(pickerInventory));
        check(pinned&&pinned->playback=="Logi Speakers"&&pinned->capture=="Unavailable mic",
            "MAIN retains the exact selected route for display even when the catalog cannot reapply it");
        check(!pinnedMainOutput(retained,{retained})&&!pinnedMainOutput({},{}),
            "MAIN never duplicates a selectable route or invents a device");
        const auto request=nativeDeviceRequest(modeInventory,shared->backend,shared->capture,shared->playback,48000,256,"mode-change");
        const auto modeConfig=request.getProperty("config",{});
        check(request.isObject()&&modeConfig.getProperty("captureDevice",{}).toString()=="Logi Mic"&&
            modeConfig.getProperty("enabledInputs",{}).getArray()->isEmpty()&&
            modeConfig.getProperty("sampleRate",{})==juce::var(0.),
            "same endpoints across backends reach canonical Apply without old pin numbers or clocks");
        check(!carryWindowsAudioEndpoints(modes,"Windows Audio",true,"Removed Mic","Logi Speakers")&&
            !carryWindowsAudioEndpoints(modes,"Windows Audio",false,"Logi Mic","Logi Speakers"),
            "a missing microphone or non-separate backend does not fabricate endpoint continuity");
        auto partial=juce::JSON::parse(R"JSON({"driverReadbackStale":false,"active":{"driverReadbackStale":false,"deviceGeneration":42,"open":true,"backend":"Windows Audio","captureDevice":"","playbackDevice":"Logi Speakers","audioPathCode":"OUTPUT_PINS_MISSING","outputNames":["Left","Right"],"enabledInputs":[],"enabledOutputs":[0]},"types":[{"name":"Windows Audio","separate":true,"inputs":[],"outputs":["Logi Speakers"]}]})JSON");
        for(const auto pins:{juce::var(juce::Array<juce::var>{0}),juce::var(juce::Array<juce::var>{})}){
            partial.getProperty("active",{}).getDynamicObject()->setProperty("enabledOutputs",pins);
            const auto repair=nativeDeviceRequest(partial,"Windows Audio","","Logi Speakers",48000,256,"stereo-recover");
            const auto repairConfig=repair.getProperty("config",{});
            check(repair.isObject()&&repair.getProperty("expectedDeviceGeneration",{})==juce::var(42)&&
                repairConfig.getProperty("captureDevice",{}).toString().isEmpty()&&
                repairConfig.getProperty("playbackDevice",{})==juce::var("Logi Speakers")&&
                repairConfig.getProperty("useStereoPlayback",{})==juce::var(true)&&
                repairConfig.getProperty("enabledOutputs",{}).isVoid()&&repairConfig.getProperty("enableAllDevicePins",{})==juce::var(false),
                "Apply repairs exact output-only WASAPI endpoint with missing active stereo pins");
        }
        auto mono=partial.clone();
        mono.getProperty("active",{}).getDynamicObject()->setProperty("outputNames",juce::Array<juce::var>{"Mono"});
        check(!nativeDeviceRequest(mono,"Windows Audio","","Logi Speakers",48000,256,"mono").isObject(),
            "known mono-only endpoint cannot fabricate a stereo route");
        auto stale=inventory.clone();stale.getDynamicObject()->setProperty("driverReadbackStale",true);
        check(!nativeDeviceRequest(stale,"ASIO","A","A",48000,256,"stale").isObject(),"stalled driver cannot admit Apply");
    }
    {
        auto live=snapshot.clone();
        auto* root=live.getDynamicObject();
        root->setProperty("mixerSession",juce::JSON::parse(R"JSON({"authority":"CHANNEL_ID","deviceEpoch":"91"})JSON"));
        root->setProperty("device",juce::JSON::parse(R"JSON({"epoch":"91","backend":"ASIO","playbackDevice":"A","outputArmed":false,"enabledInputs":[0,1,3],"enabledOutputs":[0,1,2,3,4,5,6,7],"inputEndpoints":[{"port":0,"label":"L","active":true},{"port":1,"label":"R","active":true},{"port":3,"label":"Vocal","active":true},{"port":4,"label":"Unverified","active":true}],"outputEndpoints":[{"port":0,"label":"Main L","active":true},{"port":1,"label":"Main R","active":true},{"port":2,"label":"Monitor L","active":true},{"port":3,"label":"Monitor R","active":true},{"port":4,"label":"Ext L","active":true},{"port":5,"label":"Ext R","active":true},{"port":6,"label":"Reserved L","active":true},{"port":7,"label":"Reserved R","active":true}]})JSON"));
        root->setProperty("physicalMainOutputs",juce::JSON::parse("[0,1]"));
        root->setProperty("physicalMonitorOutputs",juce::JSON::parse("[2,3]"));
        root->setProperty("logicalOutputRegistry",juce::JSON::parse(R"JSON({"ports":[{"bound":true,"playback":"A","backend":"ASIO","left":6,"right":7}]})JSON"));
        root->setProperty("externalOutputs",juce::JSON::parse("[]"));
        auto current=MixerProjection::read(live);check(current.has_value(),"physical projection fixture");
        const auto id=9007199254740993ULL;
        const auto inputs=physicalChoices(*current,live,id,false),outputs=physicalChoices(*current,live,id,true);
        check(inputs.size()==5&&outputs.size()==2&&outputs[1].left==4&&outputs[1].right==5,"only enabled and unreserved physical endpoints");
        check(physicalChoices(*current,live,current->main,false).empty(),"MAIN cannot patch input");
        root->setProperty("extWasapiDevices",juce::JSON::parse(R"JSON([{"endpointId":"e1","name":"IEM 1"},{"endpointId":"e1","name":"Duplicate"},{"endpointId":"","name":"Unknown"}])JSON"));
        root->setProperty("extWasapiRoutes",juce::JSON::parse(R"JSON([{"channelId":"9007199254740993","endpointId":"e1","name":"IEM 1","state":"pending"}])JSON"));
        const auto endpoints=wasapiExtChoices(*current,live,id);
        check(endpoints.size()==1&&endpoints.front().id=="e1","WASAPI EXT deduplicates by verified endpoint ID");
        check(wasapiExtChoices(*current,live,current->main).empty(),"MAIN is not a WASAPI EXT source");
        check(physicalExtLabel(live,id).contains("connecting"),"EXT label does not report an unaccepted worker as live");
        wasapiExtRoute(live,id).getDynamicObject()->setProperty("state","active");
        check(physicalExtLabel(live,id)=="IEM 1","active WASAPI EXT displays selected device name");
        auto standby=*current;standby.admitted=false;standby.logicalOnly=true;
        check(extRequiresPlaybackSetup(standby)&&stripExtLabel(standby,live,id)=="IEM 1 (waiting)"&&
              stripExtLabel(standby,live,id+1)=="Connect audio"&&wasapiExtChoices(standby,live,id).empty(),
              "offline EXT shows retained intent without authorizing stale physical playback");
        check(!extRequiresPlaybackSetup(*current)&&stripExtLabel(*current,live,id)=="IEM 1",
              "the verified playback binding restores the live EXT face");
        root->removeProperty("extWasapiRoutes");
        root->removeProperty("extWasapiDevices");
        const auto stripInputs=mixerInputChoices(*current,live,id);
        check(stripInputs.size()==inputs.size()+2&&stripInputs.back().label=="SoundPad"&&stripInputs.back().deckId=="2","strip IN adds capabilities without changing physical pin matrix");
        check(mixerInputChoices(*current,live,current->main).empty()&&mixerMainOutLabel(*current,live)=="A","MAIN shows accepted playback name and is not input-patchable");
        {
            auto browserRoute=live.clone();
            browserRoute.getDynamicObject()->setProperty("browserSourceSupported",true);
            auto channelRows=browserRoute.getProperty("graph",{}).getProperty("channels",{});
            auto oldChannel=physicalRow(channelRows,id,"id");
            auto newChannel=physicalRow(channelRows,12,"id");
            const auto browser=juce::JSON::parse(
                R"({"sourceFormat":"BROWSER","sourceId":"3"})");
            oldChannel.getDynamicObject()->setProperty("source",browser);
            newChannel.getDynamicObject()->setProperty("source",juce::var{});
            const auto menu=mixerInputChoices(*current,browserRoute,id);
            const PhysicalChoice browserChoice{"Browser Audio","BROWSER",-1,-1};
            check(menu.size()==stripInputs.size()+1&&menu.back()==browserChoice&&
                  physicalChoiceMatches(browserRoute,id,false,browserChoice),
                "current Browser route uses internal identity 3, not a physical pin");
            PhysicalPatchIntent move;
            const auto detach=move.begin(*current,browserRoute,id,false,menu.front(),100);
            check(detach.getProperty("mode",{})==juce::var("NONE"),"None dispatches explicit detach");
            auto ack=std::make_unique<juce::DynamicObject>();
            ack->setProperty("ok",true);
            ack->setProperty("channelId",decimalText(id));
            ack->setProperty("requestId",detach.getProperty("requestId",{}));
            check(move.acceptAck(juce::var(ack.release())),"Browser detach ACK acknowledged");
            oldChannel.getDynamicObject()->setProperty("source",juce::var{});
            move.observe(*current,browserRoute,101);
            check(!move.pending,"None readback settles Browser detach");
            auto capture=browserRoute.getProperty("device",{});
            capture.getDynamicObject()->setProperty("enabledInputs",juce::JSON::parse("[]"));
            capture.getDynamicObject()->setProperty("inputEndpoints",juce::JSON::parse("[]"));
            const auto destinationChoices=mixerInputChoices(*current,browserRoute,12);
            check(destinationChoices.size()==4&&destinationChoices.back()==browserChoice&&
                  physicalChoices(*current,browserRoute,12,false).size()==1,
                "Browser remains in another strip with no previous assignment or capture pins");
            const auto reattach=move.begin(*current,browserRoute,12,false,destinationChoices.back(),102);
            check(reattach.getProperty("channelId",{})==juce::var("12")&&
                  reattach.getProperty("mode",{})==juce::var("BROWSER")&&
                  reattach.getProperty("left",{})==juce::var(-1)&&
                  reattach.getProperty("right",{})==juce::var(-1)&&
                  !reattach.hasProperty("deckId"),"Browser uses canonical native source patch");
            auto receipt=std::make_unique<juce::DynamicObject>();
            receipt->setProperty("ok",true);
            receipt->setProperty("channelId","12");
            receipt->setProperty("requestId",reattach.getProperty("requestId",{}));
            check(move.acceptAck(juce::var(receipt.release())),"Browser reattach ACK acknowledged");
            newChannel.getDynamicObject()->setProperty("source",juce::JSON::parse(
                R"({"sourceFormat":"BROWSER","sourceId":"2"})"));
            move.observe(*current,browserRoute,103);
            check(move.pending.has_value(),"incorrect Browser source ID cannot settle");
            newChannel.getDynamicObject()->setProperty("source",browser);
            move.observe(*current,browserRoute,104);
            check(!move.pending&&!physicalChoiceMatches(browserRoute,id,false,browserChoice)&&
                  physicalChoiceMatches(browserRoute,12,false,browserChoice),
                "Browser readback confirms only the new channel");
        }
        PhysicalPatchIntent sourcePatch;
        const auto sourceRequest=sourcePatch.begin(*current,live,id,false,stripInputs.back(),100);
        check(sourceRequest.getProperty("action",{})==juce::var("routingNativeSourcePatch")&&sourceRequest.getProperty("mode",{})==juce::var("PLAYER")&&sourceRequest.getProperty("deckId",{})==juce::var("2"),"internal sources use same exact channelId intent");
        check(!physicalChoiceMatches(live,id,false,stripInputs.back()),"selection is not optimistic readback");
        auto playerReadback=live.clone();
        auto* playerChannels=playerReadback.getProperty("graph",{}).getProperty("channels",{}).getArray();
        auto playerChannel=physicalRow(juce::var(*playerChannels),id,"id");
        playerChannel.getDynamicObject()->setProperty("source",juce::JSON::parse(R"JSON({"sourceFormat":"PLAYER","playerDeckId":"2","requestedSwitchTicket":"11","appliedSwitchTicket":"11"})JSON"));
        check(physicalChoiceMatches(playerReadback,id,false,stripInputs.back(),"11")&&
              !physicalChoiceMatches(playerReadback,id,false,stripInputs[stripInputs.size()-2],"11")&&
              !physicalChoiceMatches(playerReadback,id,false,stripInputs.back(),"10"),"readback requires exact deck and callback ticket");
        auto nativeAck=juce::JSON::parse(R"JSON({"channelId":"9007199254740993","ok":true,"sourceSwitchTicket":"11"})JSON");
        nativeAck.getDynamicObject()->setProperty("requestId",sourceRequest.getProperty("requestId",{}));
        sourcePatch.observe(*current,playerReadback,120);
        check(sourcePatch.pending.has_value(),"a graph snapshot without native ACK cannot unlock the Inputs Matrix");
        check(sourcePatch.acceptAck(nativeAck),"normal input ACK arrives at the same UI owner as output ACK");
        sourcePatch.observe(*current,playerReadback,121);
        check(!sourcePatch.pending&&sourcePatch.status=="Physical patch verified","native ACK + PCM clears the gate on the next snapshot, not at ten seconds");
        const PhysicalChoice none{"None","NONE",-1,-1};
        playerChannel.getDynamicObject()->setProperty("source",juce::JSON::parse(R"JSON({"sourceFormat":"NONE","requestedSwitchTicket":"12","appliedSwitchTicket":"11"})JSON"));
        check(!physicalChoiceMatches(playerReadback,id,false,none,"12"),"detachment also waits for its exact callback");
        playerChannel.getProperty("source",{}).getDynamicObject()->setProperty("appliedSwitchTicket","12");
        check(physicalChoiceMatches(playerReadback,id,false,none,"12"),"exact detach receipt settles");
        root->setProperty("driverReadbackStale",false);
        auto* dev=live.getProperty("device",{}).getDynamicObject();
        dev->setProperty("captureDevice","A");dev->setProperty("sampleRate",48000);
        const auto active=namedRecallActive(live,true);
        check(active.isObject()&&active.getProperty("inputNames",{})[3]==juce::var("Vocal")&&active.getProperty("inputNames",{})[4]==juce::var(""),"named recall uses only verified pins");
        check(!namedRecallActive(live,false).isObject(),"named recall cannot grant authorization");
        auto library=juce::JSON::parse(R"JSON({"revision":4,"readOnly":false,"entries":[{"id":"v","name":"Vocal mic","side":"input","backend":"ASIO","captureDevice":"A","playbackDevice":"A","mode":"MONO","left":3,"right":-1,"leftName":"Vocal","available":true},{"id":"o","name":"Ext stereo","side":"output","backend":"ASIO","captureDevice":"A","playbackDevice":"A","mode":"STEREO","left":4,"right":5,"leftName":"Ext L","rightName":"Ext R","available":true},{"id":"reserved","name":"Reserved","side":"output","backend":"ASIO","captureDevice":"A","playbackDevice":"A","mode":"STEREO","left":6,"right":7,"leftName":"Reserved L","rightName":"Reserved R","available":true}]})JSON");
        const auto namedIn=namedRecallChoices(*current,live,id,false,library),namedOut=namedRecallChoices(*current,live,id,true,library);
        check(namedIn.size()==1&&namedIn.front().physical.left==3&&namedOut.size()==1&&namedOut.front().physical.left==4,"named presets are exact admitted physical aliases");
        auto renamed=library.clone();renamed.getProperty("entries",{})[0].getDynamicObject()->setProperty("leftName","wrong");
        check(namedRecallChoices(*current,live,id,false,renamed).empty(),"renamed pin cannot recall");
        renamed=library.clone();renamed.getDynamicObject()->setProperty("revision",5);
        check(namedRecallChoices(*current,live,id,false,renamed).front()!=namedIn.front(),"library revision fences open popup");
        root->setProperty("driverReadbackStale",true);
        check(namedRecallChoices(*current,live,id,false,library).empty()&&!namedRecallActive(live,true).isObject(),"stale driver recall fails closed");
        root->setProperty("driverReadbackStale",false);
        const auto matrix=routingMatrixRows(*current,live,true);
        check(matrix.size()==3&&matrix.front().id==id&&matrix.front().canInput&&matrix.front().canOutput&&matrix.front().canExternal&&matrix.front().output=="Master","matrix uses exact canonical identities");
        check(matrix.back().external=="1/2"&&!matrix.back().canInput&&!matrix.back().canOutput&&!matrix.back().canExternal,"MAIN physical display only");
        auto logicalExt=live.clone();
        logicalExt.getDynamicObject()->setProperty("logicalOutputRegistry",juce::JSON::parse(
            R"JSON({"revision":"3","ports":[{"id":"501","name":"Stage","bound":true}],"references":[{"channelId":"9007199254740993","portId":"501","role":"EXTERNAL"}]})JSON"));
        check(logicalExternalPortId(logicalExt,id)=="501"&&routingMatrixRows(*current,logicalExt,true).front().canExternal&&
              routingMatrixRows(*current,logicalExt,true).front().external=="Logical EXT"&&physicalChoices(*current,logicalExt,id,true).empty()&&wasapiExtChoices(*current,logicalExt,id).empty(),
              "logical EXT stays actionable without granting physical override");
        LogicalIoDraft clearExt;
        clearExt.output=true;clearExt.confirmed=true;clearExt.operation="CLEAR";clearExt.channel=decimalText(id);
        LogicalIoIntent clearOnly;
        auto clearRequest=clearOnly.begin(*current,logicalExt,clearExt,10);
        check(clearRequest.isObject()&&clearRequest.getProperty("operation",{})==juce::var("CLEAR")&&
              clearRequest.getProperty("logicalRevision",{})==juce::var("3"),"quick disconnect uses the canonical live-safe CLEAR");
        auto busOwned=logicalExt.clone();
        busOwned.getProperty("logicalOutputRegistry",{}).getProperty("references",{})[0].getDynamicObject()->setProperty("role","MONITOR");
        check(logicalExternalPortId(busOwned,id).isEmpty()&&!routingMatrixRows(*current,busOwned,true).front().canExternal&&
              !logicalEditAllowed(*current,busOwned,clearExt),"logical bus references cannot be cleared by EXT");
        const auto busyMatrix=routingMatrixRows(*current,live,false);
        check(!busyMatrix.front().canInput&&!busyMatrix.front().canOutput&&!busyMatrix.front().canExternal,"pending topology prevents matrix edits");
        auto offlineMatrix=*current;offlineMatrix.admitted=false;offlineMatrix.logicalOnly=true;
        const auto unavailable=routingMatrixRows(offlineMatrix,live,true);
        check(unavailable.front().input=="Offline"&&unavailable.front().external=="Unavailable"&&!unavailable.front().canExternal,"offline cannot claim physical routing");
        root->setProperty("logicalInputRegistry",juce::JSON::parse(R"JSON({"revision":"1","ports":[],"references":[]})JSON"));
        LogicalIoIntent logical;
        LogicalIoDraft q;q.operation="ADD";q.name="Vocal";q.format="MONO";
        auto lr=logical.begin(*current,live,q,10);
        check(lr.isObject()&&lr.getProperty("logicalRevision",{})==juce::var("1"),"logical intent revision");
        auto la=juce::JSON::parse(R"JSON({"ok":true,"logicalRevision":"2","graphRevision":"25"})JSON");
        la.getDynamicObject()->setProperty("requestId",lr.getProperty("requestId",{}));
        check(logical.acceptAck(la),"logical ACK correlated");
        logical.observe(*current,live,20);check(logical.pending.has_value(),"logical ACK not readback");
        root->setProperty("logicalInputRegistry",juce::JSON::parse(R"JSON({"revision":"2","ports":[{"id":"101","name":"Vocal","format":"MONO","bound":false}],"references":[]})JSON"));
        logical.observe(*current,live,30);check(!logical.pending&&logical.status=="Logical I/O verified","logical ADD exact accepted readback");
        q.output=true;q.format="STEREO";
        check(!logical.begin(*current,live,q,40).isObject(),"logical output edit fails closed without explicit mute proof");
        LogicalIoDraft binding;binding.operation="BIND";binding.port="101";binding.format="MONO";binding.left=3;binding.leftName="wrong label";
        check(!logicalEditAllowed(*current,live,binding),"logical binding requires verified exact pin identity");
        binding.leftName="Vocal";check(logicalEditAllowed(*current,live,binding),"verified mono logical binding");
        auto bindReq=logical.begin(*current,live,binding,50);
        check(bindReq.isObject(),"logical binding request");
        auto switched=*current;switched.workspace++;
        logical.observe(switched,live,60);check(!logical.pending&&logical.status=="Logical I/O context changed","logical workspace fencing");
        root->setProperty("physicalBusPatchSupported",true);root->setProperty("physicalBusOutputObserved",true);
        root->setProperty("logicalOutputRegistry",juce::JSON::parse(R"JSON({"revision":"1","ports":[{"bound":true,"playback":"A","backend":"ASIO","left":6,"right":7}],"references":[]})JSON"));
        const auto busOptions=busPairs(*current,live,false);
        check(busOptions.size()==1&&busOptions[0].left==4&&busOptions[0].right==5,"bus remap excludes monitor and logical reservations");
        PhysicalBusIntent bus;
        auto busReq=bus.begin(*current,live,false,busOptions[0],busPairReadback(live,false).clone(),10);
        check(busReq.isObject()&&busReq.getProperty("previousLeft",{})==juce::var(0)&&busReq.getProperty("confirmed",{})==juce::var(true),"bus exact previous pair and confirmation");
        auto busAck=juce::JSON::parse(R"JSON({"ok":true})JSON");busAck.getDynamicObject()->setProperty("requestId",busReq.getProperty("requestId",{}));
        check(bus.acceptAck(busAck),"bus correlated ACK");
        bus.observe(*current,live,20);check(bus.pending.has_value(),"bus ACK not callback readback");
        root->setProperty("physicalMainOutputs",juce::JSON::parse("[4,5]"));
        bus.observe(*current,live,30);check(!bus.pending&&bus.status=="Bus mapping verified","bus readback accepted");
        root->setProperty("physicalMainOutputs",juce::JSON::parse("[0,1]"));
        const auto pins=pinRows(*current,live,true,{0,2,4,6},true);
        check(pins.size()>=3&&pins[0].cells[0].face=="L"&&!pins[0].cells[1].enabled&&pins[0].cells[2].enabled&&!pins[0].cells[3].enabled,"physical matrix reserved pins and actual bus pair");
        // Exercise real JUCE panels and retain runtime raster evidence.
        {
            NativeMixerBank bank;bank.setSize(720,866);bank.setVisible(true);
            bank.onIntent=[](auto){};bank.acceptSnapshot(live);
            NativeRoutingMatrix panel(bank);panel.setSize(960,460);panel.open();
            auto activate=[](juce::Component& parent,const juce::String& label){
                for(auto* child:parent.getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(child))
                    if(b->getButtonText()==label&&b->isVisible()){b->onClick();return true;}
                return false;
            };
            auto render=[&](juce::Component& component,const char* filename){
                auto raster=component.createComponentSnapshot(component.getLocalBounds(),true,1.f);
                check(raster.isValid()&&raster.getWidth()==960&&raster.getHeight()==460,"native routing panel raster geometry");
                if(argc<=1)return;
                auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile(filename);
                check(!file.exists()||file.deleteFile(),"stale native routing evidence");
                juce::FileOutputStream stream(file);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"native routing raster saved");
            };
            NativeCrosspointMatrix* grid=nullptr;NativePhysicalPinMatrix* pins=nullptr;
            for(auto* child:panel.getChildren()){
                if(auto* c=dynamic_cast<NativeCrosspointMatrix*>(child))grid=c;
                if(auto* c=dynamic_cast<NativePhysicalPinMatrix*>(child))pins=c;
            }
            check(grid&&grid->isVisible()&&pins&&!pins->isVisible(),"Matrix opens the signal grid, not the overview table");
            PatchAxisFocus axes;int repaints=0;axes.repaint=[&]{++repaints;};
            axes.keyboardAt({2,4});axes.pointerAt({3,5});
            check(axes.rowLit(3)&&axes.columnLit(5)&&axes.cellLit({3,5})&&
                  axes.cellAxesLit({3,8})&&axes.cellAxesLit({8,5})&&!axes.cellAxesLit({8,8}),
                  "active crosspoint lights both axes without leaking to unrelated cells");
            axes.pointerLeft({1,2});check(axes.cellLit({3,5}),"stale pointer leave cannot erase active cell");
            axes.pointerLeft({3,5});check(axes.cellLit({2,4}),"keyboard axes return after hover");
            axes.clear();check(!axes.active().valid()&&repaints==4,"axis changes repaint once and clear on view change");
            check(activate(*grid,"Parallel send")&&activate(*grid,"Primary out"),"patch modes stay distinct");
            render(panel,"native-mixer-crosspoints.png");
            check(activate(panel,"Hardware patch")&&pins->isVisible()&&!grid->isVisible(),"hardware is a separate patch surface");
            check(activate(*pins,"Output patch")&&activate(*pins,"Input patch"),"input and output patch buttons select exact sides");
            render(panel,"native-mixer-pin-matrix.png");
            check(activate(panel,"Overview"),"channel summary remains available");render(panel,"native-mixer-routing-overview.png");
            panel.hide();
            NativeLogicalIoPanel logicalPanel(bank);logicalPanel.setSize(960,460);logicalPanel.open();
            render(logicalPanel,"native-mixer-logical-inputs.png");
            check(activate(logicalPanel,"OUTPUTS"),"native logical output mode switch");render(logicalPanel,"native-mixer-logical-outputs.png");
            logicalPanel.hide();
        }
        PhysicalPatchIntent patch;
        auto req=patch.begin(*current,live,id,true,outputs[1],100);
        check(req.isObject()&&req.getProperty("confirmed",{})==juce::var(true)&&req.getProperty("channelId",{})==decimalText(id),"exact channel identity and explicit EXT intent");
        auto ack=juce::JSON::parse(R"JSON({"ok":true,"channelId":"9007199254740993"})JSON");
        ack.getDynamicObject()->setProperty("requestId",req.getProperty("requestId",{}));
        check(patch.acceptAck(ack),"correlated EXT acknowledgement");
        patch.observe(*current,live,200);check(patch.pending.has_value(),"ACK cannot establish physical readback");
        root->setProperty("externalOutputs",juce::JSON::parse(R"JSON([{"channelId":"9007199254740993","physicalLeft":4,"physicalRight":5,"status":"PENDING"}])JSON"));
        patch.observe(*current,live,300);check(patch.pending.has_value(),"pending callback must not settle");
        root->setProperty("externalOutputs",juce::JSON::parse(R"JSON([{"channelId":"9007199254740993","physicalLeft":4,"physicalRight":5,"status":"ASSIGNED_SILENT"}])JSON"));
        patch.observe(*current,live,400);check(!patch.pending&&physicalExtLabel(live,id)=="5/6 SILENT","silent physical assignment independently verified");
        check(routingMatrixRows(*current,live,true).front().external=="5/6 SILENT","matrix reflects independent physical readback");
        req=patch.begin(*current,live,id,true,outputs[0],500);
        check(req.isObject()&&req.getProperty("left",{})==juce::var(-1)&&req.getProperty("right",{})==juce::var(-1),"EXT None exact removal");
        auto source=patch.begin(*current,live,id,false,inputs[1],501);
        check(!source.isObject(),"no duplicate physical transaction");
        patch.invalidate();
        source=patch.begin(*current,live,id,false,inputs[1],600);
        check(source.isObject()&&source.getProperty("rosterRevision",{})==juce::var("9")&&source.getProperty("mode",{})==juce::var("MONO"),"native IN context");
        auto changed=*current;changed.workspace++;
        patch.observe(changed,live,601);check(!patch.pending,"workspace change invalidates intent");
    }
    check(p->globalFxBypassed==false&&p->allows(*p->find(p->main),"FX_RACK_POWER"),"canonical MAIN FX power admission");
    check(fxPowerFace(false,false,false)==FxPowerFace::on&&fxPowerFace(false,true,false)==FxPowerFace::rackOff&&fxPowerFace(true,false,false)==FxPowerFace::rackOff&&fxPowerFace(false,false,true)==FxPowerFace::off&&fxPowerFace({},false,false)==FxPowerFace::unknown,"effective power state distinct from local slot preference");
    check(p->main==UINT64_MAX&&p->channels[0].id==9007199254740993ULL,"uint64 identity");
    const auto cross=crosspointRows(*p,{p->channels[0].id,p->channels[1].id,p->main},true);
    check(cross.size()==2&&cross[0].cells[0]==CrosspointFace::unavailable&&cross[0].cells[1]==CrosspointFace::sendOn&&cross[0].cells[2]==CrosspointFace::empty,"crosspoint exact identities and accepted sends");
    const auto disabledCross=crosspointRows(*p,{p->channels[1].id},false);
    check(disabledCross[0].cells[0]==CrosspointFace::sendOn&&disabledCross[1].cells[0]==CrosspointFace::unavailable,"pending crosspoint preserves accepted face");
    check(std::abs(p->channels[0].peakL+6.0206f)<.001f,"linear meter conversion");
    {
        auto power = *p;
        auto& row = power.channels.front();
        MixerIntentGate fx;
        auto request = fx.begin(power, row.id, "FX_SLOT_POWER", true, 0, 0);
        check(request.getProperty("insertId", {}).toString() == "exact-test-lease"
              && request.getProperty("action", {}).toString() == "routingNativeFxInsertBypass",
              "slot power uses installed instance, not catalog");
        const auto receipt = [](const juce::var& command) {
            auto accepted = std::make_unique<juce::DynamicObject>();
            accepted->setProperty("requestId", command.getProperty("requestId", {}));
            accepted->setProperty("channelId", command.getProperty("channelId", {}));
            accepted->setProperty("bypassed", command.getProperty("value", {}));
            accepted->setProperty("ok", true);
            return juce::var(accepted.release());
        };
        check(fx.acceptAck(receipt(request)), "slot power receipt consumed");
        fx.observe(power, 1);
        check(fx.pending.has_value(), "slot waits for installed readback");
        row.effects.front().instance = "replacement-test-lease";
        row.effects.front().bypassed = true;
        fx.observe(power, 2);
        check(!fx.pending && fx.status == "FX insert changed", "replacement cannot settle old power");
        auto rack = fx.begin(power, row.id, "FX_RACK_POWER", true, 3);
        check(rack.getProperty("action", {}).toString() == "routingNativeFxRackBypass"
              && fx.acceptAck(receipt(rack)), "rack power uses canonical rack handler");
        fx.observe(power, 4);
        check(fx.pending.has_value(), "rack waits for accepted state");
        row.rackBypassed = true;
        fx.observe(power, 5);
        check(!fx.pending && fx.status == "Accepted", "rack settles without changing slot authority");
        check(!fx.begin(power, row.id, "FX_SLOT_POWER", false, 6, 8).isObject(), "invalid slot unavailable");
    }
    {
        auto rack=*p;
        auto& row=rack.channels.front();
        rack.ops.add(juce::String("MOVE_INSERT"));rack.ops.add(juce::String("REMOVE_INSERT"));rack.ops.add(juce::String("LOAD_INSERT"));
        row.effects.push_back({"Second FX","second-lease",true});
        MixerIntentGate edit;
        auto move=edit.begin(rack,row.id,"MOVE_INSERT",fxMoveValue("exact-test-lease",row.id,1),0,0);
        check(move.isObject(),"same-rack move admitted");
        const auto payload=move.getProperty("payload",{});
        check(payload.getProperty("instanceId",{}).toString()=="exact-test-lease","rack move exact instance");
        check(payload.getProperty("toSlot",{}).isInt()&&int(payload.getProperty("toSlot",{}))==1,"rack move exact slot");
        check(decimalId(payload.getProperty("toChannelId",{}))==std::optional<std::uint64_t>(row.id),"rack move exact destination");
        const auto receipt=[&](const juce::var& request){
            auto a=std::make_unique<juce::DynamicObject>();
            a->setProperty("requestId",request.getProperty("requestId",{}));
            a->setProperty("status","ACCEPTED");a->setProperty("deviceEpoch",decimalText(rack.epoch));
            a->setProperty("graphRevision",decimalText(rack.revision+1));a->setProperty("rosterRevision",decimalText(rack.roster));
            return juce::var(a.release());
        };
        check(edit.acceptAck(receipt(move)),"move ACK");
        ++rack.revision;edit.observe(rack,1);check(edit.pending.has_value(),"unchanged order not settled");
        std::swap(row.effects[0],row.effects[1]);edit.observe(rack,2);
        check(!edit.pending&&edit.status=="Accepted","move exact ordered readback");
        check(!edit.begin(rack,row.id,"REMOVE_INSERT","wrong-lease",3,1).isObject(),"stale remove rejected");
        auto remove=edit.begin(rack,row.id,"REMOVE_INSERT","exact-test-lease",3,1);
        check(remove.isObject()&&edit.acceptAck(receipt(remove)),"remove ACK");
        ++rack.revision;edit.observe(rack,4);check(edit.pending.has_value(),"remove waits for producer");
        row.effects.pop_back();edit.observe(rack,5);
        check(!edit.pending&&edit.status=="Accepted","remove exact rack readback");
        auto& target=rack.channels[1];
        auto cross=edit.begin(rack,row.id,"MOVE_INSERT",fxMoveValue("second-lease",target.id,0),6,0);
        check(cross.isObject()&&edit.acceptAck(receipt(cross)),"cross rack move admitted");
        ++rack.revision;auto item=row.effects.front();row.effects.clear();
        edit.observe(rack,7);check(edit.pending.has_value(),"source absence alone cannot settle move");
        target.effects.push_back(item);edit.observe(rack,8);
        check(!edit.pending&&edit.status=="Accepted","cross move both racks read back");
        auto load=edit.begin(rack,row.id,"LOAD_INSERT",juce::String("armix.eq"),9,0,true);
        std::optional<MixerIntentGate::FxPickerEditorTarget> pickerEditor;
        check(load.isObject()&&load.getProperty("payload",{}).getProperty("catalogId",{}).toString()=="armix.eq","load canonical catalog");
        check(edit.acceptAck(receipt(load)),"load ACK");
        ++rack.revision;row.effects.push_back({"Wrong catalog","new-lease",false,"other"});
        edit.observe(rack,10,&pickerEditor);check(edit.pending.has_value()&&!pickerEditor,"wrong catalog cannot settle or open editor");
        row.effects.front().catalog="armix.eq";edit.observe(rack,11,&pickerEditor);
        check(pickerEditor&&pickerEditor->channel==row.id&&pickerEditor->slot==0&&pickerEditor->instance=="new-lease",
              "picker opens the exact newly installed instance only after ACK and readback");
        pickerEditor.reset();edit.observe(rack,11,&pickerEditor);
        check(!pickerEditor,"duplicate snapshots cannot open an editor again");
        check(!edit.pending&&edit.status=="Accepted","load exact catalog and new instance read back");
        check(edit.begin(rack,rack.main,"LOAD_INSERT",juce::String("armix.eq"),12,0).isObject(),"MAIN FX admission independent of master scalar");
        edit.invalidate();
        row.effects.front().instance="second-lease";
        FxEditorIntent editor;
        auto open=editor.begin(rack,row.id,0,"second-lease",6);
        check(open.getProperty("action",{})==juce::var("routingFxEditor")&&
              open.getProperty("instanceId",{})==juce::var("second-lease"),"editor canonical lease");
        check(edit.begin(rack,row.id,"SET_FADER",-2.,7).isObject(),"editor does not block scalar gate");
        target.effects.front().instance="other-editor-lease";
        auto other=editor.begin(rack,target.id,0,"other-editor-lease",7);
        check(other.isObject()&&editor.pendingFor(row.id,0)&&editor.pendingFor(target.id,0),
            "independent editor opens do not share a global pending lock");
        check(!editor.begin(rack,target.id,0,"other-editor-lease",7).isObject(),"same pending slot coalesces");
        auto ack=std::make_unique<juce::DynamicObject>();ack->setProperty("requestId",open.getProperty("requestId",{}));
        ack->setProperty("instanceId","second-lease");ack->setProperty("ok",true);
        check(editor.acceptAck(juce::var(ack.release()))&&!editor.pendingFor(row.id,0)&&editor.pendingFor(target.id,0),
            "first editor ACK cannot clear an unrelated pending owner");
        auto ackOther=std::make_unique<juce::DynamicObject>();ackOther->setProperty("requestId",other.getProperty("requestId",{}));
        ackOther->setProperty("instanceId","other-editor-lease");ackOther->setProperty("ok",true);
        check(editor.acceptAck(juce::var(ackOther.release()))&&!editor.hasPending()&&editor.status=="FX editor opened",
            "independent editor ACK settles only its own lease");
        check(!editor.begin(rack,row.id,0,"old-lease",8).isObject(),"stale editor unavailable");
        check(editor.begin(rack,row.id,0,"second-lease",8).isObject(),"editor reopen");
        ++rack.workspace;editor.observe(rack,9);check(!editor.hasPending(),"editor workspace fence");
    }
    {
        auto offline=*p;offline.logicalOnly=true;offline.admitted=false;offline.logicalToken="exact-workspace";
        offline.ops.add("MOVE_FX_REFERENCE");
        auto& source=offline.channels.front();
        auto& target=offline.channels[1];
        source.effects={{"Original EQ","offline-preset-id",true,"armix.eq"}};
        target.effects={{"Original Dynamics","offline-dynamics",false,"armix.comp"}};
        MixerIntentGate edit;
        check(!edit.begin(offline,source.id,"MOVE_INSERT",fxMoveValue("stale",target.id,1),10,0).isObject(),
              "offline drag rejects a stale slot");
        const auto move=edit.begin(offline,source.id,"MOVE_INSERT",fxMoveValue("offline-preset-id",target.id,1),10,0);
        const auto payload=move.getProperty("payload",{});
        check(move.getProperty("operation",{})==juce::var("MOVE_FX_REFERENCE")&&
              move.getProperty("workspaceToken",{})==juce::var("exact-workspace")&&
              payload.getProperty("instanceId",{})==juce::var("offline-preset-id")&&
              payload.getProperty("toChannelId",{})==juce::var(decimalText(target.id)),
              "offline cross-rack drop is one durable exact-workspace command");
        auto receipt=std::make_unique<juce::DynamicObject>();
        receipt->setProperty("requestId",move.getProperty("requestId",{}));
        receipt->setProperty("status","ACCEPTED");receipt->setProperty("physicalOutputAdmitted",false);
        receipt->setProperty("revision",decimalText(offline.revision+1));
        check(edit.acceptAck(juce::var(receipt.release())),"offline move durably acknowledged");
        edit.observe(offline,11);
        check(edit.pending&&source.effects.size()==1&&target.effects.size()==1,
              "ACK alone cannot move painted rows");
        ++offline.revision;
        const auto moved=source.effects.front();
        source.effects.clear();
        edit.observe(offline,12);
        check(edit.pending.has_value(),"partial destination readback cannot settle");
        target.effects.push_back(moved);
        edit.observe(offline,13);
        check(!edit.pending&&edit.status=="Accepted","ordered source and destination readback settles move");
    }
    {
        const auto catalog=juce::JSON::parse(R"JSON({"builtIns":[{"id":"eq","name":"Parametric EQ","category":"EQ","showInPicker":true},{"id":"hidden","name":"Old FX","showInPicker":false}],"items":[{"id":"waves","name":"R Vox","vendor":"Waves","category":"Dynamics","favorite":true},{"id":"waves","name":"Duplicate"}],"scanning":false})JSON");
        const auto choices=readFxChoices(catalog);
        check(choices.size()==2&&choices.front().id=="waves","catalog exact ID dedup and favorite ordering");
        const auto matches=filterFxChoices(choices,"waves dynamics",1);
        check(matches.size()==1&&choices[matches.front()].id=="waves","catalog multi-term search");
        check(filterFxChoices(choices,"",2).size()==1&&filterFxChoices(choices,"",4).size()==1,"catalog type and favorite filters");
        auto scanning=juce::JSON::parse(juce::JSON::toString(catalog));
        scanning.getDynamicObject()->setProperty("scanning",true);
        scanning.getDynamicObject()->setProperty("mutating",false);
        check(readFxChoices(scanning)==choices,"read-only scan preserves exact cached picker choices");
        scanning.getDynamicObject()->setProperty("mutating",true);
        check(readFxChoices(scanning)==choices,"Vault mutation retains browsing; submission is fenced by host");
        {
            // Actual JUCE callout geometry, at the right edge of the visible
            // rack (the window position from the field report).
            juce::Component owner; owner.setSize(580,520);
            const juce::Rectangle<int> slot{436,156,124,28};
            const auto fit=fxPickerFitArea(owner.getLocalBounds(),slot);
            NativeFxCatalogPicker panel("MAIN - FX 4",choices,false,[](auto){});
            const auto size=fxPickerContentSize(fit);
            panel.setSize(size.x,size.y);
            NativeAnchoredCalloutLook look{true,&HardwareArtwork::drawPopupChassis};
            juce::CallOutBox box(panel,slot,&owner);
            box.setLookAndFeel(&look);box.setArrowSize(12.f);box.updatePosition(slot,fit);
            const auto body=owner.getLocalArea(&panel,panel.getLocalBounds());
            auto* search=panel.findChildWithID("fx.picker.search");
            auto* list=dynamic_cast<juce::ListBox*>(panel.findChildWithID("fx.picker.list"));
            auto rowTitle=[&](int row){auto* c=list?list->getComponentForRowNumber(row):nullptr;return c?c->getTitle():juce::String{};};
            check(list&&list->getModel()->getNumRows()==4&&rowTitle(0)=="Internal FX"&&rowTitle(1)=="Parametric EQ"&&
                  rowTitle(2)=="External VST3"&&rowTitle(3)=="R Vox"&&list->getSelectedRow()==1,
                  "external favorite cannot displace the internal group or its first selectable effect");
            auto* header=dynamic_cast<juce::Button*>(list->getComponentForRowNumber(0));
            check(header&&!header->isEnabled()&&!header->onClick,"internal section heading is not an insert button");
            panel.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
            check(list->getSelectedRow()==3,"picker arrow skips external section heading");
            panel.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
            check(list->getSelectedRow()==1,"picker arrow skips back to internal effect");
            list->selectRow(2);
            check(list->getSelectedRow()==3,"native ListBox selection cannot stop on a section heading");
            const auto tip=box.getLocalPoint(&owner,juce::Point<int>{slot.getCentreX(),slot.getBottom()+4});
            check(fit.contains(box.getBounds())&&body.getY()>slot.getBottom()&&body.getRight()<=owner.getWidth(),
                  "FX callout stays below the clicked Add FX row and inside the mixer");
            check(box.hitTest(tip.x,tip.y),"seamless FX pointer aims at the clipped rack's Add FX slot");
            check(search&&list&&search->getBottom()<list->getY()&&list->getHeight()>=32,
                  "FX Picker preserves usable search and list geometry");
            box.setLookAndFeel(nullptr);
            const auto narrow=fxPickerFitArea({0,0,336,280},{214,46,102,28});
            const auto cramped=fxPickerFitArea({0,0,336,210},{214,158,102,28});
            const auto lowSlot=juce::Rectangle<int>{436,628,124,28};
            const auto above=fxPickerFitArea({0,0,580,800},lowSlot);
            check(narrow.getY()==68&&cramped.getY()==5&&above.getBottom()==lowSlot.getY()+6,
                  "prefer below or the taller above side, with a visible-area fallback");
            const auto narrowSize=fxPickerContentSize(narrow);
            check(narrowSize.x+2*NativeFxCatalogPicker::calloutBorder<narrow.getWidth()&&
                  narrowSize.y+2*NativeFxCatalogPicker::calloutBorder<narrow.getHeight(),
                  "reserve placement freedom inside a narrow clip for a correct native arrow");
            {
                juce::Component upperOwner;upperOwner.setSize(580,800);
                NativeFxCatalogPicker upper("MAIN - FX 4",choices,false,[](auto){});
                const auto upperSize=fxPickerContentSize(above);
                upper.setSize(upperSize.x,upperSize.y);
                NativeAnchoredCalloutLook upperLook{true,&HardwareArtwork::drawPopupChassis};
                juce::CallOutBox upperBox(upper,lowSlot,&upperOwner);
                upperBox.setLookAndFeel(&upperLook);upperBox.setArrowSize(12.f);upperBox.updatePosition(lowSlot,above);
                const auto upperBody=upperOwner.getLocalArea(&upper,upper.getLocalBounds());
                const auto upperTip=upperBox.getLocalPoint(&upperOwner,juce::Point<int>{lowSlot.getCentreX(),lowSlot.getY()-4});
                check(above.contains(upperBox.getBounds())&&upperBody.getBottom()<lowSlot.getY()&&
                      upperBox.hitTest(upperTip.x,upperTip.y),"low slot places a tall callout above with its pointer still attached");
                upperBox.setLookAndFeel(nullptr);
            }
        }
        {
            auto many=choices;
            // Starred built-ins rank only within their own group.
            many.push_back({"internal-favorite","ZZ Favorite internal",{},"Dynamics",true,true});
            many.push_back({"internal-8d","8D-SonKu",{},"Spatial",true});
            many.push_back({"external-early","Abbey Road Chambers","Waves","Reverb"});
            for(int i=0;i<60;++i)
                many.push_back({"extra-"+juce::String(i),"ZZ Effect "+juce::String(i),{},"VST3"});
            juce::Component owner;owner.setSize(580,800);
            const juce::Rectangle<int> slot{436,248,124,28};
            const auto fit=fxPickerFitArea(owner.getLocalBounds(),slot);
            NativeFxCatalogPicker panel("MAIN - FX 4",many,false,[](auto){},[]{});
            const auto size=fxPickerContentSize(fit);
            panel.setSize(size.x,size.y);
            NativeAnchoredCalloutLook look{true,&HardwareArtwork::drawPopupChassis};
            juce::CallOutBox box(panel,slot,&owner);
            box.setLookAndFeel(&look);box.setArrowSize(12.f);box.updatePosition(slot,fit);
            const auto body=owner.getLocalArea(&panel,panel.getLocalBounds());
            auto* list=dynamic_cast<juce::ListBox*>(panel.findChildWithID("fx.picker.list"));
            auto* search=dynamic_cast<juce::TextEditor*>(panel.findChildWithID("fx.picker.search"));
            auto* manage=panel.findChildWithID("fx.picker.manage");
            check(list&&manage&&search&&list->getVerticalScrollBar().isVisible(),
                  "large native FX catalog exposes a visible vertical scrollbar");
            check(fit.contains(box.getBounds())&&body.getY()>slot.getBottom()&&body.getHeight()>=460&&
                  list->getHeight()/list->getRowHeight()>=11,
                  "1184 x 890 split-view scale fits a much taller picker with eleven or more visible list rows");
            auto titleAt=[&](int row){auto* c=list->getComponentForRowNumber(row);return c?c->getTitle():juce::String{};};
            check(titleAt(0)=="Internal FX"&&titleAt(1)=="ZZ Favorite internal"&&titleAt(2)=="8D-SonKu"&&
                  titleAt(3)=="Parametric EQ"&&titleAt(4)=="External VST3"&&titleAt(5)=="R Vox"&&
                  titleAt(6)=="Abbey Road Chambers","favorites sort only inside each visibly separated section");
            const auto initial=manage->getBounds();
            check(initial.getHeight()==28&&initial.getY()>list->getBottom(),
                  "footer has a full-height shared key outside the list clip");
            const int last=list->getModel()->getNumRows()-1;
            list->scrollToEnsureRowIsOnscreen(last);
            check(list->getVerticalScrollBar().getCurrentRangeStart()>0.&&
                  list->getComponentForRowNumber(last)&&manage->getBounds()==initial,
                  "last FX is reachable without moving the footer");
            search->setText("Parametric EQ",false);search->onTextChange();
            check(list->getModel()->getNumRows()==2&&titleAt(0)=="Internal FX"&&titleAt(1)=="Parametric EQ"&&
                  list->getSelectedRow()==1&&!list->getVerticalScrollBar().isVisible()&&manage->getBounds()==initial,
                  "internal search removes the external group and keeps the footer fixed");
            search->setText("Abbey Road",false);search->onTextChange();
            check(list->getModel()->getNumRows()==2&&titleAt(0)=="External VST3"&&titleAt(1)=="Abbey Road Chambers"&&
                  list->getSelectedRow()==1&&manage->getBounds()==initial,"external-only search is still directly selectable");
            search->setText("no such effect",false);search->onTextChange();
            check(list->getModel()->getNumRows()==0&&list->getSelectedRow()<0,"unmatched search has no ghost section");
            box.setLookAndFeel(nullptr);
        }
        {
            bool busy=true;
            juce::String chosen;
            NativeFxCatalogPicker picker(juce::String::fromUTF8("Channel \xC2\xB7 Host"),choices,true,
                [&](auto id){chosen=id;},{},[&] {return busy?juce::String("Mixer is updating"):juce::String{};});
            auto* status=dynamic_cast<juce::Label*>(picker.findChildWithID("fx.picker.status"));
            auto* list=dynamic_cast<juce::ListBox*>(picker.findChildWithID("fx.picker.list"));
            check(status&&list&&list->getSelectedRow()==1,"picker selects the first effect, never a header");
            check(status->getText()==juce::String::fromUTF8("VST3 scanning\xE2\x80\xA6"),
                  "scanner status uses Unicode text, not ANSI mojibake");
            list->getListBoxModel()->returnKeyPressed(0);
            check(chosen.isEmpty()&&status->getText().startsWith("VST3 scanning"),"header enter never dispatches");
            list->getListBoxModel()->returnKeyPressed(1);
            check(chosen.isEmpty()&&list->getSelectedRow()==1&&status->getText()=="Mixer is updating",
                  "pending audio receipt leaves picker and selected effect actionable");
            busy=false;list->getListBoxModel()->returnKeyPressed(1);
            list->getListBoxModel()->returnKeyPressed(3);
            check(chosen=="eq","accepted ready insert sends exactly one canonical effect ID");
        }
        if(argc>1){
            auto visual=choices;
            visual.push_back({"8d","8D-SonKu",{},"Spatial",true});
            visual.push_back({"anti","Anti Noiz",{},"Dynamics",true});
            visual.push_back({"antivals","AntiVals",{},"Utility",true});
            visual.push_back({"comp","Compressor",{},"Dynamics",true});
            visual.push_back({"de-ezzer","de-Ezzer",{},"Dynamics",true});
            visual.push_back({"enhancer","Enhancer V2",{},"Utility",true,true});
            visual.push_back({"limiter","Limiter",{},"Dynamics",true});
            visual.push_back({"abbey","Abbey Road Chambers","Waves","Reverb"});
            NativeFxCatalogPicker picker("MAIN - FX 4",visual,false,[](auto){},[]{});
            juce::Component owner;owner.setSize(580,800);
            const juce::Rectangle<int> slot{436,248,124,28};
            const auto fit=fxPickerFitArea(owner.getLocalBounds(),slot);
            const auto size=fxPickerContentSize(fit);
            picker.setSize(size.x,size.y);
            NativeAnchoredCalloutLook look{true,&HardwareArtwork::drawPopupChassis};
            juce::CallOutBox box(picker,slot,&owner);
            box.setLookAndFeel(&look);box.setArrowSize(12.f);box.updatePosition(slot,fit);
            auto image=box.createComponentSnapshot(box.getLocalBounds(),true,1.f);
            box.setLookAndFeel(nullptr);
            auto output=juce::File(argv[1]).getSiblingFile("native-mixer-catalog-picker.png");
            check(!output.exists()||output.deleteFile(),"stale picker capture");
            juce::FileOutputStream stream(output);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"catalog picker capture");
        }
        auto rack=*p;rack.ops.add("LOAD_INSERT");rack.ops.add("REMOVE_INSERT");
        FxRackFileIntent file;
        const auto id=rack.channels.front().id;
        check(!file.begin(rack,id,"DEACTIVATE",0,"wrong").isObject(),"archive exact instance fence");
        check(!file.begin(rack,id,"COPY_SINGLE",0,"wrong").isObject(),"copy requires the exact accepted insert lease");
        const auto copy=file.begin(rack,id,"COPY_SINGLE",0,"exact-test-lease");
        check(copy.isObject()&&copy.getProperty("instanceId",{})==juce::var("exact-test-lease")&&
              copy.getProperty("workspaceGeneration",{})==juce::var(decimalText(rack.workspace)),
              "copy freezes workspace and source instance");
        file.invalidate();
        const auto paste=file.begin(rack,id,"PASTE_SINGLE");
        check(paste.isObject()&&paste.getProperty("instanceId",{}).isVoid()&&
              paste.getProperty("workspaceGeneration",{})==juce::var(decimalText(rack.workspace)),
              "paste pins destination workspace and never reuses the source instance");
        file.invalidate();
        auto request=file.begin(rack,id,"SAVE_SINGLE",0,"exact-test-lease");
        check(request.isObject()&&request.getProperty("action",{}).toString()=="fxRackFile"&&
              request.getProperty("instanceId",{}).toString()=="exact-test-lease","archive canonical request");
        check(decimalId(request.getProperty("channelId",{}))==std::optional<std::uint64_t>(id),"archive uint64 identity");
        auto receipt=std::make_unique<juce::DynamicObject>();
        for(auto* key:{"requestId","operation","channelId"})receipt->setProperty(key,request.getProperty(key,{}));
        receipt->setProperty("phase","CHOOSER");
        const juce::var response(receipt.release());
        check(file.acceptAck(response)&&file.pending,"chooser not terminal");
        ++rack.revision;file.observe(rack);check(file.pending.has_value(),"archive survives valid publication");
        response.getDynamicObject()->setProperty("phase","CANCELLED");
        check(file.acceptAck(response)&&!file.pending,"archive cancellation terminal");
        check(file.begin(rack,id,"OPEN").isObject(),"archive open admitted");
        ++rack.workspace;file.observe(rack);check(!file.pending,"archive workspace fence");
    }
    {
        auto mix=*p;
        auto send=mix.edges.front();
        send.tap="PRE_FADER";
        auto other=mix.channels.front();
        other.id=19;other.name="Drummer click";other.db=-22.f;
        auto unpatched=other;unpatched.id=20;unpatched.name="No monitor send";
        mix.channels.push_back(other);mix.channels.push_back(unpatched);
        auto second=send;second.id=21;second.from=other.id;second.gain=.25;second.sendEnabled=false;
        mix.edges.front()=send;mix.edges.push_back(second);
        const auto destination=std::find_if(mix.channels.begin(),mix.channels.end(),[&](const auto& c){return c.id==send.to;});
        check(destination!=mix.channels.end(),"monitor destination exists");
        destination->role="GROUP";
        MixerIntentGate pre;
        auto noSend=mix;noSend.edges.clear();
        const auto request=pre.begin(noSend,other.id,"WIRE_CONNECT_PRE",decimalText(send.to),1.);
        const auto step=request.getProperty("payload",{}).getProperty("changes",{})[0];
        check(request.getProperty("operation",{})==juce::var("APPLY_WIRE_TRANSACTION")&&
              step.getProperty("op",{})==juce::var("CONNECT")&&step.getProperty("tap",{})==juce::var("PRE_FADER")&&
              std::abs(double(step.getProperty("gainLinear",{}))-MixerIntentGate::monitorStartGain)<1e-7,
              "Monitor Send adds a low-level PRE send without modifying the primary WIRE");
        MixerIntentGate silent;
        const auto zero=silent.begin(noSend,other.id,"WIRE_CONNECT_SILENT",decimalText(send.to),1.);
        const auto zeroStep=zero.getProperty("payload",{}).getProperty("changes",{})[0];
        check(zero.getProperty("operation",{})==juce::var("APPLY_WIRE_TRANSACTION")&&
              zeroStep.getProperty("op",{})==juce::var("CONNECT")&&
              zeroStep.getProperty("tap",{})==juce::var("POST_FADER")&&
              zeroStep.getProperty("gainLinear",{}).isDouble()&&double(zeroStep.getProperty("gainLinear",{}))==0.,
              "SOF add send uses the canonical parallel transaction at silence");
        silent.invalidate();
        check(!silent.begin(mix,other.id,"WIRE_CONNECT_SILENT",decimalText(send.to),2.).isObject()&&
              !silent.begin(noSend,other.id,"WIRE_CONNECT_SILENT",decimalText(noSend.main),2.).isObject(),
              "SOF cannot duplicate or create a primary MAIN route");
        check(mix.sendToMix(send.from,send.to)->id==send.id&&
              mix.sendToMix(other.id,send.to)->id==second.id&&
              !mix.sendToMix(unpatched.id,send.to),"one destination resolves each source by its own EdgeId");
        HardwareArtwork art;NativePanelLook look;
        std::uint64_t editedChannel=0,editedEdge=0;juce::String editedOperation;
        NativeMixerStrip strip(art,[&](auto channel,const auto& op,auto,auto edge,bool){
            editedChannel=channel;editedEdge=edge;editedOperation=op;
        },[](auto){},look);
        NativeFaderPanel* fader=nullptr;
        for(auto* child:strip.getChildren())if(auto* panel=dynamic_cast<NativeFaderPanel*>(child))fader=panel;
        check(fader!=nullptr,"SOF uses the actual native fader");
        mix.ops.add("SET_SEND_ENABLED");
        mix.ops.add("APPLY_WIRE_TRANSACTION");
        strip.setSize(126,780);
        strip.setLayout(solveLayout(780,{}),{});
        strip.bind(mix,other,false,false,send.to,{},false,{}, {},false,false,true);
        auto* sendKey=dynamic_cast<juce::TextButton*>(strip.findChildWithID("mixer.sof.send"));
        auto* tapKey=dynamic_cast<juce::TextButton*>(strip.findChildWithID("mixer.sof.tap"));
        check(sendKey&&tapKey&&sendKey->isVisible()&&tapKey->isVisible()&&
              sendKey->isEnabled()&&tapKey->isEnabled()&&sendKey->getButtonText()=="OFF"&&tapKey->getButtonText()=="PRE"&&
              !sendKey->getBounds().intersects(tapKey->getBounds())&&
              strip.row(Row::effects).contains(sendKey->getBounds())&&strip.row(Row::effects).contains(tapKey->getBounds()),
              "real narrow native SOF strip renders separate accepted SEND and PRE actions inside the old FX row");
        sendKey->onClick();
        check(editedOperation=="SET_SEND_ENABLED"&&editedEdge==second.id,"send ON targets only the accepted edge");
        tapKey->onClick();
        check(editedOperation=="WIRE_TAP"&&editedEdge==second.id,"tap toggle targets only the accepted edge");
        check(std::abs(fader->displayedDb()-float(20.*std::log10(second.gain)))<.01f&&
              fader->keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&
              editedChannel==other.id&&editedEdge==second.id&&editedOperation=="SET_WIRE_GAIN",
              "SOF edits the second source send, not source one's selected edge or the FOH fader");
        std::uint64_t addSource=0,addTarget=0;
        strip.onSofAdd=[&](auto source,auto target){addSource=source;addTarget=target;};
        strip.bind(mix,unpatched,false,false,send.to,{},false,{}, {},false,true,true);
        check(sendKey->getButtonText()=="+ Send"&&sendKey->isEnabled()&&!tapKey->isVisible()&&
              addSource==0,"unpatched fader offers explicit add without creating anything on viewing");
        sendKey->onClick();
        check(addSource==unpatched.id&&addTarget==send.to,"explicit Add Send forwards the exact source and destination");
        check(!fader->keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&editedChannel==other.id,
              "unpatched channel never falls through to the FOH fader during SOF");
        unpatched.out=send.to;
        strip.bind(mix,unpatched,false,false,send.to,{},false,{}, {},false,false,true);
        check(sendKey->getButtonText()=="PRIMARY OUT"&&!sendKey->isEnabled(),
              "primary-only route is not misrepresented as an editable parallel send");
        strip.bind(mix,other,false,false,0);
        check(!sendKey->isVisible()&&!tapKey->isVisible(),"ordinary strip restores its processing view");
        check(fader->displayedDb()==other.db&&fader->keyPressed(juce::KeyPress(juce::KeyPress::upKey))&&
              editedOperation=="SET_FADER"&&editedEdge==0,"returning to MAIN restores its original fader");
    }
    MixerIntentGate gate;auto r=gate.begin(*p,p->channels[0].id,"SET_FADER",-3.,1);
    check(r.isObject()&&r.getProperty("targetChannelId","").toString()=="9007199254740993","exact intent identity");
    check(!gate.begin(*p,p->main,"SET_FADER",0.,1).isObject(),"pending fenced");
    auto ack=std::make_unique<juce::DynamicObject>();ack->setProperty("requestId",r.getProperty("requestId",{}));ack->setProperty("status","ACCEPTED");ack->setProperty("deviceEpoch","91");ack->setProperty("graphRevision","25");ack->setProperty("rosterRevision","9");
    check(gate.acceptAck(juce::var(ack.release()))&&gate.pending.has_value(),"ack is not readback");
    gate.observe(*p,2);check(gate.pending.has_value(),"wrong value cannot complete");p->channels[0].db=-3;gate.observe(*p,3);check(!gate.pending,"later readback completes");
    check(!gate.begin(*p,p->main,"SET_FADER",0.,4).isObject(),"MAIN unsupported fenced");
    check(gate.begin(*p,p->channels[0].id,"SET_WIRE_GAIN",-6.,4,p->edges[0].id).isObject(),"SOF edge intent");
    p->epoch++;gate.observe(*p,5);check(!gate.pending,"epoch fence");
    auto edge=p->edges.front();auto remove=gate.begin(*p,edge.from,"WIRE_REMOVE",{},6,edge.id);
    check(remove.isObject()&&remove.getProperty("operation","").toString()=="APPLY_WIRE_TRANSACTION","wire transaction translation");
    check(remove.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("edgeId","").toString()==decimalText(edge.id),"exact remove identity");
    auto receipt=std::make_unique<juce::DynamicObject>();receipt->setProperty("requestId",remove.getProperty("requestId",{}));receipt->setProperty("status","ACCEPTED");receipt->setProperty("deviceEpoch",decimalText(p->epoch));receipt->setProperty("graphRevision","26");receipt->setProperty("rosterRevision","10");
    check(gate.acceptAck(juce::var(receipt.release())),"topology ACK");
    p->revision=26;p->roster=10;gate.observe(*p,7);check(gate.pending.has_value(),"wire still present");
    p->edges.clear();gate.observe(*p,8);check(!gate.pending&&gate.status=="Accepted","accepted remove readback");
    check(gate.begin(*p,edge.from,"WIRE_CONNECT",decimalText(edge.to),9).isObject(),"connect intent");
    gate.invalidate();check(!gate.begin(*p,edge.from,"WIRE_CONNECT",decimalText(p->main),10).isObject(),"no decorative MAIN wire");
    p->edges.push_back(edge);
    check(gate.begin(*p,edge.from,"SET_SEND_ENABLED",false,11,edge.id).isObject(),"send OFF does not delete wire");
    gate.invalidate();
    for(auto& c:p->channels)if(c.id==edge.from)c.out=p->main;
    EdgeView primary{100,edge.from,p->main,1,true,true,true,"POST_FADER"};
    p->edges.push_back(primary);
    auto clear=gate.begin(*p,edge.from,"WIRE_CLEAR_PRIMARY",{},11.1,primary.id);
    check(clear.isObject()&&clear.getProperty("payload",{}).getProperty("changes",{})[0].getProperty("op","").toString()=="REMOVE","clear exact primary edge");
    gate.invalidate();
    check(!gate.begin(*p,edge.from,"WIRE_CLEAR_PRIMARY",{},11.2,edge.id).isObject(),"parallel send cannot clear primary");
    check(gate.begin(*p,edge.from,"WIRE_ROUTE_ONLY",decimalText(edge.to),11.3).isObject(),"primary route-only gateway");
    gate.invalidate();
    // Actual MAIN/PFL transport identity and subsequent receipt settlement.
    p->mainAvailable=true;p->legacyRevision=3;
    auto master=gate.begin(*p,p->main,"SET_FADER",-2.,12);
    check(master.getProperty("action","").toString()=="routingM4Control"&&master.getProperty("parameter","").toString()=="masterGain","MAIN uses physical host gateway");
    auto masterAck=std::make_unique<juce::DynamicObject>();masterAck->setProperty("requestId",master.getProperty("requestId",{}));masterAck->setProperty("ok",true);
    masterAck->setProperty("channel",-1);masterAck->setProperty("parameter","masterGain");masterAck->setProperty("deviceEpoch",decimalText(p->epoch));masterAck->setProperty("routingRevision","3");
    check(gate.acceptAck(juce::var(masterAck.release()))&&gate.pending,"MAIN ACK waits for readback");
    gate.observe(*p,13);check(gate.pending.has_value(),"MAIN old value");
    for(auto& c:p->channels)if(c.id==p->main)c.db=-2;
    gate.observe(*p,14);check(!gate.pending&&gate.status=="Accepted","MAIN accepted readback");
    check(!gate.begin(*p,edge.from,"SET_PFL",true,15).isObject(),"PFL unavailable without a verified mixer intent identity");
    p->pflSelectable=true;p->pflEligible.insert(edge.from);
    auto cue=gate.begin(*p,edge.from,"SET_PFL",true,16);
    check(cue.getProperty("action","").toString()=="routingNativePfl","PFL uses its own intent gateway with no MON route");
    auto cueAck=std::make_unique<juce::DynamicObject>();cueAck->setProperty("requestId",cue.getProperty("requestId",{}));cueAck->setProperty("ok",true);
    check(gate.acceptAck(juce::var(cueAck.release()))&&gate.pending,"PFL ACK waits for selection readback");
    p->pflRequested=edge.from;gate.observe(*p,17);
    check(!gate.pending&&gate.status=="Accepted"&&!p->pflApplied,
          "PFL intent settles even without audible callback readback");
    NativeMixerBank bank;
    bank.setVisible(true); // Component hit-testing requires visibility even offscreen.
    bank.setBounds(0,0,626,866);
    bank.acceptSnapshot(snapshot);
    check(bank.visibleStrips()==3,"bank and MAIN");
    {
        auto measured=juce::JSON::parse(juce::JSON::toString(snapshot));
        auto* root=measured.getDynamicObject();
        const auto graph=measured.getProperty("graph",{});
        auto session=std::make_unique<juce::DynamicObject>();
        session->setProperty("authority","CHANNEL_ID");
        session->setProperty("deviceEpoch",measured.getProperty("device",{}).getProperty("epoch",{}));
        session->setProperty("routeRevision",graph.getProperty("revision",{}));
        session->setProperty("rosterRevision",graph.getProperty("rosterRevision",{}));
        root->setProperty("mixerSession",juce::var(session.release()));
        root->setProperty("nativeMainIntegratedLufs",-14.24);
        root->setProperty("nativeMainTruePeakDbtp",-1.1);
        const auto live=MixerProjection::read(measured);
        check(live&&live->mainIntegratedLufs==-14.24,"MAIN consumes only accepted integrated LUFS");
        NativeMixerBank meterBank;meterBank.setSize(626,866);meterBank.setVisible(true);
        meterBank.acceptSnapshot(measured);
        NativeMixerStrip* masterStrip=nullptr;NativeMixerStrip* inputStrip=nullptr;
        for(auto* child:meterBank.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child)){
            if(strip->identity()==live->main)masterStrip=strip;
            else inputStrip=strip;
        }
        check(masterStrip&&inputStrip,"LUFS probe has MAIN and ordinary strip");
        const auto hasSolo=[](const NativeMixerStrip& strip){
            for(auto* child:strip.getChildren())
                if(child->getTitle()=="Solo"&&child->isVisible())return true;
            return false;
        };
        auto* meter=dynamic_cast<MainIntegratedLufsDisplay*>(masterStrip->findChildWithID("strip-main-integrated-lufs"));
        const auto initialTip=juce::String::fromUTF8("Loudness: \xe2\x88\x92""14.2 LUFS \xc2\xb7 \xe2\x88\x92""1.1 dB TP");
        check(meter&&meter->isVisible()&&!meter->getBounds().isEmpty()&&
              meter->getDescription()==juce::String::fromUTF8("\xe2\x88\x92""14.2 LUFS")&&
              dynamic_cast<juce::TooltipClient*>(meter)&&dynamic_cast<juce::TooltipClient*>(meter)->getTooltip()==initialTip,
              "MAIN delivers measured LUFS and true peak without a fallback value");
        const auto hoverPos=meter->getLocalBounds().getCentre().toFloat();
        const auto hoverTime=juce::Time::getCurrentTime();
        const auto hover=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),hoverPos,
            juce::ModifierKeys{},0,0,0,0,0,meter,meter,hoverTime,hoverPos,hoverTime,0,false);
        meter->mouseEnter(hover);
        auto* tip=dynamic_cast<juce::Label*>(meterBank.findChildWithID("strip-main-loudness-callout"));
        check(tip&&tip->isVisible()&&tip->isAlwaysOnTop()&&tip->getText()==initialTip&&!tip->hitTest(12,12)&&
              meterBank.getLocalBounds().contains(tip->getBounds())&&tip->getHeight()==49,
              "MAIN tooltip appears on the real hover path, inside the host and transparent to input");
        root->setProperty("nativeMainTruePeakDbtp",-.7);
        meterBank.acceptSnapshot(measured);
        check(tip->isVisible()&&tip->getText()==juce::String::fromUTF8("Loudness: \xe2\x88\x92""14.2 LUFS \xc2\xb7 \xe2\x88\x92""0.7 dB TP"),
              "MAIN tooltip refreshes live true peak without resetting the hover");
        meter->mouseExit(hover);
        check(!tip->isVisible(),"MAIN tooltip disappears on mouse exit");
        check(!hasSolo(*masterStrip)&&hasSolo(*inputStrip)&&
              !inputStrip->findChildWithID("strip-main-integrated-lufs")->isVisible(),
              "SOLO remains on ordinary strips only");
        root->setProperty("nativeMainIntegratedLufs","-14.2");
        meterBank.acceptSnapshot(measured);
        check(meter->getDescription()==juce::String::fromUTF8("\xe2\x80\x94 LUFS"),
              "missing or invalid loudness clears previous reading, never fakes zero");
        root->setProperty("nativeMainIntegratedLufs",-12.0);
        measured.getProperty("mixerSession",{}).getDynamicObject()->setProperty("deviceEpoch","90");
        const auto stale=MixerProjection::read(measured);
        check(stale&&!stale->mainIntegratedLufs,"stale device authority cannot show a LUFS reading");
        {
            HardwareArtwork caps;
            HardwareKey key(caps,KeyKind::mute,"Mute");
            key.setBounds(0,0,104,32);key.setVisible(true);
            key.setState(juce::Button::buttonNormal);
            const auto idle=key.createComponentSnapshot(key.getLocalBounds(),true,1.f);
            key.setState(juce::Button::buttonOver);
            const auto hover=key.createComponentSnapshot(key.getLocalBounds(),true,1.f);
            const auto cap=keyFaceBounds({0.f,0.f,104.f,32.f});
            const juce::Rectangle<float> visibleCap{cap.x,cap.y,cap.w,cap.h};
            bool lit=false,spill=false;
            for(int y=0;y<idle.getHeight();++y)for(int x=0;x<idle.getWidth();++x){
                if(idle.getPixelAt(x,y)==hover.getPixelAt(x,y))continue;
                lit=true;if(!visibleCap.contains(float(x)+.5f,float(y)+.5f))spill=true;
            }
            check(lit&&!spill&&key.acceptedFace()==KeyFace::off,
                  "wide MAIN Mute hover lights the cap only and never changes accepted mute state");
        }
        for(const int bankWidth:{390,626,1600}){
            meterBank.setSize(bankWidth,866);
            const MainIntegratedLufsDisplay* display=nullptr;
            const juce::Component* mainMute=nullptr;
            for(auto* child:meterBank.getChildren())
                if(auto* strip=dynamic_cast<NativeMixerStrip*>(child);strip&&strip->identity()==live->main)
                    for(auto* control:strip->getChildren()){
                        if(auto* lufs=dynamic_cast<MainIntegratedLufsDisplay*>(control))display=lufs;
                        if(control->getTitle()=="Mute")mainMute=control;
                    }
            check(display&&mainMute,"MAIN retains the LUFS display and Mute when resized");
            const auto lcd=display->lcdBounds();
            check(lcd.getX()>=32&&lcd.getWidth()>=36&&
                  lcd.getHeight()==(display->getWidth()>=84?23:20)&&
                  display->getLocalBounds().contains(lcd)&&mainMute->getWidth()>=42,
                  "MAIN keeps the LUFS label outside the numeric LCD and preserves the Mute hitbox");
        }
    }
    {
        NativeMixerStrip* strip=nullptr;
        for(auto* child:bank.getChildren())if(auto* c=dynamic_cast<NativeMixerStrip*>(child))
            if(c->identity()==9007199254740993ULL)strip=c;
        check(strip!=nullptr,"channel identity strip");
        juce::var action;
        bank.onIntent=[&](juce::var q){action=q;};
        const auto pos=strip->row(Row::identity).getCentre().toFloat();
        const auto now=juce::Time::getCurrentTime();
        const auto mouse=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pos,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,strip,strip,now,pos,now,2,false);
        strip->mouseDoubleClick(mouse);
        check(action.getProperty("action",{}).toString()=="nativeChannelIdentityOpen"&&
            action.getProperty("channelId",{}).toString()=="9007199254740993"&&
            action.getProperty("operation",{}).isVoid(),"double click opens only the selected channel identity");
        bank.onIntent={};
    }

    {
        NativeMixerBank interlock;
        interlock.setVisible(true);interlock.setSize(626,866);
        interlock.acceptSnapshot(snapshot);
        NativeMixerStrip* host=nullptr;
        for(auto* child:interlock.getChildren())if(auto* strip=dynamic_cast<NativeMixerStrip*>(child))
            if(strip->identity()==9007199254740993ULL)host=strip;
        check(host!=nullptr,"structural/scalar fixture");
        NativeFaderPanel* fader=nullptr;
        for(auto* child:host->getChildren())if(auto* f=dynamic_cast<NativeFaderPanel*>(child))fader=f;
        check(fader!=nullptr,"fader target");
        std::vector<juce::var> sent;
        interlock.onIntent=[&](juce::var command){sent.push_back(command);};
        auto area=host->row(Row::effects).reduced(6,5).withTrimmedTop(27);
        const auto pos=juce::Point<float>(float(area.getRight()-10),float(area.getY()+NativeMixerStrip::fxRowHeight/2));
        const auto source=juce::Desktop::getInstance().getMainMouseSource();
        const auto time=juce::Time::getCurrentTime();
        host->mouseDown(juce::MouseEvent(source,pos,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,host,host,time,pos,time,1,false));
        check(sent.size()==1,"one rack mutation dispatched");
        check(fader->keyPressed(juce::KeyPress(juce::KeyPress::downKey)),"fader accepts local gesture during rack edit");
        check(sent.size()==1,"scalar held behind rack transaction");
        auto ack=std::make_unique<juce::DynamicObject>();
        ack->setProperty("requestId",sent.front().getProperty("requestId",{}));
        ack->setProperty("status","REJECTED");
        check(interlock.acceptAck(juce::var(ack.release())),"rack rejection correlated");
        check(sent.size()==1,"ACK alone does not release scalar");
        interlock.acceptSnapshot(snapshot);
        check(sent.size()==2,"fresh authoritative snapshot releases queued scalar");
    }
    {
        // Open a real anchored menu peer. Inspect its actual pixels to catch
        // a silent fallback to the default JUCE LookAndFeel.
        juce::TextButton anchor("IN");
        anchor.setBounds(40,40,120,26);
        anchor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        anchor.setVisible(true);
        auto menu=makeMixerSvgMenu();
        menu.addSectionHeader("IN - Input source");
        menu.addItem(1,"None",true,true);
        menu.addItem(2,"Music Player");
        menu.addItem(3,"Unavailable",false);
        juce::PopupMenu child;child.addItem(4,"Stereo pair");
        menu.addSubMenu("Available inputs",child);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor)
            .withMinimumWidth(248).withStandardItemHeight(27));
        auto* live=juce::Component::getCurrentlyModalComponent();
        check(live&&live!=&anchor&&live->isShowing(),"SVG menu uses live anchored popup");
        const auto image=live->createComponentSnapshot(live->getLocalBounds());
        check(image.isValid()&&image.getWidth()>=248,"SVG menu actual peer snapshot");
        const int x=image.getWidth()-44;
        int shell=0,selected=0,normal=0;
        juce::Image metal(juce::Image::RGB,image.getWidth(),image.getHeight(),true);
        juce::Graphics chassis(metal);HardwareArtwork::drawPopupChassis(chassis,metal.getBounds());
        for(int y=5;y<image.getHeight()-5;++y){
            const auto pixel=image.getPixelAt(x,y).getARGB();
            shell+=image.getPixelAt(x,y)==metal.getPixelAt(x,y);
            selected+=pixel==NativeSvgMenuLook::lit;
            normal+=pixel==NativeSvgMenuLook::row;
        }
        check(shell>4&&selected>=18&&normal>=36,"Figma popup renders distinct shell, selected and idle rows");
        if(argc>1){
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-menu-svg.png");
            check(!file.exists()||file.deleteFile(),"stale menu raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"SVG menu raster saved");
        }
        juce::PopupMenu::dismissAllActiveMenus();
        // Render the same scoped routing LookAndFeel used by IN/OUT/EXT, not
        // the generic application menu above. Submenus use that same skin.
        auto routing=makeRoutingSvgMenu();
        routing.addSectionHeader("IN - Physical input");
        routing.addItem(1,"None",true,true);
        auto mono=makeRoutingSvgMenu();mono.addItem(2,"Input 1");
        routing.addSubMenu("Mono inputs",mono);
        auto stereo=makeRoutingSvgMenu();stereo.addItem(3,"Input 1/2");
        routing.addSubMenu("Stereo inputs",stereo);
        routing.addItem(4,"Custom stereo L/R...");
        routing.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor));
        auto* routePeer=juce::Component::getCurrentlyModalComponent();
        check(routePeer&&routePeer!=&anchor&&routePeer->isShowing(),"routing dropdown has real popup peer");
        const auto raster=routePeer->createComponentSnapshot(routePeer->getLocalBounds());
        check(raster.isValid()&&raster.getWidth()>=234,"compact brushed routing menu width");
        int metalRows=0,routeRows=0;
        for(int y=8;y<raster.getHeight()-8;++y){
            const auto colour=raster.getPixelAt(raster.getWidth()-45,y);
            routeRows+=colour.getARGB()==0xff253035||colour.getARGB()==0xff384b51;
            metalRows+=colour.getRed()>=48&&colour.getRed()<=100&&colour.getRed()>=colour.getBlue()-14;
        }
        check(routeRows>=58&&metalRows>=5,"routing rows and brushed chassis both visible");
        if(argc>1){
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-routing-menu-debug.png");
            check(!file.exists()||file.deleteFile(),"replace routing popup raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"capture actual routing popup");
        }
        juce::PopupMenu::dismissAllActiveMenus();
        // Regression: the actual strip device dropdown must retain its rim
        // over rows and JUCE scroll zones. Also exercise an inactive tick.
        auto stripMenu=makeStripRouteSvgMenu();
        stripMenu.addSectionHeader("Windows Audio (Low Latency Mode)");
        stripMenu.addItem(1,"Speakers (Realtek(R) Audio)",false,true);
        stripMenu.addItem(2,"HP Z24n G2 (HD Audio Driver for Display Audio)");
        stripMenu.addSectionHeader("Windows Audio");
        for(int i=3;i<70;++i)stripMenu.addItem(i,"Playback device "+juce::String(i));
        stripMenu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor)
            .withMinimumWidth(294).withMaximumNumColumns(1));
        auto* stripPeer=juce::Component::getCurrentlyModalComponent();
        check(stripPeer&&stripPeer->isShowing(),"device selector is the actual popup");
        const auto stripRaster=stripPeer->createComponentSnapshot(stripPeer->getLocalBounds(),true,1.f);
        check(stripRaster.isValid()&&stripRaster.getWidth()>=294&&stripRaster.getHeight()>140,
              "long single-column device dropdown has a native peer raster");
        int leftEdge=0,rightEdge=0,checked=0,white=0;
        const auto rim=juce::Colour(StripRouteSvgMenuLook::edge);
        const auto isRim=[rim](juce::Colour c){
            return std::abs(int(c.getRed())-int(rim.getRed()))<=3&&
                std::abs(int(c.getGreen())-int(rim.getGreen()))<=3&&
                std::abs(int(c.getBlue())-int(rim.getBlue()))<=3&&c.getAlpha()>=245;
        };
        for(int py=9;py<stripRaster.getHeight()-9;++py){
            leftEdge+=isRim(stripRaster.getPixelAt(1,py));
            rightEdge+=isRim(stripRaster.getPixelAt(stripRaster.getWidth()-2,py));
            for(int px=stripRaster.getWidth()-38;px<stripRaster.getWidth()-10;++px){
                const auto colour=stripRaster.getPixelAt(px,py);
                checked+=colour.getRed()>93&&colour.getGreen()>157&&colour.getBlue()>167;
            }
        }
        for(int py=0;py<9;++py)for(int px=0;px<9;++px)
            white+=stripRaster.getPixelAt(px,py)==juce::Colours::white;
        check(leftEdge>stripRaster.getHeight()*9/10&&rightEdge>stripRaster.getHeight()*9/10,
              "device popup rim remains continuous on both sides, including scroll zones");
        check(!white&&checked>0,"device popup has no white corner and an inactive in-use row keeps its mark");
        if(argc>1){
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]))
                .getSiblingFile("native-strip-device-menu-debug.png");
            check(!file.exists()||file.deleteFile(),"replace strip device popup raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(stripRaster,stream),"capture strip device popup");
        }
        juce::PopupMenu::dismissAllActiveMenus();
        NativeSvgMenuLook appLook(NativeSvgMenuLook::Face::application),
                          appFlyoutLook(NativeSvgMenuLook::Face::applicationFlyout);
        const auto appFont=appLook.getPopupMenuFont();
        check(appFont==armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f)&&appFont.getHeight()>11.f,
              "application menu uses a 12px embedded Inter em, not an 11px line box");
        int w=0,h=0;
        appFlyoutLook.getIdealPopupMenuItemSize("New from I/O defaults",false,0,w,h);
        check(w+2*appFlyoutLook.getPopupMenuBorderSize()>=244&&h==29,
              "application cascade retains readable 28px rows and a gutter");
        auto app=makeApplicationSvgMenu();
        auto project=makeApplicationSvgMenu(true);project.addItem(9,"New from I/O defaults");
        app.addSubMenu("Project",project);
        app.addItem(1,juce::String::fromUTF8("Open mixer (.smix)…"));
        app.addSectionHeader("Native auxiliary tools");
        app.addItem(6,"MIDI & Control Surfaces");
        app.addItem(13,"Hide Browser (keep audio)");
        app.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor));
        auto* appPeer=juce::Component::getCurrentlyModalComponent();
        check(appPeer&&appPeer->isShowing(),"application menu uses the real anchored popup");
        const auto appRaster=appPeer->createComponentSnapshot(appPeer->getLocalBounds());
        check(appRaster.isValid()&&appRaster.getWidth()>=224,"application menu popup width matches WebView");
        if(argc>1){
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-application-menu-debug.png");
            check(!file.exists()||file.deleteFile(),"replace application menu raster");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(appRaster,stream),"capture actual application popup");
        }
        juce::PopupMenu::dismissAllActiveMenus();
        anchor.removeFromDesktop();
    }
    {
        MixerProjection current;
        current.admitted=current.liveRosterVerified=true;
        current.main=15;current.epoch=7;current.revision=4;current.roster=12;
        ChannelView first,spare,main;
        first.id=1;first.out=15;first.role="INPUT";first.known=true;
        first.displayOrdinal=1;first.name="CH 1";first.rackBypassed=false;current.globalFxBypassed=false;
        spare=first;spare.id=11;spare.displayOrdinal=5;spare.name="CH 5"; // outside the four-strip viewport
        main.id=15;main.role="MAIN";main.known=true;
        current.channels={first,spare,main};
        current.edges={{1,1,15,1.,true,true,true,"POST_FADER"},
                       {2,11,15,1.,true,true,true,"POST_FADER"}};
        const auto state=juce::JSON::parse(R"JSON({
          "device":{"epoch":"7","enabledInputs":[0],"inputEndpoints":[{"port":0,"label":"Input 1","active":true}]},
          "graph":{"channels":[{"role":"INPUT","id":"1"},{"role":"INPUT","id":"11"},{"role":"MAIN","id":"15"}]},
          "mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"7"}
        })JSON");
        auto rows=state.getProperty("graph",{}).getProperty("channels",{});auto& ch=*(*rows.getArray())[0].getDynamicObject();
        auto source=[&](const char* json){ch.setProperty("source",juce::JSON::parse(json));};
        const auto karaoke=juce::JSON::parse(R"JSON({
          "device":{"epoch":"7"},"mixerSession":{"authority":"CHANNEL_ID","deviceEpoch":"7"},
          "graph":{"channels":[{"id":"1","role":"INPUT"},{"id":"11","role":"INPUT"},{"id":"12","role":"INPUT"}]}
        })JSON");
        auto karaokeProjection=current;
        auto& music=karaokeProjection.channels[1];
        music.displayOrdinal=2;music.name="CH 2";music.stereo=true;
        music.db=-12.0412f;music.inputGain=0.;
        auto sfx=music;sfx.id=12;sfx.displayOrdinal=3;sfx.name="CH 3";
        karaokeProjection.channels.push_back(sfx);
        karaokeProjection.edges.push_back({3,12,15,1.,true,true,true,"POST_FADER"});
        const PhysicalChoice browser{"Browser Audio","BROWSER",-1,-1},pads{"SoundPad","PLAYER",-1,-1,"2"};
        const auto kRows=karaoke.getProperty("graph",{}).getProperty("channels",{});
        auto* bRow=(*kRows.getArray())[1].getDynamicObject();
        const auto* proposedBrowser=assistantKaraokeMediaTarget(karaokeProjection,karaoke,2,browser);
        const auto* proposedPads=assistantKaraokeMediaTarget(karaokeProjection,karaoke,3,pads);
        check(proposedBrowser&&proposedBrowser->id==11&&proposedPads&&proposedPads->id==12,
              "reference Karaoke maps Browser to CH 02 and SoundPad to CH 03");
        bRow->setProperty("source",juce::JSON::parse(R"({"sourceFormat":"MONO","portId":"in:0"})"));
        check(!assistantKaraokeMediaTarget(karaokeProjection,karaoke,2,browser)&&
              assistantKaraokeMediaTarget(karaokeProjection,karaoke,3,pads),
              "authored CH 02 is preserved without blocking free CH 03");
        bRow->setProperty("source",juce::JSON::parse(R"({"sourceFormat":"PLAYER","playerDeckId":"2"})"));
        check(!assistantKaraokeMediaTarget(karaokeProjection,karaoke,3,pads),"do not steal SoundPad from another strip");
        bRow->removeProperty("source");
        karaokeProjection.channels[1].db=-9.f;
        check(!assistantKaraokeMediaTarget(karaokeProjection,karaoke,2,browser),"do not use a customized spare strip");
        check(assistantInputSuggestion(current,state)==1,"exact empty graph offers a qualified input");
        check(assistantUnpatchedVocalTarget(current,state)==&current.channels[0],
              "explicit setup can prepare CH 01 before any microphone is routed");
        check(!assistantAutomaticVocalPin(current,state),"a generic pin is never an autonomous mic");
        state.getDynamicObject()->setProperty("device",juce::JSON::parse(R"JSON({
          "epoch":"7","backend":"Windows Audio","captureDevice":"Microphone (USB Audio)","playbackDevice":"Speakers",
          "enabledInputs":[4],"inputEndpoints":[{"port":4,"label":"Input 5","active":true}]
        })JSON"));
        const auto usb=assistantAutomaticVocalPin(current,state);
        check(usb&&usb->first==4,"single verified named non-ASIO mic uses its own active pin, not the reference pin");

        state.getDynamicObject()->setProperty("device",juce::JSON::parse(R"JSON({
          "epoch":"7","backend":"ASIO","captureDevice":"Maono ASIO","playbackDevice":"Maono ASIO",
          "enabledInputs":[0,1,2,3,4,5,6,7],"inputEndpoints":[
          {"port":0,"label":"Maono MIC In 1","active":true},{"port":1,"label":"Maono MIC In 2","active":true},
          {"port":2,"label":"Maono VC In 1","active":true},{"port":3,"label":"Maono VC In 2","active":true},
          {"port":4,"label":"Maono VC In 3","active":true},{"port":5,"label":"Maono VC In 4","active":true},
          {"port":6,"label":"Maono Loopback 1","active":true},{"port":7,"label":"Maono Loopback 2","active":true}]
        })JSON"));
        auto& sibling=*(*rows.getArray())[1].getDynamicObject();
        sibling.setProperty("source",juce::JSON::parse(R"({"sourceFormat":"BROWSER","sourceId":"3"})"));
        current.channels[2].rackBypassed=false;
        check(assistantRecipeTarget(current,state,current.channels[0],GuidedVocalFx::browserDucker)==&current.channels[1]&&
              assistantRecipeTarget(current,state,current.channels[0],GuidedVocalFx::mainDeEzzer)==&current.channels[2],
              "recipe uses verified Browser ChannelId 11, not ordinal/id 2, and actual MAIN");
        check(assistantRecipeTarget(current,state,current.channels[0],GuidedVocalFx::pitch)==&current.channels[0],
              "vocal effects stay on the mic");

        current.channels[0].effects.push_back({"Compressor","lease",false,"armix.builtin.channel-compressor.v1"});
        const auto mic=assistantAutomaticVocalPin(current,state);
        check(mic&&mic->first==0&&mic->second=="Maono MIC In 1",
              "live Browser and a prepared vocal rack must not block verified Mic 1");
        source(R"({"sourceFormat":"NONE","requestedSwitchTicket":"8","appliedSwitchTicket":"7"})");
        check(!assistantAutomaticVocalPin(current,state),"pending patch must not be replaced");
        source(R"({"sourceFormat":"MONO","portId":"in:0","requestedSwitchTicket":"8","appliedSwitchTicket":"8"})");
        check(assistantVocalTarget(current,state,true)&&assistantMicRouteMatches(state,1,0)&&
              !assistantAutomaticVocalPin(current,state),"accepted mic ACK works with prepared rack and never resubmits");
        source(R"({"sourceFormat":"STEREO","portId":"in:0","portIdRight":"in:1","requestedSwitchTicket":"8","appliedSwitchTicket":"8"})");
        check(assistantVocalTarget(current,state,true)&&assistantRoutedVocalPins(state,1)==std::pair{0,1}&&
              !assistantMicRouteMatches(state,1,0)&&!assistantAutomaticVocalPin(current,state),
              "Karaoke retains an existing exact CH 01 stereo route and never requests a mono repatch");
        source(R"({"sourceFormat":"STEREO","portId":"in:1","portIdRight":"in:0"})");
        check(assistantRoutedVocalPins(state,1)!=std::pair{0,1},"reversed pin order invalidates the original scope");
        source(R"({"sourceFormat":"STEREO","portId":"in:0","portIdRight":"in:1","requestedSwitchTicket":"9","appliedSwitchTicket":"8"})");
        check(!assistantRoutedVocalPins(state,1),"pending stereo route is not accepted evidence");
        source(R"({"sourceFormat":"STEREO","portId":"in:0","portIdRight":"in:1","bindingState":"NEEDS_REMAP"})");
        check(!assistantRoutedVocalPins(state,1),"stereo route requiring remap is not accepted evidence");
        source(R"({"sourceFormat":"STEREO","portId":"in:0","portIdRight":"in:0"})");
        check(!assistantRoutedVocalPins(state,1),"duplicate stereo pins cannot stand in for an active pair");
        current.channels[0].effects.clear();
        state.getDynamicObject()->setProperty("device",juce::JSON::parse(R"({
            "epoch":"7","enabledInputs":[0],"inputEndpoints":[{"port":0,"label":"Input 1","active":true}]
        })"));
        sibling.removeProperty("source");

        source(R"({"sourceFormat":"NONE","requestedSwitchTicket":"8","appliedSwitchTicket":"7"})");
        check(!assistantUnpatchedVocalTarget(current,state),"unpatched setup must not touch a pending route");
        source(R"({"sourceFormat":"BROWSER"})");
        check(!assistantUnpatchedVocalTarget(current,state),"do not reuse the browser strip for vocals");
        source(R"({"sourceFormat":"MONO","portId":"in:0"})");
        check(assistantInputSuggestion(current,state)==0,"CH1 hardware route suppresses setup on spare strips");
        check(assistantVocalTarget(current,state)==&current.channels[0],"verified CH 01 offers vocal preset");
        check(assistantMicRouteMatches(state,1,0)&&!assistantMicRouteMatches(state,1,1)&&
              !assistantMicRouteMatches(state,11,0),"auto vocal setup uses only the exact routed mic pin and channel");
        source(R"({"sourceFormat":"MONO","portId":"in:0","requestedSwitchTicket":"8","appliedSwitchTicket":"7"})");
        check(!assistantMicRouteMatches(state,1,0),"do not auto-install FX on a staged input switch");
        source(R"({"sourceFormat":"MONO","portId":"in:0","requestedSwitchTicket":"8","appliedSwitchTicket":"8"})");
        check(assistantMicRouteMatches(state,1,0),"engine-acknowledged input switch can continue without a second click");
        source(R"({"sourceFormat":"MONO","portId":"in:0"})");
        current.channels[0].effects.push_back({"User FX","lease",false,"example"});
        check(!assistantVocalTarget(current,state),"vocal preset never replaces an existing rack");
        current.channels[0].effects.clear();
        current.channels[0].name="Custom";
        check(!assistantVocalTarget(current,state),"vocal preset never renames a custom track");
        current.channels[0].name="CH 1";
        source(R"({"sourceFormat":"STEREO","portId":"in:0"})");
        check(!assistantVocalTarget(current,state),"both physical pins must be verified in stereo");
        source(R"({"sourceFormat":"MONO","portId":"in:0","requestedSwitchTicket":"8","appliedSwitchTicket":"7"})");
        check(!assistantVocalTarget(current,state),"vocal preset waits for the actual input switch receipt");
        source(R"({"sourceFormat":"MONO","portId":"in:0"})");
        current.channels[0].mute=true;
        current.channels[0].peakL=-60;
        check(assistantInputSuggestion(current,state)==0,"silent or muted CH1 remains an intentional hardware assignment");
        source(R"({"sourceFormat":"STEREO","bindingState":"NEEDS_REMAP"})");
        check(assistantInputSuggestion(current,state)==0,"a missing physical pin does not justify replacing an authored input");
        source(R"({"sourceFormat":"NONE","requestedSwitchTicket":"8","appliedSwitchTicket":"7"})");
        check(assistantInputSuggestion(current,state)==0,"do not offer setup during a known input handoff");
        source(R"({"sourceFormat":"BROWSER","sourceId":"3"})");
        check(assistantInputSuggestion(current,state)==0,"preserve Browser assigned to CH 1; do not substitute a spare strip");
        state.getDynamicObject()->setProperty("logicalInputRegistry",juce::JSON::parse(R"({"references":[{"channelId":"1","logicalId":"3"}]})"));
        check(assistantInputSuggestion(current,state)==0,"logical input intent suppresses setup even without a physical projection");
        state.getDynamicObject()->removeProperty("logicalInputRegistry");
        state.getDynamicObject()->setProperty("driverReadbackStale",true);
        check(assistantInputSuggestion(current,state)==0,"stale driver state cannot warrant a setup prompt");
    }
    {
        // Exercise the real owned desktop surface under the CI window manager,
        // not a fake readback or a headless callback that bypasses its guards.
        juce::var recoveryRequest;
        int submitted=0;
        NativeMixerHostSurface shell([&](juce::var q){recoveryRequest=std::move(q);++submitted;});
        shell.setBounds(40,40,555,780);
        shell.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        shell.setVisible(true);shell.showNative(true);
        const auto locate=[](auto&& self,juce::Component& c)->juce::TextButton*{
            if(c.getComponentID()=="mixer.workspace.audioIo")return dynamic_cast<juce::TextButton*>(&c);
            for(auto* child:c.getChildren())if(auto* found=self(self,*child))return found;
            return nullptr;
        };
        auto* pet=dynamic_cast<NativeSmartIoToast*>(shell.findChildWithID("mixer.smartIo.toast"));
        auto* petClose=pet?dynamic_cast<juce::Button*>(pet->findChildWithID("mixer.smartIo.dismiss")):nullptr;
        check(pet&&pet->isShowing()&&petClose&&petClose->isShowing()&&
              pet->caption()=="Here to help"&&submitted==0,
              "floating assistant is discoverable on a cold native shell without a device receipt");
        const auto uncoveredMain=[&]{
            const auto& bank=shell.nativeSurface().routingBank();
            const auto main=shell.getLocalArea(&bank,bank.pinnedMainColumn());
            return main.getWidth()>0&&!pet->getBounds().intersects(main);
        };
        check(uncoveredMain()&&pet->getBottom()>=shell.getHeight()-64&&
              pet->getBottom()<shell.getHeight(),
              "idle assistant leaves pinned MAIN visible, above the footer");
        auto* petDrag=pet->findChildWithID("mixer.smartIo.grip");
        check(petDrag&&pet->getComponentAt(20,30)==petDrag&&!pet->hitTest(2,2)&&
              !petClose->hitTest(0,0)&&petClose->hitTest(12,12)&&
              pet->getComponentAt(petClose->getBounds().getCentre())==petClose,
              "painted body owns drag, transparent corners pass through, and Close wins hit testing");
        shell.setBrowserMixerBody({0,0,310,shell.getHeight()});
        check(uncoveredMain()&&pet->getRight()==shell.getWidth()-10&&pet->getX()>=320,
              "right Browser dock takes priority over the mixer");
        shell.setBrowserMixerBody({245,0,310,shell.getHeight()});
        check(uncoveredMain()&&pet->getRight()<=235,"left Browser dock also leaves MAIN clear");
        shell.setBrowserMixerBody({});
        shell.showFirstPlaybackDevice("Verified ASIO interface");
        check(uncoveredMain(),"an Apply receipt cannot obscure MAIN in mixer-only mode");
        shell.showStartupSessionRestored(false,true);
        check(pet->caption()=="Previous mixer restored"&&pet->getDescription().contains("MAIN paused")&&submitted==0,
              "restore receipt is visible without waiting for connection-only chatter or dispatching audio");
        pet->clearStatus();
        check(pet->caption()!="Previous mixer restored","startup restore toast is shown once");
        pet->clearStatus();
        shell.setMixerPreferredZoom(80);
        shell.setSize(760,640);
        check(uncoveredMain(),"height fit and zoom do not expose MAIN to toast overlap");
        shell.setMixerPreferredZoom(100);
        shell.setSize(555,780);
        shell.setSmartIoPlaybackDevice("Saved interface");
        check(pet->caption()=="Audio device"&&pet->getDescription().contains("Saved interface")&&
              !petClose->isVisible()&&!pet->getDescription().contains("Your mixer is running"),
              "connected is not a verified live-audio claim");
        unsigned resumeRequests=0;
        shell.onResumeAudio=[&]{++resumeRequests;};
        shell.setRestoredOutputResumeAvailable(true);
        auto* resumeButton=dynamic_cast<juce::TextButton*>(&pet->primaryAction());
        check(resumeButton&&resumeButton->isVisible()&&
              resumeButton->getButtonText()=="Resume audio"&&resumeRequests==0,
              "a saved output hold presents one action without auto-starting output");
        if(resumeButton&&resumeButton->onClick)resumeButton->onClick();
        check(resumeRequests==1,"the assistant uses the same explicit Resume output command");
        shell.setRestoredOutputResumeAvailable(false);
        check(resumeButton&&!resumeButton->isVisible(),"stale Resume disappears when the route is no longer available");
        shell.onResumeAudio={};
        shell.setSmartIoPlaybackStatus(NativeSmartIoToast::MixerAudioStatus::working);
        check(pet->getDescription().contains("Your mixer is running smoothly"),
              "accepted working status and identity stay on the idle assistant");
        check(NativeSmartIoToastRenderProbe::settledBubbleIsOpaque(*pet),
              "settled idle bubble stays opaque while the transparent peer corners pass through");
        shell.setSmartIoPlaybackStatus(NativeSmartIoToast::MixerAudioStatus::checking);
        check(pet->getDescription().contains("I'm checking the audio connection")&&petClose->isShowing(),
              "visible status follows the current check state");
        shell.setSmartIoPlaybackStatus(NativeSmartIoToast::MixerAudioStatus::working);
        const auto idleCopy=pet->getDescription();
        check(shell.narrateAudioDevice("Saved interface",false)&&
              shell.narrateAudioDevice("Saved interface",true)&&pet->getDescription()==idleCopy&&submitted==0,
              "hot-plug changes queue behind visible status without audio commands");
        NativeSmartIoToastRenderProbe::expireMessage(*pet);
        check(pet->deviceSpeechVisible()&&pet->getDescription().contains("Routing restored")&&submitted==0,
              "verified return supersedes the obsolete queued loss message");
        check(shell.narrateAudioDevice("Saved interface",false)&&
              pet->getDescription().contains("Your audio device disconnected"),
              "a new disconnect replaces a visible obsolete return message");
        check(shell.narrateAudioDevice("Saved interface",false)&&
              pet->getDescription().contains("Your audio device disconnected"),
              "a repeated loss does not duplicate narration");
        check(NativeSmartIoToastRenderProbe::expiredSpeechLeavesRobot(*pet)&&submitted==0,
              "completed speech expires only its bubble, leaving painted interactive artwork");
        shell.setSmartIoPlaybackStatus(NativeSmartIoToast::MixerAudioStatus::checking);
        check(pet->isChatBubbleDismissed()&&pet->isShowing(),
              "a heartbeat change does not reopen finished narration");
        pet->showAssistant();
        pet->clearStatus();
        check(pet->present(NativeSmartIoToast::Stage::speech,"Mixer","First receipt.")&&
              pet->present(NativeSmartIoToast::Stage::speech,"Mixer","Queued receipt."),
              "prepare two narration receipts before recovery");
        pet->offerRecovery("Speakers","Choose a working output.");
        check(pet->recoveryShowing()&&pet->getDescription().contains("Choose a working output."),
              "an actionable recovery bypasses ordinary narration");
        pet->clearStatus();
        NativeSmartIoToastRenderProbe::expireMessage(*pet);
        check(!pet->getDescription().contains("Queued receipt."),
              "recovery cancels stale queued narration from the previous route");
        pet->showAssistant();
        pet->clearStatus();
        {
            const auto preferences=juce::File::getSpecialLocation(juce::File::tempDirectory)
                .getNonexistentChildFile("armix-assistant-probe-","",false);
            check(preferences.createDirectory().wasOk(),"create isolated assistant preferences");
            const auto positionFile=preferences.getChildFile("position.txt");
            NativeSmartIoToast sample;
            // JUCE's visible flag alone is not enough for the speech timer.
            // Host this specimen in the real visible window, like the robot.
            shell.addChildComponent(sample);
            sample.setPositionFile(positionFile);
            const juce::Rectangle<int> area{10,60,520,620};
            sample.placeIn(area,280);sample.setOverlayAvailable(true);
            check(sample.isShowing(),"bubble fixture must have a visible JUCE peer for its speech timer");
            auto* idLanguage=dynamic_cast<juce::Button*>(sample.findChildWithID("mixer.smartIo.languageId"));
            auto* enLanguage=dynamic_cast<juce::Button*>(sample.findChildWithID("mixer.smartIo.languageEn"));
            check(idLanguage&&enLanguage&&idLanguage->isVisible()&&enLanguage->isVisible(),
                  "the first Assistant prompt presents two real language buttons");
            int deviceApplies=0;
            sample.onUseDevice=[&]{++deviceApplies;};
            sample.offerRecovery("Test output");
            enLanguage->onClick();
            check(!enLanguage->isVisible()&&sample.recoveryShowing()&&deviceApplies==0,
                  "language choice reveals the retained recovery prompt without applying audio");
            sample.clearStatus();
            sample.offerStartup("Speakers",true,"No sound yet. Click to choose your output.",true);
            auto* primary=dynamic_cast<juce::Button*>(&sample.primaryAction());
            check(primary&&primary->isVisible()&&primary->getButtonText()=="See recommended output"&&
                  sample.caption()=="Recommended output"&&deviceApplies==0,
                  "the visible recovery prompt points to the verified suggestion without applying");
            check(NativeSmartIoToastRenderProbe::containsControl(sample,*primary),
                "the suggested output button stays inside the same opaque bubble");
            int selected=0;
            sample.showChoices("Choose your audio device",{{1,"Recommended Realtek",true,{}},
                {0,"Maono ASIO",false,{{2,"Input and output",false,{}},{3,"Output only",false,{}}}}},
                [&](int id){selected=id;});
            auto* row0=dynamic_cast<juce::Button*>(sample.findChildWithID("mixer.smartIo.choice0"));
            auto* row1=dynamic_cast<juce::Button*>(sample.findChildWithID("mixer.smartIo.choice1"));
            check(row0&&row1&&row0->isVisible()&&row1->isVisible()&&selected==0&&
                NativeSmartIoToastRenderProbe::containsControl(sample,*row0)&&
                NativeSmartIoToastRenderProbe::containsControl(sample,*row1),
                "device choices are real in-bubble buttons with no selection on open");
            row1->onClick();
            check(selected==0&&row0->getButtonText()=="Input and output",
                "selecting a group reveals modes without applying audio");
            row1->onClick();
            check(selected==3&&!row0->isVisible(),"explicit mode returns its original identity once");
            sample.clearStatus();
            auto* grip=sample.findChildWithID("mixer.smartIo.grip");
            {
                NativeSmartIoToast micOffer;
                micOffer.setPositionFile(preferences.getChildFile("id-offer").getChildFile("position.txt"));
                micOffer.placeIn(area,NativeSmartIoToast::preferredWidth);
                micOffer.setOverlayAvailable(true);
                auto* language=dynamic_cast<juce::Button*>(micOffer.findChildWithID("mixer.smartIo.languageId"));
                check(language&&language->isVisible(),"Indonesian mic offer fixture language button");
                language->onClick();
                micOffer.setInputOffer("Maono ASIO / Maono MIC In 1");
                check(NativeSmartIoToastRenderProbe::compactOffer(micOffer,micOffer.primaryAction()),
                    "mic offer fits its copy and buttons; the raised bubble still points at the robot head");
                check(NativeSmartIoToastRenderProbe::interfaceHasRoom(micOffer),
                    "approved interface artwork has a larger foreground lane without shrinking the action bubble");
                if(argc>1){
                    const auto output=juce::File::getCurrentWorkingDirectory()
                        .getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-assistant-compact-bubble.png");
                    check(!output.exists()||output.deleteFile(),"clear old compact bubble evidence");
                    const auto raster=NativeSmartIoToastRenderProbe::settledOfferRaster(micOffer);
                    juce::FileOutputStream stream(output);
                    check(raster.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),
                        "capture actual compact Indonesian mic-offer bubble");
                }
                micOffer.setInputOffer({});
                int accepts=0,skips=0;
                micOffer.onGuidedVocalChoice=[&](bool yes){if(yes)++accepts;else ++skips;};
                micOffer.setGuidedVocalQuestion("Mau pasang kompresor supaya volume vokal lebih rata?");
                auto* yes=dynamic_cast<juce::Button*>(&micOffer.primaryAction());
                // Both buttons are hosted inside the foreground action plate.
                auto* actions=yes?yes->getParentComponent():nullptr;
                auto* skip=actions?dynamic_cast<juce::Button*>(actions->findChildWithID("mixer.smartIo.manual")):nullptr;
                check(yes&&skip&&yes->getButtonText()=="Oke"&&skip->getButtonText()=="Lewati"&&
                    accepts==0&&skips==0&&NativeSmartIoToastRenderProbe::containsControl(micOffer,*yes)&&
                    NativeSmartIoToastRenderProbe::containsControl(micOffer,*skip),
                    "guided effect offers two visible controls and no implicit acceptance");
                yes->onClick();skip->onClick();
                check(accepts==1&&skips==1,"guided effect distinguishes opt-in from skipping");
            }
            const auto stable=sample.getBounds();
            const auto inspectNarration=[&](NativeSmartIoToast::Stage stage,const juce::String& message){
                if(stage==NativeSmartIoToast::Stage::sessionRestored){
                    sample.clearStatus();
                    sample.offerRestoredSession(message);
                    check(sample.caption()=="Previous mixer restored"&&sample.getDescription().contains(message),
                          "real session restore keeps its status and accessible detail");
                }else check(sample.present(stage,"CH 1",message),"accept the speech specimen");
                check(sample.getDescription().contains(message)&&!sample.isChatBubbleDismissed(),
                      "paint the requested speech specimen, not the preceding FIFO entry");
                check(sample.getBounds()==stable,"narration does not move or resize the robot popup");
                NativeSmartIoToastRenderProbe::forceNarrationMotion(sample);
                const auto inspectFrame=[&](juce::uint32 age){
                    juce::Image raster(juce::Image::ARGB,sample.getWidth(),sample.getHeight(),true);
                    juce::Graphics paint(raster);
                    NativeSmartIoToastRenderProbe::paint(sample,paint,age);
                    check(raster.getPixelAt(12,7).getAlpha()==0&&!grip->hitTest(12,7),
                          "narration clears the old card and passes clicks outside visible art");
                    check(NativeSmartIoToastRenderProbe::bubbleFrameIsOpaque(sample,raster,age),
                          "bubble body is fully opaque at every sampled entrance frame");
                    int glass=0;
                    for(int x=140;x<sample.getWidth()-30;++x)
                        for(int y=4;y<48;++y)if(raster.getPixelAt(x,y).getAlpha()>100)++glass;
                    return glass;
                };
                const auto launch=inspectFrame(0);
                (void)inspectFrame(26u);
                const auto apex=inspectFrame(smartIoBubbleApexMs);
                check(launch>50&&apex>launch,"bubble is visible immediately and expands at the cartoon pop apex");
                check(NativeSmartIoToastRenderProbe::lateTickNeedsRepaint(sample)&&
                      !NativeSmartIoToastRenderProbe::lateTickNeedsRepaint(sample),
                      "a delayed timer still invalidates the fully legible bubble exactly once");
                check(inspectFrame(smartIoBubblePopMs)>120,"opaque speech glass and text are painted beside the robot");
                check(sample.getBounds()==stable,"bubble keeps its position after entering");
                // Each raster specimen checks its own bubble, not one that
                // the production FIFO is still reading from the previous specimen.
                NativeSmartIoToastRenderProbe::expireMessage(sample);
            };
            inspectNarration(NativeSmartIoToast::Stage::inputPreparing,"Routing your mic.");
            inspectNarration(NativeSmartIoToast::Stage::vocalPreparing,"Preparing your vocal FX.");
            inspectNarration(NativeSmartIoToast::Stage::vocalReady,"Mic ready. Try speaking.");
            inspectNarration(NativeSmartIoToast::Stage::speech,"TWS disconnected. Waiting for output.");
            inspectNarration(NativeSmartIoToast::Stage::sessionRestored,"Latest autosaved settings restored");
            {
                NativeSmartIoToast narrow;
                narrow.setPositionFile(preferences.getChildFile("narrow").getChildFile("position.txt"));
                narrow.placeIn({10,60,220,120},220);
                narrow.setOverlayAvailable(true);
                auto* en=dynamic_cast<juce::Button*>(narrow.findChildWithID("mixer.smartIo.languageEn"));
                check(en!=nullptr,"narrow toast language control");
                en->onClick();
                const auto announcement=juce::String::fromUTF8(
                    "Suara tidak bisa keluar lewat perangkat tadi. Saya jaga setelan mixer kamu dan cari sambungan lain yang cocok. "
                    "Kalau sambungannya pulih, kita bisa lanjut dengar dari perangkat terakhir.");
                narrow.present(NativeSmartIoToast::Stage::speech,
                    "A-very-long-unbroken-driver-name-Realtek-PS22-48kHz-USB-TWS",announcement);
                check(NativeSmartIoToastRenderProbe::textFitsBubble(narrow)&&
                      narrow.getDescription().contains(announcement),
                      "long speech fits short narrow bubble and keeps full accessible text");
            }
            sample.clearStatus();
            sample.showAssistant();
            check(grip!=nullptr,"visible Smart I/O drag grip");
            const auto position=sample.getPosition();
            const auto when=juce::Time::getCurrentTime();
            const auto source=juce::Desktop::getInstance().getMainMouseSource();
            const auto md=juce::Point<float>{15.f,8.f};
            const auto event=[&](juce::Point<float> p,bool drag){
                return juce::MouseEvent(source,p,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
                    0,0,0,0,0,grip,grip,when,md,when,1,drag);
            };
            grip->mouseDown(event(md,false));
            grip->mouseDrag(event(md.translated(-88.f,-132.f),true));
            check(sample.getPosition()==position.translated(-88,-132),"drag follows first desktop delta");
            // After the peer moves under the held pointer, the next event's
            // local coordinates reset. The frozen desktop anchor must not.
            grip->mouseDrag(event(md.translated(-11.f,-14.f),true));
            grip->mouseUp(event(md,true));
            check(sample.getPosition()==position.translated(-99,-146)&&positionFile.existsAsFile(),
                  "drag moves only assistant and saves once when released");
            NativeSmartIoToast reopened;
            reopened.setPositionFile(positionFile);reopened.placeIn(area,280);
            check(reopened.getPosition()==sample.getPosition(),"assistant restores the saved position on reopen");
            const juce::Rectangle<int> small{8,48,310,206};
            reopened.placeIn(small,280);
            check(small.contains(reopened.getBounds()),"saved position remains reachable on smaller windows");
            check(reopened.caption()=="Here to help"&&
                  !reopened.findChildWithID("mixer.smartIo.languageEn")->isVisible(),
                  "stored language skips the first-use prompt");
            check(preferences.deleteRecursively(),"clean up isolated assistant preferences");
        }
        petClose->onClick();
        shell.setSize(570,780);
        check(pet->isShowing()&&!petClose->isVisible()&&submitted==0,
              "closed bubble stays closed through resize while the robot remains visible");
        shell.showFirstPlaybackDevice("Test verified playback");
        check(pet->isShowing()&&!petClose->isVisible()&&submitted==0,
              "a connection-only status cannot reopen the closed bubble");
        check(shell.narrateAudioDevice("Test verified playback",true)&&petClose->isVisible()&&submitted==0,
              "a verified recovery can still appear without replaying audio");
        petClose->onClick();
        shell.setSize(555,780);
        check(pet->isShowing()&&!petClose->isVisible()&&submitted==0,
              "bubble close does not dismiss the Assistant or dispatch audio");
        check(shell.offerAudioIoRecovery(23),"the visible robot can narrate a new recovery episode");
        check(petClose->isVisible(),"a new recovery reopens the bubble");
        check(submitted==1&&recoveryRequest.getProperty("action",{})==juce::var("secondaryOutputInventory")&&
              !shell.audioIoShowing()&&pet->recoveryShowing()&&uncoveredMain(),
              "disconnect asks the WASAPI output worker, not the primary device manager");
        shell.offerAudioIoRecovery(23);
        check(submitted==1,"same disconnect episode does not start a second scan");
        const auto findAction=[](auto&& self,juce::Component& parent,const juce::String& id)->juce::Button*{
            if(parent.getComponentID()==id)return dynamic_cast<juce::Button*>(&parent);
            for(auto* child:parent.getChildren())if(auto* match=self(self,*child,id))return match;
            return nullptr;
        };
        auto* use=findAction(findAction,*pet,"mixer.smartIo.useDevice");
        auto* manual=findAction(findAction,*pet,"mixer.smartIo.manual");
        auto unavailable=juce::JSON::parse(R"({"outputs":[],"recoveryScope":"91/4"})");
        unavailable.getDynamicObject()->setProperty("requestId",recoveryRequest.getProperty("requestId",{}));
        shell.secondaryOutputInventory(unavailable);
        check(use&&manual&&use->isShowing()&&!manual->isShowing()&&!shell.audioIoShowing(),
              "empty output inventory still allows retry without sending operator to setup");
        use->onClick();
        check(submitted==2&&recoveryRequest.getProperty("action",{})==juce::var("secondaryOutputInventory"),
              "retry performs only another independent output discovery");
        auto offeredRecovery=juce::JSON::parse(R"({"outputs":["Built-in Speakers","USB Headphones"],"recoveryScope":"91/4"})");
        offeredRecovery.getDynamicObject()->setProperty("requestId",recoveryRequest.getProperty("requestId",{}));
        shell.secondaryOutputInventory(offeredRecovery);
        use->onClick();
        auto* speakers=findAction(findAction,*pet,"mixer.smartIo.choice0");
        auto* headphones=findAction(findAction,*pet,"mixer.smartIo.choice1");
        check(speakers&&headphones&&speakers->isShowing()&&headphones->isShowing()&&
              speakers->getButtonText()=="Built-in Speakers"&&headphones->getButtonText()=="USB Headphones"&&
              NativeSmartIoToastRenderProbe::containsControl(*pet,*speakers)&&
              NativeSmartIoToastRenderProbe::containsControl(*pet,*headphones)&&
              juce::Component::getCurrentlyModalComponent()==nullptr&&submitted==2&&!shell.audioIoShowing(),
              "recovery outputs are real buttons inside the speech bubble and never apply on open");
        auto arrived=juce::JSON::parse(R"({"outputs":["Bluetooth Headphones"],"recommendedRecoveryOutput":"Bluetooth Headphones","recoveryScope":"91/4","playbackTopology":"9"})");
        shell.refreshAssistantRecoveryPlayback("9");
        check(submitted==3&&recoveryRequest.getProperty("action",{})==juce::var("secondaryOutputInventory")&&
              !speakers->isShowing()&&!headphones->isShowing()&&!shell.audioIoShowing(),
              "Windows topology refresh retires stale bubble choices without applying a route");
        arrived.getDynamicObject()->setProperty("requestId",recoveryRequest.getProperty("requestId",{}));
        shell.secondaryOutputInventory(arrived);
        use->onClick();
        check(submitted==4&&recoveryRequest.getProperty("action",{})==juce::var("standbyRecoverySelect"),
              "explicit recovery choice maps the newly discovered headset");
        auto primary=juce::JSON::parse(R"({"action":"standbyRecoverySelect","primaryApply":true,"ok":true,"selectedOutput":"Bluetooth Headphones"})");
        primary.getDynamicObject()->setProperty("requestId",recoveryRequest.getProperty("requestId",{}));
        shell.secondaryOutputAck(primary);
        check(pet->recoveryShowing()&&!shell.audioIoShowing()&&
              pet->getDescription().contains("Connecting MAIN output"),
              "when a temporary sink is unavailable the robot waits for canonical MAIN Apply without opening I/O");
        auto applied=juce::JSON::parse(R"JSON({"ok":true,"state":"ACCEPTED_LIVE","mixerBound":true,"outputMuted":false,"active":{"driverReadbackStale":false,"open":true,"authorized":true,"backend":"Windows Audio (Low Latency Mode)","playbackDevice":"Bluetooth Headphones"}})JSON");
        applied.getDynamicObject()->setProperty("requestId",recoveryRequest.getProperty("requestId",{}));
        shell.deviceApplyAck(applied);
        check(!pet->recoveryShowing()&&pet->getDescription().contains("Bluetooth Headphones"),
              "only verified canonical Apply finishes the robot's MAIN recovery");
        shell.clearAudioIoRecovery();
        check(!pet->recoveryShowing()&&!shell.audioIoShowing(),"primary recovery closes assistant offer without opening I/O");
        submitted=0;
        const auto startupCatalog=juce::JSON::parse(R"JSON({
          "firstSetup":true,"starterInputsAllowed":true,"driverReadbackStale":false,"verifiedFirstRunAsio":"USB Interface",
          "active":{"deviceGeneration":8,"driverReadbackStale":false,"authorized":true,"open":true,"backend":"Windows Audio","captureDevice":"","playbackDevice":"Built-in Speakers"},
          "types":[{"name":"ASIO","separate":false,"inputs":["USB Interface"],"outputs":["USB Interface"]},
                   {"name":"Windows Audio","separate":true,"inputs":["Built-in Mic"],"outputs":["Built-in Speakers"],"defaultCapture":"Built-in Mic"}]
        })JSON");
        shell.offerStartupAudioSetup();
        shell.deviceInventory(startupCatalog);
        const auto offered=assistantStartupChoices(startupCatalog);
        check(offered.size()==3&&offered[0]==NativeDeviceEndpoints{"ASIO","USB Interface","USB Interface"}&&
            offered[1]==NativeDeviceEndpoints{"Windows Audio","Built-in Mic","Built-in Speakers"}&&
            offered[2].capture.isEmpty(),"verified interface first; Windows mic and output-only remain real explicit choices");
        check(assistantPlaybackVerified(startupCatalog)&&!assistantRecommendedDevice(startupCatalog,offered),
            "do not recommend replacing verified playback when the user has not selected a mic");
        auto unboundCatalog=startupCatalog.clone();
        unboundCatalog.getProperty("active",{}).getDynamicObject()->setProperty("audioPathCode","NATIVE_ROUTE_UNBOUND");
        check(!assistantPlaybackVerified(unboundCatalog),
            "an open interface without an admitted MAIN route still needs output setup");
        const auto chosen=nativeDeviceRequest(startupCatalog,offered[0].backend,offered[0].capture,offered[0].playback,0.,0,"native-io-startup-test",true);
        check(chosen.getProperty("config",{}).getProperty("seedStarterInputs",{})==juce::var(true)&&
            submitted==1&&recoveryRequest.getProperty("action",{})==juce::var("nativeAssistantPlaybackInventory")&&
            use->isShowing()&&use->getButtonText()=="Choose device"&&manual->isShowing()&&
            !shell.audioIoShowing(),"startup with working playback still offers mic setup without opening Audio I/O");
        manual->onClick();
        check(shell.audioIoShowing(),"explicit Manual can still open full Audio I/O at startup");
        NativeAudioIoPanel* manualPanel=nullptr;
        for(auto* child:shell.getChildren())
            if(auto* panel=dynamic_cast<NativeAudioIoPanel*>(child))manualPanel=panel;
        if(!manualPanel)
            for(int i=0;i<juce::Desktop::getInstance().getNumComponents();++i)
                if(auto* window=dynamic_cast<juce::DocumentWindow*>(juce::Desktop::getInstance().getComponent(i)))
                    if(auto* panel=dynamic_cast<NativeAudioIoPanel*>(window->getContentComponent()))manualPanel=panel;
        check(manualPanel&&manualPanel->isShowing(),"startup manual action still owns the existing I/O panel");
        manualPanel->hide();
        submitted=0;
        auto* recovery=locate(locate,shell);
        check(recovery&&recovery->isShowing()&&submitted==0&&shell.nativeActive(),
              "real desktop shows native recovery without an automatic transaction");
        recovery->onClick();
        check(submitted==1&&recoveryRequest.getProperty("action",{})==juce::var("nativeAudioIoInventory")&&
                  shell.nativeActive(),
              "recovery opens only the canonical native inventory with no WebView adapter");
        const auto findTab=[](auto&& self,juce::Component& c,const juce::String& name)->juce::Button*{
            if(auto* b=dynamic_cast<juce::Button*>(&c);b&&b->getButtonText()==name)return b;
            for(auto* child:c.getChildren())if(auto* found=self(self,*child,name))return found;
            return nullptr;
        };
        const auto findPlayerAction=[](auto&& self,juce::Component& c,const char* id)->juce::Button*{
            if(c.getComponentID()==id)return dynamic_cast<juce::Button*>(&c);
            for(auto* child:c.getChildren())if(auto* found=self(self,*child,id))return found;
            return nullptr;
        };
        auto* playerTab=findTab(findTab,shell,"Player");
        auto* playerShortcut=findPlayerAction(findPlayerAction,shell,"mixer.header.player");
        check(playerTab&&!playerTab->isVisible()&&playerShortcut&&playerShortcut->isShowing(),
              "compact shell hides the Player tab, not the titlebar shortcut");
        const auto shortcutPoint=shell.getLocalPoint(playerShortcut,playerShortcut->getLocalBounds().getCentre());
        check(shell.getComponentAt(shortcutPoint)==playerShortcut,"compact Player shortcut owns its titlebar hit target");
        const int beforePlayer=submitted;
        playerShortcut->onClick();
        check(submitted==beforePlayer&&shell.playerRibbonVisible(),
              "compact Player shortcut shows transport without opening the owned window");
        shell.setPlayerRibbonTransport(false,true,true);
        constexpr const char* transportIds[]{"mixer.ribbon.player.previous","mixer.ribbon.player.toggle",
                                             "mixer.ribbon.player.stop","mixer.ribbon.player.next"};
        int previousRight=-1;
        for(const auto* id:transportIds){
            auto* control=findPlayerAction(findPlayerAction,shell,id);
            check(control&&control->isShowing()&&control->getWidth()==control->getHeight()&&
                    control->getX()>=previousRight&&dynamic_cast<prism::OpticalKey*>(control),
                  "compact Player transport presents four ordered round optical keys");
            previousRight=control->getRight();
        }
        auto* transport=findPlayerAction(findPlayerAction,shell,"mixer.ribbon.player.toggle");
        shell.setPlayerRibbonTransport(true,true,true);
        check(transport->getButtonText()=="Pause"&&transport->getTitle()=="Pause",
              "Player transport projects the actual playing state as Pause");
        shell.setSize(1200,780);
        check(playerTab->isShowing()&&playerShortcut->isShowing(),"desktop presents the Player tab and shortcut");
        const auto tabPoint=shell.getLocalPoint(playerTab,playerTab->getLocalBounds().getCentre());
        check(shell.getComponentAt(tabPoint)==playerTab,"desktop Player tab owns its hit target");
        playerTab->onClick();
        auto* open=findPlayerAction(findPlayerAction,shell,"mixer.ribbon.player.open");
        auto* queue=findPlayerAction(findPlayerAction,shell,"mixer.ribbon.player.queue");
        check(submitted==beforePlayer&&playerTab->getToggleState()&&open&&open->isShowing()&&queue&&queue->isShowing(),
              "desktop Player tab exposes the ribbon without opening the owned window");
        const auto openPoint=shell.getLocalPoint(open,open->getLocalBounds().getCentre());
        check(shell.getComponentAt(openPoint)==open,"Player ribbon Open receives the real pointer target");
        open->onClick();
        check(submitted==beforePlayer+1&&recoveryRequest.getProperty("action",{})==juce::var("nativeAuxPlayer"),
              "Player ribbon Open requests the same owned window");
        queue->onClick();
        check(submitted==beforePlayer+2&&recoveryRequest.getProperty("action",{})==juce::var("nativeAuxPlayerQueue"),
              "Player ribbon Queue requests the existing queue without changing audio setup");
        shell.setSize(555,780);
        auto* ioTab=findTab(findTab,shell,"Audio I/O");
        check(ioTab&&ioTab->isShowing(),"Audio I/O workflow remains available");
        const int beforeIo=submitted;ioTab->onClick();
        check(submitted==beforeIo+1&&recoveryRequest.getProperty("action",{})==juce::var("nativeAudioIoInventory"),
              "Audio I/O tab opens one canonical inventory request");
        {
            HardwareArtwork art;
            NativeAuxiliaryWindow<NativePlayerPanel> player(shell,"ArSon Player",art,452,684);
            check(player.present()&&player.ready(),"Player presents an actual owned modeless desktop peer");
            const auto raster=player.createComponentSnapshot(player.getLocalBounds(),true,1.f);
            check(raster.isValid(),"owned Player full window raster");
            if(argc>1){
                const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-player-owned-debug.png");
                check(!file.exists()||file.deleteFile(),"replace Player window raster");
                juce::FileOutputStream stream(file);
                check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"capture real owned Player window");
            }
            player.hide();check(!player.ready()&&player.present(),"Player can close and reopen the same peer");
            player.hide();
        }
        shell.removeFromDesktop();
    }
    {
        // Catalog management has its own owned modeless window and survives
        // changing mixer focus. It never reuses the insert picker or loads FX.
        {
            NativePanelLook look;
            juce::TextButton command("Apply");command.setSize(120,UtilityMetrics::action);
            panelUtilityAction(command);panelPrimary(command);
            const auto capture=[&](bool hover,bool down) {
                juce::Image image(juce::Image::ARGB,120,UtilityMetrics::action,true);
                juce::Graphics g(image);
                look.drawButtonBackground(g,command,juce::Colours::grey,hover,down);
                return image;
            };
            const auto idle=capture(false,false),hover=capture(true,false),pressed=capture(true,true);
            command.setToggleState(true,juce::dontSendNotification);
            const auto latched=capture(false,false);
            const auto blueEnergy=[](const juce::Image& im){
                unsigned sum=0;for(int y=0;y<im.getHeight();++y)
                    for(int x=0;x<im.getWidth();++x){const auto c=im.getPixelAt(x,y);sum+=c.getBlue()*c.getAlpha()/255;}
                return sum;
            };
            check(blueEnergy(pressed)>blueEnergy(hover)&&blueEnergy(latched)>blueEnergy(idle),
                  "utility lamp visibly lights on press and accepted toggle, not on default command");
            command.setToggleState(false,juce::dontSendNotification);
            panelUtilityHue(command,UtilityHue::orange);
            const auto orange=capture(false,false);
            const auto amber=orange.getPixelAt(58,20),blue=idle.getPixelAt(58,20);
            check(amber.getRed()>amber.getBlue()&&blue.getBlue()>blue.getRed(),
                  "OFF utility controls retain role colour without changing hit bounds");
            check(orange.getPixelAt(1,16).getAlpha()==0&&idle.getPixelAt(1,16).getAlpha()==0,
                  "idle coloured utility lenses do not emit outside the face");
            command.setEnabled(false);
            check(blueEnergy(capture(false,false))==blueEnergy(capture(true,true)),
                  "disabled utility lamp ignores pointer illumination");
        }
        juce::Component owner;owner.setBounds(15,15,768,680);
        owner.addToDesktop(juce::ComponentPeer::windowIsTemporary);owner.setVisible(true);
        HardwareArtwork art;
        NativeAuxiliaryWindow<NativeFxManager> manager(owner,"Plugin Manager",art,1108,356);
        auto data=juce::JSON::parse(R"JSON({"scanning":false,"message":"Ready - 2 VST3 effects","items":[{"id":"c","name":"Compressor","vendor":"Vendor A","category":"Dynamics","favorite":true},{"id":"d","name":"Delay","vendor":"Vendor B","category":"Delay"}],"builtIns":[{"id":"eq","name":"Parametric EQ","category":"EQ","showInPicker":true}],"scanPaths":[{"path":"C:/Shared/VST3","enabled":true,"available":true,"custom":false}]})JSON");
        manager.panel.read=[&]{return data;};
        std::vector<juce::var> commands;
        manager.panel.dispatch=[&](juce::var action){
            commands.push_back(std::move(action));
            if(commands.back().getProperty("action",{})==juce::var("scanVst3"))data.getDynamicObject()->setProperty("scanning",true);
        };
        check(manager.getCloseButton()&&manager.getCloseButton()->isEnabled(),
            "Plugin Manager Close is pointer-interactive before activating its window");
        check(manager.present(),"Plugin Manager owns a real modeless native peer");
        manager.panel.refresh();
        auto* search=dynamic_cast<juce::TextEditor*>(manager.panel.findChildWithID("fx.manager.search"));
        auto* list=dynamic_cast<juce::ListBox*>(manager.panel.findChildWithID("fx.manager.inventory"));
        auto* scan=dynamic_cast<juce::TextButton*>(manager.panel.findChildWithID("fx.manager.scan"));
        auto* favorite=dynamic_cast<juce::TextButton*>(manager.panel.findChildWithID("fx.manager.favorite"));
        check(search&&list&&scan&&favorite&&list->getModel()->getNumRows()==3,"manager presents real accepted catalogue and actions");
        check(search->getHeight()>=UtilityMetrics::field&&scan->getHeight()>=UtilityMetrics::field&&
              favorite->getHeight()>=UtilityMetrics::field,"Plugin Manager field and footer height parity");
        search->setText("vendor b",false);search->onTextChange();
        check(list->getModel()->getNumRows()==1,"manager searches by verified vendor");
        auto* rowFlags=list->getComponentForRowNumber(0);
        check(rowFlags&&rowFlags->getNumChildComponents()==2,"Both row flags are real buttons");
        auto* unstarred=dynamic_cast<juce::TextButton*>(rowFlags->findChildWithID("fx.manager.rowFavorite"));
        auto* unblocked=dynamic_cast<juce::TextButton*>(rowFlags->findChildWithID("fx.manager.rowListing"));
        check(unstarred&&unblocked&&!unstarred->getToggleState()&&!unblocked->getToggleState(),
              "Idle inventory flags follow accepted state");
        const auto visibleFlagInk=[](juce::TextButton& btn){
            const auto image=btn.createComponentSnapshot(btn.getLocalBounds(),true,1.f);
            int bright=0;
            for(int y=0;y<image.getHeight();++y)for(int x=0;x<image.getWidth();++x){
                const auto pixel=image.getPixelAt(x,y);
                if(pixel.getAlpha()>=190&&pixel.getRed()>=140&&pixel.getGreen()>=165)++bright;
            }
            return bright;
        };
        check(unstarred->getWidth()==28&&unblocked->getWidth()==28&&
              unstarred->getRight()<unblocked->getX()&&unblocked->getRight()<=rowFlags->getWidth(),
              "Dedicated action columns keep both 28px hit targets inside every row");
        for(auto* flag:{unstarred,unblocked}){
            const auto point=manager.panel.getLocalPoint(flag,flag->getLocalBounds().getCentre());
            check(manager.panel.getComponentAt(point)==flag&&visibleFlagInk(*flag)>=20,
                  "Idle star and block stay legible and pointer-reachable without a hover or active glow");
        }
        list->selectRow(0);check(favorite->isEnabled(),"selected VST3 supports favorite");
        favorite->onClick();
        check(commands.size()==1&&commands.back().getProperty("action",{})==juce::var("setPluginFavorite")&&
            commands.back().getProperty("id",{})==juce::var("d"),"filtered action keeps canonical catalogue identity");
        search->setText({},false);search->onTextChange();
        auto* vendorSort=dynamic_cast<juce::Button*>(manager.panel.findChildWithID("fx.manager.sort.1"));
        check(vendorSort&&vendorSort->isShowing()&&vendorSort->getWidth()>0,"vendor header is a real sort button");
        vendorSort->onClick();
        check(list->getSelectedRow()==2,"ascending vendor sort keeps the selected Delay by ID");
        vendorSort->onClick();
        check(list->getSelectedRow()==0,"descending vendor sort reverses direction and keeps Delay");
        scan->onClick();check(commands.size()==2&&!scan->isEnabled()&&list->getModel()->getNumRows()==3,
            "scan uses native dispatcher and keeps inventory visible while busy");
        data.getDynamicObject()->setProperty("scanning",false);manager.panel.refresh();
        check(scan->isEnabled()&&manager.ready(),"accepted completion leaves manager available");
        auto* removeListing=dynamic_cast<juce::TextButton*>(manager.panel.findChildWithID("fx.manager.listing"));
        auto* folders=dynamic_cast<juce::ListBox*>(manager.panel.findChildWithID("fx.manager.folders"));
        auto* folderAdd=dynamic_cast<juce::TextButton*>(manager.panel.findChildWithID("fx.manager.addFolder"));
        check(removeListing&&folders&&folderAdd&&folderAdd->getTitle()=="Add VST3 scan folder","direct library and folder-list actions");
        search->setText("vendor b",false);search->onTextChange();list->selectRow(0);
        check(removeListing->isEnabled(),"selected user VST3 can be removed");
        removeListing->onClick();
        check(commands.back().getProperty("action",{})==juce::var("setPluginListed")&&
              commands.back().getProperty("id",{})==juce::var("d")&&commands.back().getProperty("listed",{})==juce::var(false),
              "removal dispatches canonical selected row, not a path");
        data.getProperty("items",{})[1].getDynamicObject()->setProperty("hidden",true);
        manager.panel.refresh();
        check(list->getModel()->getNumRows()==0&&readFxChoices(data,true).size()==2,"accepted removal updates manager and picker");
        auto row=juce::var(new juce::DynamicObject());row.getDynamicObject()->setProperty("path","C:/User/VST3");
        row.getDynamicObject()->setProperty("custom",true);row.getDynamicObject()->setProperty("enabled",true);
        data.getDynamicObject()->setProperty("scanPaths",juce::var(juce::Array<juce::var>{
            data.getProperty("scanPaths",{})[0],row}));
        manager.panel.refresh();
        check(folders->getModel()->getNumRows()==2,"scan sources appear as separate rows");
        auto* system=folders->getComponentForRowNumber(0);
        auto* custom=folders->getComponentForRowNumber(1);
        auto* systemPower=system?dynamic_cast<juce::TextButton*>(system->findChildWithID("fx.manager.folderAction")):nullptr;
        auto* customRemove=custom?dynamic_cast<juce::TextButton*>(custom->findChildWithID("fx.manager.folderAction")):nullptr;
        auto* pathHelp=custom?dynamic_cast<juce::SettableTooltipClient*>(custom):nullptr;
        check(pathHelp&&pathHelp->getTooltip()=="C:/User/VST3"&&systemPower&&customRemove&&
              systemPower->getTitle()=="Disable system folder"&&customRemove->getTitle()=="Remove scan folder",
              "full path stays on hover; protected system rows toggle while custom rows can be removed");
        check(manager.panel.getLocalPoint(folderAdd,folderAdd->getLocalBounds().getCentre()).x==
              manager.panel.getLocalPoint(systemPower,systemPower->getLocalBounds().getCentre()).x,
              "scan folder add and power share a vertical centreline");
        check(removeListing->getWidth()>=123,"remove-from-list caption has a wider footer key");
        const auto beforeFolderMenu=commands.size();
        const auto folderLocal=juce::Point<float>(12.f,18.f);
        const auto folderClickTime=juce::Time::getCurrentTime();
        custom->mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),folderLocal,
            juce::ModifierKeys::rightButtonModifier,0,0,0,0,0,custom,custom,folderClickTime,folderLocal,folderClickTime,1,false));
        const auto* folderMenu=juce::Component::getCurrentlyModalComponent();
        check(folderMenu&&folderMenu->isShowing()&&commands.size()==beforeFolderMenu,
              "right click opens the exact folder menu without removing anything");
        juce::PopupMenu::dismissAllActiveMenus();
        customRemove->onClick();
        check(commands.back().getProperty("action",{})==juce::var("removeScanFolder")&&
              commands.back().getProperty("path",{})==juce::var("C:/User/VST3"),
              "custom bin removes the exact configured scan location, not the system folder");
        systemPower->onClick();
        check(commands.back().getProperty("action",{})==juce::var("setSystemScanFolderEnabled")&&
              commands.back().getProperty("path",{})==juce::var("C:/Shared/VST3")&&
              commands.back().getProperty("enabled",{})==juce::var(false),"system row cannot dispatch a deletion");
        folderAdd->onClick();
        check(commands.back().getProperty("action",{})==juce::var("addScanFolder"),"folder-plus opens the canonical chooser");
        search->setText("",false);search->onTextChange();

        if(argc>1){
            const auto raster=manager.createComponentSnapshot(manager.getLocalBounds());
            check(raster.isValid()&&raster.getPixelAt(600,8).getBlue()>raster.getPixelAt(600,37).getBlue()+12,
                  "Plugin Manager caption has Figma optical relief, not stock titlebar");
            check(manager.getCloseButton()&&manager.getCloseButton()->getBounds().getCentreX()>1000,
                  "Plugin Manager keeps shared reachable Close button");
            const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-plugin-manager.png");
            check(!file.exists()||file.deleteFile(),"remove stale Plugin Manager raster");
            juce::FileOutputStream stream(file);
            check(raster.isValid()&&stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(raster,stream),"save live Plugin Manager raster");
        }
        check(commands.size()==6,"favorite, scan, listing and all three folder actions dispatch exactly once");
        const auto beforeClose=commands.size();
        manager.hide();check(!manager.ready()&&commands.size()==beforeClose,"closing manager does not touch mixer commands");
        owner.removeFromDesktop();
    }
    probeNativeFxRackGesture(snapshot);
    probeNativeWireSnap(snapshot,nullptr);
    const auto findButton = [&](const juce::String& name) -> juce::Button* {
        auto descend=[&](auto&& self, juce::Component& parent)->juce::Button* {
            for(auto* child:parent.getChildren()){
                if(child->getName()==name)if(auto* b=dynamic_cast<juce::Button*>(child))return b;
                if(auto* found=self(self,*child))return found;
            }
            return nullptr;
        };
        return descend(descend,bank);
    };
    auto* routeRail = findButton("Input/output section");
    auto* effectsRail = findButton("FX rack or gain section");
    auto* wireRail = findButton("Wire section");
    auto* gainMode = findButton("GAIN");
    check(routeRail && effectsRail && wireRail && gainMode, "rail and toolbar buttons exist");
    check(routeRail->getWantsKeyboardFocus() && effectsRail->getWantsKeyboardFocus()
          && wireRail->getWantsKeyboardFocus(), "rail supports focus traversal");
    const auto checkRail = [&](juce::Button& button, Row row) {
        const auto layout = solveLayout(bank.getHeight() - 62, bank.foldState(), bank.getHeight() < 800);
        auto expected = juce::Rectangle<int>{0, 42 + int(layout.top(row)), 27, int(layout.height(row))};
        check(button.getBounds() == expected, "rail row geometry");
        check(bank.getComponentAt(expected.getCentre()) == &button, "rail pointer reaches button");
        for (auto* child : bank.getChildren())
            if (auto* strip = dynamic_cast<NativeMixerStrip*>(child))
                check(strip->row(row).translated(0, strip->getY()).getVerticalRange()
                      == expected.getVerticalRange(), "rail aligned with strip and MAIN");
    };
    const auto click = [](juce::Component& button) {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto position = button.getLocalBounds().getCentre().toFloat();
        const auto time = juce::Time::getCurrentTime();
        const auto event = [&](juce::ModifierKeys mods) {
            return juce::MouseEvent(source, position, mods, 0, 0, 0, 0, 0, &button, &button,
                                    time, position, time, 1, false);
        };
        button.mouseDown(event(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        button.mouseUp(event({}));
    };
    {
        // Actual component geometry: a compact strip must not hide the
        // fifth through eighth insert from pointer/keyboard navigation.
        auto rack=*p;auto& row=rack.channels.front();row.effects.clear();
        for(int i=0;i<8;++i)row.effects.push_back({"FX "+juce::String(i+1),"instance-"+juce::String(i+1),false,"armix.eq"});
        HardwareArtwork artwork;
        {
            // Compare the painted plateau and the two bevel strokes to the
            // checked-in, hash-pinned Figma exports. The ON frame has two
            // bright strokes; the old synthetic +55 top-minus-bottom rule
            // incorrectly rejected that original artwork.
            using namespace NativeMixerArtworkBinary;
            const auto on=juce::ImageFileFormat::loadFrom(rack_row_on_png,rack_row_on_pngSize);
            const auto off=juce::ImageFileFormat::loadFrom(rack_row_off_png,rack_row_off_pngSize);
            const auto well=juce::ImageFileFormat::loadFrom(rack_well_png,rack_well_pngSize);
            check(on.isValid()&&off.isValid()&&well.isValid(),"Figma rack references decode");
            const auto avg=[](const juce::Image& im,juce::Rectangle<int> region,int y) {
                int r=0,green=0,blue=0;
                const auto left=region.getX()+region.getWidth()/4;
                const auto right=region.getRight()-region.getWidth()/4;
                for(int x=left;x<right;++x){
                    const auto c=im.getPixelAt(x,y);
                    r+=c.getRed();green+=c.getGreen();blue+=c.getBlue();
                }
                const auto n=right-left;
                return std::array<int,3>{r/n,green/n,blue/n};
            };
            const auto checkProfile=[&](const juce::Image& raster,juce::Rectangle<int> dest,
                                        const juce::Image& source,const char* message) {
                // Top and bottom five-pixel strips must survive compact
                // width, as must the shaded center. Compare RGB, not only
                // red, to detect tinting as well as a lost bevel.
                for(const int edge:{0,1,3,-4,-2,-1}){
                    const auto y=[](int h,int i){return i<0?h+i:i;};
                    const auto reference=avg(source,source.getBounds(),y(source.getHeight(),edge));
                    const auto painted=avg(raster,dest,dest.getY()+y(dest.getHeight(),edge));
                    for(std::size_t c=0;c<3;++c)check(std::abs(painted[c]-reference[c])<=4,message);
                }
                for(const int percent:{25,50,75}){
                    const auto reference=avg(source,source.getBounds(),source.getHeight()*percent/100);
                    const auto painted=avg(raster,dest,dest.getY()+dest.getHeight()*percent/100);
                    for(std::size_t c=0;c<3;++c)check(std::abs(painted[c]-reference[c])<=4,message);
                }
            };
            for(const int width:{126,160,169}){
                juce::Image raster(juce::Image::RGB,width+6,122,true);
                juce::Graphics g(raster);
                const juce::Rectangle<int> onRect{3,12,width,30},offRect{3,44,width,30};
                artwork.drawRackWell(g,raster.getBounds());
                int lo=255,hi=0;
                for(int y=10;y<60;++y)for(int x=20;x<width-16;++x){
                    const auto v=int(raster.getPixelAt(x,y).getRed());
                    lo=juce::jmin(lo,v);hi=juce::jmax(hi,v);
                }
                check(hi>lo&&hi-lo<18,"original grain retained, no raised sheen in well");
                artwork.drawRackSlot(g,onRect,true);
                artwork.drawRackSlot(g,offRect,false);
                checkProfile(raster,onRect,on,"active rack slot preserves Figma bevel and gradient");
                checkProfile(raster,offRect,off,"bypassed rack slot preserves Figma bevel and gradient");
                check(avg(raster,onRect,12)[0]>avg(raster,offRect,44)[0]+10,
                      "active and bypass rack surfaces remain distinguishable");
                const auto wellRed=avg(raster,raster.getBounds(),88)[0];
                check(std::abs(wellRed-avg(well,well.getBounds(),well.getHeight()*3/4)[0])<=4
                      &&avg(raster,onRect,26)[0]>wellRed+10,
                      "rack well remains recessed and samples the exact Figma material");

            }
        }
        juce::String operation,identity;std::uint64_t actionSlot=99;
        NativePanelLook scrollLook;
        NativeMixerStrip strip(artwork,[&](auto id,auto op,auto v,auto slot,auto){check(id==row.id,"FX action channel");operation=op;identity=v.toString();actionSlot=slot;},[](auto){},scrollLook);
        const auto layout=solveLayout(610,{true,true,true,ProcessingView::effects},true);
        strip.setVisible(true);strip.setBounds(0,0,149,int(layout.extent()));
        strip.setLayout(layout,{true,true,true,ProcessingView::effects});
        strip.bind(rack,row,false,false,0);
        std::uint64_t accessed=0;std::size_t clicked=99;
        juce::Point<int> menuAnchor;
        std::size_t popupSlot=99;
        strip.onFxRack=[&](auto id,juce::Point<int>){accessed=id;};
        strip.onFxSlot=[&](auto id,auto slot,auto token,bool popup,juce::Point<int> at){
            check(id==row.id&&token==row.effects[slot].instance,"scroll hit exact FX identity");
            if(popup){popupSlot=slot;menuAnchor=at;}else clicked=slot;
        };
        juce::Button* access=nullptr;
        for(auto* child:strip.getChildren())if(child->getName()=="FX Rack access")access=dynamic_cast<juce::Button*>(child);
        check(access&&access->isVisible()&&access->isEnabled()&&access->getWantsKeyboardFocus(),"full rack keyboard menu target");
        click(*access);check(accessed==row.id,"count opens exact channel rack");
        juce::Button* add=nullptr;
        for(auto* child:strip.getChildren())if(child->getName()=="Add FX")add=dynamic_cast<juce::Button*>(child);
        check(add&&add->isVisible()&&add->isEnabled()&&add->getWantsKeyboardFocus()&&
              !add->getBounds().intersects(access->getBounds()),"full rack keeps separate keyboard Add action visible");
        std::uint64_t addTarget=0;
        strip.onFxAdd=[&](auto id,bool header){check(header,"Add header anchor");addTarget=id;};
        accessed=0;click(*add);
        check(accessed==row.id&&addTarget==0&&operation.isEmpty(),"full rack opens management without mutating inserts");
        auto area=strip.row(Row::effects).reduced(6,5).withTrimmedTop(27);
        const int capacity=(area.getHeight()+NativeMixerStrip::fxRowGap)/NativeMixerStrip::fxPitch;
        check(capacity>0&&capacity<8,"compact fixture overflows");
        juce::ScrollBar* scroll=nullptr;
        for(auto* child:strip.getChildren())if(child->getName()=="FX rack scrollbar")scroll=dynamic_cast<juce::ScrollBar*>(child);
        check(scroll&&scroll->isVisible()&&scroll->getWantsKeyboardFocus(),"overflow has interactive focusable scrollbar");
        check(scroll->getBounds().getWidth()==12&&area.contains(scroll->getBounds()),"compact reserved scrollbar lane");
        check(scroll->getCurrentRangeSize()==capacity&&scroll->getMaximumRangeLimit()==8.0,"thumb reflects visible rows");
        const auto lane=scroll->getBounds();
        const auto source=juce::Desktop::getInstance().getMainMouseSource();
        const auto time=juce::Time::getCurrentTime();
        const auto event=[&](juce::Point<float> position,juce::ModifierKeys mods){
            return juce::MouseEvent(source,position,mods,0,0,0,0,0,&strip,&strip,time,position,time,1,false);
        };
        juce::MouseWheelDetails wheel{};wheel.deltaY=-1.0f;
        for(int i=0;i<12;++i)strip.mouseWheelMove(event(area.getCentre().toFloat(),{}),wheel);
        check(scroll->getCurrentRangeStart()==8-capacity,"wheel synchronizes thumb to bottom");
        const juce::Point<float> last{float(area.getX()+45),float(area.getY()+(capacity-1)*NativeMixerStrip::fxPitch+NativeMixerStrip::fxRowHeight/2)};
        strip.mouseDown(event(last,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check(clicked==99,"insert editor does not open on press");
        strip.mouseUp(event(last,{}));
        check(clicked==7,"eighth FX reachable on release after local scroll");
        const auto openContext=event(last,juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
        strip.mouseDown(openContext);
        check(popupSlot==7&&menuAnchor==openContext.getScreenPosition()&&operation.isEmpty(),
              "FX right-click anchors the exact scrolled slot without a mixer command");

        strip.mouseDown(event({float(lane.getX()-12),last.y},juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check(operation=="REMOVE_INSERT"&&identity==row.effects[7].instance&&actionSlot==7,"remove hit exact eighth insert");
        strip.mouseDown(event({float(area.getX()+10),last.y},juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check(operation=="FX_SLOT_POWER"&&actionSlot==7,"power hit separate from editor and remove");
        operation.clear();clicked=99;
        strip.mouseDown(event(lane.getCentre().toFloat(),juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        check(operation.isEmpty()&&clicked==99,"scrollbar lane cannot invoke insert commands");
        scroll->setCurrentRangeStart(0.0,juce::sendNotificationSync);
        const juce::Point<float> first{last.x,float(area.getY()+NativeMixerStrip::fxRowHeight/2)};
        strip.mouseDown(event(first,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        strip.mouseUp(event(first,{}));
        check(clicked==0,"thumb navigation synchronizes insert hit testing");
        for(int i=0;i<12;++i)strip.mouseWheelMove(event(area.getCentre().toFloat(),{}),wheel);
        if(argc>1){
            auto image=strip.createComponentSnapshot(strip.getLocalBounds(),true,1.f);
            auto output=juce::File(argv[1]).getSiblingFile("native-mixer-rack-detail.png");
            check(!output.exists()||output.deleteFile(),"stale rack detail");
            juce::FileOutputStream stream(output);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"rack detail capture");
        }
        strip.setLayout(solveLayout(610,{true,false,true,ProcessingView::effects},true),{true,false,true,ProcessingView::effects});
        check(!access->isVisible()&&!add->isVisible()&&!scroll->isVisible(),"folded FX rack controls hidden");
        row.effects.resize(1);
        strip.setLayout(layout,{true,true,true,ProcessingView::effects});strip.bind(rack,row,false,false,0);
        check(!scroll->isVisible(),"no scrollbar when all rows fit");
        for(int i=1;i<capacity;++i)row.effects.push_back({"FX "+juce::String(i+1),"instance-"+juce::String(i+1),false,"armix.eq"});
        strip.bind(rack,row,false,false,0);
        check(scroll->isVisible()&&scroll->getMaximumRangeLimit()==capacity+1,"Add FX row counts toward overflow");
        accessed=0;click(*add);
        check(add->isVisible()&&addTarget==row.id&&accessed==0,"Add opens picker even when the inline row is clipped");
        strip.setLayout(layout,{true,true,true,ProcessingView::gain});
        check(!scroll->isVisible(),"gain view has no FX scrollbar");
    }
    for (int i = 0; i < 12; ++i) {
        bank.setSize(i % 2 ? 750 : 626, i % 2 ? 760 : 866);
        const auto routeWasExpanded = bank.foldState().route;
        click(*routeRail);
        check(routeRail->getToggleState() == bank.foldState().route
              && bank.foldState().route != routeWasExpanded, "I/O click toggles the shared state");
        checkRail(*routeRail, Row::route);
        const auto wireWasExpanded = bank.foldState().wire;
        click(*wireRail);
        check(wireRail->getToggleState() == bank.foldState().wire
              && bank.foldState().wire != wireWasExpanded, "WIRE click toggles the shared state");
        checkRail(*wireRail, Row::wire);
        gainMode->onClick();
        check(bank.foldState().view == ProcessingView::gain, "toolbar selects gain");
        check(effectsRail->getTitle()=="Input gain section","the rail caption and accessible name follow GAIN");
        const auto wasExpanded = bank.foldState().effects;
        click(*effectsRail);
        check(bank.foldState().view == ProcessingView::gain && bank.foldState().effects != wasExpanded,
              "processing rail folds current mode");
        checkRail(*effectsRail, Row::effects);
    }
    bank.setSize(626, 866);
    bank.setFold({true,true,true,ProcessingView::effects}, false);
    const auto fxSection=effectsRail->createComponentSnapshot(effectsRail->getLocalBounds());
    bank.setFold({true,true,true,ProcessingView::gain}, false);
    const auto gainSection=effectsRail->createComponentSnapshot(effectsRail->getLocalBounds());
    check(fxSection.getBounds()==gainSection.getBounds()&&effectsRail->getTitle()=="Input gain section",
          "switching the caption retains fold geometry and GAIN accessibility");
    const auto countLightOutsideFx=[&]{
        int count=0;
        for(int y=gainSection.getHeight()/2-18;y<gainSection.getHeight()/2+18;++y)
            if(std::abs(y-gainSection.getHeight()/2)>8)
                for(int x=6;x<21;++x)
                    if(gainSection.getPixelAt(x,y).getGreen()>140&&fxSection.getPixelAt(x,y).getGreen()<=140)++count;
        return count;
    };
    check(countLightOutsideFx()>10,"standing GAIN caption extends beyond the square FX glyph");
    bank.setFold({}, false);
    if(argc>1){
        auto image=bank.createComponentSnapshot(bank.getLocalBounds(),true,1.f);
        const auto model=solveLayout(bank.getHeight()-62,bank.foldState(),false);
        const auto middle=[&](Row row){return 42+int(model.top(row))+int(model.height(row))/2;};
        const auto panY=middle(Row::pan),footerY=middle(Row::footer);
        int panOutline=0;
        for(int x=9;x<=17;++x)panOutline=std::max(panOutline,int(image.getPixelAt(x,panY).getRed()));
        check(panOutline>120&&image.getPixelAt(13,panY).getRed()<65,"PAN rail has a hollow vector circle");
        check(image.getPixelAt(13,footerY).getRed()>150&&image.getPixelAt(8,footerY).getRed()<65,
              "footer rail has a clean filled vector square");
        for(const auto* button:{routeRail,effectsRail,wireRail})
            check(image.getPixelAt(26,button->getY()+button->getHeight()/2).getRed()<35,
                  "native section rail avoids a bright framing edge");
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1]));
        check(!file.exists()||file.deleteFile(),"stale render");
        juce::FileOutputStream stream(file);check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"bank render");
    }
    {
        const auto identitySnapshot=juce::JSON::parse(R"({
            "workspaceGeneration":"3","device":{"epoch":"8"},
            "mixerSession":{"authority":"CHANNEL_ID"},"graph":{
            "revision":"9","rosterRevision":"10","capabilities":{"callbackOwnsChannelIds":true},
            "channels":[{"id":"9007199254740993","role":"INPUT","name":"Host Vocal"}]}})");
        auto fixture=identitySnapshot;
        auto* root=fixture.getDynamicObject();
        auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("armix-native-identity","",false);
        check(dir.createDirectory().wasOk(),"identity fixture directory");
        armix::appearance::Store store(dir);
        root->setProperty("channelAppearance",store.snapshot(fixture.getProperty("graph",{})));
        auto draft=ChannelIdentityDraft::read(fixture,"9007199254740993");
        check(draft&&draft->writable&&draft->name=="Host Vocal"&&draft->title=="CH 01","identity accepted stable ChannelId beyond JS integer range");
        check(!ChannelIdentityDraft::read(fixture,"1"),"identity never resolves an ordinal alias");
        NativeChannelIdentityPanel panel;
        panel.begin(*draft);
        const auto findChoice=[&](const juce::String& label)->juce::Button*{
            for(auto* child:panel.getChildren())
                if(auto* button=dynamic_cast<juce::Button*>(child);
                   button!=nullptr&&(button->getTitle()==label||button->getButtonText()==label))
                    return button;
            return nullptr;
        };
        juce::TextEditor* nameField=nullptr;
        for(auto* child:panel.getChildren())
            if(child->getTitle()=="Channel name")
                nameField=dynamic_cast<juce::TextEditor*>(child);
        auto* generalTab=findChoice("General");
        auto* instrumentsTab=findChoice("Instruments");
        auto* note=findChoice("Note");
        auto* kendang=findChoice("Kendang");
        auto* color=findChoice("Electric Cyan");
        auto* apply=findChoice("Apply");
        auto* cancel=findChoice("Cancel");
        check(nameField&&nameField->isVisible()&&!nameField->isReadOnly()&&nameField->getText()=="Host Vocal"&&
              generalTab&&instrumentsTab&&apply&&apply->isEnabled()&&cancel&&cancel->isVisible()&&
              note&&note->isVisible()&&kendang&&!kendang->isVisible()&&color&&color->isVisible(),
              "identity opens with editable name, general icons, colors and visible actions");
        if(instrumentsTab&&generalTab&&note&&kendang&&color){
            instrumentsTab->onClick();
            check(instrumentsTab->getToggleState()&&kendang->isVisible()&&!note->isVisible()&&color->isVisible(),
                  "identity switches to instrument icons without hiding channel colors");
            generalTab->onClick();
            check(generalTab->getToggleState()&&note->isVisible()&&!kendang->isVisible(),
                  "identity switches back to saved general icon choices");
        }
        auto edit=*draft;edit.name="Backing Vocal";edit.color="#b92e41";edit.icon="inst:contrabass";
        check(store.apply(edit.request(),fixture).isEmpty(),"native identity request saves through canonical store");
        auto stale=*draft;stale.name="Stale draft";
        check(store.apply(stale.request(),fixture)=="STALE_CHANNEL_APPEARANCE_REVISION","stale editor cannot overwrite accepted values");
        armix::appearance::Store reopened(dir);
        root->setProperty("channelAppearance",reopened.snapshot(fixture.getProperty("graph",{})));
        const auto confirmed=ChannelIdentityDraft::read(fixture,edit.id);
        check(confirmed&&confirmed->sameValues(edit)&&confirmed->revision=="1","accepted readback survives store reopen");
        const auto stored=juce::JSON::parse(dir.getChildFile("channel-appearance.v1.json").loadFileAsString());
        const auto row=stored.getProperty("entries",{})[0];
        check(row.getProperty("icon",{}).toString()==armix::appearance::Store::icons()[4]&&
            row.getProperty("instrumentIcon",{}).toString()=="inst:contrabass","old builds retain valid fallback");
        for(const auto& icon:armix::appearance::instrumentIcons)
            check(!juce::Drawable::parseSVGPath(icon.svgPath).isEmpty(),"every instrument has vector artwork");
        for(const auto& mask:instrumentIconPngCells()){
            check(mask.isValid()&&mask.getWidth()==48&&mask.getHeight()==48,"embedded instrument PNG cell is available");
            int clear=0,ink=0;
            for(int y=0;y<mask.getHeight();++y)for(int x=0;x<mask.getWidth();++x){
                const auto alpha=mask.getPixelAt(x,y).getAlpha();
                clear+=alpha==0;ink+=alpha>0;
            }
            check(clear>100&&ink>100,"instrument PNG cell is nonempty and transparent");
        }
        auto image=juce::Image(juce::Image::ARGB,24,24,true);juce::Graphics iconGraphics(image);
        iconGraphics.setColour(juce::Colours::white);
        check(paintInstrumentIcon(iconGraphics,"inst:contrabass",{0,0,24,24},20.f),"resolved strip instrument PNG");
        int visible=0;for(int y=0;y<24;++y)for(int x=0;x<24;++x)
            if(image.getPixelAt(x,y).getAlpha()>0)++visible;
        check(visible>=12,"instrument renders without emoji fonts");
        // The popup and both mixer captions share font-independent drawing.
        for(const auto& symbol:armix::appearance::Store::icons()){
            auto glyph=juce::Image(juce::Image::ARGB,24,24,true);
            juce::Graphics g(glyph);g.setColour(juce::Colours::white);
            check(paintChannelIdentityGlyph(g,symbol,{0,0,24,24},18.f),"legacy saved icon resolves");
            int ink=0;
            for(int y=0;y<24;++y)for(int x=0;x<24;++x)
                if(glyph.getPixelAt(x,y).getAlpha()>0)++ink;
            check(ink>=12,"legacy saved icon produces visible pixels without a font");
        }
        const auto gridRows=[&](bool instruments){
            std::set<int> ys;
            for(auto* child:panel.getChildren()){
                const auto& title=child->getTitle();
                if(instruments ? (title=="Kick drum"||title=="Grand piano"||title=="Kendang") :
                                 (title=="Electric Cyan"||title=="Coral"||title=="Jade"))
                    ys.insert(child->getY());
            }
            return ys.size();
        };
        check(gridRows(true)==3&&gridRows(false)==3,"identity exposes three distinct instrument and color rows");

        auto legacyRename=*confirmed;legacyRename.name="String Bass";
        auto oldRequest=legacyRename.request();
        oldRequest.getDynamicObject()->removeProperty("iconSelectionExplicit");
        oldRequest.getDynamicObject()->setProperty("icon",armix::appearance::Store::icons()[4]);
        check(reopened.apply(oldRequest,fixture).isEmpty(),"old client can rename using fallback");
        root->setProperty("channelAppearance",reopened.snapshot(fixture.getProperty("graph",{})));
        const auto renamed=ChannelIdentityDraft::read(fixture,edit.id);
        check(renamed&&renamed->icon=="inst:contrabass"&&renamed->name=="String Bass","old client does not clear instrument on rename");
        panel.begin(*renamed);
        if(argc>1){
            auto image=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
            auto file=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getSiblingFile("native-channel-identity.png");
            check(!file.exists()||file.deleteFile(),"stale identity render");
            juce::FileOutputStream stream(file);
            check(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),"native identity raster");
        }
        panel.reset();
        check(dir.deleteRecursively(),"identity fixture cleanup");
    }
    probeTrackPackage();
    probeNativeSoundPad(snapshot,argc>1?argv[1]:nullptr);
    auto full=fullMixerFixture(snapshot);
    bank.setBounds(0,0,1680,860);
    bank.acceptSnapshot(full);
    check(bank.visibleStrips()==11,"ten channels plus MAIN");
    if(argc>1){
        auto dir=juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[1])).getParentDirectory();
        probeFullMixerVisual(full,dir.getFullPathName().toRawUTF8());
    }
    bank.setFold({true,true,true,ProcessingView::gain},false);
    bank.setViewportSize(1680, 860, 14);
    bank.setFold({true,true,false,ProcessingView::effects},false);
    bank.setViewportSize(1680, 860, 14);
    std::array<double,120> durations{};
    auto meters=full.getProperty("telemetry",{}).getProperty("channelMeterRmsPeak",{}).getProperty("9007199254740993",{});
    for(std::size_t i=0;i<durations.size();++i){
        meters.getDynamicObject()->setProperty("peakL",double(i%60)/60.);
        const auto start=std::chrono::steady_clock::now();
        bank.acceptSnapshot(full);
        auto image=bank.createComponentSnapshot(bank.getLocalBounds(),true,1.f);
        check(image.isValid(),"offscreen image");
        durations[i]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
    std::sort(durations.begin(),durations.end());
    std::cout<<"DIAGNOSTIC: 11-strip full offscreen raster + snapshot p50 "<<durations[59]<<" ms; p95 "<<durations[113]<<" ms; max "<<durations.back()<<" ms (not real frame/PCM)\n";
#if JUCE_LINUX
    struct rusage usage{};
    if(getrusage(RUSAGE_SELF,&usage)==0)std::cout<<"DIAGNOSTIC: probe process peak RSS "<<usage.ru_maxrss<<" KiB; not incremental GUI memory or Windows/WebView comparison\n";
#endif
    const auto setShortViewport = [&] { bank.setViewportSize(1000, 680, 14); };
    bank.setFold({true,true,true,ProcessingView::gain},false);
    setShortViewport();
    check(bank.getWidth() == 986 && bank.getHeight() > 680, "short viewport reserves and scrolls to footer");
    for (auto* child : bank.getChildren())
        if (auto* strip = dynamic_cast<NativeMixerStrip*>(child))
            check(strip->getBottom() <= bank.getHeight() - 20, "footer clears qualification status");
    bank.setFold({false,false,true,ProcessingView::gain},false);
    setShortViewport();
    check(bank.getWidth() == 1000 && bank.getHeight() == 680, "collapsed viewport uses the available space");
    bank.acceptSnapshot({});check(bank.visibleStrips()==0,"invalid projection fails closed");
    auto& routeComponent = static_cast<juce::Component&>(*routeRail);
    const auto routeWasExpanded = bank.foldState().route;
    check(routeComponent.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "rail accepts Return");
    auto* messages = juce::MessageManager::getInstance();
    check(juce::MessageManager::callAsync([&] {
        check(bank.foldState().route != routeWasExpanded, "keyboard action toggles rail");
        messages->stopDispatchLoop();
    }), "post keyboard assertion");
    messages->runDispatchLoop();
    std::cout<<"PASS: pointer and keyboard rail activation, repeated fold and resize; native bank, canonical uint64 snapshot/intent, amplitude meter, ACK/readback and epoch fencing\n";
    return 0;
}
