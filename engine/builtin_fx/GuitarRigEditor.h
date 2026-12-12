// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarRigProcessor.h"
#include "GuitarRigForge65Art.h"
#include "GuitarRigOpticalMeter.h"
#include "GuitarRigPrecision82Art.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPower.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <functional>
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
#include "BinaryData.h"
#endif

// Single native JUCE editor opened by the ALREADY EXISTING FxInstance
// vendor-editor lease. No second WebView, callback, device or mixer.
// Decorative original PNGs are embedded into ARMixAssets ONLY in the
// production app; test binaries use a lightweight drawn fallback.
namespace armix::builtin_fx {
class GuitarRigEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer {
    using Program=armix::guitarfx::Program;
    using Module=armix::guitarfx::Module;
    struct PrecisionKnob final : juce::Slider {
        bool premium=false;
        std::function<void()> onGesture;
        double snapValue(double v,DragMode mode) override {
            return premium?forge66::detent(v,getDoubleClickReturnValue(),
                mode==absoluteDrag,juce::ModifierKeys::getCurrentModifiers().isCtrlDown()):v;
        }
        void mouseEnter(const juce::MouseEvent& event) override {juce::Slider::mouseEnter(event);if(premium)repaint();}
        void mouseExit(const juce::MouseEvent& event) override {juce::Slider::mouseExit(event);if(premium)repaint();}
        void mouseDown(const juce::MouseEvent& event) override {if(onGesture)onGesture();juce::Slider::mouseDown(event);if(premium)repaint();}
        void mouseUp(const juce::MouseEvent& event) override {juce::Slider::mouseUp(event);if(premium)repaint();}
    };
    // Header controls keep a normal click and keyboard action. Crossing the
    // drag threshold captures the window and suppresses the click on release.
    struct HeaderButton final : juce::TextButton {
        GuitarRigEditor* owner=nullptr;
        bool armed=false,dragged=false;
        void mouseDown(const juce::MouseEvent& e) override {
            armed=owner&&e.mods.isLeftButtonDown()&&owner->beginHeaderDrag(e.getEventRelativeTo(owner));
            dragged=false;juce::TextButton::mouseDown(e);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if(armed&&(dragged||e.getDistanceFromDragStart()>=5)){
                dragged=true;setState(juce::Button::buttonNormal);owner->mouseDrag(e.getEventRelativeTo(owner));return;
            }
            juce::TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            const bool suppress=dragged;armed=dragged=false;
            if(owner)owner->mouseUp(e.getEventRelativeTo(owner));
            if(suppress){setState(juce::Button::buttonNormal);return;}
            juce::TextButton::mouseUp(e);
        }
    };
    struct NeedleTimer final : juce::Timer {
        explicit NeedleTimer(GuitarRigEditor& e):editor(e){}
        void timerCallback() override {editor.tickNeedle(juce::Time::getMillisecondCounterHiRes());}
        GuitarRigEditor& editor;
    };
    struct OpticalTimer final : juce::Timer {
        explicit OpticalTimer(GuitarRigEditor& e):editor(e){}
        void timerCallback() override {editor.advanceOptics(juce::Time::getMillisecondCounter());}
        GuitarRigEditor& editor;
    };
    struct HardwareKnobs final : juce::LookAndFeel_V4 {
        juce::Image image;
        bool projected=false, pedal=true, precisionCap=false;
        juce::Slider::SliderLayout getSliderLayout(juce::Slider& s) override {
            if(!projected)return juce::LookAndFeel_V4::getSliderLayout(s);
            juce::Slider::SliderLayout layout;layout.sliderBounds=s.getLocalBounds();return layout;
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,
                              float pos,float start,float end,
                              juce::Slider& slider) override {
            if(!image.isValid()) {
                juce::LookAndFeel_V4::drawRotarySlider(g,x,y,w,h,pos,start,end,slider);
                return;
            }
            if(projected){
                const forge65::Rect b{float(x),float(y),float(w),float(h)};
                if(precisionCap)forge82::cap(g,image,b,pos);else forge65::rotary(g,image,b,pos,pedal);
                forge65::rotaryInteraction(g,b,slider.isMouseOverOrDragging(),slider.isMouseButtonDown(),slider.hasKeyboardFocus(true));
                return;
            }
            juce::Graphics::ScopedSaveState saved(g);
            const float cx=static_cast<float>(x+w/2),cy=static_cast<float>(y+h/2);
            const float radians=start+pos*(end-start);
            g.addTransform(juce::AffineTransform::rotation(radians,cx,cy));
            g.drawImageWithin(image,x+3,y+3,w-6,h-6,
                              juce::RectanglePlacement::centred);
        }
    };
    struct SkinButtons final : juce::LookAndFeel_V4 {
        juce::Image off,on;
        void drawButtonBackground(juce::Graphics& g,juce::Button& button,
                                  const juce::Colour&,bool hovered,bool down) override {
            // ON and OFF are pixel-aligned full-frame skins. Hover and
            // pressed feedback tint the inset face, NEVER the housing
            // geometry, so even rapid mouse interaction cannot flicker.
            const auto& bitmap=button.getToggleState()?on:off;
            if(bitmap.isValid())g.drawImageWithin(bitmap,0,0,button.getWidth(),
                button.getHeight(),juce::RectanglePlacement::stretchToFit);
            else juce::LookAndFeel_V4::drawButtonBackground(g,button,
                juce::Colour::fromRGB(38,42,47),hovered,down);
            if(!button.isEnabled())return;
            if(hovered||down) {
                auto face=juce::Rectangle<float>(
                    6.f,5.f,static_cast<float>(button.getWidth()-12),
                    static_cast<float>(button.getHeight()-10));
                if(face.getWidth()>4.f&&face.getHeight()>4.f) {
                    g.setColour(down?juce::Colours::black.withAlpha(0.20f):
                        juce::Colour::fromRGB(255,197,116).withAlpha(0.12f));
                    g.fillRoundedRectangle(face,
                        std::min(face.getHeight()*0.45f,11.f));
                }
            }
        }
    };
    // An editor-owned, bounded popup, not a JUCE PopupMenu or OS window.
    // The transparent outside area dismisses without changing a preset.
    struct PresetMenu final : juce::Component {
        explicit PresetMenu(GuitarRigEditor& owner):owner_(owner) {
            setWantsKeyboardFocus(true);
            for(unsigned i=0;i<rows_.size();++i){
                auto& b=rows_[i];b.setButtonText(armix::guitarfx::factoryToneNames[i]);
                b.setLookAndFeel(&look_);b.setWantsKeyboardFocus(false);b.setMouseClickGrabsKeyboardFocus(false);
                b.onClick=[this,i]{owner_.dismissPresetMenu();owner_.choosePreset(int(i)+1);};
                addAndMakeVisible(b);
            }
        }
        ~PresetMenu() override {for(auto& b:rows_)b.setLookAndFeel(nullptr);}
        void open(){
            highlighted_=owner_.selectedPreset_>0?owner_.selectedPreset_-1:0;
            setVisible(true);toFront(true);if(isShowing())grabKeyboardFocus();repaint();
        }
        void resized() override {
            for(unsigned i=0;i<rows_.size();++i)rows_[i].setBounds(owner_.usesPrecisionChrome()?owner_.scaled82(forge82::presetRow(i)):owner_.scaled({376.f,72.f+35.f*i,310.f,32.f}));
        }
        void paint(juce::Graphics& g) override {
            using namespace forge65;
            const juce::Graphics::ScopedSaveState saved(g);
            g.addTransform(juce::AffineTransform::scale(float(getWidth())/1320.f,float(getHeight())/880.f));
            if(owner_.usesPrecisionChrome()){
                g.addTransform(juce::AffineTransform::scale(1320.f/forge82::canvasW,880.f/forge82::canvasH));
                image(g,owner_.precision_.menu,{588,75,344,190});
                image(g,owner_.precision_.row,forge82::presetRow(unsigned(highlighted_)));
                for(unsigned i=0;i<4;++i)forge82::text(g,juce::String(i+1).paddedLeft('0',2)+"   "+armix::guitarfx::factoryToneNames[i],forge82::presetRow(i).reduced(10,0),16,i==unsigned(highlighted_)?juce::Colour(0xfff4d59e):juce::Colour(0xffe1e2e0),juce::Justification::centredLeft);
                forge82::text(g,"Factory tones · active bank "+juce::String(owner_.selectedBank_==0?"A":"B"),{604,231,310,20},11,juce::Colour(0xffa0a9ab),juce::Justification::centredLeft);
                return;
            }
            image(g,owner_.shell_.menu,{366,64,330,190});
            image(g,owner_.shell_.row,{376,72.f+35.f*highlighted_,310,32});
            for(int i=0;i<5;++i){
                const auto name=i<4?juce::String("0")+juce::String(i+1)+"   "+armix::guitarfx::factoryToneNames[std::size_t(i)]:
                    juce::String("     Custom / saved state");
                g.setColour(i==highlighted_?juce::Colour(0xfff2d9a6):i==4?juce::Colour(0xff929b9a):juce::Colour(0xffdeded6));
                g.setFont(juce::Font(juce::FontOptions(13.f)));
                g.drawFittedText(name,386,72+35*i,290,32,juce::Justification::centredLeft,1);
            }
        }
        void mouseDown(const juce::MouseEvent&) override {owner_.dismissPresetMenu();}
        bool keyPressed(const juce::KeyPress& key) override {
            if(key==juce::KeyPress::escapeKey){owner_.dismissPresetMenu();return true;}
            if(key==juce::KeyPress::upKey||key==juce::KeyPress::downKey){
                highlighted_=juce::jlimit(0,3,highlighted_+(key==juce::KeyPress::upKey?-1:1));repaint();return true;
            }
            if(key==juce::KeyPress::returnKey){owner_.dismissPresetMenu();owner_.choosePreset(highlighted_+1);return true;}
            return false;
        }
        void focusLost(FocusChangeType) override {owner_.dismissPresetMenu();}
        GuitarRigEditor& owner_;
        // One planar metal drawer: hover does not create a raised button.
        struct RowHitLook final : juce::LookAndFeel_V4 {
            void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down) override {
                if(over||down){g.setColour(juce::Colour(0xffe3c18f).withAlpha(down?.16f:.08f));g.fillRect(b.getLocalBounds());}
            }
            void drawButtonText(juce::Graphics&,juce::TextButton&,bool,bool) override {}
        } look_{};
        std::array<juce::TextButton,4> rows_{};
        int highlighted_=0;
    };
    struct LibraryMenu final : juce::Component {
        explicit LibraryMenu(GuitarRigEditor& e):owner_(e){
            setWantsKeyboardFocus(true);
            for(unsigned i=0;i<rows_.size();++i){auto& b=rows_[i];b.setLookAndFeel(&look_);b.setWantsKeyboardFocus(false);b.setMouseClickGrabsKeyboardFocus(false);b.onClick=[this,i]{activate(i);};addAndMakeVisible(b);}
        }
        ~LibraryMenu() override {for(auto& b:rows_)b.setLookAndFeel(nullptr);}
        void open(){owner_.dismissPresetMenu();page_=owner_.dynamicChain()?1u:0u;highlighted_=page_==0?int(owner_.focus_):0;refreshRows();setVisible(true);toFront(true);if(isShowing())grabKeyboardFocus();owner_.repaint();}
        void activate(unsigned i){
            using namespace armix::guitarfx;
            if(i>=rows_.size())return;
            if(page_==0){if(i<4){setVisible(false);owner_.selectFocus(i);owner_.repaint();return;}page_=1;highlighted_=0;}
            else if(page_==1){category_=static_cast<GearCategory>(i);if(owner_.gearTarget(category_)==maxBlocks)return;page_=2;highlighted_=int(owner_.selectedGearId(category_))+1;}
            else if(i==0){page_=1;highlighted_=int(category_);}
            else {owner_.chooseGear(category_,i-1);setVisible(false);owner_.repaint();return;}
            refreshRows();repaint();
        }
        void refreshRows(){
            using namespace armix::guitarfx;
            constexpr const char* installed[]={"Silent Gate","Copper Drive","Forge Boutique","Forge Dual Cabinet","MODEL CATALOG"};
            for(unsigned i=0;i<rows_.size();++i){
                rows_[i].setButtonText(page_==0?installed[i]:page_==1?gearCategoryNames[i]:i==0?"BACK TO CATEGORIES":gearNames[unsigned(category_)][i-1]);
                rows_[i].setTitle(rows_[i].getButtonText());
                rows_[i].setEnabled(page_!=1||owner_.gearTarget(static_cast<GearCategory>(i))!=maxBlocks);
            }
            resized();
        }
        void resized() override {
            for(unsigned i=0;i<rows_.size();++i)rows_[i].setBounds(owner_.scaled82(page_==0?(i<4?forge82::libraryRow(i):forge65::Rect{1234,507,384,20}):forge65::Rect{1234,239.f+52.f*i,384,46}));
        }
        void paint(juce::Graphics& g) override {
            using namespace armix::guitarfx;using forge65::image;using forge82::text;
            juce::Graphics::ScopedSaveState save(g);
            g.addTransform(juce::AffineTransform::scale(float(getWidth())/forge82::canvasW,float(getHeight())/forge82::canvasH));
            forge82::panel(g,{1218,166,416,363},juce::Colour(0xff171d20));
            const auto ink=juce::Colour(0xffe5d4b8),muted=juce::Colour(0xffa2abad);const auto left=juce::Justification::centredLeft;
            text(g,page_==0?"RIG LIBRARY":"MODEL CATALOG",{1237,178,300,26},16,ink,left);forge82::hardwareIcon(g,{1594,182,18,18},3);
            text(g,page_==0?"INSTALLED / 4 MODULES":page_==1?"ALGORITHMIC MODELS / LIVE AUDITION":gearCategoryNames[unsigned(category_)],{1237,210,375,19},11,muted,left);
            if(page_==0){
                const char* title[]={"Silent Gate",gearName(owner_.draft_,GearCategory::drive),gearName(owner_.draft_,GearCategory::amplifier),gearName(owner_.draft_,GearCategory::cabinet)};
                constexpr const char* desc[]={"Noise gate","Overdrive","Amplifier","Cabinet FIR"};
                for(unsigned i=0;i<4;++i){const auto b=forge82::libraryRow(i);const bool on=int(i)==highlighted_;
                    g.setColour(juce::Colour(on?0xff393025:0xff101517));g.fillRoundedRectangle(b,4);
                    image(g,i==2?owner_.precision_.amp:owner_.forge_.body(i),i<2?forge65::Rect{1270,b.getY()+6,35,46.67f}:forge65::Rect{1246,b.getY()+12,86,37});
                    text(g,title[i],{1345,b.getY()+6,255,24},15,on?ink:juce::Colour(0xffe0e3e1),left);
                    text(g,desc[i],{1345,b.getY()+31,255,19},12,muted,left);
                }
                g.setColour(juce::Colour(highlighted_==4?0xff393025:0xff252c2e));g.fillRoundedRectangle({1234,507,384,20},3);
                text(g,"MODEL CATALOG",{1240,507,360,20},12,ink,left);return;
            }
            for(unsigned i=0;i<rows_.size();++i){
                const forge65::Rect b{1234,239.f+52.f*i,384,46};
                const bool selected=page_==2&&i>0&&owner_.selectedGearId(category_)==i-1;
                const bool hovered=int(i)==highlighted_||rows_[i].isOver();
                g.setColour(juce::Colour(selected||hovered?0xff393025:0xff101517));g.fillRoundedRectangle(b,3);
                if(selected){g.setColour(ink);g.fillRect(forge65::Rect{b.getX(),b.getY()+6.f,3.f,34.f});}
                text(g,rows_[i].isEnabled()?rows_[i].getButtonText():juce::String("SELECT A DRIVE PEDAL FIRST"),{1250,b.getY()+2,350,page_==2&&i>0?23.f:42.f},15,!rows_[i].isEnabled()?muted:selected?ink:juce::Colour(0xffe0e3e1),left);
                if(page_==2&&i>0)text(g,gearDescriptions[unsigned(category_)][i-1],{1250,b.getY()+25,350,18},11,muted,left);
            }
        }
        void mouseDown(const juce::MouseEvent&) override {setVisible(false);owner_.repaint();}
        bool keyPressed(const juce::KeyPress& k) override {
            if(k==juce::KeyPress::escapeKey){setVisible(false);owner_.repaint();return true;}
            if(k==juce::KeyPress::upKey||k==juce::KeyPress::downKey){highlighted_=juce::jlimit(0,4,highlighted_+(k==juce::KeyPress::upKey?-1:1));repaint();return true;}
            if(k==juce::KeyPress::returnKey){activate(unsigned(highlighted_));return true;}return false;
        }
        void focusLost(FocusChangeType) override {setVisible(false);owner_.repaint();}
        GuitarRigEditor& owner_;
        PresetMenu::RowHitLook look_{};
        std::array<juce::TextButton,5> rows_{};
        unsigned page_=0;
        armix::guitarfx::GearCategory category_=armix::guitarfx::GearCategory::drive;
        int highlighted_=0;
    };
public:
    explicit GuitarRigEditor(GuitarRigProcessor& processor)
        : juce::AudioProcessorEditor(processor),processor_(processor) {
        setOpaque(true);
        // An earlier window may have closed after PCM applied a preset but
        // before its timer drained the completion. Reduce it before showing
        // the restored tone: opening another editor must not display stale
        // accepted settings from the previous window.
        processor_.serviceCompletions();
        selectedBank_=processor_.activeBank();
        bankDrafts_[0]=processor_.acceptedBankProgram(0);
        bankDrafts_[1]=processor_.acceptedBankProgram(1);
        draft_=bankDrafts_[selectedBank_];
        if(processor_.auditionActive())draft_=processor_.acceptedProgram();
        accepted_=draft_;
        lastAuditionResetSerial_=processor_.auditionResetSerial();
        wasAudition_=processor_.auditionActive();
        lastMidiRevision_=processor_.midiProgramRevision();
        // Decode the old skin only when the approved production art is unavailable.
        if(!usesHardwareChrome())loadArt();
        lastSerial_=processor_.observedBlockSerial();
        nowMs_=juce::Time::getMillisecondCounter();
        lastBlockMs_=nowMs_;
        knobsLook_.image=knob_;
        buttonLook_.off=buttonOff_;buttonLook_.on=buttonOn_;
        switchLook_.off=switchOff_;switchLook_.on=switchOn_;
        stompLook_.off=stompOff_;stompLook_.on=stompOn_;
        const bool v65=usesHardwareChrome();
        if(v65){focus_=0;knobsLook_.projected=true;driveLook_.projected=true;driveLook_.image=forge_.goldcap;
            forgeStompLook_.art=&forge_;forgeStompLook_.precision=usesPrecisionChrome();forgeRockerLook_.art=&forge_;}
        if(v65){presetHit_.owner=this;scale_.owner=this;rigPower_.owner=this;for(auto& b:bankButtons_)b.owner=this;}
        setSize(v65?int(canvasWidth()):1060,v65?int(canvasHeight()):640);
        for(std::size_t i=0;i<armix::guitarfx::factoryToneNames.size();++i)
            preset_.addItem(armix::guitarfx::factoryToneNames[i],
                            static_cast<int>(i)+1);
        preset_.addItem("Custom / saved state",5);
        selectedPreset_=armix::guitarfx::identifyFactoryTone(draft_);
        preset_.setSelectedId(selectedPreset_?selectedPreset_:5,
                              juce::dontSendNotification);
        preset_.onChange=[this]{choosePreset(preset_.getSelectedId());};
        addAndMakeVisible(preset_);
        for(std::size_t i=0;i<2;++i){
            bankButtons_[i].setButtonText(i==0?"A":"B");
            bankButtons_[i].setLookAndFeel(&buttonLook_);
            bankButtons_[i].setClickingTogglesState(false);
            bankButtons_[i].onClick=[this,i] {
                requestBank(static_cast<std::uint8_t>(i));
            };
            addAndMakeVisible(bankButtons_[i]);
        }
        for(std::size_t i=0;i<4;++i){
            library_[i].setButtonText(armix::guitarfx::factoryToneNames[i]);
            library_[i].setLookAndFeel(&buttonLook_);
            library_[i].setClickingTogglesState(false);
            library_[i].onClick=[this,i]{
                const int id=static_cast<int>(i)+1;
                preset_.setSelectedId(id,juce::dontSendNotification);
                choosePreset(id);
            };
            addAndMakeVisible(library_[i]);
        }
        for(std::size_t i=0;i<4;++i){
            const auto* name=names_[i];
            focusButtons_[i].setButtonText(name);
            focusButtons_[i].setLookAndFeel(&buttonLook_);
            focusButtons_[i].setClickingTogglesState(false);
            focusButtons_[i].onClick=[this,i]{
                selectFocus(i);
            };
            addAndMakeVisible(focusButtons_[i]);
            power_[i].setButtonText("");
            power_[i].setTooltip(juce::String("Toggle ")+name);
            power_[i].setLookAndFeel(&switchLook_);
            power_[i].setClickingTogglesState(false);
            power_[i].onClick=[this,i]{
                if(draft_.count<=i)return;
                toggleBlock(i);
            };
            addAndMakeVisible(power_[i]);
        }
        for(std::size_t i=0;i<3;++i){
            sliders_[i].setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            sliders_[i].setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            sliders_[i].setRange(0.,1.,0.005);
            sliders_[i].setScrollWheelEnabled(true);
            sliders_[i].setMouseDragSensitivity(180);
            sliders_[i].premium=v65;
            if(v65){sliders_[i].setVelocityModeParameters(.35,1,0.,true,juce::ModifierKeys::ctrlModifier);
                sliders_[i].setTooltip("Drag to adjust / Ctrl fine / double-click default");}
            sliders_[i].setRotaryParameters(juce::degreesToRadians(225.f),juce::degreesToRadians(495.f),true);
            sliders_[i].setChangeNotificationOnlyOnRelease(false);
            sliders_[i].setLookAndFeel(&knobsLook_);
            sliders_[i].onValueChange=[this,i] {
                const auto module=usesPrecisionChrome()&&tab_==2?ampIndex(draft_):usesHardwareChrome()&&focus_<2?0u:focus_;
                if(refreshing_ || module>=draft_.count)return;
                draft_.blocks[module].values[i]=static_cast<float>(
                    sliders_[i].getValue());
                markCustom();dirty_=true;repaintParameter(module);
            };
            addAndMakeVisible(sliders_[i]);
        }
        // A second ON/OFF hit target on the physical pedal footwell
        // forwards the SAME DSP intent as its top-row toggle.
        stomp_.setButtonText("");
        stomp_.setLookAndFeel(&stompLook_);
        stomp_.onClick=[this]{
            if(focus_<2)toggleBlock(usesHardwareChrome()?0u:focus_);
        };
        addAndMakeVisible(stomp_);
        if(v65){
            preset_.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff080c0d));
            preset_.setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff464845));
            preset_.setColour(juce::ComboBox::textColourId,juce::Colour(0xffe7d4b8));
            preset_.setColour(juce::ComboBox::arrowColourId,juce::Colour(0xffdfbd8c));
            status_.setFont(juce::Font(juce::FontOptions(11.f)));status_.setJustificationType(juce::Justification::centred);
            for(auto& b:bankButtons_)b.setLookAndFeel(&hitLook_);
            if(shell_.ready()){
                preset_.setVisible(false);
                presetHit_.setLookAndFeel(&hitLook_);
                presetHit_.onClick=[this]{libraryMenu_.setVisible(false);if(presetMenu_.isVisible())dismissPresetMenu();else presetMenu_.open();};
                addAndMakeVisible(presetHit_);
                close_.setTitle("Close Guitar FX");close_.setComponentID("forge.close");
                close_.onClick=[this]{dismissPresetMenu();if(hostClose_)hostClose_();};
                addAndMakeVisible(close_);close_.setEnabled(false);
                scale_.setTitle("Change window size");scale_.setTooltip("Cycle full fit / 85% / 70%");scale_.setLookAndFeel(&hitLook_);
                scale_.onClick=[this]{resizeWindow();};addAndMakeVisible(scale_);
                addChildComponent(presetMenu_);
                if(usesPrecisionChrome()){
                    for(unsigned i=0;i<2;++i){auto& b=auditionButtons_[i];b.setLookAndFeel(&hitLook_);b.setClickingTogglesState(false);b.onClick=[this,i]{performAuditionAction(i);};b.onStateChange=[this,i]{repaint(auditionButtons_[i].getBounds());};addAndMakeVisible(b);}
                    addChildComponent(libraryMenu_);
                }
            }
            stomp_.setLookAndFeel(&forgeStompLook_);
            stomp_.setTitle("Silent Gate bypass");
            driveStomp_.setLookAndFeel(&forgeStompLook_);driveStomp_.setTitle("Copper Drive bypass");
            driveStomp_.onClick=[this]{toggleBlock(1);};addAndMakeVisible(driveStomp_);
            ampRocker_.setLookAndFeel(usesPrecisionChrome()?static_cast<juce::LookAndFeel*>(&hitLook_):static_cast<juce::LookAndFeel*>(&forgeRockerLook_));ampRocker_.setTitle("Amplifier power");
            ampRocker_.onClick=[this]{toggleBlock(usesPrecisionChrome()?ampIndex(draft_):2u);};addAndMakeVisible(ampRocker_);
            driveSlider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            driveSlider_.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            driveSlider_.setRange(0.,1.,0.005);driveSlider_.setMouseDragSensitivity(180);
            driveSlider_.setRotaryParameters(juce::degreesToRadians(225.f),juce::degreesToRadians(495.f),true);
            driveSlider_.setScrollWheelEnabled(true);driveSlider_.setLookAndFeel(&driveLook_);
            driveSlider_.premium=true;
            driveSlider_.onGesture=[this]{selectFocus(1);};
            for(auto& s:sliders_)s.onGesture=[this]{if(focus_<2)selectFocus(0);};
            driveSlider_.setVelocityModeParameters(.35,1,0.,true,juce::ModifierKeys::ctrlModifier);
            driveSlider_.setTooltip("Drag to adjust / Ctrl fine / double-click default");
            driveSlider_.setTitle("Drive");driveSlider_.setDoubleClickReturnValue(true,armix::guitarfx::factoryTone(0).blocks[1].values[0]);
            driveSlider_.onValueChange=[this]{if(!refreshing_&&draft_.count>1){draft_.blocks[1].values[0]=float(driveSlider_.getValue());markCustom();dirty_=true;repaintParameter(1);}};
            addAndMakeVisible(driveSlider_);
            for(std::size_t i=0;i<4;++i){
                focusButtons_[i].setLookAndFeel(&chainHitLook_);library_[i].setLookAndFeel(&hitLook_);
                focusButtons_[i].onStateChange=[this]{updateOpticalTargets();};
                power_[i].setLookAndFeel(&chainHitLook_);power_[i].setTitle(juce::String("Toggle ")+names_[i]);
                rigButtons_[i].setButtonText(names_[i]);rigButtons_[i].setLookAndFeel(&hitLook_);
                rigButtons_[i].onClick=[this,i]{selectFocus(i);};addAndMakeVisible(rigButtons_[i]);
            }
            studio_.setButtonText("Studio");studio_.setLookAndFeel(&chainHitLook_);studio_.onClick=[this]{selectTab(0);};addAndMakeVisible(studio_);
            for(unsigned i=1;i<7;++i){
                auto& b=navButtons_[i-1];b.setButtonText(navNames_[i]);b.setLookAndFeel(&chainHitLook_);
                b.onClick=[this,i]{selectTab(i);};addAndMakeVisible(b);
            }
            if(usesPrecisionChrome()){navButtons_[3].setButtonText("Library");navButtons_[3].onClick=[this]{if(libraryMenu_.isVisible()){libraryMenu_.setVisible(false);repaint();}else libraryMenu_.open();};}
            rigPower_.setButtonText("Rig bypass");rigPower_.setTitle("Bypass entire Guitar FX insert");
            rigPower_.setLookAndFeel(&hitLook_);
            rigPower_.onStateChange=[this]{repaint(rigPower_.getBounds());};
            rigPower_.onClick=[this]{
                if(hostBypassRequest_&&(hostOverlay_==HostOverlay::none||hostOverlay_==HostOverlay::slot)){
                    (void)hostBypassRequest_(hostOverlay_==HostOverlay::none);
                    synchronizeHostPower();
                }
            };
            addAndMakeVisible(rigPower_);rigPower_.setEnabled(false);
        }
        status_.setJustificationType(v65?juce::Justification::centred:juce::Justification::centredRight);
        status_.setText("DSP OFFLINE",juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId,
                          juce::Colour::fromRGB(213,170,112));
        addAndMakeVisible(status_);
        if(usesPrecisionChrome())initDynamicBoard();
        refreshWidgets();refreshAuditionControls();
        if(v65){
            for(unsigned i=0;i<4;++i){
                opticalPaint_[i]=float(forge66::selectedDevice(i,unsigned(focus_)));
                optics_[i].reset(opticalPaint_[i]);
            }
            opticsReady_=true;
        }
        startTimerHz(15); // UI only, never a second audio timer/callback.
    }
    ~GuitarRigEditor() override {
        opticsReady_=false;opticalTimer_.stopTimer();needleTimer_.stopTimer();
        for(auto& b:focusButtons_)b.onStateChange=nullptr;
        stopTimer();
        // Closing a floating native editor must not discard the last knob
        // movement made between 15 Hz UI ticks. Ownership remains in the
        // processor after the window disappears; callback ACK can still be
        // reduced by .smix save/reopen, without any hidden editor timer.
        const bool audition=processor_.auditionActive();
        if(audition)processor_.cancelAuditionOnClose();
        if(!audition && dirty_ && processor_.isReady()){
            const auto id=processor_.nextRequestId();
            if(id && processor_.queueProgram(draft_,id,selectedBank_))
                dirty_=false;
        }
        // If the performer selected B while A was applying, retain B as a
        // separate ordered intent when the editor closes mid-transition.
        if(!audition && requestedBank_>=0 && processor_.isReady()){
            const auto target=static_cast<std::uint8_t>(requestedBank_);
            const auto id=processor_.nextRequestId();
            if(id) (void)processor_.queueProgram(bankDrafts_[target],id,target);
        }
        for(auto& slider:sliders_)slider.setLookAndFeel(nullptr);
        for(auto& b:focusButtons_)b.setLookAndFeel(nullptr);
        for(auto& b:power_)b.setLookAndFeel(nullptr);
        for(auto& b:library_)b.setLookAndFeel(nullptr);
        for(auto& b:bankButtons_)b.setLookAndFeel(nullptr);
        for(auto& b:auditionButtons_){b.onStateChange=nullptr;b.setLookAndFeel(nullptr);}
        stomp_.setLookAndFeel(nullptr);
        driveStomp_.setLookAndFeel(nullptr);ampRocker_.setLookAndFeel(nullptr);driveSlider_.setLookAndFeel(nullptr);
        studio_.setLookAndFeel(nullptr);for(auto& b:rigButtons_)b.setLookAndFeel(nullptr);
        for(auto& b:navButtons_)b.setLookAndFeel(nullptr);rigPower_.setLookAndFeel(nullptr);
        presetHit_.setLookAndFeel(nullptr);scale_.setLookAndFeel(nullptr);
        destroyDynamicBoard();
    }
    void paint(juce::Graphics& g) override {
        if(usesPrecisionChrome()){paint82(g);return;}
        if(usesHardwareChrome()){paintForge(g);return;}
        g.fillAll(juce::Colour::fromRGB(18,21,26));
        const auto gold=juce::Colour::fromRGB(211,159,94);
        const auto muted=juce::Colour::fromRGB(155,166,179);
        g.setColour(juce::Colour::fromRGB(33,39,46));
        g.fillRect(0,0,getWidth(),64);
        g.fillRect(0,64,getWidth(),92);
        g.fillRect(0,156,204,getHeight()-156);
        g.setColour(juce::Colour::fromRGB(58,64,71));
        g.drawLine(0.f,64.f,static_cast<float>(getWidth()),64.f,1.f);
        g.drawLine(0.f,156.f,static_cast<float>(getWidth()),156.f,1.f);
        g.drawLine(204.f,156.f,204.f,static_cast<float>(getHeight()),1.f);
        g.setColour(gold);
        g.setFont(juce::Font(juce::FontOptions(20.f,juce::Font::bold)));
        g.drawText("ArSonMix  /  GUITAR FX RIG",18,17,390,31,
                   juce::Justification::centredLeft);
        g.setColour(muted);
        g.setFont(juce::Font(juce::FontOptions(11.f)));
        g.drawText("TONE",18,77,162,25,juce::Justification::centredLeft);
        g.drawText("SIGNAL CHAIN  •  click hardware to focus",224,70,540,20,
                   juce::Justification::centredLeft);
        g.drawText("FACTORY TONES",18,177,171,24,
                   juce::Justification::centredLeft);
        // Reusable PNG frame; the hardware BODY has empty mounting wells.
        // Every knob/stomp is its own JUCE interactive child on top, never
        // baked into a pedal JPG/PNG and never a decorative fake parameter.
        const auto stage=juce::Rectangle<int>(226,177,getWidth()-250,365);
        if(panel_.isValid())g.drawImageWithin(panel_,stage.getX(),stage.getY(),
            stage.getWidth(),stage.getHeight(),
            juce::RectanglePlacement::stretchToFit);
        else {
            g.setColour(juce::Colour::fromRGB(30,33,37));
            g.fillRoundedRectangle(stage.toFloat(),12.f);
        }
        const auto& hero=focus_==2?amp_:focus_==3?cab_:focus_==0?gate_:pedal_;
        const auto art=artBounds();
        if(hero.isValid())
            g.drawImageWithin(hero,juce::roundToInt(art.getX()),
                juce::roundToInt(art.getY()),juce::roundToInt(art.getWidth()),
                juce::roundToInt(art.getHeight()),
                juce::RectanglePlacement::centred);
        else {
            g.setColour(juce::Colour::fromRGB(59,48,40));
            g.fillRoundedRectangle(art,12.f);
        }
        g.setColour(gold);
        g.setFont(juce::Font(juce::FontOptions(13.f)));
        g.drawText(names_[focus_],246,184,242,26,
                   juce::Justification::centredLeft);
        // Labels and live DSP values are always vector text drawn by JUCE;
        // no PNG text or hidden controls underneath the art.
        g.setFont(juce::Font(juce::FontOptions(11.f)));
        for(std::size_t i=0;i<activeControlCount();++i){
            const bool amp=focus_==2;
            const int x=amp?juce::roundToInt(knobBounds(i).getCentreX())-65:840;
            const int y=amp?519:244+static_cast<int>(i)*64;
            const int ox=amp?x:840;
            g.setColour(muted);
            g.drawText(controlNames_[focus_][i],ox,y,130,18,
                       amp?juce::Justification::centred:
                           juce::Justification::centredLeft);
            g.setColour(gold);
            const float normalized=draft_.blocks[focus_].values[i];
            juce::String reading;
            if(focus_==0 && i==0)
                reading=juce::String(-80.f+50.f*normalized,0)+" dB";
            else if(focus_==0 && i==1)
                reading=juce::String(120.f*normalized,0)+" ms";
            else if(focus_==0 && i==2)
                reading=juce::String(12.f+228.f*normalized,0)+" ms";
            else reading=juce::String(normalized*100.f,0)+"%";
            g.drawText(reading,ox,y+18,130,18,
                       amp?juce::Justification::centred:
                           juce::Justification::centredLeft);
        }
        if(focus_==3){
            g.setColour(muted);
            g.drawText("65-TAP CABINET FIR · FIXED 48-SAMPLE FX PDC",
                       316,532,600,24,juce::Justification::centred);
        }
        g.setColour(juce::Colour::fromRGB(51,57,65));
        g.fillRect(205,getHeight()-37,getWidth()-205,37);
        g.setColour(muted);
        const bool live=observedLive();
        g.drawText(live?"PCM CALLBACK OBSERVED":"PCM OFFLINE  ·  NO FAKE METER",
                   225,getHeight()-34,240,30,juce::Justification::centredLeft);
        const int peakX=getWidth()-363,peakW=125;
        const auto paintPeak=[&](int x,float peak,const juce::String& title){
            g.setColour(muted);
            g.drawText(title,x-32,getHeight()-32,28,26,
                       juce::Justification::centredRight);
            g.setColour(juce::Colour::fromRGB(24,29,34));
            g.fillRoundedRectangle(static_cast<float>(x),
                static_cast<float>(getHeight()-25),static_cast<float>(peakW),10.f,3.f);
            if(live){
                const auto magnitude=std::clamp(std::isfinite(peak)?peak:0.f,0.f,1.f);
                g.setColour(juce::Colour::fromRGB(107,193,143));
                g.fillRoundedRectangle(static_cast<float>(x),
                    static_cast<float>(getHeight()-25),
                    std::max(1.f,magnitude*peakW),10.f,3.f);
            }
        };
        paintPeak(peakX,processor_.observedInputPeak(),"IN");
        paintPeak(peakX+178,processor_.observedOutputPeak(),"OUT");
        g.setColour(live?juce::Colour::fromRGB(98,197,141):
                         juce::Colour::fromRGB(108,113,119));
        g.fillEllipse(static_cast<float>(getWidth()-17),
                      static_cast<float>(getHeight()-23),9.f,9.f);
    }
    enum class HostOverlay { none, slot, rack, global, unavailable };
    void bindHostBypassReadback(std::function<HostOverlay()> readback) {
        hostBypassReadback_=std::move(readback);
        synchronizeHostPower();repaint();
    }
    void bindHostPower(std::function<bool(bool)> request,std::function<HostOverlay()> readback){
        hostBypassRequest_=std::move(request);bindHostBypassReadback(std::move(readback));
    }
    bool usesHardwareChrome() const noexcept {return forge_.ready()&&shell_.ready();}
    void bindHostWindow(std::function<void()> close,juce::Rectangle<int> anchor){
        hostClose_=std::move(close);close_.setEnabled(bool(hostClose_));
        if(usesHardwareChrome())setWindowScale(displayFit(anchor));
    }
    void dismissPresetMenu(){if(presetMenu_.isVisible())presetMenu_.setVisible(false);}
    bool headerDragArea(juce::Point<float> p) const noexcept {
        return p.x>=0.f&&p.x<canvasWidth()&&p.y>=0.f&&p.y<(usesPrecisionChrome()?92.f:77.f);
    }
    bool beginHeaderDrag(const juce::MouseEvent& event){
        if(!usesHardwareChrome()||!hostClose_||!event.mods.isLeftButtonDown())return false;
        const auto p=event.position.transformedBy(juce::AffineTransform::scale(canvasWidth()/getWidth(),canvasHeight()/getHeight()));
        if(!headerDragArea(p))return false;
        if(auto* top=getTopLevelComponent();top&&top!=this){
            windowDragging_=true;windowDragger_.startDraggingComponent(top,event);return true;
        }
        return false;
    }
    void mouseDown(const juce::MouseEvent& event) override {
        if(!usesHardwareChrome())return;
        if(beginHeaderDrag(event))return;
        const auto p=event.position.transformedBy(juce::AffineTransform::scale(canvasWidth()/getWidth(),canvasHeight()/getHeight()));
        if(usesPrecisionChrome()){
            if(tab_==1&&!dynamicBoardStage())for(unsigned i=0;i<2;++i)if(forge82::pedal(i,false).contains(p)){selectFocus(i);break;}
            return;
        }
        if(tab_>1)return;
        for(unsigned i=0;i<2;++i)if(forge65::hero(i).contains(p)){selectFocus(i);break;}
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        if(windowDragging_)if(auto* top=getTopLevelComponent();top&&top!=this)windowDragger_.dragComponent(top,event,nullptr);
    }
    void mouseUp(const juce::MouseEvent&) override {windowDragging_=false;}
    void visibilityChanged() override {if(!isShowing()){windowDragging_=false;needleTimer_.stopTimer();dismissPresetMenu();libraryMenu_.setVisible(false);}}
    void paintOverChildren(juce::Graphics& g) override {
        if(rigPower_.isVisible()&&!rigPower_.getBounds().isEmpty()){
            const auto power=armix::ui::captionPowerFromReadback(hostOverlay_!=HostOverlay::unavailable,visualBypass());
            armix::ui::paintFxCaptionPower(g,rigPower_.getBounds().toFloat(),power,
                rigPower_.isEnabled()&&rigPower_.isOver(),rigPower_.isEnabled()&&rigPower_.isDown(),
                rigPower_.isEnabled()&&rigPower_.hasKeyboardFocus(false));
        }
        if(!hostBypassReadback_)return;
        juce::Graphics::ScopedSaveState clip(g);
        if(usesPrecisionChrome()){
            if(presetMenu_.isVisible())g.excludeClipRegion(scaled82({588,75,344,190}));
            if(libraryMenu_.isVisible())g.excludeClipRegion(scaled82({1218,166,416,363}));
        }
        const auto title=usesPrecisionChrome()?scaled82({0,0,1672,93}).getBottom():
            usesHardwareChrome()?scaled({0,0,1320,78}).getBottom():64;
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),title,visualBypass());
    }
    void resized() override {
        if(usesPrecisionChrome()){layout82();return;}
        if(usesHardwareChrome()){layoutForge();return;}
        preset_.setBounds(getWidth()-280,16,258,33);
        bankButtons_[0].setBounds(getWidth()-445,22,77,22);
        bankButtons_[1].setBounds(getWidth()-360,22,77,22);
        status_.setBounds(16,getHeight()-105,175,46);
        for(std::size_t i=0;i<4;++i){
            library_[i].setBounds(18,216+static_cast<int>(i)*54,168,43);
        }
        for(std::size_t i=0;i<4;++i){
            const int x=228+static_cast<int>(i)*199;
            focusButtons_[i].setBounds(x,104,137,39);
            power_[i].setBounds(x+141,113,52,20);
        }
        stomp_.setBounds(stompBounds());
        for(std::size_t i=0;i<3;++i)
            sliders_[i].setBounds(knobBounds(i));
    }
