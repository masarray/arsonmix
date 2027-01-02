// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../src/NativeMixerSessionFxRestore.h"
#include "../../../src/NativeLogicalMixerWorkspace.h"
// Included after PluginEditorWindow in the private FIELD executable only.
static void runFluxFieldQualification(const juce::File& out,const juce::String& source){
    using namespace armix::builtin_fx;
    using namespace arsonmix::bender;
    const auto require=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    require(out.createDirectory().wasOk(),"evidence folder");
    juce::DocumentWindow mixer("FLUX qualification owner",juce::Colours::darkgrey,0);
    mixer.setUsingNativeTitleBar(false);mixer.setBounds(30,30,980,720);mixer.setVisible(true);
    BenderProcessor p;p.prepareToPlay(48000.,128);require(p.isReady(),"processor ready");
    auto owner=armix::ui::createHostedAudioEditor(p);require(owner!=nullptr,"hosted editor");
    auto& ui=dynamic_cast<BenderNativeEditor&>(*owner);
    PluginEditorWindow host("FLUX qualification",std::move(owner),mixer);
    require(ui.artworkReady()&&ui.getWidth()==901&&ui.getHeight()==416,"compact art");
    require(host.presentationConfirmed()&&host.fieldRegionMatches(),"native owned compact region");
    require(!host.isUsingNativeTitleBar()&&host.getTitleBarHeight()==0,"frameless host");
    bool bypass=false;ui.bindHostPower([&](bool v){bypass=v;return true;},[&]{return bypass?1:0;});
    const auto button=[&](const juce::String& name)->juce::Button&{
        for(int i=0;i<ui.getNumChildComponents();++i)if(auto* b=dynamic_cast<juce::Button*>(ui.getChildComponent(i));b&&(b->getName()==name||b->getComponentID()==name))return *b;
        throw std::runtime_error("button absent");
    };
    const auto click=[&](const char* name){
        auto& b=button(name);auto* target=ui.getComponentAt(b.getBounds().getCentre());
        require(b.isVisible()&&b.isEnabled()&&(target==&b||b.isParentOf(target))&&bool(b.onClick),"hit target");b.onClick();
    };
    const auto save=[&](juce::Component& c,const char* name,float scale=1.f){
        const auto im=c.createComponentSnapshot(c.getLocalBounds(),true,scale);
        require(im.isValid()&&std::abs(im.getWidth()-c.getWidth()*scale)<=1&&std::abs(im.getHeight()-c.getHeight()*scale)<=1,"native snapshot dimensions");
        juce::FileOutputStream stream(out.getChildFile(name));juce::PNGImageFormat png;
        require(stream.openedOk()&&png.writeImageToStream(im,stream),"snapshot PNG");
        if(scale==1.f){
            juce::FileOutputStream jpg(out.getChildFile(juce::String(name)+".jpg"));
            juce::JPEGImageFormat enc;enc.setQuality(.72f);
            require(jpg.openedOk()&&enc.writeImageToStream(im,jpg),"review snapshot");
        }
    };
    unsigned sample=0;
    const auto process=[&](int blocks){
        juce::AudioBuffer<float> pcm(2,128);juce::MidiBuffer midi;
        for(int k=0;k<blocks;++k){
            for(int i=0;i<128;++i,++sample){const float x=.15f*std::sin(float(6.283185307179586*220.*sample/48000.));pcm.setSample(0,i,x);pcm.setSample(1,i,x);}
            p.processBlock(pcm,midi);
            for(int c=0;c<2;++c)for(int i=0;i<128;++i)require(std::isfinite(pcm.getSample(c,i)),"finite PCM");
            if(host.isVisible()&&(k+1)%13==0)ui.fieldPoll();
        }
        require(p.stateSnapshotQuiescent(),"engine ACK");
    };
    click("Next preset");process(28);require(encodeWords(p.core().port.requested())==encodeWords(preset(1)),"preset button applies");
    save(ui,"01-compact.png");save(ui,"02-compact-150pct.png",1.5f);
    // Exercise real native focus, not a simulated colour override. Snapshot
    // each control with keyboard focus, preserve the approved amber locator.
    auto& presetButton=button("Preset");auto& closeButton=button("flux.close");
    require(presetButton.getWantsKeyboardFocus(),"preset keyboard navigation");
    presetButton.grabKeyboardFocus();require(presetButton.hasKeyboardFocus(true),"preset keyboard focus");
    save(ui,"09-focus-preset.png");
    closeButton.grabKeyboardFocus();require(closeButton.hasKeyboardFocus(true),"close keyboard focus");
    save(ui,"10-focus-close.png");
    click("Preset");
    if(auto* popup=juce::Component::getCurrentlyModalComponent()){
        require(popup!=&ui&&popup->isShowing(),"native preset popup");save(*popup,"03-preset-menu.png");
    }else throw std::runtime_error("native preset popup not found");
    require(juce::PopupMenu::dismissAllActiveMenus(),"popup dismissal");
    click("Edit Motion");require(ui.getHeight()==661&&host.fieldRegionMatches(),"expanded owned region");
    save(ui,"04-expanded.png");save(ui,"05-expanded-150pct.png",1.5f);
    click("M1");click("Sequencer");require(p.core().port.requested().motion[0].sequence,"sequence mode");
    const auto graph=bender_ui::rect(166,bender_ui::motionY+133,662,210);
    const auto makeMouse=[&](juce::Point<int> at,juce::Point<int> down,int flags,bool drag){
        const auto now=juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at.toFloat(),juce::ModifierKeys(flags),
            1.f,0.f,0.f,0.f,0.f,&ui,&ui,now,down.toFloat(),now,1,drag);
    };
    const auto inside=juce::Point<int>(graph.getX()+8,graph.getY()+8);
    const auto outside=juce::Point<int>(graph.getX()-4,graph.getY()+8);
    const auto before=p.core().port.requested().motion[0].steps[0];
    ui.mouseDown(makeMouse(outside,outside,juce::ModifierKeys::leftButtonModifier,false));
    ui.mouseDrag(makeMouse(inside,outside,juce::ModifierKeys::leftButtonModifier,true));
    ui.mouseUp(makeMouse(inside,outside,0,true));
    require(p.core().port.requested().motion[0].steps[0]==before,"outside drag does not edit");
    ui.mouseDown(makeMouse(inside,inside,juce::ModifierKeys::leftButtonModifier,false));
    ui.mouseUp(makeMouse(inside,inside,0,false));
    require(p.core().port.requested().motion[0].steps[0]>.7f,"sequence edits live state");
    process(28);save(ui,"06-sequencer.png");
    click("Edit Motion");require(ui.getHeight()==416&&host.fieldRegionMatches(),"collapsed native region");save(ui,"07-collapsed.png");
    const auto state=encodeWords(p.core().port.requested());const auto telemetry=p.core().telemetryRevision();
    click("flux.close");require(!host.isVisible()&&!ui.fieldTimerRunning()&&p.getActiveEditor()==&ui,"close stops UI only");
    process(16);require(p.core().telemetryRevision()==telemetry,"hidden telemetry inactive");
    host.present();require(host.presentationConfirmed()&&host.fieldRegionMatches()&&ui.fieldTimerRunning(),"reopen owned region");
    require(encodeWords(p.core().port.requested())==state,"reopen retains state");save(ui,"08-reopened.png");
    // Actual saved FLUX state, hardware-sized 480-frame reprepare, then
    // an invalid but hash-authenticated blob beside a healthy FX. Verify
    // Beta.4 ordinary restore and explicit Apply both isolate FLUX; corrupt
    // state hashes must still reject the graph before publication.
    {
        using namespace armix::session;
        using namespace armix::mixer;
        juce::MemoryBlock validBytes;p.getStateInformation(validBytes);
        require(validBytes.getSize()==296,"FLUX valid save");
        auto restored=prepareNativeBuiltInFx<BenderProcessor>(48000.,480,
            validBytes.getData(),static_cast<int>(validBytes.getSize()));
        require(restored!=nullptr,"FLUX 48k/480 saved-state restore");
        juce::MemoryBlock roundTrip;restored->getStateInformation(roundTrip);
        require(roundTrip==validBytes,"FLUX restored bytes exact");
        NativeLogicalMixerWorkspace workspace;
        auto doc=workspace.document();auto rows=doc.roster.channels();
        for(auto& row:rows)if(row.id.value==1||row.id.value==2)
            row.insertCatalogIds.push_back(BenderProcessor::catalogIdentity);
        require(doc.roster.restoreExact(doc.acceptedRevision,rows),"restore test roster");
        armix::shows::BinaryState good,bad;
        good.bytes=validBytes;good.sha256=juce::SHA256(good.bytes).toHexString();
        const char invalid[]="invalid FLUX state";bad.bytes.append(invalid,sizeof(invalid));
        bad.sha256=juce::SHA256(bad.bytes).toHexString();
        doc.inserts.push_back({{1},0,BenderProcessor::catalogIdentity,{},bad.sha256,"FLUX",0,false,"g5c-101"});
        doc.inserts.push_back({{2},0,BenderProcessor::catalogIdentity,{},good.sha256,"FLUX",0,false,"g5c-102"});
        juce::AudioPluginFormatManager formats;
        std::shared_ptr<DynamicChannelFxLeaseBank> bank;
        using Restore=NativeMixerSessionFxRestore;
        require(Restore::prepare(doc,{bad,good},formats,48000.,480,1,1,bank).isEmpty()&&bank,
            "ordinary restore isolates authenticated rejected FLUX");
        const auto* ordinaryFailed=bank->ownerForControl({1},0);
        const auto* ordinaryHealthy=bank->ownerForControl({2},0);
        require(ordinaryFailed&&*ordinaryFailed&&ordinaryHealthy&&*ordinaryHealthy&&
            dynamic_cast<SavedBuiltInFxHold*>((*ordinaryFailed)->processor.get())!=nullptr&&
            dynamic_cast<BenderProcessor*>((*ordinaryHealthy)->processor.get())!=nullptr,
            "ordinary restore retains healthy FLUX and isolates only rejected slot");
        require((*ordinaryFailed)->instanceId=="g5c-101"&&(*ordinaryHealthy)->instanceId=="g5c-102",
            "ordinary restore preserves FX identities");
        juce::MemoryBlock ordinarySaved;
        require((*ordinaryFailed)->captureLiveState(ordinarySaved)&&ordinarySaved==bad.bytes,
            "ordinary restore preserves rejected bytes");
        bank.reset();
        juce::StringArray held;
        require(Restore::prepare(doc,{bad,good},formats,48000.,480,1,1,bank,nullptr,&held).isEmpty()&&bank&&held.size()==1,
            "explicit Apply isolates rejected FLUX without rejecting healthy graph");
        const auto* failed=bank->ownerForControl({1},0);
        const auto* healthy=bank->ownerForControl({2},0);
        require(failed&&*failed&&healthy&&*healthy,"both slots preserved");
        require((*failed)->instanceId=="g5c-101"&&(*healthy)->instanceId=="g5c-102","stable FX identities");
        require(dynamic_cast<SavedBuiltInFxHold*>((*failed)->processor.get())!=nullptr&&
            dynamic_cast<BenderProcessor*>((*healthy)->processor.get())!=nullptr,"only failed FX held");
        juce::MemoryBlock saved;require((*failed)->captureLiveState(saved)&&saved==bad.bytes,"failed state retained byte exact");
        std::array<float,480> l{},r{};l.fill(.25f);r.fill(.25f);
        // Match the native publisher's role-aware dispatch. Calling the
        // bare instance omits serial authorization and deliberately fails closed.
        require((*failed)->restoreMode==LiveChannelFxGraph::RestoreMode::dryOnSerial,
                "failed serial slot retains dry restore mode");
        DynamicChannelFxLeaseBank::renderForRole(bank.get(),{1},l.data(),r.data(),480,ChannelRole::input);
        require(std::all_of(l.begin(),l.end(),[](float v){return v==.25f;})&&
                std::all_of(r.begin(),r.end(),[](float v){return v==.25f;}),
                "active failed serial slot preserves PCM");
        // A return must not leak dry PCM even if a retained lease originated
        // on a serial input. Check the same dispatcher with a non-serial role.
        DynamicChannelFxLeaseBank::renderForRole(bank.get(),{1},l.data(),r.data(),480,ChannelRole::fxReturn);
        require(std::all_of(l.begin(),l.end(),[](float v){return v==0.f;})&&
                std::all_of(r.begin(),r.end(),[](float v){return v==0.f;}),
                "non-serial dispatch remains silent");
        require(!(*failed)->bypassRequested.load(std::memory_order_acquire),
                "fallback does not rewrite saved bypass intent");
        auto original=std::make_shared<const juce::MemoryBlock>(bad.bytes);
        juce::AudioBuffer<float> fallbackPcm(2,480);juce::MidiBuffer fallbackMidi;
        for(int policy=0;policy<2;++policy){
            SavedBuiltInFxHold safeHold(original,policy==0,policy==1);
            for(int ch=0;ch<2;++ch)for(int i=0;i<480;++i)fallbackPcm.setSample(ch,i,.25f);
            safeHold.processBlock(fallbackPcm,fallbackMidi);
            require(fallbackPcm.getMagnitude(0,480)==0.f,"wet return or protective limiter stays silent");
            juce::MemoryBlock originalBytes;safeHold.getStateInformation(originalBytes);
            require(originalBytes==bad.bytes,"silent hold retains original bytes");
        }
        auto previous=bank;bad.bytes.append(invalid,sizeof(invalid));
        require(Restore::prepare(doc,{bad,good},formats,48000.,480,1,2,bank).isNotEmpty()&&bank==previous,
            "ordinary restore rejects corrupt hash without replacing bank");
        require(Restore::prepare(doc,{bad,good},formats,48000.,480,1,2,bank,nullptr,&held).isNotEmpty()&&bank==previous,
            "corrupt blob hash remains fatal, no publication");
        // Empty but authenticated bytes are also preserved, not defaulted.
        bad.bytes.reset();bad.sha256=juce::SHA256(bad.bytes).toHexString();doc.inserts[0].sha256=bad.sha256;
        require(Restore::prepare(doc,{bad,good},formats,48000.,480,1,2,bank,nullptr,&held).isEmpty(),
            "authenticated empty FX state isolated");
        require((*bank->ownerForControl({1},0))->captureLiveState(saved)&&saved.isEmpty(),"empty original state preserved");
        }
    require(out.getChildFile("report.txt").replaceWithText("FLUX_V36_NATIVE_SMOKE_PASS "+source+" | DEVICE_APPLY_FLUX_STATE_ISOLATION_PASS; exact embedded JUCE renderer; HWND region compact/expanded/collapsed/reopen; popup open/dismiss; preset button; sequence gesture ownership; real PCM ACK; hidden timer/telemetry stop; actual preset/close focus screenshots; 150% raster (not physical multi-monitor DPI).\n"),"receipt");
}
