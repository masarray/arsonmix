// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#include "../src/NativeOwnedFloatingWindow.h"
#include <cstdlib>
#include <iostream>

using namespace armix::builtin_fx;
using B=armix::ui::BuiltInFxBypass;
using S=armix::harmony::Settings;
namespace {
void check(bool v,const char* reason){if(!v){std::cerr<<reason<<'\n';std::exit(1);}}
juce::Component* lookup(juce::Component& c,const juce::String& id){
    if(c.getComponentID()==id)return &c;
    for(auto* child:c.getChildren())if(auto* found=lookup(*child,id))return found;
    return nullptr;
}
template<class T> T& find(juce::Component& c,const juce::String& id){
    auto* view=dynamic_cast<T*>(lookup(c,id));check(view,"actual control mounted");return *view;
}
}
int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    ChannelHarmonyProcessor p;p.prepareToPlay(48000.,128);p.sealForRealtime();
    check(p.isReady(),"legacy Harmonice actual processor prepared");
    auto editor=armix::ui::createHostedAudioEditor(p);
    auto* face=dynamic_cast<LegacyHarmonyNativeEditor*>(editor.get());check(face,"actual FX rack editor factory");
    bool active=true;unsigned seq=0,toggles=0;auto gate=B::none;
    constexpr std::uint64_t guide=9007199254741053ULL;
    const LegacyHarmonyNativeEditor::Host host{
        "CH03 / FX 1",[&]{return active;},[]{return true;},[&](S s){return p.queueAccepted(s,++seq);},
        [&]{return gate;},[&]{++toggles;},[]{return std::vector<LegacyHarmonyNativeEditor::Source>{{guide,"Music Player"}};},
        {},[](const juce::String&)->std::optional<S>{S s;s.key=3;s.wet=.4f;return s;},{}
    };
    face->bindHost(host);
    auto settle=[&]{p.consumeRealtimeEdits();ChannelHarmonyProcessor::Completion a;
        check(p.pollCompletion(a)&&a.requestId==seq&&a.applied,"real RT ACK");
        if(editor)face->refresh();};
    auto click=[&](const char* id){find<juce::Button>(*face,id).onClick();};
    auto render=[&]{return face->createComponentSnapshot(face->getLocalBounds(),true,1.f);};
    const auto bright=render();
    check(bright.getWidth()==1056&&bright.getHeight()==360,"approved Figma KeyDeck geometry");
    const auto lamp=bright.getPixelAt(35,152),beyondLamp=bright.getPixelAt(41,152);
    check(lamp.getGreen()>180&&beyondLamp.getGreen()<125,"authored status lens viewport not fitted to visible ink");
    const auto centerArc=bright.getPixelAt(302,240),insideArc=bright.getPixelAt(328,240);
    check(centerArc.getGreen()>180&&insideArc.getGreen()<170,"partial arc uses original 100px SVG viewport");
    check(insideArc.getGreen()<180&&int(centerArc.getGreen())-int(centerArc.getRed())>25,
          "saturated mint emitter contrasts with the unlit dial deck");
    const auto keyLit=bright.getPixelAt(415,132),keyUnlit=bright.getPixelAt(524,132);
    check(int(keyLit.getGreen())-int(keyLit.getRed())>28&&
          int(keyLit.getGreen())-int(keyLit.getRed())>int(keyUnlit.getGreen())-int(keyUnlit.getRed())+22,
          "active piano key has an independent mint emitter");
    const auto voiceLip=bright.getPixelAt(850,92),voiceShadow=bright.getPixelAt(850,116);
    check(int(voiceLip.getBrightness()*255.f)-int(voiceShadow.getBrightness()*255.f)>40,
          "voicing button relief is visible in composited native output");
    auto& powerKey=find<juce::Button>(*face,"harm.power");
    auto* closeKey=lookup(*face,"harm.close");
    check(closeKey&&closeKey->getRight()==1040&&closeKey->getX()-powerKey.getRight()==5&&
          closeKey->getY()==powerKey.getY()&&closeKey->getWidth()==24&&powerKey.getWidth()==24,
          "shared caption keys align right without overlap");
    const auto save=[&](const juce::Image& img,const char* suffix){
        if(argc!=2)return;
        const juce::File path(argv[1]);
        const auto file=*suffix?path.getSiblingFile(path.getFileNameWithoutExtension()+suffix+".png"):path;
        check(!file.exists()||file.deleteFile(),"remove stale capture");
        juce::FileOutputStream out(file);check(out.openedOk()&&juce::PNGImageFormat().writeImageToStream(img,out),"write native capture");
    };
    save(bright,"");
    check(find<juce::Button>(*face,"harm.note-0").getBounds()==juce::Rectangle<int>(394,98,54,80),"authored white key");
    check(find<juce::Button>(*face,"harm.note-1").getBounds()==juce::Rectangle<int>(434,98,30,49),"authored sharp key");
    check(find<juce::Slider>(*face,"harm.dial-2").getBounds()==juce::Rectangle<int>(636,233,100,100),"authored wet dial");
    auto chooseGuide=[&]{
        click("harm.source");
        auto& option=find<juce::Button>(*face,"harm.source-9007199254741053");
        check(option.getParentComponent()->getBounds().getWidth()>0,"Figma Guide list offers exact source ID");
        save(render(),"-guide");option.onClick();
    };
    chooseGuide();check(!p.musicSourceChannel()&&p.acceptedSettings().guideMode==0,"no premature guide activation");
    settle();check(p.musicSourceChannel()==guide&&p.acceptedSettings().guideChannelId==guide,"exact 64-bit guide key");
    check(find<juce::Button>(*face,"harm.source").isVisible(),"live guide visible");
    check(face->recallUser("existing","Existing"),"portable user preset");settle();
    check(p.acceptedSettings().key==3&&p.musicSourceChannel()==guide,"reuse valid session guide");
    click("harm.note-7");settle();check(!p.musicSourceChannel()&&p.acceptedSettings().key==7,"selecting key returns to Manual");
    click("harm.scale-1");settle();click("harm.voices-5");settle();click("harm.tune");settle();
    check(p.acceptedSettings().scale==1&&p.acceptedSettings().voices==5&&p.acceptedSettings().correction,"scale, voices and tune");
    auto& wet=find<juce::Slider>(*face,"harm.dial-2");
    wet.setValue(57,juce::sendNotificationSync);wet.setValue(64,juce::sendNotificationSync);
    check(p.acceptedSettings().wet<.41f,"dial reads accepted state until receipt");
    settle();settle();check(std::abs(p.acceptedSettings().wet-.64f)<.001f,"coalesced latest dial over freshly accepted base");
    chooseGuide();settle();
    click("harm.program");
    check(find<juce::Button>(*face,"harm.factory-0").getBounds().getHeight()==36,"Figma preset row height");
    save(render(),"-presets");click("harm.factory-0");
    editor.reset();settle();check(p.acceptedSettings().voiceMode==1&&!p.musicSourceChannel(),"close preserves accepted doubler transition");
    editor=armix::ui::createHostedAudioEditor(p);
    face=dynamic_cast<LegacyHarmonyNativeEditor*>(editor.get());check(face,"reopen editor");face->bindHost(host);
    const auto on=render();gate=B::insert;face->refresh();const auto dim=render();save(dim,"-bypassed");
    check(on.getPixelAt(90,5)==dim.getPixelAt(90,5)&&on.getPixelAt(205,190)!=dim.getPixelAt(205,190),"bypass only dims body");
    click("harm.power");check(toggles==1,"power routes to actual owner");
    click("harm.mode-0");check(p.stateSnapshotQuiescent(),"disabled control cannot queue under bypass");
    active=false;click("harm.power");check(toggles==1,"stale lease cannot change rack power");
    std::cout<<"PASS: legacy Harmonice native rack factory, exact guide ID, actual RT receipts, four control families, preset, close/reopen and bypass\n";
}
