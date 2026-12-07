// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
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
    require(out.getChildFile("report.txt").replaceWithText("FLUX_V36_NATIVE_SMOKE_PASS "+source+" | exact embedded JUCE renderer; HWND region compact/expanded/collapsed/reopen; popup open/dismiss; preset button; sequence gesture ownership; real PCM ACK; hidden timer/telemetry stop; actual preset/close focus screenshots; 150% raster (not physical multi-monitor DPI).\n"),"receipt");
}