private:
    friend struct Forge65RuntimeProbe;
    float displayFit(juce::Rectangle<int> bounds) const {
        const auto* d=juce::Desktop::getInstance().getDisplays().getDisplayForRect(bounds);
        if(!d)return 1.f;
        return juce::jlimit(.25f,1.f,juce::jmin((d->userArea.getWidth()-24)/canvasWidth(),(d->userArea.getHeight()-24)/canvasHeight()));
    }
    void setWindowScale(float factor){
        setSize(juce::roundToInt(canvasWidth()*factor),juce::roundToInt(canvasHeight()*factor));
    }
    void resizeWindow(){
        dismissPresetMenu();libraryMenu_.setVisible(false);
        auto* top=getTopLevelComponent();
        const auto* d=top&&top!=this?juce::Desktop::getInstance().getDisplays().getDisplayForRect(top->getScreenBounds()):nullptr;
        const float fit=d?displayFit(top->getScreenBounds()):1.f;
        const float current=float(getWidth())/canvasWidth();
        float next=fit;
        for(const float factor:{1.f,.85f,.70f})if(fit*factor<current-.02f){next=fit*factor;break;}
        setWindowScale(next);
        if(d&&top){
            const auto area=d->userArea,b=top->getBounds();
            top->setTopLeftPosition(juce::jlimit(area.getX(),juce::jmax(area.getX(),area.getRight()-b.getWidth()),b.getX()),
                juce::jlimit(area.getY(),juce::jmax(area.getY(),area.getBottom()-b.getHeight()),b.getY()));
        }
    }
    armix::ui::BuiltInFxBypass visualBypass() const noexcept {
        using B=armix::ui::BuiltInFxBypass;
        switch(hostOverlay_){
            case HostOverlay::slot:return B::insert;
            case HostOverlay::rack:return B::rack;
            case HostOverlay::global:return B::global;
            default:return B::none;
        }
    }
    void synchronizeHostPower(){
        const auto state=hostBypassReadback_?hostBypassReadback_():HostOverlay::none;
        const bool changed=state!=hostOverlay_;
        hostOverlay_=state;
        rigPower_.setEnabled(bool(hostBypassRequest_)&&(state==HostOverlay::none||state==HostOverlay::slot));
        rigPower_.setToggleState(state==HostOverlay::none,juce::dontSendNotification);
        if(changed)repaint();
    }
    void selectTab(unsigned next){
        if(next>=navNames_.size()||next==tab_||(usesPrecisionChrome()&&next>3))return;
        tab_=next;
        if(next<2&&focus_>=2)focus_=0;
        else if(next==2)focus_=2;
        else if(next==3)focus_=3;
        refreshWidgets();updateOpticalTargets();repaint();
    }
    void selectFocus(std::size_t next){
        if(next>=4)return;
        if(usesHardwareChrome()){
            const auto nextTab=next<2?(usesPrecisionChrome()?1u:(tab_<2?tab_:0u)):unsigned(next);
            if(next==focus_&&nextTab==tab_)return;
            tab_=nextTab;
        }else if(next==focus_)return;
        focus_=next;refreshWidgets();updateOpticalTargets();repaint();
    }
    void updateOpticalTargets(){
        if(!opticsReady_)return;
        const auto now=juce::Time::getMillisecondCounter();
        bool changed=false;
        for(unsigned i=0;i<4;++i){
            const bool selected=forge66::selectedDevice(i,unsigned(focus_));
            if(!selected){
                // No residual selection rail when a different device is clicked.
                optics_[i].reset(0.f);opticalPaint_[i]=0.f;
            }else changed|=optics_[i].retarget(forge66::targetStrength(true,
                focusButtons_[i].isOver(),focusButtons_[i].isDown()),now);
        }
        if(!usesPrecisionChrome())changed|=navMotion_.retarget(float(tab_),now);
        if(changed&&!opticalTimer_.isTimerRunning())opticalTimer_.startTimerHz(60);
    }
    void advanceOptics(juce::uint32 now){
        bool active=false;
        for(unsigned i=0;i<4;++i){
            const float next=optics_[i].value(now);
            if(next!=opticalPaint_[i]){
                opticalPaint_[i]=next;if(usesPrecisionChrome())repaint(scaled82(forge82::chain(i)));else repaint(scaled({78.f+210.f*float(i),666,184,148}));
            }
            active|=optics_[i].active(now);
        }
        const float nav=navMotion_.value(now);
        if(nav!=navPaint_){navPaint_=nav;if(!usesPrecisionChrome())repaint(scaled({16,81,1288,38}));}
        active|=navMotion_.active(now);
        if(!active)opticalTimer_.stopTimer();
    }
    void tickNeedle(double now){
        const bool changed=needle_.advance(now);
        if(tab_==2&&usesPrecisionChrome()&&changed)repaint(scaled82({1300,399,278,104}));
        if(tab_!=2||!needle_.moving()||!isShowing())needleTimer_.stopTimer();
    }
    static int meterSegments(float peak,bool live) noexcept {
        return live&&std::isfinite(peak)?juce::roundToInt(16.f*juce::jlimit(0.f,1.f,peak)):0;
    }
    void repaintParameter(std::size_t module){
        if(!usesHardwareChrome()){repaint();return;}
        if(usesPrecisionChrome()){repaint(scaled82(tab_==2?forge65::Rect{393,386,745,116}:forge65::Rect{1090,218,480,213}));repaint(scaled82(dynamicChain()?forge65::Rect{34,547,1604,171}:forge82::chain(unsigned(module))));return;}
        // The slider itself invalidates its cap. Only the live readout and
        // two thumbnails need parent invalidation; do not repaint the stage.
        repaint(scaled({23,558,908,47}));
        repaint(scaled({966,188.f+70.f*float(module),326,64}));
        repaint(scaled({78.f+210.f*float(module),666,184,148}));
        repaint(scaled({966,516,322,238}));
    }
    void timerCallback() override {
        processor_.serviceCompletions();
        const auto receipt=processor_.lastCompletion();
        if(lastAuditionResetSerial_!=processor_.auditionResetSerial()){
            lastAuditionResetSerial_=processor_.auditionResetSerial();waitingId_=0;dirty_=false;requestedBank_=-1;syncAudibleTone();
        }
        if(waitingId_ && receipt.requestId==waitingId_){
            if(receipt.applied){
                const auto previous=accepted_;
                accepted_=receipt.program;
                if(!dirty_){bankDrafts_[0]=processor_.acceptedBankProgram(0);bankDrafts_[1]=processor_.acceptedBankProgram(1);}
                if(usesHardwareChrome()){
                    refreshForgeStates();
                    if(usesPrecisionChrome()){if(dynamicChain()||!armix::guitarfx::legacyRigLayout(previous)||!armix::guitarfx::legacyRigLayout(accepted_)){refreshDynamicBoard();repaint(scaled82({34,181,1604,537}));}else for(unsigned i=0;i<4;++i)if(previous.blocks[i].enabled!=accepted_.blocks[i].enabled){repaint(scaled82({38,181,1596,350}));repaint(scaled82(forge82::chain(i)));}}else for(unsigned i=0;i<4;++i)if(previous.blocks[i].enabled!=accepted_.blocks[i].enabled){
                        repaint(scaled({966,188.f+70.f*i,326,64}));
                        repaint(scaled({78.f+210.f*i,666,184,148}));
                        if(i<2&&focus_<2)repaint(scaled(forge65::stomp(i,forge65::hero(i)).expanded(2.f)));
                    }
                }
            }else if(receipt.kind==GuitarRigProcessor::AuditionEdit::normal||receipt.kind==GuitarRigProcessor::AuditionEdit::preview){
                dirty_=true; // retain unsent ordinary draft after failed/cancelled command
            }else if(!dirty_){syncAudibleTone();}
            waitingId_=0;
        }
        if(wasAudition_!=processor_.auditionActive()){
            wasAudition_=processor_.auditionActive();
            if(!dirty_&&!waitingId_)syncAudibleTone();
        }
        const auto midiRevision=processor_.midiProgramRevision();
        if(midiRevision!=lastMidiRevision_&&!dirty_&&!waitingId_&&requestedBank_<0&&!processor_.midiPending()){
            lastMidiRevision_=midiRevision;
            selectedBank_=processor_.activeBank();
            bankDrafts_[0]=processor_.acceptedBankProgram(0);bankDrafts_[1]=processor_.acceptedBankProgram(1);
            accepted_=draft_=processor_.acceptedProgram();
            selectedPreset_=armix::guitarfx::identifyFactoryTone(draft_);
            preset_.setSelectedId(selectedPreset_?selectedPreset_:5,juce::dontSendNotification);
            refreshWidgets();repaint();
        }
        const auto serial=processor_.observedBlockSerial();
        nowMs_=juce::Time::getMillisecondCounter();
        const bool fresh=serial!=lastSerial_;
        if(serial!=lastSerial_){lastSerial_=serial;lastBlockMs_=nowMs_;hasObservedBlock_=true;}
        if(requestedBank_>=0&&!dirty_&&!waitingId_) {
            const auto next=static_cast<std::uint8_t>(requestedBank_);
            requestedBank_=-1;
            activateBank(next);
        }
        // The existing host consumes native edits even while this FX
        // instance or the entire rack is fully bypassed. Do not wait for
        // observed wet PCM here: otherwise changing a pedal while bypassed
        // silently fails, and its state is not ready when bypass turns ON.
        // No callback -> the queued intent remains PENDING, never fake-ACKed.
        if(dirty_&&!waitingId_&&processor_.isReady()) {
            const auto id=processor_.nextRequestId();
            if(id && processor_.queueProgram(draft_,id,selectedBank_)){
                waitingId_=id;dirty_=false;
            }
        }
        juce::String message;
        if(waitingId_)message=usesHardwareChrome()?"APPLYING / ACK":"APPLYING  ·  awaiting PCM ACK";
        else if(dirty_)message=usesHardwareChrome()?"TONE PENDING":"PENDING  ·  tone not yet accepted";
        else message=observedLive()?"DSP ACCEPTED":"DSP OFFLINE";
        if(requestedBank_>=0)message="A/B SWITCH QUEUED";
        if(status_.getText()!=message)status_.setText(message,juce::dontSendNotification);
        refreshAuditionControls();
        synchronizeHostPower();
        if(!usesHardwareChrome()){repaint();return;}
        const bool live=observedLive();
        const float input=processor_.observedInputPeak(),output=processor_.observedOutputPeak();
        const double meterNow=juce::Time::getMillisecondCounterHiRes();
        const bool inputChanged=meterIn_.observe(input,fresh,live,meterNow);
        const bool outputChanged=meterOut_.observe(output,fresh,live,meterNow);
        if(usesPrecisionChrome()){
            const float target=live&&meterOut_.state.lastFrame>=0.&&meterNow-meterOut_.state.lastFrame<=100.
                ?meterOut_.state.lastDb:-60.f;
            const bool moved=needle_.retarget(target,meterNow);
            if(tab_==2&&moved)repaint(scaled82({1300,399,278,104}));
            if(tab_==2&&needle_.moving()&&isShowing()){if(!needleTimer_.isTimerRunning())needleTimer_.startTimerHz(60);}
            else needleTimer_.stopTimer();
        }
        if(inputChanged||outputChanged){
            if(usesPrecisionChrome()){repaint(scaled82({912,731,435,58}));}
            else{repaint(scaled({796,21,230,43}));repaint(scaled({320,838,703,28}));}
        }
        const int in=meterSegments(input,live),out=meterSegments(output,live);
        if(live!=meterLive_){meterLive_=live;if(usesPrecisionChrome())repaint(scaled82({34,731,1604,58}));else repaint(scaled({16,838,1288,28}));}
        const bool wet=hostOverlay_==HostOverlay::none;
        const int linkIn=forge66::endpointLevel(in,live,wet),linkOut=forge66::endpointLevel(out,live,wet);
        if(linkIn!=linkIn_){linkIn_=linkIn;if(usesPrecisionChrome())repaint(scaled82({100,622,70,8}));else repaint(scaled({53,729,70,8}));}
        if(linkOut!=linkOut_){linkOut_=linkOut;if(usesPrecisionChrome())repaint(scaled82({1502,622,70,8}));else repaint(scaled({840,729,64,8}));}
        // Idle, unchanged meters and status: no parent repaint.
    }
    void loadArt() {
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
        // JUCE Image uses reference-counted image storage. Decoding 12 PNGs
        // on every floating editor reopen is avoidable startup work; the
        // first UI creation populates this thread-safe function-local cache
        // and later editors only share image handles. No audio-thread IO.
        static const std::array<juce::Image,12> skins=[] {
            return std::array<juce::Image,12>{
                juce::ImageFileFormat::loadFrom(BinaryData::gfxamphead_png,
                    static_cast<std::size_t>(BinaryData::gfxamphead_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxcabinet_png,
                    static_cast<std::size_t>(BinaryData::gfxcabinet_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxpedalgatebody_png,
                    static_cast<std::size_t>(BinaryData::gfxpedalgatebody_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxpedaldrivebody_png,
                    static_cast<std::size_t>(BinaryData::gfxpedaldrivebody_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxknob_png,
                    static_cast<std::size_t>(BinaryData::gfxknob_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxswitchoff_png,
                    static_cast<std::size_t>(BinaryData::gfxswitchoff_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxswitchon_png,
                    static_cast<std::size_t>(BinaryData::gfxswitchon_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxbuttonoff_png,
                    static_cast<std::size_t>(BinaryData::gfxbuttonoff_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxbuttonon_png,
                    static_cast<std::size_t>(BinaryData::gfxbuttonon_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxpanel_png,
                    static_cast<std::size_t>(BinaryData::gfxpanel_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxstompoff_png,
                    static_cast<std::size_t>(BinaryData::gfxstompoff_pngSize)),
                juce::ImageFileFormat::loadFrom(BinaryData::gfxstompon_png,
                    static_cast<std::size_t>(BinaryData::gfxstompon_pngSize))
            };
        }();
        amp_=skins[0];cab_=skins[1];gate_=skins[2];pedal_=skins[3];
        knob_=skins[4];switchOff_=skins[5];switchOn_=skins[6];
        buttonOff_=skins[7];buttonOn_=skins[8];panel_=skins[9];
        stompOff_=skins[10];stompOn_=skins[11];
#endif
    }
    juce::Rectangle<float> artBounds() const {
        // Stable exact positioning shared by bitmap and hit-testing.
        const bool pedal=focus_<2;
        const float width=pedal?237.f:720.f;
        const float height=pedal?332.f:300.f;
        return {631.f-width*.5f,190.f+(332.f-height)*.5f,width,height};
    }
    juce::Rectangle<int> knobBounds(std::size_t i) const {
        const auto a=artBounds();
        float nx=.5f,ny=.74f;
        if(focus_==0){
            nx=i==0?.31f:i==1?.69f:.50f;
            ny=i==2?.38f:.28f;
        }else if(focus_==1){nx=.50f;ny=.38f;}
        else {nx=i==0?.30f:i==1?.50f:.70f;ny=.73f;}
        const int cx=juce::roundToInt(a.getX()+a.getWidth()*nx);
        const int cy=juce::roundToInt(a.getY()+a.getHeight()*ny);
        return {cx-34,cy-34,68,68};
    }
    juce::Rectangle<int> stompBounds() const {
        const auto a=artBounds();
        const int x=juce::roundToInt(a.getX()+a.getWidth()*.5f);
        const float wellY=focus_==0?322.f/420.f:316.f/420.f;
        const int y=juce::roundToInt(a.getY()+a.getHeight()*wellY);
        return {x-29,y-29,58,58};
    }
    std::size_t activeControlCount() const noexcept {
        return focus_==3?0u:(focus_==0||focus_==2)?3u:1u;
    }
    void refreshWidgets(){
        refreshing_=true;
        if(shell_.ready())presetHit_.setButtonText(preset_.getText());
        for(std::size_t i=0;i<2;++i)
            bankButtons_[i].setToggleState(i==displayBank(),
                                         juce::dontSendNotification);
        for(std::size_t i=0;i<4;++i){
            library_[i].setToggleState(selectedPreset_==static_cast<int>(i)+1,
                                      juce::dontSendNotification);
            power_[i].setToggleState(draft_.blocks[i].enabled,
                                     juce::dontSendNotification);
            focusButtons_[i].setToggleState(i==focus_,
                                            juce::dontSendNotification);
        }
        if(usesHardwareChrome()){refreshForgeWidgets();refreshing_=false;return;}
        stomp_.setVisible(focus_<2);
        stomp_.setToggleState(draft_.blocks[focus_].enabled,
                              juce::dontSendNotification);
        stomp_.setBounds(stompBounds());
        for(std::size_t i=0;i<3;++i){
            sliders_[i].setVisible(i<activeControlCount());
            sliders_[i].setBounds(knobBounds(i));
            sliders_[i].setValue(draft_.blocks[focus_].values[i],
                                  juce::dontSendNotification);
        }
        refreshing_=false;
    }
    void markCustom() {
        if(!processor_.auditionActive())bankDrafts_[selectedBank_]=draft_;
        selectedPreset_=0;
        preset_.setSelectedId(5,juce::dontSendNotification);
        if(shell_.ready()){presetHit_.setButtonText(preset_.getText());if(usesPrecisionChrome()){repaint(scaled82({588,6,455,70}));repaint(scaled82({34,731,1604,58}));}else{repaint(scaled({366,21,330,43}));repaint(scaled({966,516,322,238}));}}
    }
    // Tone snapshots are processor-owned and serialized in GRX1 v2;
    // switching does NOT silently change to a different rack insert.
    // If the current bank is still pending, defer instead of discarding it.
    void requestBank(std::uint8_t target) {
        if(target>1||processor_.auditionEnding())return;
        if(target==displayBank()&&(!processor_.auditionActive()||(!dirty_&&!waitingId_))){requestedBank_=-1;return;}
        if(dirty_||waitingId_) {
            requestedBank_=static_cast<int>(target);
            return;
        }
        activateBank(target);
    }
    void activateBank(std::uint8_t target) {
        if(processor_.auditionActive()){
            if(!submitAudition(target==0?GuitarRigProcessor::AuditionEdit::compareOriginal:GuitarRigProcessor::AuditionEdit::compareCandidate))requestedBank_=target;
            return;
        }
        selectedBank_=target;
        draft_=bankDrafts_[target];
        selectedPreset_=armix::guitarfx::identifyFactoryTone(draft_);
        preset_.setSelectedId(selectedPreset_?selectedPreset_:5,
                              juce::dontSendNotification);
        dirty_=true;
        refreshWidgets();
        repaint();
    }
    void chooseGear(armix::guitarfx::GearCategory category,unsigned id){
        using namespace armix::guitarfx;
        const auto index=gearTarget(category);if(index==maxBlocks||id>=gearModels)return;
        Program next=draft_;next.blocks[index].values[gearSlot(category)]=float(id)*.25f;
        if(!supportsPedalTopology(next)||sameTone(next,draft_))return;
        draft_=next;markCustom();dirty_=true;
        if(dynamicChain())selectDynamicBlock(index);else selectFocus(gearBlock(category));
        refreshWidgets();repaint();
    }
    void choosePreset(int id){
        if(id<1||id>4)return;
        draft_=armix::guitarfx::factoryTone(
            static_cast<std::size_t>(id-1));
        if(!processor_.auditionActive())bankDrafts_[selectedBank_]=draft_;
        selectedPreset_=id;
        preset_.setSelectedId(id,juce::dontSendNotification);
        dirty_=true;
        refreshWidgets();repaint();
    }
    std::uint8_t displayBank() const noexcept {
        return processor_.auditionActive()?(processor_.auditionOriginal()?0:1):selectedBank_;
    }
    void syncAudibleTone(){
        selectedBank_=processor_.activeBank();
        bankDrafts_[0]=processor_.acceptedBankProgram(0);bankDrafts_[1]=processor_.acceptedBankProgram(1);
        accepted_=draft_=processor_.acceptedProgram();
        selectedPreset_=armix::guitarfx::identifyFactoryTone(draft_);
        preset_.setSelectedId(selectedPreset_?selectedPreset_:5,juce::dontSendNotification);
        refreshWidgets();repaint();
    }
    bool submitAudition(GuitarRigProcessor::AuditionEdit edit){
        const auto* target=processor_.auditionTarget(edit);if(!target)return false;
        const auto program=*target;const auto id=processor_.nextRequestId();
        if(!id||!processor_.queueAuditionCommand(edit,id))return false;
        draft_=program;waitingId_=id;dirty_=false;
        selectedPreset_=armix::guitarfx::identifyFactoryTone(draft_);
        preset_.setSelectedId(selectedPreset_?selectedPreset_:5,juce::dontSendNotification);
        refreshWidgets();refreshAuditionControls();repaint();return true;
    }
    void performAuditionAction(unsigned index){
        using Edit=GuitarRigProcessor::AuditionEdit;
        if(index==1&&processor_.auditionActive()){
            if(submitAudition(Edit::cancel)){requestedBank_=-1;refreshAuditionControls();}
            return;
        }
        if(dirty_||waitingId_||requestedBank_>=0)return;
        if(processor_.auditionActive())(void)submitAudition(Edit::keep);
        else if(index==0){if(processor_.beginAudition()){wasAudition_=true;syncAudibleTone();}}
        else (void)submitAudition(Edit::undo);
        refreshAuditionControls();
    }
    void refreshAuditionControls(){
        if(!usesPrecisionChrome())return;
        const bool active=processor_.auditionActive(),original=processor_.auditionOriginal();
        const bool busy=dirty_||waitingId_||requestedBank_>=0||processor_.pendingProgramChanges()||processor_.midiPending();
        const bool ready=processor_.isReady(),undo=processor_.auditionCanUndo(),ending=processor_.auditionEnding();
        const unsigned state=(active?1u:0u)|(original?2u:0u)|(busy?4u:0u)|(ready?8u:0u)|(undo?16u:0u)|(ending?32u:0u);
        if(state==auditionPaintState_)return;
        auditionPaintState_=state;
        auditionButtons_[0].setButtonText(active?(original?"KEEP B":"KEEP"):"TRY TONE");
        auditionButtons_[1].setButtonText(active?"CANCEL":"UNDO");
        auditionButtons_[0].setEnabled(ready&&!busy);
        auditionButtons_[1].setEnabled(ready&&(active?!ending:(!busy&&undo)));
        for(unsigned i=0;i<2;++i)bankButtons_[i].setToggleState(i==displayBank(),juce::dontSendNotification);
        repaint(scaled82({300,547,1010,31}));repaint(scaled82({1048,23,180,48}));
    }
    void toggleBlock(std::size_t i){
        if(i>=draft_.count)return;
        draft_.blocks[i].enabled=!draft_.blocks[i].enabled;
        markCustom();dirty_=true;refreshWidgets();repaint();
    }
    bool observedLive() const noexcept {return hasObservedBlock_&&nowMs_-lastBlockMs_<900;}
    juce::Rectangle<int> scaled(forge65::Rect b) const noexcept {
        return b.transformedBy(juce::AffineTransform::scale(float(getWidth())/1320.f,float(getHeight())/880.f)).getSmallestIntegerContainer();
    }
    void layoutForge(){
        using forge65::hero;using forge65::knob;using forge65::stomp;using forge65::stompFace;
        preset_.setBounds(scaled({366,21,330,43}));
        bankButtons_[0].setBounds(scaled({707,26,32,32}));bankButtons_[1].setBounds(scaled({744,26,32,32}));
        status_.setBounds(scaled({1028,22,76,41}));status_.setFont(juce::Font(juce::FontOptions(9.f*getWidth()/1320.f)));
        studio_.setBounds(scaled({25,84,177,32}));
        rigPower_.setBounds(scaled({1105,24,100,34}).withSizeKeepingCentre(24,24).translated(-24,0));
        presetHit_.setBounds(scaled({366,21,330,43}));close_.setBounds(scaled({1262,29,24,24}).withSizeKeepingCentre(24,24));scale_.setBounds(scaled({1214,24,32,34}));
        presetMenu_.setBounds(getLocalBounds());
        for(unsigned i=1;i<7;++i)navButtons_[i-1].setBounds(scaled({forge66::navX(float(i)),84,177,32}));
        for(unsigned i=0;i<4;++i){
            rigButtons_[i].setBounds(scaled({966,188.f+70.f*i,326,64}));
            library_[i].setBounds(scaled({966,516.f+38.f*i,322,34}));
            focusButtons_[i].setBounds(scaled({78.f+210.f*i,666,184,148}));
            power_[i].setBounds(scaled({210.f+210.f*i,785,46,26}));
        }
        const unsigned module=focus_<2?0u:2u;
        for(unsigned i=0;i<3;++i)sliders_[i].setBounds(scaled(knob(module,i,hero(module))));
        driveSlider_.setBounds(scaled(knob(1,0,hero(1))));
        stomp_.setBounds(scaled(stompFace(stomp(0,hero(0)))));
        driveStomp_.setBounds(scaled(stompFace(stomp(1,hero(1)))));
        ampRocker_.setBounds(scaled(forge65::rocker(hero(2))));
    }
    void refreshForgeStates(){
        for(unsigned i=0;i<4;++i){
            const bool enabled=usesPrecisionChrome()?acceptedEnabled(i):accepted_.blocks[i].enabled;
            power_[i].setToggleState(enabled,juce::dontSendNotification);
            power_[i].setTitle(juce::String(names_[i])+" "+(enabled?"ON":"OFF"));
        }
        if(usesPrecisionChrome()){
            // Mechanical intent is immediate; amber lamp and WAIT label distinguish
            // it from the accepted PCM state until the canonical ACK arrives.
            stomp_.setToggleState(draft_.blocks[0].enabled,juce::dontSendNotification);
            driveStomp_.setToggleState(draft_.blocks[1].enabled,juce::dontSendNotification);
        }else{
            stomp_.setToggleState(accepted_.blocks[0].enabled,juce::dontSendNotification);
            driveStomp_.setToggleState(accepted_.blocks[1].enabled,juce::dontSendNotification);
        }
        ampRocker_.setToggleState(usesPrecisionChrome()?acceptedEnabled(ampIndex(draft_)):accepted_.blocks[2].enabled,juce::dontSendNotification);
    }
    void refreshForgeWidgets(){
        if(usesPrecisionChrome()){refresh82();return;}
        const bool pedals=tab_<2,amp=tab_==2;
        studio_.setToggleState(tab_==0,juce::dontSendNotification);
        for(unsigned i=1;i<7;++i)navButtons_[i-1].setToggleState(tab_==i,juce::dontSendNotification);
        const unsigned m=pedals?0u:2u;
        knobsLook_.image=pedals?forge_.goldcap:forge_.ampcap;
        knobsLook_.pedal=pedals;
        for(unsigned i=0;i<3;++i){
            sliders_[i].setVisible(pedals||amp);
            sliders_[i].setValue(draft_.blocks[m].values[i],juce::dontSendNotification);
            sliders_[i].setTitle(controlNames_[m][i]);
            sliders_[i].setDoubleClickReturnValue(true,armix::guitarfx::factoryTone(0).blocks[m].values[i]);
            sliders_[i].repaint();
        }
        driveSlider_.setVisible(pedals);driveSlider_.setValue(draft_.blocks[1].values[0],juce::dontSendNotification);
        stomp_.setVisible(pedals);driveStomp_.setVisible(pedals);ampRocker_.setVisible(amp);
        refreshForgeStates();layoutForge();
    }
    void paintForgeGear(juce::Graphics& g,unsigned m,forge65::Rect r,bool heroView){
        using namespace forge65;
        {const juce::Graphics::ScopedSaveState opacity(g);
            g.setOpacity(forge66::selectedDevice(m,unsigned(focus_))?1.f:heroView?.92f:.89f);
            image(g,forge_.body(m),r);
        }
        if(m<2){
            const auto b=stomp(m,r);
            if(usesPrecisionChrome())pedalLamp(g,led(b),acceptedEnabled(m),pendingBlock(m));
            else centreState(g,forge_.ledoff,forge_.ledon,led(b),accepted_.blocks[m].enabled,.68f);
            // Stable shadow beneath the mechanical sprite, independent of its press state.
            auto sh=stompFace(b).translated(.8f,1.8f);
            g.setColour(juce::Colours::black.withAlpha(.35f));g.fillEllipse(sh);
            if(!heroView){if(usesPrecisionChrome())pedalSwitchFace(g,forge_.rest,forge_.pressed,stompFace(b),draft_.blocks[m].enabled);
                else centreState(g,forge_.rest,forge_.pressed,stompFace(b),accepted_.blocks[m].enabled,.68f);}
        }else if(m==2&&!heroView)image(g,accepted_.blocks[m].enabled?forge_.rockeron:forge_.rockeroff,rocker(r));
        if(!heroView&&m<3){
            for(unsigned i=0;i<(m==1?1u:3u);++i)
                rotary(g,m<2?forge_.goldcap:forge_.ampcap,knob(m,i,r),draft_.blocks[m].values[i],m<2);
        }
    }
    void paintForge(juce::Graphics& g){
        using namespace forge65;
        const juce::Graphics::ScopedSaveState saved(g);
        g.addTransform(juce::AffineTransform::scale(float(getWidth())/1320.f,float(getHeight())/880.f));
        const auto ink=juce::Colour(0xffe7e2d8),muted=juce::Colour(0xff989b98),gold=juce::Colour(0xffd8bb8e);
        auto text=[&](juce::String s,Rect b,float z,juce::Colour c,juce::Justification j=juce::Justification::centredLeft){
            if(!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
            g.setColour(c);g.setFont(juce::Font(juce::FontOptions(z)));g.drawFittedText(s,b.getSmallestIntegerContainer(),j,1);
        };
        auto panel=[&](Rect b,juce::Colour c,juce::Colour border=juce::Colour(0xff3b403e)){
            g.setColour(c);g.fillRoundedRectangle(b,4.f);g.setColour(border);g.drawRoundedRectangle(b,4.f,1.f);
        };
        image(g,forge_.chassis,{0,0,1320,880});
        image(g,shell_.header,{12,9,1296,68});
        image(g,shell_.logo,{28,20,175,40});
        text("BLACK LABEL",{207,24,140,14},10,juce::Colour(0xffb6c6ce));
        text("Guitar studio · V7",{207,41,140,15},10,muted);
        if(shell_.ready()){
            image(g,shell_.preset,{366,21,330,43});
            const auto name=selectedPreset_>0?juce::String(armix::guitarfx::factoryToneNames[std::size_t(selectedPreset_-1)]):juce::String("Custom / saved state");
            text(selectedPreset_>0?juce::String("0")+juce::String(selectedPreset_)+"  /  FACTORY TONE":juce::String("USER TONE"),{378,24,280,12},9,muted);
            text(name,{378,36,280,22},15,gold);
        }
        const bool rigOn=hostOverlay_==HostOverlay::none;
        text(rigOn?"RIG ON":hostOverlay_==HostOverlay::slot?"BYPASS":hostOverlay_==HostOverlay::global?"GLOBAL OFF":hostOverlay_==HostOverlay::rack?"RACK OFF":"UNAVAILABLE",{1146,24,58,34},10,rigOn?ink:hostOverlay_==HostOverlay::unavailable?muted:juce::Colour(0xffffa53c),juce::Justification::centred);
        image(g,shell_.scale,{1214,24,32,34});
        for(unsigned i=0;i<2;++i){const bool on=i==selectedBank_;const float x=707.f+37.f*i;
            image(g,on?shell_.keyOn:shell_.keyOff,{x,26,32,32});
            text(i==0?"A":"B",{x,26,32,32},12,on?gold:ink,juce::Justification::centred);
        }
        panel({796,21,230,43},juce::Colour(0xff0b0e0e));
        const bool live=observedLive();
        auto readback=[&](float x,const forge82::MeterLane& lane,juce::String label){
            text(label,{x,26,98,11},9,muted);
            const auto level=lane.db<=-120?juce::String("—"):juce::String(lane.db)+" dBFS";
            text(level,{x,38,98,19},12,ink);
        };
        readback(806,meterIn_,"IN PEAK");readback(919,meterOut_,"OUT PEAK");
        if(!g.clipRegionIntersects(juce::Rectangle<int>(0,76,1320,804)))return;
        panel({16,81,1288,38},juce::Colour(0xff161b1c));
        image(g,forge_.navthumb,{forge66::navX(navPaint_),84,177,32});
        for(unsigned i=0;i<7;++i)text(navNames_[i],{forge66::navX(float(i)),84,177,32},12,
            i==tab_?gold:i<4?ink:muted,juce::Justification::centred);
        panel({16,128,922,484},juce::Colour(0xff0d1010));image(g,forge_.stage,{22,134,910,423});
        text(tab_==0?"STUDIO":tab_==1?"PEDALBOARD":navNames_[tab_],{32,145,410,12},10,gold);
        text(tab_<2?"Analog essentials":tab_==2?"Forge Boutique":tab_==3?"Forge Dual Cabinet":"Equipment collection",{32,160,590,23},18,ink);
        panel({23,558,908,47},juce::Colour(0xff141819));
        if(tab_>=4){
            text("No installed devices in this category",{100,320,750,26},17,ink,juce::Justification::centred);
            text("The current four-module rig continues processing. More equipment requires DSP integration.",{100,352,750,22},12,muted,juce::Justification::centred);
        }else if(tab_<2){
            image(g,forge_.patch,{372,328,206,115});image(g,forge_.input,{106,333,92,18});image(g,forge_.output,{760,333,92,18});
            paintForgeGear(g,0,hero(0),true);paintForgeGear(g,1,hero(1),true);
            text("SILENT GATE",{93,568,380,12},10,muted,juce::Justification::centred);
            const auto& v=draft_.blocks[0].values;
            text(juce::String(-80.f+50.f*v[0],0)+" dB  ·  "+juce::String(120.f*v[1],0)+" ms  ·  "+juce::String(12.f+228.f*v[2],0)+" ms",{93,582,380,16},13,gold,juce::Justification::centred);
            text("COPPER DRIVE",{494,568,380,12},10,muted,juce::Justification::centred);
            text(juce::String(draft_.blocks[1].values[0]*100.f,0)+"%",{494,582,380,16},13,gold,juce::Justification::centred);
        }else{
            paintForgeGear(g,unsigned(focus_),hero(unsigned(focus_)),true);
            if(focus_==2){for(unsigned i=0;i<3;++i){
                const float x=knob(2,i,hero(2)).getCentreX()-65.f;
                text(controlNames_[2][i],{x,568,130,12},10,muted,juce::Justification::centred);
                text(juce::String(draft_.blocks[2].values[i]*100.f,0)+"%",{x,582,130,16},13,gold,juce::Justification::centred);
            }}else{text("CABINET FIR",{47,568,230,12},10,muted);text("65 taps",{47,582,230,16},13,gold);text("No adjustable cabinet parameters",{600,573,315,21},11,muted,juce::Justification::centredRight);}
        }
        panel({950,128,354,696},juce::Colour(0xff181d1d));
        text("RIG LIBRARY",{966,142,250,12},10,gold);text("04 / Current rig",{966,158,310,19},16,ink);
        const std::array<const char*,4> title{{"Silent Gate","Copper Drive","Forge Boutique","Forge Dual Cabinet"}};
        const std::array<const char*,4> desc{{"Noise gate","Analog drive","Boutique amplifier","Cabinet FIR"}};
        panel({16,624,922,200},juce::Colour(0xff141819));text("SIGNAL PATH",{30,638,300,12},10,gold);
        text("SERIAL / 4 MODULES",{710,638,211,12},10,muted,juce::Justification::centredRight);
        image(g,forge_.deck,{27,659,900,144});g.setColour(juce::Colour(0xffb08a58));g.fillRect(53,732,851,2);
        signalEndpoint(g,{53,731,70,3},linkIn_,true);
        signalEndpoint(g,{840,731,64,3},linkOut_,false);
        text("IN",{31,726,27,12},10,muted);text("OUT",{898,726,29,12},10,muted);
        for(unsigned i=0;i<4;++i){
            const bool selected=forge66::selectedDevice(i,unsigned(focus_));const float y=188.f+70.f*i,x=78.f+210.f*i;
            g.setColour(juce::Colour(0xff141818));g.fillRoundedRectangle({966,y,326,64},4.f);
            paintForgeGear(g,i,i<2?Rect{996,y+3,45,60}:Rect{977,y+12,95,40.66f},false);
            text(title[i],{1070,y+11,196,18},12,selected?gold:ink);text(desc[i],{1070,y+30,196,15},10,muted);
            g.setColour(accepted_.blocks[i].enabled?juce::Colour(0xff87c7a2):juce::Colour(0xff5c6562));g.fillEllipse(1264,y+29,6,6);
            chainSelection(g,{x,666,184,148},opticalPaint_[i]);
            paintForgeGear(g,i,i<2?Rect{x+51,666,82.5f,110}:Rect{x+10,684,164,70.2f},false);
            text(names_[i],{x+24,783,136,13},11,selected?juce::Colour(0xffe6cfaa):juce::Colour(0xffd5dbdc),juce::Justification::centred);
            image(g,accepted_.blocks[i].enabled?shell_.moduleOn:shell_.moduleOff,{214.f+210.f*i,789,38,18});
        }
        text("FACTORY TONES",{966,492,298,12},10,gold);
        for(unsigned i=0;i<4;++i){const float y=516.f+38.f*i;
            if(selectedPreset_==int(i)+1)panel({966,y,322,34},juce::Colour(0xff383124),juce::Colour(0xff776545));
            text(juce::String(i+1).paddedLeft('0',2),{975,y,29,34},10,muted);
            text(armix::guitarfx::factoryToneNames[i],{1004,y,268,34},12,selectedPreset_==int(i)+1?gold:ink);
        }
        text("COMPARISON BANK",{966,692,298,12},10,gold);
        for(unsigned i=0;i<2;++i){const auto p=armix::guitarfx::identifyFactoryTone(bankDrafts_[i]);
            text(i==0?"A":"B",{966,714.f+24.f*i,18,13},11,i==selectedBank_?gold:muted);
            text(p>0?juce::String(armix::guitarfx::factoryToneNames[std::size_t(p-1)]):juce::String("Custom / saved state"),{989,713.f+24.f*i,289,15},11,ink);}
        text("4 live modules / 28 expansion concepts",{966,796,322,12},10,muted);
        panel({16,838,1288,28},juce::Colour(0xff111414));
        text(live?"PCM callback observed":"PCM not observed  ·  Meters inactive",{41,846,275,12},10,muted);
        text("IN",{325,846,32,12},10,muted);
        text("OUT",{674,846,35,12},10,muted);
        forge82::OpticalMeter::shared().paint(g,{359,838.5f,294,27},meterIn_);
        forge82::OpticalMeter::shared().paint(g,{710,838.5f,294,27},meterOut_);
        text("NATIVE GUITAR FX / FORGE V7",{1030,846,260,12},10,muted,juce::Justification::centredRight);
    }
#include "GuitarRigDynamicBoard.inl"
#include "GuitarRigEditorV82.inl"
    const forge82::PrecisionArt& precision_=forge82::PrecisionArt::shared();
    const forge65::Art& forge_=forge65::Art::shared();
    const forge65::ShellArt& shell_=forge65::ShellArt::shared();
    std::function<void()> hostClose_;
    juce::ComponentDragger windowDragger_;
    bool windowDragging_=false;
    HeaderButton presetHit_{},scale_{};
    armix::ui::FloatingCloseButton close_{"Close Guitar FX"};
    HardwareKnobs driveLook_{};
    forge65::StompLook forgeStompLook_{};
    forge65::RockerLook forgeRockerLook_{};
    forge65::HitLook hitLook_{};
    forge65::ChainHitLook chainHitLook_{};
    PresetMenu presetMenu_{*this};
    LibraryMenu libraryMenu_{*this};
    PrecisionKnob driveSlider_{};
    juce::TextButton driveStomp_{},ampRocker_{},studio_{};
    std::array<juce::TextButton,4> rigButtons_{};
    std::function<HostOverlay()> hostBypassReadback_;
    std::function<bool(bool)> hostBypassRequest_;
    HeaderButton rigPower_{};
    std::array<juce::TextButton,6> navButtons_{};
    unsigned tab_=0;
    bool boardEditing_=false;
    std::uint32_t boardSelectedId_=0;
    HardwareKnobs boardLook_{};
    juce::TextButton boardEdit_{},boardSwitch_{};
    std::array<juce::TextButton,7> boardActions_{};
    std::array<juce::TextButton,armix::guitarfx::maxBlocks-2> boardRows_{};
    std::array<juce::TextButton,armix::guitarfx::maxBlocks> boardChainHits_{},boardChainPowers_{};
    std::array<PrecisionKnob,3> boardKnobs_{};
    forge66::OpticalTransition navMotion_{};
    float navPaint_=0.f;
    static constexpr std::array<const char*,7> navNames_{"Studio","Pedals","Amplifiers","Cabinets","Speakers","Microphones","Rack FX"};
    HostOverlay hostOverlay_=HostOverlay::none;
    bool hasObservedBlock_=false,meterLive_=false;
    forge82::MeterLane meterIn_,meterOut_;
    forge82::AnalogNeedle needle_{};
    NeedleTimer needleTimer_{*this};
    int linkIn_=0,linkOut_=0;
    std::array<forge66::OpticalTransition,4> optics_{};
    std::array<float,4> opticalPaint_{};
    bool opticsReady_=false;
    OpticalTimer opticalTimer_{*this};
    GuitarRigProcessor& processor_;
    HardwareKnobs knobsLook_{};
    SkinButtons buttonLook_{},switchLook_{},stompLook_{};
    juce::Image amp_,cab_,gate_,pedal_,knob_,panel_;
    juce::Image switchOff_,switchOn_,buttonOff_,buttonOn_,stompOff_,stompOn_;
    juce::TextButton stomp_;
    juce::ComboBox preset_;
    juce::Label status_;
    std::array<juce::TextButton,4> focusButtons_{};
    std::array<juce::TextButton,4> library_{};
    std::array<HeaderButton,2> bankButtons_{};
    std::array<juce::TextButton,2> auditionButtons_{};
    std::array<juce::TextButton,4> power_{};
    std::array<PrecisionKnob,3> sliders_{};
    Program draft_{},accepted_{};
    std::array<Program,2> bankDrafts_{};
    std::uint8_t selectedBank_=0;
    int requestedBank_=-1;
    std::size_t focus_=2;
    std::uint64_t waitingId_=0,lastSerial_=0,lastMidiRevision_=0;
    juce::uint32 nowMs_=0,lastBlockMs_=0;
    int selectedPreset_=1;
    bool refreshing_=false,dirty_=false,wasAudition_=false;
    std::uint64_t lastAuditionResetSerial_=0;
    unsigned auditionPaintState_=~0u;
    static constexpr std::array<const char*,4> names_{
        "GATE","OVERDRIVE","AMPLIFIER","CABINET"};
    static constexpr std::array<std::array<const char*,3>,4> controlNames_{{
        {"THRESHOLD","HOLD","RELEASE"},
        {"DRIVE","",""},
        {"GAIN","TONE","MASTER"},
        {"","",""}
    }};
};
inline juce::AudioProcessorEditor* GuitarRigProcessor::createEditor(){
    return new GuitarRigEditor(*this);
}
} // namespace armix::builtin_fx
