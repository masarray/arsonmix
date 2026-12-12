// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
#include "ApvtsParameterPort.h"
#include "HostPort.h"
#include "dsp/Engine.h"
#include <iostream>

namespace {
using namespace juce;
using namespace rappson;
// Test-only processor: no DSP or production plugin registration.
class Fixture final : public AudioProcessor {
public:
    explicit Fixture(bool host=false):AudioProcessor(BusesProperties()),state(*this,nullptr,"RAPPSON_TEST",host?HostPort::layout():layout()){}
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
static int fail(int code,const char* expression,int line){
    std::cerr<<"RappSonNativeSmoke failure "<<code<<" line "<<line<<": "<<expression<<std::endl;
    return code;
}
#define REQUIRE_OR_FAIL(condition,code) do {if(!(condition))return fail(code,#condition,__LINE__);}while(false)
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    REQUIRE_OR_FAIL(rappson::interFace()!=nullptr&&rappson::uiFont(12.f).getTypefaceName().containsIgnoreCase("Inter"),81);
#ifdef RAPPSON_EMBED_DIGITAL_FONT
    REQUIRE_OR_FAIL(rappson::digitalFont().getTypefaceName().containsIgnoreCase("Doto"),82);
#endif
    rappson::PreviewPort model;
    for(int i=0;i<100;++i){
        rappson::Editor editor(model);
        auto* knob=dynamic_cast<juce::Slider*>(editor.control("tune.humanize"));
        REQUIRE_OR_FAIL(!(!knob),1);
        knob->onDragStart();
        knob->setValue(100,juce::sendNotificationSync);
        REQUIRE_OR_FAIL(!(model.read(rappson::Param::humanize)!=100),2);
        model.write(rappson::Param::humanize,17);
        editor.synchronizeFromModel();
        REQUIRE_OR_FAIL(!(knob->getValue()!=100),3);
        knob->onDragEnd();
        REQUIRE_OR_FAIL(!(knob->getValue()!=17),4);
        knob->onDragStart();knob->setValue(24,juce::sendNotificationSync);
        auto image=editor.createComponentSnapshot(editor.getLocalBounds());
        REQUIRE_OR_FAIL(!(!image.isValid()||image.getWidth()!=860||image.getHeight()!=510),5);
    }
    // Native Smart chrome: real hit-test precedence plus screen-coordinate drag.
    // The window owns no audio processor in this fixture; the native adapter
    // uses the same Editor/native=true path and the same DocumentWindow parent.
    {
        rappson::PreviewPort p;
        rappson::Editor editor(p,nullptr,nullptr,nullptr,{},true,true);
        struct Window final:juce::DocumentWindow {
            Window():DocumentWindow("Native Smart chrome",juce::Colours::black,0){
                setUsingNativeTitleBar(false);setTitleBarHeight(0);setResizable(false,false);
            }
            void closeButtonPressed()override{setVisible(false);}
        } window;
        window.setContentNonOwned(&editor,true);window.centreWithSize(window.getWidth(),window.getHeight());window.setVisible(true);
        auto* drag=editor.control("smart.window.drag");
        auto* preset=editor.control("preset.browser");
        auto* close=dynamic_cast<armix::ui::FloatingCloseButton*>(editor.control("smart.window.close"));
        REQUIRE_OR_FAIL(drag&&preset&&close&&close->getWidth()==24&&close->getHeight()==24,83);
        REQUIRE_OR_FAIL(editor.getComponentAt(40,20)==drag&&editor.getComponentAt(180,20)==drag,84);
        REQUIRE_OR_FAIL(editor.getComponentAt(430,20)!=drag&&editor.getComponentAt(835,20)!=drag,85);
        const auto before=window.getScreenPosition();
        auto& receiver=static_cast<juce::Component&>(editor);
        receiver.mouseDown(pointerEvent(*drag,{30,15},{30,15},false));
        receiver.mouseDrag(pointerEvent(*drag,{67,42},{30,15},true));
        REQUIRE_OR_FAIL(window.getScreenPosition()==before+juce::Point<int>(37,27),86);
        receiver.mouseUp(pointerEvent(*drag,{67,42},{30,15},true,true));
        const auto stopped=window.getScreenPosition();
        receiver.mouseDrag(pointerEvent(*drag,{70,45},{30,15},true));
        REQUIRE_OR_FAIL(window.getScreenPosition()==stopped,87);
        window.clearContentComponent();
    }
    // Actual native component bindings, independent algorithm values, reorder and snapshot persistence.
    {
        const auto dir=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("RappSon-smoke","",false);
        struct Cleanup {juce::File f;~Cleanup(){f.deleteRecursively();}} cleanup{dir};
        rappson::PresetFiles files(dir);
        rappson::PreviewPort p;
        rappson::Editor editor(p,&files);
        // JUCE getComponentAt explicitly rejects invisible root components.
        // A standalone editor fixture is not automatically visible like a DocumentWindow.
        editor.setVisible(true);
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
        REQUIRE_OR_FAIL(!(!select||!power||!xy||!handle||!presets||!motion||!efx||!undo||!compare||!keep||!cancel),10);
        select->onClick();
        REQUIRE_OR_FAIL(!(p.read(rappson::Param::fxSelected)!=3||!power->getToggleState()),11);
        // Real Component mouse handlers, not only controller helpers.
        const auto xyStart=juce::Point<float>(11,40),xyEnd=juce::Point<float>(11+.72f*(264-22),40-.33f*(48-16));
        xy->mouseDown(pointerEvent(*xy,xyStart,xyStart,false));
        xy->mouseDrag(pointerEvent(*xy,xyEnd,xyStart,true));
        xy->mouseUp(pointerEvent(*xy,xyEnd,xyStart,true,true));
        REQUIRE_OR_FAIL(!(p.read(rappson::Param::fxX3)!=72||p.read(rappson::Param::fxY3)!=33),12);
        const auto before=p.capture();
        auto dragStart=juce::Point<float>(5,8);
        auto dragEnd=juce::Point<float>(5+119*3,8);
        handle->mouseDown(pointerEvent(*handle,dragStart,dragStart,false));
        handle->mouseDrag(pointerEvent(*handle,dragEnd,dragStart,true));
        auto* ghost=dynamic_cast<juce::ImageComponent*>(editor.control("fx.drag.ghost"));
        REQUIRE_OR_FAIL(ghost&&ghost->isVisible()&&ghost->getImage().isValid()&&ghost->getX()==16+119*6,61);
        handle->mouseUp(pointerEvent(*handle,dragEnd,dragStart,true,true));
        REQUIRE_OR_FAIL(!ghost->isVisible(),62);
        REQUIRE_OR_FAIL(!(rappson::decodeOrder(static_cast<unsigned>(p.read(rappson::Param::fxOrder)))[3]!=0||
           p.read(rappson::Param::fxX3)!=72||p.read(rappson::Param::mix0)!=75),13);
        undo->onClick();REQUIRE_OR_FAIL(!(p.capture()!=before),14);
        editor.removeCreative(0);REQUIRE_OR_FAIL(!(rappson::fxPresent(static_cast<unsigned>(p.read(rappson::Param::fxOrder)),0)||xy->isEnabled()||power->isVisible()),27);
        editor.installCreative(2,0);REQUIRE_OR_FAIL(!(!rappson::fxPresent(static_cast<unsigned>(p.read(rappson::Param::fxOrder)),0)||p.read(rappson::Param::fxX3)!=72),28);
        undo->onClick();undo->onClick();REQUIRE_OR_FAIL(!(p.capture()!=before),29);
        auto* key=dynamic_cast<juce::TextButton*>(editor.control("scale.cs"));
        auto* keyCombo=dynamic_cast<juce::ComboBox*>(editor.control("tune.key"));
        REQUIRE_OR_FAIL(!(!key||key->getButtonText()!=juce::String("C#")||
           !keyCombo||keyCombo->getItemText(3)!=juce::String("Eb")),30);
        // Assert the complete embedded-font pitch-class vocabulary.
        const juce::StringArray expectedNotes{"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
        REQUIRE_OR_FAIL(keyCombo->getNumItems()==expectedNotes.size(),83);
        for(int i=0;i<expectedNotes.size();++i)REQUIRE_OR_FAIL(keyCombo->getItemText(i)==expectedNotes[i],84);
        // Real editor telemetry, independent of note enable/automation state.
        const auto maskBefore=p.capture();
        editor.presentMeter({440.f,24.f,.2f,.2f,69,0,true,false,true,true});
        auto* aKey=editor.control("scale.a");
        REQUIRE_OR_FAIL(aKey&&static_cast<bool>(aKey->getProperties().getWithDefault("liveTarget",false))&&editor.displayedMeterFrames()==1&&p.capture()==maskBefore,63);
        auto* lowerA=dynamic_cast<juce::TextButton*>(editor.control("register.lower.scale.a"));
        auto* firstC=editor.control("register.lower.scale.c");
        auto* lastB=editor.control("scale.b");
        REQUIRE_OR_FAIL(firstC&&lastB&&firstC->getX()==rappson::RegisterLayout::keyX&&lastB->getRight()==rappson::RegisterLayout::keyX+rappson::RegisterLayout::keyWidth,79);
        REQUIRE_OR_FAIL(key->getWidth()==rappson::RegisterLayout::blackWidth&&firstC->getWidth()>=48,80);
        REQUIRE_OR_FAIL(lowerA&&!static_cast<bool>(lowerA->getProperties().getWithDefault("liveTarget",false)),73);
        auto* upperA=dynamic_cast<juce::TextButton*>(aKey);
        REQUIRE_OR_FAIL(upperA&&lowerA->getToggleState()==upperA->getToggleState(),74);
        lowerA->setToggleState(!lowerA->getToggleState(),juce::dontSendNotification);lowerA->onClick();
        REQUIRE_OR_FAIL(lowerA->getToggleState()==upperA->getToggleState(),75);
        lowerA->setToggleState(!lowerA->getToggleState(),juce::dontSendNotification);lowerA->onClick();
        REQUIRE_OR_FAIL(p.capture()==maskBefore,76);
        editor.presentMeter({466.16f,0.f,.2f,.2f,70,0,true,false,true});
        REQUIRE_OR_FAIL(static_cast<bool>(aKey->getProperties().getWithDefault("liveTarget",false)),65);
        editor.presentMeter({});
        REQUIRE_OR_FAIL(!static_cast<bool>(aKey->getProperties().getWithDefault("liveTarget",false))&&editor.displayedMeterFrames()==0,64);
        editor.presentMeter({110.f,12.f,.2f,.2f,45,0,true,false,true,true});
        REQUIRE_OR_FAIL(editor.displayedRegisterBase()==36&&static_cast<bool>(lowerA->getProperties().getWithDefault("liveTarget",false)),77);
        editor.presentMeter({880.f,-22.f,.2f,.2f,81,0,true,false,true,true});
        editor.presentMeter({880.f,-22.f,.2f,.2f,81,0,true,false,true,true});
        REQUIRE_OR_FAIL(editor.displayedRegisterBase()==60&&static_cast<bool>(aKey->getProperties().getWithDefault("liveTarget",false)),78);
        editor.presentMeter({});
        motion->onClick();REQUIRE_OR_FAIL(!(xy->isVisible()||!motion->getToggleState()),15);
        auto* pattern=dynamic_cast<juce::TextButton*>(editor.control("motion.pattern.next"));
        REQUIRE_OR_FAIL(!(!pattern),31);
        pattern->onClick();REQUIRE_OR_FAIL(!(rappson::motionPatternIndex(p.capture())!=1),32);
        undo->onClick();REQUIRE_OR_FAIL(!(p.capture()!=before),33);
        efx->onClick();REQUIRE_OR_FAIL(!(!xy->isVisible()||p.capture()!=before),16);
        presets->setSelectedId(2,juce::sendNotificationSync);
        REQUIRE_OR_FAIL(!(p.read(rappson::Param::retune)!=0||p.read(rappson::Param::humanize)!=0||!keep->isVisible()),17);
        cancel->onClick();REQUIRE_OR_FAIL(!(p.capture()!=before||keep->isVisible()),25);
        presets->setSelectedId(2,juce::sendNotificationSync);keep->onClick();
        REQUIRE_OR_FAIL(!(p.read(rappson::Param::retune)!=0||keep->isVisible()),26);
        compare->onClick();const auto bank=p.capture();
        compare->onClick();REQUIRE_OR_FAIL(!(p.read(rappson::Param::retune)!=0||p.capture()==bank),18);
        REQUIRE_OR_FAIL(!(!files.saveUser(0,p.capture())||!files.saveSession(p.capture())),19);
        rappson::Snapshot loaded{};REQUIRE_OR_FAIL(!(!files.loadUser(0,loaded)||loaded!=p.capture()),20);
        rappson::PreviewPort reopened;REQUIRE_OR_FAIL(!(!files.loadSession(loaded)||!reopened.restore(loaded)||reopened.capture()!=p.capture()),21);
        // Render the same logical faceplate at 100, 125, 150 and 200 percent.
        auto output=juce::File::getCurrentWorkingDirectory().getChildFile("rappson-visual");
        REQUIRE_OR_FAIL(!(output.createDirectory().failed()),22);
        for(int scale:{100,125,150,200}){
            editor.setSize(860*scale/100,510*scale/100);
            // Transform-aware hit testing at actual scaled pointer coordinates.
            efx->onClick();
            auto* key=editor.control("scale.cs");
            REQUIRE_OR_FAIL(!(!key),34);
            const auto target=editor.getLocalPoint(key,key->getLocalBounds().getCentre());
            auto* hit=editor.getComponentAt(target);
            REQUIRE_OR_FAIL(!(hit!=key),35);
            p.write(rappson::Param::humanize,100);p.write(rappson::Param::retune,100);editor.synchronizeFromModel();
            for(int view=0;view<2;++view){
                (view==0?efx:motion)->onClick();
                auto image=editor.createComponentSnapshot(editor.getLocalBounds());
                REQUIRE_OR_FAIL(!(!image.isValid()||image.getWidth()!=editor.getWidth()||image.getHeight()!=editor.getHeight()),23);
                auto path=output.getChildFile(juce::String(view==0?"efx-":"motion-")+juce::String(scale)+".png");
                path.deleteFile();juce::FileOutputStream stream(path);
                REQUIRE_OR_FAIL(!(!stream.openedOk()||!juce::PNGImageFormat().writeImageToStream(image,stream)),24);
            }
        }
    }
    // Capture active visual state from actual engine telemetry, not mock animation.
    // Synthetic input is confined to this test executable, never the plugin.
    {
        rappson::PreviewPort p;
        p.write(rappson::Param::key,3);p.write(rappson::Param::scale,0);
        p.write(rappson::Param::retune,3);p.write(rappson::Param::humanize,24);
        p.write(rappson::Param::fxOn,0);p.write(rappson::Param::tune,1);p.write(rappson::Param::play,0);
        rappson::MeterMailbox mailbox;rappson::ProfileSelection profile;
        profile.request(1);profile.applied(1);
        rappson::Editor editor(p,nullptr,&mailbox,&profile);editor.setVisible(true);
        auto engine=std::make_unique<rappson::dsp::Engine>();
        REQUIRE_OR_FAIL(engine->prepare(48000,rappson::dsp::Engine::LatencyMode::balanced32,rappson::dsp::Engine::QualityMode::advanced),66);
        engine->setParameters(p.capture());
        std::array<float,800> pcm{};double phase=0.;unsigned voiced=0;std::uint32_t revision=0;
        for(unsigned frame=0;frame<rappson::PitchDisplay::capacity+8;++frame){
            const int note=frame<36?63:frame<72?65:frame<108?67:63;
            for(unsigned n=0;n<pcm.size();++n){
                const double time=(frame*pcm.size()+n)/48000.;
                const double hz=440.*std::exp2((note-69.+.16*std::sin(2.*3.141592653589793*5.1*time))/12.);
                phase+=2.*3.141592653589793*hz/48000.;
                pcm[n]=static_cast<float>(.18*std::sin(phase)+.035*std::sin(2.*phase+.2)+.018*std::sin(3.*phase+.7));
            }
            engine->processPrepared(pcm.data(),nullptr,static_cast<int>(pcm.size()));
            const auto& t=engine->telemetry();if(t.voiced)++voiced;
            mailbox.publish({t.inputHz,t.correctionCents,t.inputPeak,t.outputPeak,t.targetNote,t.motionStep,t.voiced,t.limited,true,true});
            rappson::MeterFrame observed{};REQUIRE_OR_FAIL(mailbox.read(observed,revision),67);editor.presentMeter(observed);
        }
        REQUIRE_OR_FAIL(voiced>=120&&editor.displayedMeterFrames()==rappson::PitchDisplay::capacity,68);
        auto* key=editor.control("scale.ds");
        if(!key)key=editor.control("scale.eb");
        REQUIRE_OR_FAIL(key&&static_cast<bool>(key->getProperties().getWithDefault("liveTarget",false)),69);
        auto dir=juce::File::getCurrentWorkingDirectory().getChildFile("rappson-visual");
        REQUIRE_OR_FAIL(dir.createDirectory().wasOk(),70);
        for(int scale:{100,200}){
            editor.setSize(860*scale/100,510*scale/100);
            auto image=editor.createComponentSnapshot(editor.getLocalBounds());
            REQUIRE_OR_FAIL(image.isValid()&&image.getWidth()==editor.getWidth()&&image.getHeight()==editor.getHeight(),71);
            auto path=dir.getChildFile("active-engine-"+juce::String(scale)+".png");
            path.deleteFile();juce::FileOutputStream stream(path);
            REQUIRE_OR_FAIL(stream.openedOk()&&juce::PNGImageFormat().writeImageToStream(image,stream),72);
        }
        std::cout<<"RAPPSON_ACTIVE_VISUAL_PASS voiced_frames="<<voiced<<" history="<<editor.displayedMeterFrames()<<std::endl;
    }
    // Actual native GUI -> canonical port -> audio-owner mailbox -> PCM.
    {
        rappson::dsp::EnginePort p;auto state=p.capture();
        state[rappson::index(rappson::Param::fxOn)]=0;
        state[rappson::index(rappson::Param::tune)]=0;
        REQUIRE_OR_FAIL(p.restore(state),36);
        rappson::Editor editor(p);
        auto engine=std::make_unique<rappson::dsp::Engine>();
        REQUIRE_OR_FAIL(engine->prepare(48000),37);
        auto* mix=dynamic_cast<juce::Slider*>(editor.control("global.mix"));
        auto* output=dynamic_cast<juce::Slider*>(editor.control("global.output"));
        REQUIRE_OR_FAIL(mix&&output,38);
        mix->setValue(0,juce::sendNotificationSync);
        output->setValue(-6,juce::sendNotificationSync);
        std::vector<float> pcm(12000,.2f);
        engine->process(pcm.data(),nullptr,static_cast<int>(pcm.size()),p.mailbox());
        REQUIRE_OR_FAIL(std::abs(pcm.back()-.2f*std::pow(10.f,-.3f))<.0001f,39);
        output->setValue(0,juce::sendNotificationSync);
        std::fill(pcm.begin(),pcm.end(),.2f);
        engine->process(pcm.data(),nullptr,static_cast<int>(pcm.size()),p.mailbox());
        REQUIRE_OR_FAIL(std::abs(pcm.back()-.2f)<.0001f,40);
    }
    {
        Fixture host(true);rappson::HostPort port(host.state);rappson::Snapshot audio{};
        REQUIRE_OR_FAIL(port.audioSnapshot(audio)&&audio==port.capture(),41);
        REQUIRE_OR_FAIL(!port.audioSnapshot(audio),42);
        rappson::EditorViewModel vm(port);
        auto changed=port.capture();changed[rappson::index(rappson::Param::retune)]=77;
        REQUIRE_OR_FAIL(vm.audition(changed),43);
        auto session=changed;session[rappson::index(rappson::Param::retune)]=11;
        REQUIRE_OR_FAIL(port.restoreFromHost(session),44);
        REQUIRE_OR_FAIL(!vm.cancelAudition()&&port.capture()==session,45);
        REQUIRE_OR_FAIL(port.audioSnapshot(audio)&&audio==session,46);
        auto* scale=port.parameter(rappson::Param::scale);
        scale->setValueNotifyingHost(scale->convertTo0to1(2.f));
        REQUIRE_OR_FAIL(port.audioSnapshot(audio),47);
        for(unsigned i=0;i<12;++i)REQUIRE_OR_FAIL(audio[rappson::index(rappson::offset(rappson::Param::note0,i))]==1.f,48);
    }
    Fixture fixture;
    rappson::ApvtsParameterPort port(fixture.state);
    {
        rappson::Editor editor(port);
        auto* knob=dynamic_cast<juce::Slider*>(editor.control("tune.humanize"));
        REQUIRE_OR_FAIL(!(!knob),6);
        knob->setValue(100,juce::sendNotificationSync);
        REQUIRE_OR_FAIL(!(port.read(rappson::Param::humanize)!=100),7);
        auto* param=fixture.state.getParameter("tune.humanize");
        param->setValueNotifyingHost(param->convertTo0to1(42.f));
        editor.synchronizeFromModel();
        REQUIRE_OR_FAIL(!(knob->getValue()!=42),8);
        const auto saved=fixture.state.copyState();
        port.write(rappson::Param::humanize,11);
        fixture.state.replaceState(saved);
        editor.synchronizeFromModel();
        REQUIRE_OR_FAIL(!(knob->getValue()!=42),9);
    }
    std::cout<<"RappSon native editor and APVTS fixture smoke PASS\n";
    return 0;
}
