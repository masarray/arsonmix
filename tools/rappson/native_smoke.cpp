// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
#include "ApvtsParameterPort.h"
#include <iostream>

namespace {
using namespace juce;
using namespace rappson;
// Test-only processor: no DSP or production plugin registration.
class Fixture final : public AudioProcessor {
public:
    Fixture():AudioProcessor(BusesProperties()),state(*this,nullptr,"RAPPSON_TEST",layout()){}
    const String getName() const override{return "RappSon parameter fixture";}
    void prepareToPlay(double,int) override{}
    void releaseResources() override{}
    void processBlock(AudioBuffer<float>&,MidiBuffer&) override{}
    bool acceptsMidi() const override{return false;}
    bool producesMidi() const override{return false;}
    double getTailLengthSeconds() const override{return 0;}
    int getNumPrograms() override{return 1;}
    int getCurrentProgram() override{return 0;}
    void setCurrentProgram(int) override{}
    const String getProgramName(int) override{return {};}
    void changeProgramName(int,const String&) override{}
    bool hasEditor() const override{return false;}
    AudioProcessorEditor* createEditor() override{return nullptr;}
    void getStateInformation(MemoryBlock&) override{}
    void setStateInformation(const void*,int) override{}
    AudioProcessorValueTreeState state;
private:
    static AudioProcessorValueTreeState::ParameterLayout layout(){
        AudioProcessorValueTreeState::ParameterLayout result;
        const auto ids=ApvtsParameterPort::canonicalIds();
        for(std::size_t i=0;i<ids.size();++i){
            const auto r=range(static_cast<Param>(i));
            result.add(std::make_unique<AudioParameterFloat>(ParameterID{ids[i],1},ids[i],NormalisableRange<float>{r.lo,r.hi,r.step},r.initial));
        }
        return result;
    }
};
}
static juce::MouseEvent pointerEvent(juce::Component& c,juce::Point<float> pos,juce::Point<float> down,bool dragged,bool up=false){
    auto now=juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),pos,juce::ModifierKeys(up?0:juce::ModifierKeys::leftButtonModifier),1.f,0.f,0.f,0.f,0.f,&c,&c,now,down,now,1,dragged};
}
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    rappson::PreviewPort model;
    for(int i=0;i<100;++i){
        rappson::Editor editor(model);
        auto* knob=dynamic_cast<juce::Slider*>(editor.control("tune.humanize"));
        if(!knob)return 1;
        knob->onDragStart();
        knob->setValue(100,juce::sendNotificationSync);
        if(model.read(rappson::Param::humanize)!=100)return 2;
        model.write(rappson::Param::humanize,17);
        editor.synchronizeFromModel();
        if(knob->getValue()!=100)return 3;
        knob->onDragEnd();
        if(knob->getValue()!=17)return 4;
        knob->onDragStart();knob->setValue(24,juce::sendNotificationSync);
        auto image=editor.createComponentSnapshot(editor.getLocalBounds());
        if(!image.isValid()||image.getWidth()!=860||image.getHeight()!=510)return 5;
    }
    // Actual native component bindings, independent algorithm values, reorder and snapshot persistence.
    {
        const auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("RappSon-smoke","",false);
        struct Cleanup {juce::File f;~Cleanup(){f.deleteRecursively();}} cleanup{dir};
        rappson::PresetFiles files(dir);
        rappson::PreviewPort p;
        rappson::Editor editor(p,&files);
        auto* select=dynamic_cast<juce::TextButton*>(editor.control("fx.select.3"));
        auto* power=dynamic_cast<juce::TextButton*>(editor.control("fx.slot1.enabled"));
        auto* xy=dynamic_cast<rappson::FxPad*>(editor.control("fx.xy"));
        auto* handle=dynamic_cast<rappson::FxDragHandle*>(editor.control("fx.drag.0"));
        auto* presets=dynamic_cast<juce::ComboBox*>(editor.control("preset.browser"));
        auto* motion=dynamic_cast<juce::TextButton*>(editor.control("workspace.motion"));
        auto* efx=dynamic_cast<juce::TextButton*>(editor.control("workspace.efx"));
        auto* undo=dynamic_cast<juce::TextButton*>(editor.control("preset.undo"));
        auto* compare=dynamic_cast<juce::TextButton*>(editor.control("preset.compare"));
        auto* keep=dynamic_cast<juce::TextButton*>(editor.control("preset.keep"));
        auto* cancel=dynamic_cast<juce::TextButton*>(editor.control("preset.cancel"));
        if(!select||!power||!xy||!handle||!presets||!motion||!efx||!undo||!compare||!keep||!cancel)return 10;
        select->onClick();
        if(p.read(rappson::Param::fxSelected)!=3||!power->getToggleState())return 11;
        // Real Component mouse handlers, not only controller helpers.
        const auto xyStart=juce::Point<float>(11,40),xyEnd=juce::Point<float>(11+.72f*(264-22),40-.33f*(48-16));
        xy->mouseDown(pointerEvent(*xy,xyStart,xyStart,false));
        xy->mouseDrag(pointerEvent(*xy,xyEnd,xyStart,true));
        xy->mouseUp(pointerEvent(*xy,xyEnd,xyStart,true,true));
        if(p.read(rappson::Param::fxX3)!=72||p.read(rappson::Param::fxY3)!=33)return 12;
        const auto before=p.capture();
        auto dragStart=juce::Point<float>(5,8);
        auto dragEnd=juce::Point<float>(5+119*3,8);
        handle->mouseDown(pointerEvent(*handle,dragStart,dragStart,false));
        handle->mouseDrag(pointerEvent(*handle,dragEnd,dragStart,true));
        handle->mouseUp(pointerEvent(*handle,dragEnd,dragStart,true,true));
        if(rappson::decodeOrder(static_cast<unsigned>(p.read(rappson::Param::fxOrder)))[3]!=0||
           p.read(rappson::Param::fxX3)!=72||p.read(rappson::Param::mix0)!=75)return 13;
        undo->onClick();if(p.capture()!=before)return 14;
        editor.removeCreative(0);if(rappson::fxPresent(static_cast<unsigned>(p.read(rappson::Param::fxOrder)),0)||xy->isEnabled()||power->isVisible())return 27;
        editor.installCreative(2,0);if(!rappson::fxPresent(static_cast<unsigned>(p.read(rappson::Param::fxOrder)),0)||p.read(rappson::Param::fxX3)!=72)return 28;
        undo->onClick();undo->onClick();if(p.capture()!=before)return 29;
        auto* key=dynamic_cast<juce::TextButton*>(editor.control("scale.cs"));
        auto* keyCombo=dynamic_cast<juce::ComboBox*>(editor.control("tune.key"));
        if(!key||key->getButtonText()!=juce::String("C")+juce::String::charToString(0x266f)||
           !keyCombo||keyCombo->getItemText(3)!=juce::String("E")+juce::String::charToString(0x266d))return 30;
        motion->onClick();if(xy->isVisible()||!motion->getToggleState())return 15;
        auto* pattern=dynamic_cast<juce::TextButton*>(editor.control("motion.pattern.next"));
        if(!pattern)return 31;
        pattern->onClick();if(rappson::motionPatternIndex(p.capture())!=1)return 32;
        undo->onClick();if(p.capture()!=before)return 33;
        efx->onClick();if(!xy->isVisible()||p.capture()!=before)return 16;
        presets->setSelectedId(2,juce::sendNotificationSync);
        if(p.read(rappson::Param::retune)!=0||p.read(rappson::Param::humanize)!=0||!keep->isVisible())return 17;
        cancel->onClick();if(p.capture()!=before||keep->isVisible())return 25;
        presets->setSelectedId(2,juce::sendNotificationSync);keep->onClick();
        if(p.read(rappson::Param::retune)!=0||keep->isVisible())return 26;
        compare->onClick();const auto bank=p.capture();
        compare->onClick();if(p.read(rappson::Param::retune)!=0||p.capture()==bank)return 18;
        if(!files.saveUser(0,p.capture())||!files.saveSession(p.capture()))return 19;
        rappson::Snapshot loaded{};if(!files.loadUser(0,loaded)||loaded!=p.capture())return 20;
        rappson::PreviewPort reopened;if(!files.loadSession(loaded)||!reopened.restore(loaded)||reopened.capture()!=p.capture())return 21;
        // Render the same logical faceplate at 100, 125, 150 and 200 percent.
        auto output=juce::File::getCurrentWorkingDirectory().getChildFile("rappson-visual");
        if(output.createDirectory().failed())return 22;
        for(int scale:{100,125,150,200}){
            editor.setSize(860*scale/100,510*scale/100);
            // Transform-aware hit testing at actual scaled pointer coordinates.
            efx->onClick();
            auto* key=editor.control("scale.cs");
            if(!key)return 34;
            const auto target=editor.getLocalPoint(key,key->getLocalBounds().getCentre());
            auto* hit=editor.getComponentAt(target);
            if(hit!=key)return 35;
            p.write(rappson::Param::humanize,100);p.write(rappson::Param::retune,100);editor.synchronizeFromModel();
            for(int view=0;view<2;++view){
                (view==0?efx:motion)->onClick();
                auto image=editor.createComponentSnapshot(editor.getLocalBounds());
                if(!image.isValid()||image.getWidth()!=editor.getWidth()||image.getHeight()!=editor.getHeight())return 23;
                auto path=output.getChildFile(juce::String(view==0?"efx-":"motion-")+juce::String(scale)+".png");
                path.deleteFile();juce::FileOutputStream stream(path);
                if(!stream.openedOk()||!juce::PNGImageFormat().writeImageToStream(image,stream))return 24;
            }
        }
    }
    Fixture fixture;
    rappson::ApvtsParameterPort port(fixture.state);
    {
        rappson::Editor editor(port);
        auto* knob=dynamic_cast<juce::Slider*>(editor.control("tune.humanize"));
        if(!knob)return 6;
        knob->setValue(100,juce::sendNotificationSync);
        if(port.read(rappson::Param::humanize)!=100)return 7;
        auto* param=fixture.state.getParameter("tune.humanize");
        param->setValueNotifyingHost(param->convertTo0to1(42.f));
        editor.synchronizeFromModel();
        if(knob->getValue()!=42)return 8;
        const auto saved=fixture.state.copyState();
        port.write(rappson::Param::humanize,11);
        fixture.state.replaceState(saved);
        editor.synchronizeFromModel();
        if(knob->getValue()!=42)return 9;
    }
    std::cout<<"RappSon native editor and APVTS fixture smoke PASS\n";
    return 0;
}
