// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../src/FxCaptionPowerControl.h"
#include "DynamicEqEditorModel.h"
#include "DynamicEqVisualMotion.h"
#include "../../../src/MixerLedMeter.h"
#include "../../../src/ArSonFloatingCloseButton.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <DynamicEqArtworkData.h>
#include <functional>
#include <iterator>
#include <string>
#include <exception>

namespace armix::builtin_fx::dynamic_eq {
// Native content only: the host owns window chrome, lifetime and audio.
// Coordinates follow Figma V4.4 78:247 / 78:584 (960x560 logical px).
// No WebView, no standard JUCE knob widgets and no new audio device.
class Editor final : public juce::Component, private juce::Timer {
public:
    explicit Editor(Session& s):model_(s){
        setOpaque(true);setWantsKeyboardFocus(true);
        loadArtwork();prepareDepth();buildBase();releaseBakedArtwork();meterPainter_.prepare(30);
        addAndMakeVisible(power_);power_.setComponentID("dynamic-eq.power");
        power_.onClick=[this]{
            if(presetMenuOpen_||detectorMenuOpen_){presetMenuOpen_=false;detectorMenuOpen_=false;repaint();return;}
            togglePower();
        };
        refreshHostPower();
        addAndMakeVisible(close_);close_.setTitle("Close Dynamic EQ");close_.setComponentID("dynamic-eq.close");
        close_.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        setSize(960,560);
    }
    ~Editor() override {motionTimer_.stopTimer();stopTimer();model_.close();if(onClosed)onClosed();}
    std::function<void()> onClosed;
    std::function<void(int,int)> requestSize;
    std::function<void()> toggleFullscreen; // supplied by owned host window
    std::function<void(int)> requestMidiLearn; // supplied by host mapping service
    bool artworkReady() const noexcept {return artworkReady_;}
    void resized() override {
        const auto toPixels=juce::AffineTransform::scale(float(getWidth())/960.f,float(getHeight())/560.f);
        power_.setBounds(rect(892,15,24,24).transformedBy(toPixels).toNearestInt());
        close_.setBounds(rect(922,15,24,24).transformedBy(toPixels).toNearestInt());
    }
    void bindHostPower(std::function<bool(bool)> set,std::function<int()> read){
        setHostPower_=std::move(set);readHostPower_=std::move(read);refreshHostPower();repaint();
    }
    bool bypassed() const noexcept {return !model_.fxEnabled()||hostPower_==1||hostPower_==2;}
    bool powerAvailable() const noexcept {return !readHostPower_||hostPower_==0||hostPower_==1;}
    void visibilityChanged() override {updateLifecycle();}
    void parentHierarchyChanged() override {updateLifecycle();}
    void focusLost(juce::Component::FocusChangeType) override {releaseAudition();detectorMenuOpen_=false;repaint();}
    void paint(juce::Graphics& g) override {
        g.fillAll(col(0xff192536));
        g.addTransform(juce::AffineTransform::scale(float(getWidth())/960.f,float(getHeight())/560.f));
        g.drawImage(base_,rect(0,0,960,560),juce::RectanglePlacement::stretchToFit);
        drawGraph(g);drawMeters(g);drawHeader(g);
        if(model_.selected()>=0&&selectedBand().present){
            drawInspector(g);
            if(model_.details())drawAdvanced(g);
            drawQuick(g);
        }
        drawFooter(g);
        if(readHostPower_&&hostPower_<0){
            g.setColour(col(0xff080e15).withAlpha(.68f));g.fillRect(rect(9,45,942,506));
            g.setColour(ink().withAlpha(.88f));g.setFont(juce::FontOptions(36.f,juce::Font::bold));
            g.drawFittedText("UNAVAILABLE",rect(260,176,440,60).toNearestInt(),juce::Justification::centred,1);
        }else if(bypassed()){
            const auto gate=hostPower_==2?armix::ui::BuiltInFxBypass::rack:armix::ui::BuiltInFxBypass::insert;
            armix::ui::paintBuiltInFxBypass(g,{9,9,942,542},36,gate);
        }
        if(presetMenuOpen_)drawPresetMenu(g);
        if(detectorMenuOpen_)drawDetectorMenu(g);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();draggingWindow_=false;
        const auto p=logical(e.position);
        if(e.mods.isLeftButtonDown()&&!presetMenuOpen_&&!detectorMenuOpen_&&
           rect(9,9,942,36).contains(p)&&!headerCommandAt(p)){
            if(auto* w=findParentComponentOfClass<juce::DocumentWindow>()){windowDrag_.startDraggingComponent(w,e);draggingWindow_=true;return;}
        }
        pointerDown(logical(e.position),e.mods,e.getNumberOfClicks());
    }
    void mouseMove(const juce::MouseEvent& e) override {setHover(logical(e.position));}
    void mouseExit(const juce::MouseEvent&) override {setHover({-1000.f,-1000.f});}
    void mouseDrag(const juce::MouseEvent& e) override {
        if(draggingWindow_){if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())windowDrag_.dragComponent(w,e,nullptr);return;}
        pointerDrag(logical(e.position),e.mods.isShiftDown());
    }
    void mouseUp(const juce::MouseEvent&) override {if(draggingWindow_){draggingWindow_=false;return;}pointerUp();}
private:
    // The smoke fixture exercises the exact production pointer routing,
    // not a second implementation or direct writes to DSP parameters.
    friend struct EditorQualification;
    void pointerDown(juce::Point<float> p,juce::ModifierKeys mods,int clicks) {
        setHover(p);pressPoint_=p;pressMotion_.snap(.55f);pressMotion_.retarget(1.f,motionNow(),45.);
        routePointerDown(p,mods,clicks);syncSelectionMotion();wakeMotion();
    }
    void routePointerDown(juce::Point<float> p,juce::ModifierKeys mods,int clicks) {
        releaseAudition();
        if(drag_!=Drag::none)model_.endGesture();
        drag_=Drag::none;hover_=p;held_=true;repaint();
        if(detectorMenuOpen_){const int row=detectorRowAt(p);detectorMenuOpen_=false;applyDetector(row);return;}
        if(presetMenuOpen_){
            const int row=presetRowAt(p);presetMenuOpen_=false;
            if(row>=0)selectPreset(row);
            return; // outside click dismisses without editing the graph
        }
        if(mods.isPopupMenu()){
            const int h=hitBand(p);
            if(h>=0){model_.select(h);bandMenu();}
            return;
        }
        if(topClick(p))return;
        if(footerClick(p))return;
        if(model_.selected()>=0&&selectedBand().present){
            // Passive readout never intercepts graph input.
            if(hitBand(p)<0&&quickPowerBounds().contains(p)){model_.toggleBand();return;}
            if(hitBand(p)<0&&quickAuditionBounds().contains(p)){beginAudition(p);return;}
            for(int i=0;i<7;++i){
                if(i>=5&&!model_.details())continue;
                if(knobRect(i).expanded(4,2).contains(p)){
                    if(clicks>1)resetKnob(i);else startKnob(i,p);
                    return;
                }
                if(knobValueRect(i).contains(p)) {if(clicks==1)numericEdit(i);return;}
            }
            if(model_.details()&&rect(493,243,250,104).contains(p)){
                if(rect(643,289,88,27).contains(p)){detectorMenu();return;}
                return;
            }
            if(rect(183,357,560,120).contains(p)){
                if(bandPowerBounds().contains(p))model_.toggleBand();
                else if(rect(531,381,77,23).contains(p))model_.toggleDynamics();
                else if(rect(207,412,90,27).contains(p))shapeMenu();
                else if(detailsButtonBounds().contains(p))model_.toggleDetails();
                else if(rect(610,380,50,24).contains(p))model_.calibrate();
                else if(soloButtonBounds().contains(p))model_.toggleSolo();
                return;
            }
        }
        if(plot().contains(p)){
            if(model_.selected()>=0){
                const auto b=selectedBand();const auto q=point(b);
                const float y=dbY(b.gain+b.range);
                if(b.present&&b.enabled&&b.dynamicsEnabled&&gainShape(b.shape)&&std::abs(y-q.y)>7.f
                    &&std::abs(p.x-q.x)<9.f&&std::abs(p.y-y)<9.f){
                    drag_=Drag::range;model_.beginGesture();repaint();return;
                }
            }
            const int h=hitBand(p);
            if(h>=0){
                model_.select(h);
                if(mods.isAltDown())model_.toggleBand();
                else {drag_=Drag::band;model_.beginGesture();}
            }else if(clicks>1){
                model_.beginGesture();
                if(model_.add(xHz(p.x),yDb(p.y))>=0)drag_=Drag::band;
                else model_.endGesture();
            }else model_.select(-1);
        }
        repaint();
    }
    void pointerDrag(juce::Point<float> p,bool fine=false) {
        hover_=p;
        if(auditionSlot_>=0){
            if(model_.selected()!=auditionSlot_){releaseAudition();return;}
            const float dx=p.x-auditionStart_.x;
            if(!auditionSweeping_&&std::abs(dx)>2.f){model_.beginGesture();auditionSweeping_=true;}
            if(auditionSweeping_)model_.set(Param::frequency,xHz(auditionHzX_+dx));
            repaint();return;
        }
        if(drag_==Drag::band)model_.move(xHz(p.x),yDb(p.y));
        else if(drag_==Drag::range)model_.set(Param::range,yDb(p.y)-selectedBand().gain);
        else if(drag_==Drag::knob){
            const double d=(start_.y-p.y)*(fine?.0006:.006);
            model_.set(params_[std::size_t(knob_)],fromNorm(knob_,norm(knob_)+d));
            start_=p;
        }else if(drag_==Drag::amount)model_.setAmount(startValue_+(start_.y-p.y)*.01);
        else if(drag_==Drag::output)model_.setOutput(startValue_+(start_.y-p.y)*.12);
        repaint();
    }
    void pointerUp() {
        releaseAudition();
        if(drag_!=Drag::none)model_.endGesture();
        drag_=Drag::none;held_=false;pressMotion_.retarget(0.f,motionNow(),100.);wakeMotion();repaint();
    }
public:
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto p=logical(e.position);
        // Knob double-click is routed by pointerDown (default reset).
        if(rect(690,521,80,28).contains(p))model_.setAmount(1.);
        if(rect(785,521,105,28).contains(p))model_.setOutput(0.);
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel) override {
        const auto p=logical(e.position);repaint();
        if(presetMenuOpen_||detectorMenuOpen_)return;
        if(model_.selected()>=0&&selectedBand().present){
            for(int i=0;i<7;++i){
                if(i>=5&&!model_.details())continue;
                if(knobRect(i).expanded(5,10).contains(p)){
                    model_.set(params_[std::size_t(i)],fromNorm(i,norm(i)+wheel.deltaY*(e.mods.isShiftDown()?.008:.08)));return;
                }
            }
        }
        const int h=hitBand(p);
        if(h>=0){model_.select(h);
            if(e.mods.isAltDown()&&gainShape(selectedBand().shape))model_.set(Param::range,selectedBand().range+wheel.deltaY*3.);
            else model_.set(Param::q,selectedBand().q*std::exp(wheel.deltaY*(e.mods.isShiftDown()?.04:.4)));}
    }
    bool keyPressed(const juce::KeyPress& k) override {
        repaint();
        if(detectorMenuOpen_){
            if(k==juce::KeyPress::escapeKey){detectorMenuOpen_=false;return true;}
            if(k==juce::KeyPress::upKey||k==juce::KeyPress::downKey){detectorFocus_=1-detectorFocus_;return true;}
            if(k==juce::KeyPress::returnKey){detectorMenuOpen_=false;applyDetector(detectorFocus_);return true;}
            return true;
        }
        if(k==juce::KeyPress::escapeKey&&auditionSlot_>=0){releaseAudition();return true;}
        if(presetMenuOpen_){
            if(k==juce::KeyPress::escapeKey){presetMenuOpen_=false;return true;}
            if(k==juce::KeyPress::downKey){presetFocus_=(presetFocus_+1)%4;return true;}
            if(k==juce::KeyPress::upKey){presetFocus_=(presetFocus_+3)%4;return true;}
            if(k==juce::KeyPress::returnKey){presetMenuOpen_=false;selectPreset(presetFocus_);return true;}
            return true;
        }
        if(k==juce::KeyPress::deleteKey||k==juce::KeyPress::backspaceKey){model_.remove();return true;}
        if(k==juce::KeyPress::escapeKey){model_.select(-1);return true;}
        if(k.getModifiers().isCommandDown()&&k.getKeyCode()=='Z'){
            if(k.getModifiers().isShiftDown())model_.redo();else model_.undo();return true;
        }
        if(k.getModifiers().isCommandDown()&&k.getKeyCode()=='Y'){model_.redo();return true;}
        return false;
    }
private:
    using P=juce::Point<float>;
    using R=juce::Rectangle<float>;
    using Param=EditorModel::Param;
    enum class Drag {none,band,range,knob,amount,output};
    enum class Art {ambient,grid,header,footer,shell,selector,bell,detail,advanced,
        rotaryCap,bandOn,bandOff,dynOn,dynOff,dynPaused,quick,
        lens1,lens2,lens3,lens4,lens5,lens6,meterIdle,legendPre,legendPost,legendLive,recess,
        rotaryTrack,rotaryPointer,buttonIdle,buttonHover,buttonPressed,buttonActive,buttonBypassed,buttonDisabled,
        selectorIdle,selectorHover,selectorOpen,selectorDisabled,bandIdle,bandBypassed,bandSolo,bandKeyboard,
        powerGlyph,chevron,tooltipSurface,reductionTrack,reductionFill,focusOutline,menuRowHover,menuRowSelected,metalIdle,metalHover,metalActive,metalPressed,metalDisabled,headphones,quickIdle,quickActive,presetChassis,detectorChassis,count};
    static constexpr const char* resources_[]={
        "ambient_svg","v41_graph_grid_exact_svg","header_png","footer_png","shell_png","selector_svg","v41_bell_glyph_exact_svg","detail_svg","advanced_png",
        "rotary_cap_png","band_on_svg","band_off_svg","dyn_on_svg","dyn_off_svg","dyn_paused_svg","quick_svg",
        "v41_band_color_01_exact_svg","v41_band_color_02_exact_svg","v41_band_color_03_exact_svg","v41_band_color_04_selected_exact_svg","v41_band_color_05_exact_svg","v41_band_color_06_exact_svg",
        "meter_idle_svg","legend_pre_svg","legend_post_svg","legend_live_svg","recess_svg",
        "v41_rotary_track_svg","v41_rotary_pointer_svg","v41_button_idle_svg","v41_button_hover_svg","v41_button_pressed_svg","v41_button_active_svg","v41_button_bypassed_svg","v41_button_disabled_svg",
        "v41_selector_idle_svg","v41_selector_hover_svg","v41_selector_open_svg","v41_selector_disabled_svg","v41_band_idle_svg","v41_band_bypassed_svg","v41_band_solo_svg","v41_band_keyboard_svg",
        "v41_power_glyph_exact_svg","v41_details_chevron_exact_svg","v41_tooltip_surface_svg","v41_reduction_track_svg","v41_reduction_fill_svg","v41_focus_outline_svg","v41_menu_row_hover_svg","v41_menu_row_selected_svg",
        "v44_metal_idle_svg","v44_metal_hover_svg","v44_metal_active_svg","v44_metal_pressed_svg","v44_metal_disabled_svg","v44_headphones_svg","v44_quick_idle_svg","v44_quick_active_svg",
        "v45_preset_chassis_svg","v45_detector_chassis_svg"};
    static_assert(std::size(resources_)==std::size_t(Art::count));
    static constexpr std::array<Param,7> params_{Param::frequency,Param::gain,Param::q,Param::range,Param::threshold,Param::attack,Param::release};
    static constexpr std::array<const char*,7> names_{"FREQ","GAIN","Q","RANGE","THR","ATT","REL"};
    static constexpr std::array<std::uint32_t,6> colours_{0xffffaa63,0xffff6fa3,0xff8496ff,0xff55efd6,0xffba86ff,0xff55c8ff};
    // Paint the Figma optical falloff explicitly: JUCE SVG does not reproduce
    // the source filter glow. Cache six small radial sprites, never blur a frame.
    static const juce::Image& lensHalo(std::size_t i){
        static const auto halos=[] {
            std::array<juce::Image,colours_.size()> out;
            for(std::size_t n=0;n<out.size();++n){
                out[n]=juce::Image(juce::Image::ARGB,64,64,true);
                juce::Graphics g(out[n]);
                const auto hue=juce::Colour(colours_[n]);
                juce::ColourGradient glow(hue.withAlpha(.62f),32.f,32.f,hue.withAlpha(0.f),64.f,32.f,true);
                glow.addColour(.38,hue.withAlpha(.40f));
                glow.addColour(.63,hue.withAlpha(.15f));
                g.setGradientFill(glow);g.fillEllipse(0.f,0.f,64.f,64.f);
            }
            return out;
        }();
        return halos[i%halos.size()];
    }
    static constexpr const char* shapeNames_[]={"Bell","Low Shelf","High Shelf","High Pass","Low Pass","Notch"};
    static R rect(float x,float y,float w,float h) noexcept {return {x,y,w,h};}
    static R plot() noexcept {return rect(49,63,828,420);}
    // Figma V4.5 inspector geometry: one owner for drawing, hover and hit-testing.
    static R detailsButtonBounds() noexcept {return rect(681,419,48,26);}
    static R bandPowerBounds() noexcept {return rect(207,382,22,22);}
    static R soloButtonBounds() noexcept {return bandPowerBounds().translated(28.f,0.f);}
    static juce::Colour col(std::uint32_t v){return juce::Colour(v);}
    static juce::Colour ink(){return col(0xffd8e5ed);}
    static juce::Colour muted(){return col(0xff8fa5b5);}
    static juce::Colour accent(){return col(0xff8ef6df);}
    static juce::Colour bandColour(std::size_t i){return col(colours_[i%colours_.size()]);}
    static float hzX(double f){return 49.f+828.f*float(std::log(std::clamp(f,10.,24000.)/10.)/std::log(2400.));}
    static double xHz(float x){return 10.*std::pow(2400.,std::clamp(double((x-49.f)/828.f),0.,1.));}
    static float dbY(double db){return std::clamp(230.312f-13.4262f*float(db),63.f,483.f);}
    static double yDb(float y){return std::clamp((230.312-y)/13.4262,-18.,18.);}
    static R knobRect(int i){
        switch(i){case 0:return rect(319,384,44,44);case 1:return rect(390,383,46,46);
            case 2:return rect(463,384,44,44);case 3:return rect(547,407,32,32);
            case 4:return rect(619,407,32,32);case 5:return rect(517,272,34,34);
            default:return rect(585,272,34,34);}
    }
    static R knobValueRect(int i){
        const auto b=knobRect(i);return rect(b.getCentreX()-31,b.getBottom()+14,62,14);
    }
    void resetKnob(int i){
        const Band defaults{};
        const double values[]={defaults.frequency,defaults.gain,defaults.q,defaults.range,defaults.threshold,defaults.attackMs,defaults.releaseMs};
        model_.set(params_[std::size_t(i)],values[i]);
    }
    int hoverTarget(P p) const {
        if(model_.selected()>=0&&selectedBand().present){
            for(int i=0;i<7;++i)if((i<5||model_.details())&&(knobRect(i).expanded(4,2).contains(p)||knobValueRect(i).contains(p)))return 100+i;
            if(quickPowerBounds().contains(p))return 200;
            if(quickAuditionBounds().contains(p))return 210;
            if(model_.details()&&rect(493,243,250,104).contains(p))return 201;
            if(rect(183,357,560,120).contains(p))return 202;
        }
        const int h=hitBand(p);if(plot().contains(p)&&h>=0)return h;
        if(p.y>=9.f&&p.y<=45.f)return 300+int(p.x/12.f);
        if(p.y>=519.f)return 400+int(p.x/12.f);
        return -1;
    }
    // Interaction-only animation: bounded scalar state, never audio parameter smoothing.
    static double motionNow() noexcept {return juce::Time::getMillisecondCounterHiRes();}
    struct MotionTimer final : juce::Timer {
        explicit MotionTimer(Editor& e):owner(e){}
        void timerCallback() override {owner.tickMotion(motionNow());}
        Editor& owner;
    };
    void wakeMotion(){
        if(isShowing()&&!motionTimer_.isTimerRunning())motionTimer_.startTimerHz(60);
    }
    void syncSelectionMotion(){
        const int selected=model_.selected();
        if(selected==motionSelected_)return;
        motionSelected_=selected;
        const double now=motionNow();
        selectionMotion_.snap(.42f);quickMotion_.snap(0.f);
        if(selected>=0){selectionMotion_.retarget(1.f,now,120.);quickMotion_.retarget(1.f,now,140.);wakeMotion();}
    }
    void tickMotion(double now){
        const bool active=hoverMotion_.advance(now)|pressMotion_.advance(now)|selectionMotion_.advance(now)|quickMotion_.advance(now);
        repaint();
        if(!active)motionTimer_.stopTimer();
    }
    void resetMotion(){
        motionTimer_.stopTimer();hoverMotion_.snap(0.f);pressMotion_.snap(0.f);
        selectionMotion_.snap(1.f);quickMotion_.snap(1.f);motionSelected_=-1;
        hoverPaint_={-1000.f,-1000.f};pressPoint_=hoverPaint_;menuPoint_=hoverPaint_;menuOpen_=false;
    }
    // Stable IDs distinguish controls sharing an inspector or header. This
    // avoids re-starting a hover animation for every pointer pixel.
    int motionTarget(P p) const {
        if(model_.selected()>=0&&selectedBand().present){
            if(quickPowerBounds().contains(p))return 200;
            if(quickAuditionBounds().contains(p))return 210;
            for(int i=0;i<7;++i)if(i<5||model_.details()){
                if(knobRect(i).expanded(4,2).contains(p))return 100+i;
                if(knobValueRect(i).contains(p))return 110+i;
            }
            if(model_.details()&&rect(643,289,88,27).contains(p))return 201;
            int k=202;
            for(auto b:{bandPowerBounds(),rect(531,381,77,23),rect(207,412,90,27),detailsButtonBounds(),rect(610,380,50,24),soloButtonBounds()}){
                if(b.contains(p))return k;++k;
            }
        }
        const int h=hoverTarget(p);
        if(h>=0&&h<100)return h;
        int k=300;
        for(auto b:{rect(252,9,31,36),rect(283,9,32,36),rect(321,9,36,36),rect(358,9,43,36),rect(405,9,33,36),rect(441,9,123,36),rect(571,9,32,36),rect(690,9,40,36),rect(745,9,40,36),rect(801,9,50,36),rect(860,9,28,36),rect(106,519,86,32),rect(400,519,166,32),rect(684,519,80,32),rect(783,519,111,32)}){
            if(b.contains(p))return k;++k;
        }
        return -1;
    }
    void setHover(P p){
        if(detectorMenuOpen_){hover_=p;const int row=detectorRowAt(p);if(row>=0)detectorFocus_=row;repaint();return;}
        if(presetMenuOpen_){hover_=p;const int row=presetRowAt(p);if(row>=0)presetFocus_=row;repaint();return;}
        const int prev=motionTarget(hover_),next=motionTarget(p);hover_=p;
        if(next>=0)hoverPaint_=p;
        if(prev!=next){
            const double now=motionNow();
            if(next>=0){hoverMotion_.snap(0.f);hoverMotion_.retarget(1.f,now,90.);}
            else hoverMotion_.retarget(0.f,now,100.);
            wakeMotion();repaint();
        }else if(next>=0)repaint();
    }
    float hoverAlpha(R b) const noexcept {return b.contains(hoverPaint_)?hoverMotion_.value:0.f;}
    float pressAlpha(R b) const noexcept {return b.contains(pressPoint_)&&(!held_||b.contains(hover_))?pressMotion_.value:0.f;}
    P logical(P p) const {return {p.x*960.f/float(std::max(1,getWidth())),p.y*560.f/float(std::max(1,getHeight()))};}
    Band selectedBand() const {return model_.selected()<0?Band{}:model_.band(static_cast<std::size_t>(model_.selected()));}
    static juce::String number(double v,int digits=1){return juce::String(v,digits);}
    static juce::String signedDb(double v){return (v>0.?juce::String("+"):juce::String())+number(v)+" dB";}
    static void label(juce::Graphics& g,const juce::String& s,R b,float size=10.5f,juce::Colour colour=juce::Colour(0xffd8e5ed),juce::Justification j=juce::Justification::centred){
        g.setColour(colour);g.setFont(juce::FontOptions(size));
        g.drawFittedText(s,b.toNearestInt(),j,1);
    }
    // Exact Figma source SVGs parsed once and raster-cached at 2x. SVG filter
    // support depends on JUCE; no claim of screenshot parity until rendered.
    void loadArtwork(){
        artworkReady_=true;
        for(std::size_t i=0;i<images_.size();++i){
            int bytes=0;const auto* data=DynamicEqArtworkData::getNamedResource(resources_[i],bytes);
            if(!data||bytes<=0){artworkReady_=false;continue;}
            if(juce::String(resources_[i]).endsWith("_png")){
                images_[i]=juce::ImageFileFormat::loadFrom(data,std::size_t(bytes));
                if(images_[i].isNull())artworkReady_=false;
                continue;
            }
            auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(data,bytes));
            auto image=xml?juce::Drawable::createFromSVG(*xml):nullptr;
            if(!image){artworkReady_=false;continue;}
            const double width=xml->getDoubleAttribute("width"),height=xml->getDoubleAttribute("height");
            if(width<=0.||height<=0.){artworkReady_=false;continue;}
            const int w=int(std::ceil(width*2)),h=int(std::ceil(height*2));
            images_[i]=juce::Image(juce::Image::ARGB,w,h,true);
            juce::Graphics g(images_[i]);image->draw(g,1.f,juce::AffineTransform::scale(2.f));
        }
    }
    void art(juce::Graphics& g,Art a,R b,float alpha=1.f) const {
        const auto& im=images_[std::size_t(a)];if(im.isNull())return;
        g.setOpacity(alpha);g.drawImage(im,b,juce::RectanglePlacement::stretchToFit);g.setOpacity(1.f);
    }
    // Depth is raster-cached once from the actual metal silhouette; Figma
    // shadow radii/offsets at 2x. No blur in the repaint path.
    static juce::Image depthCache(const juce::Image& face,int padding,int radius,int offset,float alpha){
        if(face.isNull())return {};
        juce::Image mask(juce::Image::ARGB,face.getWidth()+2*padding,face.getHeight()+2*padding,true);
        {juce::Graphics g(mask);g.drawImageAt(face,padding,padding);}
        juce::Image result(juce::Image::ARGB,mask.getWidth(),mask.getHeight(),true);
        {juce::Graphics g(result);
         juce::DropShadow(juce::Colours::black.withAlpha(alpha),radius,{0,offset}).drawForImage(g,mask);
         juce::DropShadow(juce::Colours::black.withAlpha(.40f),std::max(1,radius/4),{0,std::max(1,offset/4)}).drawForImage(g,mask);}
        return result;
    }
    void prepareDepth(){
        shellDepth_=depthCache(images_[std::size_t(Art::shell)],48,32,16,.66f);
        advancedDepth_=depthCache(images_[std::size_t(Art::advanced)],48,32,16,.66f);
        keyDepth_=depthCache(images_[std::size_t(Art::metalIdle)],16,8,4,.55f);
        quickDepth_=depthCache(images_[std::size_t(Art::quickIdle)],16,8,4,.55f);
        presetDepth_=depthCache(images_[std::size_t(Art::presetChassis)],24,16,8,.65f);
        detectorDepth_=depthCache(images_[std::size_t(Art::detectorChassis)],24,16,8,.65f);
    }
    static void shadowArt(juce::Graphics& g,const juce::Image& im,R b,int padding,float opacity=1.f){
        if(im.isNull()||opacity<=0.f)return;
        const float x=b.getWidth()*float(padding)/float(im.getWidth()-2*padding);
        const float y=b.getHeight()*float(padding)/float(im.getHeight()-2*padding);
        g.setOpacity(opacity);g.drawImage(im,b.expanded(x,y),juce::RectanglePlacement::stretchToFit);g.setOpacity(1.f);
    }
    void buttonSurface(juce::Graphics& g,R b,bool active=false,bool enabled=true,float opacity=1.f) const {
        const bool compactKey=b.getWidth()<=24.f;
        const float h=enabled?hoverAlpha(b)*opacity:0.f,p=enabled?pressAlpha(b)*opacity:0.f;
        shadowArt(g,compactKey?quickDepth_:keyDepth_,b,16,opacity*(1.f-p));
        art(g,!enabled?Art::metalDisabled:compactKey?(active?Art::quickActive:Art::quickIdle):active?Art::metalActive:Art::metalIdle,b,opacity);
        if(h>0.f)art(g,Art::metalHover,b,h);
        if(p>0.f)art(g,Art::metalPressed,b,p);
    }
    void selectorSurface(juce::Graphics& g,R b,bool enabled=true) const {
        const bool opened=(menuOpen_&&b.contains(menuPoint_))||(detectorMenuOpen_&&b==rect(643,289,88,27));
        buttonSurface(g,b,opened,enabled);
    }
    void commandFeedback(juce::Graphics& g,R b,bool enabled=true) const {
        if(!enabled)return;
        const float h=hoverAlpha(b),p=pressAlpha(b);
        if(h>0.f){shadowArt(g,keyDepth_,b,16,.8f*h*(1.f-p));art(g,Art::metalHover,b,.8f*h);}
        if(p>0.f)art(g,Art::metalPressed,b,.8f*p);
    }
    void buildBase(){
        base_=juce::Image(juce::Image::RGB,1920,1120,true);
        juce::Graphics g(base_);g.addTransform(juce::AffineTransform::scale(2.f));
        g.fillAll(col(0xff192536));
        juce::ColourGradient display(col(0xff1d2937),0,9,col(0xff111923),0,551,false);
        display.addColour(.35,col(0xff101822));display.addColour(.69,col(0xff192536));
        g.setGradientFill(display);g.fillRect(rect(9,9,942,542));
        art(g,Art::ambient,rect(9,9,942,542));art(g,Art::grid,plot());
        art(g,Art::header,rect(9,9,942,62.25f));art(g,Art::footer,rect(9,519,942,32));
        art(g,Art::recess,rect(915,63,28,420));
        art(g,Art::meterIdle,rect(919,63,10,420));art(g,Art::meterIdle,rect(929,63,10,420));
        for(double f:{20.,50.,100.,200.,500.,1000.,2000.,5000.,10000.,20000.}){
            const auto t=f<1000?number(f,0):number(f/1000.,0)+"k";
            label(g,t,rect(hzX(f)-18,489,36,17),9.5f,muted());
        }
        for(int db=-15;db<=12;db+=3)label(g,db>0?"+"+number(db,0):number(db,0),rect(880,dbY(db)-8,24,16),9.5f,muted(),juce::Justification::centredRight);
        for(int db=-100;db<=-20;db+=20)label(g,number(db,0),rect(17,63.f-4.2f*float(db)-8,25,16),9.f,muted(),juce::Justification::centredRight);
        label(g,"dBFS",rect(16,68,27,17),8.5f,muted());
        label(g,"L",rect(918,486,10,16),9.f,muted());label(g,"R",rect(928,486,10,16),9.f,muted());
        label(g,"Dynamic EQ",rect(9,9,163.469f,47.31f),16.f,ink());
        label(g,"12 dB",rect(856,47,47,17),10.f,ink());
        g.setColour(col(0xffd7aa72).withAlpha(.8f));g.drawLine(634.f,59.5f,653.f,59.5f,1.2f);label(g,"Static",rect(653,49,36,17),9.5f,muted());
        art(g,Art::legendPost,rect(700,57,19,5));label(g,"Live",rect(720,49,30,17),9.5f,muted());
        art(g,Art::legendLive,rect(764,55,13,7));label(g,"Dynamic",rect(779,49,48,17),9.5f,muted());
    }
    void releaseBakedArtwork(){
        // These layers are already in base_. Do not keep a second full-size
        // raster of the chassis/grid after composing the immutable surface.
        for(auto a:{Art::ambient,Art::grid,Art::header,Art::footer,Art::recess,
                    Art::meterIdle,Art::legendPre,Art::legendPost,Art::legendLive})
            images_[std::size_t(a)]={};
    }
    void updateLifecycle(){
        if(isShowing()){model_.open();refreshHostPower();model_.setSpectrumEnabled(analyzerMode_!=3);if(!isTimerRunning())startTimerHz(30);}
        else{stopTimer();drag_=Drag::none;held_=false;draggingWindow_=false;presetMenuOpen_=false;detectorMenuOpen_=false;releaseAudition();hover_={-1000.f,-1000.f};resetMotion();model_.close();if(onClosed)onClosed();spectrum_={};displaySpectrum_.reset();lastSpectrumMs_=0.;pre_.clear();post_.clear();meterState_={};}
    }
    void timerCallback() override {
        const bool changed=model_.refresh();const bool powerChanged=refreshHostPower();syncSelectionMotion();
        if(auditionSlot_>=0&&(bypassed()||model_.selected()!=auditionSlot_))releaseAudition();
        if(detectorMenuOpen_&&(model_.selected()!=detectorSlot_||!model_.details()||bypassed()))detectorMenuOpen_=false;
        MeterFrame mf;const bool meter=model_.readMeter(mf);
        bool meterChanged=false;
        const double meterNow=motionNow();
        for(std::size_t i=0;i<2;++i){
            const float db=meter?float(20.*std::log10(std::max(1.e-6,double(mf.peak[i])))):-120.f;
            meterChanged|=meterState_[i].observe(meter,db,meterNow,30);
        }
        bool fresh=model_.readSpectrum(frame_)&&analyzerMode_!=3;
        if(fresh){
            computer_.compute(frame_,spectrum_);
            const double now=juce::Time::getMillisecondCounterHiRes();
            displaySpectrum_.update(spectrum_,lastSpectrumMs_>0.?(now-lastSpectrumMs_)*.001:1./30.);
            lastSpectrumMs_=now;updateSpectrumPaths();
        }
        if(changed)updateEqPaths();
        if(changed||powerChanged||fresh||meterChanged||drag_!=Drag::none)repaint();
    }
    bool refreshHostPower(){
        const int next=readHostPower_?readHostPower_():0;const bool changed=hostPower_!=next;
        hostPower_=next;
        using Power=armix::ui::FxCaptionPower;
        const bool available=powerAvailable();
        power_.present(hostPower_==2?Power::inheritedBypass:!available?Power::unavailable:
            bypassed()?Power::bypassed:Power::active,available);
        if(changed)power_.setTooltip(hostPower_==2?"FX rack bypass is active":hostPower_<0?"FX power unavailable":"Dynamic EQ power");
        return changed;
    }
    void togglePower(){
        refreshHostPower();if(!powerAvailable())return;
        if(!readHostPower_){model_.toggleFx();refreshHostPower();repaint();return;}
        // Hosted power belongs to the retained slot gate. Recover a legacy
        // internal-disabled session when explicitly enabling.
        if(hostPower_==1){
            if(setHostPower_&&setHostPower_(false)&&!model_.fxEnabled())model_.toggleFx();
        }else if(!model_.fxEnabled())model_.toggleFx();
        else if(setHostPower_)setHostPower_(true);
        refreshHostPower();repaint();
    }
    void updateEqPaths(){
        const auto& s=model_.snapshot();combined_.clear();staticCurve_.clear();
        auto nominal=s;
        for(auto& b:nominal.bands)b=nominalBand(b.settings,s.sampleRate);
        for(auto& p:bandPaths_)p.clear();
        for(auto& p:bandFills_)p.clear();
        for(auto& p:rangePaths_)p.clear();
        if(!model_.ready()||!Core::validRate(s.sampleRate))return;
        constexpr int steps=240;
        for(std::size_t j=0;j<bandCount;++j){
            const auto& b=s.bands[j].settings;
            if(!b.present||!b.enabled||!b.dynamicsEnabled||!gainShape(b.shape)||b.range==0.)continue;
            const auto limit=nominalBand(b,s.sampleRate,b.range);
            const auto base=nominalBand(b,s.sampleRate);
            std::array<P,steps+1> other{};int count=0;
            auto& path=rangePaths_[j];
            for(int i=0;i<=steps;++i){
                const float x=49.f+828.f*float(i)/steps;const double f=xHz(x);
                if(f>=s.sampleRate*.5)break;
                const auto y=[&](const BandReadback& v){return dbY(20.*std::log10(std::max(1.e-12,std::abs(bandResponse(v,s.sampleRate,f)))));};
                if(i==0)path.startNewSubPath(x,y(base));else path.lineTo(x,y(base));
                other[std::size_t(count++)]={x,y(limit)};
            }
            for(int i=count-1;i>=0;--i)path.lineTo(other[std::size_t(i)]);
            if(count)path.closeSubPath();
        }
        for(int i=0;i<=steps;++i){
            const float x=49.f+828.f*float(i)/steps;
            const double f=xHz(x);
            if(f>s.sampleRate*.5)break;
            const double db=responseDb(s,f);
            if(i==0)combined_.startNewSubPath(x,dbY(db));else combined_.lineTo(x,dbY(db));
            const auto nd=20.*std::log10(std::max(1.e-12,std::abs(eqResponseAt(nominal,f))));
            if(i==0)staticCurve_.startNewSubPath(x,dbY(nd));else staticCurve_.lineTo(x,dbY(nd));
            for(std::size_t j=0;j<bandCount;++j){
                const auto& b=s.bands[j];if(!b.settings.present||b.wet==0.)continue;
                const double bd=20.*std::log10(std::max(1.e-12,std::abs(bandResponse(b,s.sampleRate,f))));
                if(i==0)bandPaths_[j].startNewSubPath(x,dbY(bd));else bandPaths_[j].lineTo(x,dbY(bd));
            }
        }
        // Rebuild the closed area with its source response, not during paint.
        for(std::size_t j=0;j<bandCount;++j)if(!bandPaths_[j].isEmpty()){
            auto& fill=bandFills_[j];fill=bandPaths_[j];
            const auto b=fill.getBounds();
            fill.lineTo(b.getRight(),zeroY_);fill.lineTo(b.getX(),zeroY_);fill.closeSubPath();
        }
    }
    void updateSpectrumPaths(){
        pre_.clear();post_.clear();
        if(displaySpectrum_.count<2)return;
        const auto build=[&](juce::Path& path,const SpectrumDisplay::Trace& values){
            const auto point=[&](std::size_t i){
                return P{49.f+828.f*float(i)/float(SpectrumDisplay::points-1),63.f-4.2f*values[i]};
            };
            auto prev=point(0);path.startNewSubPath(prev.x,prev.y);
            for(std::size_t i=1;i<displaySpectrum_.count;++i){
                const auto next=point(i);
                path.quadraticTo(prev.x,prev.y,(prev.x+next.x)*.5f,(prev.y+next.y)*.5f);
                prev=next;
            }
            path.lineTo(prev.x,prev.y);
        };
        build(pre_,displaySpectrum_.pre);build(post_,displaySpectrum_.post);
    }
    static void spectrumCurve(juce::Graphics& g,const juce::Path& p,bool post){
        if(p.isEmpty())return;
        auto fill=p;const auto bounds=p.getBounds();
        if(bounds.getY()>=482.99f)return;
        fill.lineTo(bounds.getRight(),483.f);fill.lineTo(bounds.getX(),483.f);fill.closeSubPath();
        const auto c=post?col(0xffa8c6db):col(0xff758da3);
        juce::ColourGradient fade(c.withAlpha(post?.24f:.13f),0.f,bounds.getY(),
                                  col(0xff273b4b).withAlpha(.015f),0.f,483.f,false);
        g.setGradientFill(fade);g.fillPath(fill);
        g.setColour((post?col(0xffb2cbdc):col(0xff7e97aa)).withAlpha(post?.55f:.33f));
        g.strokePath(p,juce::PathStrokeType(post?1.f:.8f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    static constexpr float zeroY_=230.312f;
    static void drawBandCurve(juce::Graphics& g,const juce::Path& p,const juce::Path& fill,
                               juce::Colour colour,bool enabled,bool selected){
        if(p.isEmpty()||fill.isEmpty())return;
        if(enabled){
            const float top=p.getBounds().getY(),bottom=p.getBounds().getBottom();
            const float edge=(zeroY_-top>=bottom-zeroY_)?top:bottom;
            if(std::abs(edge-zeroY_)>=1.f){
                juce::ColourGradient tint(colour.withAlpha(selected?.38f:.25f),0.f,edge,
                    colour.withAlpha(.035f),0.f,zeroY_,false);
                g.setGradientFill(tint);g.fillPath(fill);
            }
            if(selected){
                g.setColour(colour.withAlpha(.19f));g.strokePath(p,juce::PathStrokeType(6.f));
            }
        }
        g.setColour(colour.withAlpha(!enabled?.17f:selected?.95f:.80f));
        g.strokePath(p,juce::PathStrokeType(selected&&enabled?1.5f:1.f));
    }
    void drawGraph(juce::Graphics& g){
        juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(plot().toNearestInt());
        if(analyzerMode_==0||analyzerMode_==1)spectrumCurve(g,pre_,false);
        if(analyzerMode_==0||analyzerMode_==2)spectrumCurve(g,post_,true);
        for(std::size_t i=0;i<bandCount;++i){
            const bool enabled=model_.band(i).enabled;
            drawBandCurve(g,bandPaths_[i],bandFills_[i],bandColour(i),enabled,int(i)==model_.selected());
            if(enabled&&!rangePaths_[i].isEmpty()){
                g.setColour(bandColour(i).withAlpha(.25f));g.fillPath(rangePaths_[i]);
                g.setColour(bandColour(i).withAlpha(.64f));g.strokePath(rangePaths_[i],juce::PathStrokeType(.6f));
            }
        }
        g.setColour(col(0xffd7aa72).withAlpha(.80f));
        g.strokePath(staticCurve_,juce::PathStrokeType(1.2f));
        // Keep the icy highlight distinct from the individual band colours.
        // The two narrow solid passes recreate the approved blue skirt cheaply.
        g.setColour(col(0xff48bdfa).withAlpha(.20f));g.strokePath(combined_,juce::PathStrokeType(7.f));
        g.setColour(col(0xff7ad7ff).withAlpha(.56f));g.strokePath(combined_,juce::PathStrokeType(3.6f));
        g.setColour(col(0xffd7f3ff));g.strokePath(combined_,juce::PathStrokeType(1.6f));
        for(std::size_t i=0;i<bandCount;++i){
            const auto b=model_.band(i);if(!b.present)continue;
            const auto p=point(b);
            const auto a=static_cast<Art>(std::size_t(Art::lens1)+i%6);
            const auto box=rect(p.x-18,p.y-18,36,36);
            const bool selected=int(i)==model_.selected();
            const bool over=hitBand(hover_)==int(i)&&hoverTarget(hover_)==int(i);
            if(b.enabled&&!bypassed()){
                g.setOpacity(selected?.84f:.56f);
                g.drawImage(lensHalo(i),rect(p.x-27,p.y-27,54,54),juce::RectanglePlacement::stretchToFit);
                g.setOpacity(1.f);
            }
            art(g,!b.enabled?Art::bandBypassed:model_.monitor().solo==int(i)?Art::bandSolo:i%6==3&&!selected?Art::bandIdle:a,box,b.enabled?1.f:.58f);
            const float hoverGlow=over?hoverMotion_.value:0.f;
            if((hoverGlow>0.f||(selected&&drag_==Drag::band))&&b.enabled){
                g.setColour(bandColour(i).withAlpha(selected&&drag_==Drag::band?.42f:.24f*hoverGlow));g.drawEllipse(rect(p.x-14,p.y-14,28,28),1.2f);
            }
            if(selected){
                g.setColour((b.enabled?bandColour(i).interpolatedWith(juce::Colours::white,.46f):muted()).withAlpha(selectionMotion_.value*(b.enabled?1.f:.48f)));g.drawEllipse(rect(p.x-11,p.y-11,22,22),1.2f);
                if(b.enabled&&b.dynamicsEnabled&&gainShape(b.shape)){
                    const float y=dbY(b.gain+b.range);
                    g.setColour(bandColour(i).withAlpha(.8f));g.drawLine(p.x,p.y,p.x,y,1.3f);
                    g.fillEllipse(rect(p.x-3,y-3,6,6));
                }
            }
            if(model_.pending(i)){g.setColour(ink().withAlpha(.8f));g.drawEllipse(rect(p.x-13,p.y-13,26,26),.7f);}
        }
    }
    P point(const Band& b) const {
        const double maxHz=model_.ready()?std::min(24000.,model_.rate()*.45):24000.;
        return {hzX(std::min(b.frequency,maxHz)),dbY(gainShape(b.shape)?b.gain:0.)};
    }
    int hitBand(P p) const {
        int hit=-1;float distance=19.f;
        for(std::size_t i=0;i<bandCount;++i){const auto b=model_.band(i);if(!b.present)continue;
            const float d=p.getDistanceFrom(point(b));if(d<distance){distance=d;hit=int(i);}}
        return hit;
    }
    void drawMeters(juce::Graphics& g){
        for(int ch=0;ch<2;++ch)meterPainter_.paint(g,919.f+10.f*ch,63.f,meterState_[std::size_t(ch)]);
        const float peak=std::max(meterState_[0].peakDb,meterState_[1].peakDb);
        label(g,peak>-120.f?number(peak):juce::String::fromUTF8("-\xe2\x88\x9e"),rect(912,47,34,16),9.5f,ink());
    }
    void drawHeader(juce::Graphics& g){
        for(auto b:{rect(252,14,31,26),rect(283,14,32,26),rect(321,14,36,26),rect(358,14,43,26),rect(405,14,33,26),rect(441,14,123,26),rect(571,14,32,26),rect(690,14,40,26),rect(745,14,40,26),rect(801,14,50,26)})
            commandFeedback(g,b);
        commandFeedback(g,rect(860,14,28,26),bool(toggleFullscreen));
        label(g,juce::String::fromUTF8("\xe2\x86\xb6"),rect(252,16,32,22),17.f);label(g,juce::String::fromUTF8("\xe2\x86\xb7"),rect(282,16,32,22),17.f);
        label(g,model_.abIndex()==0?"A/B":"B/A",rect(321,17,36,22),11.f);
        label(g,"Copy",rect(358,17,40,22),11.f);
        label(g,juce::String::fromUTF8("\xe2\x80\xb9"),rect(405,16,33,22),17.f);label(g,juce::String::fromUTF8("\xe2\x80\xba"),rect(571,16,32,22),17.f);
        const int current=currentPreset();
        label(g,current>0?presetNames_[std::size_t(current)]:"Custom",rect(441,16,110,24),12.f);
        {juce::Graphics::ScopedSaveState save(g);if(!presetMenuOpen_)g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,561.f,27.f));art(g,Art::chevron,rect(557,24,8,6));}
        label(g,"Delta",rect(690,17,40,22),11.f,model_.monitor().delta?accent():muted());
        label(g,"Help",rect(745,17,40,22),11.f,muted());
        label(g,number(100.*zoom_,0)+"%",rect(801,17,50,22),11.f);
        label(g,juce::String::fromUTF8("\xe2\x9b\xb6"),rect(860,16,28,22),15.f,toggleFullscreen?ink():muted().withAlpha(.5f));
        label(g,analyzerMode_==0?"PRE / POST":analyzerMode_==1?"PRE":analyzerMode_==2?"POST":"ANALYZER OFF",rect(57,68,105,17),8.5f,muted(),juce::Justification::centredLeft);
    }
    double value(int i) const {
        const auto b=selectedBand();
        switch(i){case 0:return b.frequency;case 1:return b.gain;case 2:return b.q;case 3:return b.range;
            case 4:return b.threshold;case 5:return b.attackMs;default:return b.releaseMs;}
    }
    static double fromNorm(int i,double n){
        n=std::clamp(n,0.,1.);
        switch(i){case 0:return 10.*std::pow(2400.,n);case 1:case 3:return -18.+36.*n;
            case 2:return .2*std::pow(100.,n);case 4:return -80.+80.*n;
            case 5:return .1*std::pow(2000.,n);default:return 5.*std::pow(400.,n);}
    }
    double norm(int i) const {
        const double v=value(i);
        switch(i){case 0:return std::log(v/10.)/std::log(2400.);case 1:case 3:return (v+18.)/36.;
            case 2:return std::log(v/.2)/std::log(100.);case 4:return (v+80.)/80.;
            case 5:return std::log(v/.1)/std::log(2000.);default:return std::log(v/5.)/std::log(400.);}
    }
    juce::String valueText(int i) const {
        const auto v=value(i);
        if(i==0)return v>=1000.?number(v/1000.,2)+" kHz":number(v,1)+" Hz";
        if(i==2)return number(v,2);
        if(i>=5)return number(v,v<10.?1:0)+" ms";
        return signedDb(v);
    }
    void drawKnob(juce::Graphics& g,int i){
        const auto b=knobRect(i);
        const float x=b.getCentreX(),y=b.getCentreY(),r=b.getWidth()*(19.3f/44.f);
        const bool dragging=drag_==Drag::knob&&knob_==i;
        const float glowAlpha=dragging?.46f:.24f*hoverAlpha(b.expanded(4,2));
        g.setColour(juce::Colours::black.withAlpha(.36f));g.fillEllipse(b.reduced(b.getWidth()*.11f).translated(0,2));
        art(g,Art::rotaryCap,b);
        art(g,Art::rotaryTrack,b);
        constexpr float start=-2.35619449f,end=2.35619449f;
        const float angle=start+float(std::clamp(norm(i),0.,1.))*(end-start);
        juce::Path arc;if(angle>start)arc.addCentredArc(x,y,r,r,0,start,angle,true);
        if(glowAlpha>0.f){
            juce::Path glow;glow.addCentredArc(x,y,r+1.5f,r+1.5f,0,start,end,true);
            g.setColour(accent().withAlpha(glowAlpha));g.strokePath(glow,juce::PathStrokeType(1.f));
        }
        const auto emit=accent();
        if(selectedBand().enabled&&!bypassed()){
            g.setColour(emit.withAlpha(dragging?.32f:.19f));g.strokePath(arc,juce::PathStrokeType(4.2f));
            g.setColour(emit.withAlpha(.48f));g.strokePath(arc,juce::PathStrokeType(2.6f));
        }
        g.setColour(emit.withAlpha(selectedBand().enabled?1.f:.33f));
        g.strokePath(arc,juce::PathStrokeType(dragging?2.f:1.5f));
        {juce::Graphics::ScopedSaveState save(g);g.addTransform(juce::AffineTransform::rotation(angle,x,y));art(g,Art::rotaryPointer,b);}
        const float valueGlow=hoverAlpha(knobValueRect(i));if(valueGlow>0.f)art(g,Art::focusOutline,knobValueRect(i),.42f*valueGlow);
        label(g,names_[std::size_t(i)],rect(x-28,b.getBottom()+1,56,13),9.2f,muted());
        label(g,valueText(i),rect(x-34,b.getBottom()+14,68,14),10.5f);
    }
    void drawBandPower(juce::Graphics& g,bool enabled){
        const auto b=bandPowerBounds();buttonSurface(g,b,enabled);
        art(g,Art::powerGlyph,b.reduced(3.f),enabled?1.f:.55f);
    }
    void drawInspector(juce::Graphics& g){
        const auto b=selectedBand();const auto i=std::size_t(model_.selected());
        shadowArt(g,shellDepth_,rect(183,357,560,120),48);
        art(g,Art::shell,rect(183,357,560,120));
        const auto dynButton=rect(531,381,77,23);
        drawBandPower(g,b.enabled);
        const auto soloButton=soloButtonBounds();
        buttonSurface(g,soloButton,model_.monitor().solo==int(i));
        art(g,Art::headphones,soloButton.reduced(3.f));
        buttonSurface(g,dynButton,b.enabled&&b.dynamicsEnabled,gainShape(b.shape));
        art(g,Art::powerGlyph,rect(538,385.5f,14,14),b.enabled&&b.dynamicsEnabled?1.f:.45f);
        label(g,"DYN",rect(557,382,43,21),10.f,b.enabled&&b.dynamicsEnabled?accent():muted(),juce::Justification::centredLeft);
        label(g,juce::String(int(i+1)).paddedLeft('0',2),rect(277,380,27,24),11.f,accent());
        selectorSurface(g,rect(207,412,90,27));
        if(b.shape==Shape::bell)art(g,Art::bell,rect(215,419,24,13));
        label(g,shapeNames_[std::size_t(b.shape)],rect(240,414,49,22),10.f);
        {juce::Graphics::ScopedSaveState save(g);g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,289.f,425.5f));art(g,Art::chevron,rect(285,422.5f,8,6));}
        label(g,"Stereo",rect(204,446,45,21),10.5f,muted());

        for(int k=0;k<5;++k)drawKnob(g,k);
        commandFeedback(g,rect(610,380,50,24),b.enabled&&b.dynamicsEnabled);
        label(g,rect(610,380,50,24).contains(hover_)?"Auto":"Manual",rect(611,380,49,24),10.f,muted());
        const auto reduction=model_.snapshot().bands[i].dynamicDb;
        label(g,signedDb(reduction),rect(670,376,62,23),10.5f,accent());
        art(g,Art::reductionTrack,rect(677,401,50,4));
        const float amount=50.f*float(std::min(1.,std::abs(reduction)/std::max(.1,std::abs(b.range))));
        if(amount>0.f){juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(rect(677,401,amount,4).getSmallestIntegerContainer());art(g,Art::reductionFill,rect(677,401,50,4));}
        buttonSurface(g,detailsButtonBounds(),model_.details());
        label(g,"Details",rect(683,420,33,24),9.5f,ink());
        {juce::Graphics::ScopedSaveState save(g);if(!model_.details())g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,722.f,432.f));art(g,Art::chevron,rect(718,429,8,6));}
        if(!b.enabled){g.setColour(col(0xff080e15).withAlpha(.54f));g.fillRoundedRectangle(rect(186,361,554,114),12.f);drawBandPower(g,false);}
    }
    void drawAdvanced(juce::Graphics& g){
        shadowArt(g,advancedDepth_,rect(493,243,250,104),48);
        art(g,Art::advanced,rect(493,243,250,104));
        label(g,"DYNAMICS DETAILS",rect(507,247,170,18),10.5f,ink(),juce::Justification::centredLeft);
        drawKnob(g,5);drawKnob(g,6);
        label(g,"Detector",rect(643,268,88,16),10.f,muted(),juce::Justification::centredLeft);
        selectorSurface(g,rect(643,289,88,27));
        const auto b=selectedBand();
        const bool external=b.detector==Detector::external;
        label(g,external?"External":"Internal",rect(649,291,64,22),10.5f);
        {juce::Graphics::ScopedSaveState save(g);if(!detectorMenuOpen_)g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,723.f,302.5f));art(g,Art::chevron,rect(719,299.5f,8,6));}
        label(g,external&&!model_.snapshot().externalAvailable?"SC missing":"Timing: manual",rect(642,320,93,18),9.5f,external&&!model_.snapshot().externalAvailable?col(0xffefb878):muted());
        if(!b.enabled){g.setColour(col(0xff080e15).withAlpha(.54f));g.fillRoundedRectangle(rect(493,243,250,104),7.f);}
    }
    // One geometry owner for paint and hit testing. The footprint includes
    // 3 px optical clearance and the full 19 px lens exclusion radius.
    // Clamp against the plot BEFORE testing obstacles, not after.
    static R placeQuick(P p,const std::array<R,bandCount>& occupied,bool details){
        constexpr float w=152.f,h=36.f,gap=24.f;
        const auto bounds=plot().reduced(3.f);
        const std::array<P,16> offsets{{
            {gap,-32.f},{-w-gap,-32.f},{gap,20.f},{-w-gap,20.f},
            {-w*.5f,-h-gap},{-w*.5f,gap},
            {gap,-h-gap},{-w-gap,-h-gap},
            {gap,gap},{-w-gap,gap},{-w,-h-gap},{0.f,-h-gap},
            {-w*.5f,317.f-p.y},{-w*.5f,203.f-p.y},
            {gap,317.f-p.y},{-w-gap,317.f-p.y}
        }};
        for(const auto off:offsets){
            const auto candidate=rect(std::clamp(p.x+off.x,bounds.getX(),bounds.getRight()-w),
                                      std::clamp(p.y+off.y,bounds.getY(),bounds.getBottom()-h),w,h);
            const auto safe=candidate.expanded(3.f);
            if(!plot().contains(safe)||safe.intersects(rect(183,357,560,120))||
               (details&&safe.intersects(rect(493,243,250,104))))continue;
            bool collision=false;
            for(const auto& obstacle:occupied)
                if(!obstacle.isEmpty()&&safe.intersects(obstacle)){collision=true;break;}
            if(!collision)return candidate;
        }
        return {};
    }
    R quickBounds() const {
        if(model_.selected()<0||!selectedBand().present||drag_==Drag::band||drag_==Drag::range)return {};
        std::array<R,bandCount> occupied{};
        for(std::size_t i=0;i<bandCount;++i){
            const auto b=model_.band(i);if(!b.present)continue;
            const auto dot=point(b);occupied[i]=rect(dot.x-19,dot.y-19,38,38);
        }
        return placeQuick(point(selectedBand()),occupied,model_.details());
    }
    R quickPowerBounds() const {
        const auto q=quickBounds();return q.isEmpty()?R{}:rect(q.getX()+100,q.getY()+7,22,22);
    }
    R quickAuditionBounds() const {
        const auto q=quickBounds();return q.isEmpty()?R{}:rect(q.getX()+126,q.getY()+7,22,22);
    }
    void beginAudition(P p){
        if(bypassed()||model_.selected()<0||!selectedBand().present)return;
        auto monitor=model_.monitor();previousSolo_=monitor.solo;
        monitor.solo=model_.selected();
        if(model_.setMonitor(monitor)){auditionSlot_=monitor.solo;auditionStart_=p;auditionHzX_=hzX(selectedBand().frequency);auditionSweeping_=false;}
    }
    void releaseAudition(){
        if(auditionSlot_<0)return;
        if(auditionSweeping_)model_.endGesture();
        auto monitor=model_.monitor();
        if(monitor.solo==auditionSlot_){
            monitor.solo=previousSolo_>=0&&model_.band(std::size_t(previousSolo_)).present?previousSolo_:-1;
            model_.setMonitor(monitor);
        }
        auditionSlot_=previousSolo_=-1;auditionSweeping_=false;
    }
    void drawQuick(juce::Graphics& g){
        const auto b=selectedBand();const auto q=quickBounds();if(q.isEmpty())return;
        const float opacity=quickMotion_.value,dim=b.enabled?1.f:.55f;
        const auto surface=q.translated(0.f,3.f*(1.f-opacity));
        g.setColour(col(0xff14222c).withAlpha(.38f*opacity));g.fillRoundedRectangle(surface,4.f);
        g.setColour(col(0xff5f8290).withAlpha(.24f*opacity));g.drawRoundedRectangle(surface,4.f,.6f);
        label(g,valueText(0),rect(q.getX()+7,q.getY()+2,90,16),12.f,ink().withAlpha(opacity*dim),juce::Justification::centredLeft);
        label(g,valueText(1),rect(q.getX()+7,q.getY()+19,49,13),10.f,accent().withAlpha(opacity*dim),juce::Justification::centredLeft);
        label(g,"Q "+number(b.q,2),rect(q.getX()+54,q.getY()+19,44,13),9.f,muted().withAlpha(opacity*dim));
        const auto power=quickPowerBounds();
        buttonSurface(g,power,b.enabled,true,opacity);art(g,Art::powerGlyph,rect(power.getX()+4,power.getY()+4,14,14),opacity*dim);
        const auto audition=quickAuditionBounds();
        buttonSurface(g,audition,model_.monitor().solo==model_.selected(),!bypassed(),opacity);
        art(g,Art::headphones,rect(audition.getX()+4,audition.getY()+4,14,14),opacity);
    }
    static R presetBounds() noexcept {return rect(441,45,144,104);}
    static R presetRow(int row) noexcept {return rect(449,49+24.f*row,128,24);}
    static int presetRowAt(P p) noexcept {for(int i=0;i<4;++i)if(presetRow(i).contains(p))return i;return -1;}
    void drawPresetMenu(juce::Graphics& g){
        const auto b=presetBounds();drawMenuShell(g,b,Art::presetChassis,presetDepth_);
        const int current=currentPreset();
        for(int i=0;i<4;++i){
            const auto row=presetRow(i);
            drawMenuKey(g,row,i==current,i==presetFocus_);
            label(g,presetNames_[std::size_t(i)],row.withTrimmedLeft(8).withTrimmedRight(6),11.f,i==current?col(0xffa9e3dc):ink(),juce::Justification::centredLeft);
        }
    }
    void drawFooter(juce::Graphics& g){
        for(auto b:{rect(400,522,166,26),rect(684,522,80,26),rect(783,522,111,26)})commandFeedback(g,b);
        commandFeedback(g,rect(106,522,86,26),bool(requestMidiLearn)&&model_.selected()>=0);
        label(g,"MIDI Learn",rect(106,523,86,24),10.5f,requestMidiLearn?ink():muted().withAlpha(.55f));
        label(g,"Minimum Phase",rect(252,523,113,24),10.5f,ink());
        const char* modes[]={"Pre + Post","Pre","Post","Off"};
        label(g,juce::String("Analyzer:  ")+modes[analyzerMode_],rect(400,523,166,24),10.5f,ink());
        label(g,model_.ready()?number(model_.snapshot().sampleRate/1000.,1)+" kHz":juce::String::fromUTF8("\xe2\x80\x94 kHz"),rect(590,523,62,24),10.f,muted());
        label(g,"EQ "+number(100.*model_.monitor().amount,0)+"%",rect(684,523,80,24),10.f,ink());
        label(g,"Output  "+signedDb(model_.monitor().outputDb),rect(783,523,111,24),10.5f,ink());
    }
    void startKnob(int i,P p){
        model_.beginGesture();knob_=i;start_=p;startValue_=norm(i);drag_=Drag::knob;
    }
    template<class Fn>void menu(juce::PopupMenu& m,Fn f){
        menuOpen_=true;menuPoint_=hover_;repaint();
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
            [safe=juce::Component::SafePointer<Editor>(this),f](int id){if(safe){safe->menuOpen_=false;safe->held_=false;safe->pressMotion_.retarget(0.f,motionNow(),100.);if(id)f(*safe,id);safe->syncSelectionMotion();safe->wakeMotion();safe->repaint();}});
    }
    void shapeMenu(){
        const int slot=model_.selected();
        juce::PopupMenu m;for(int i=0;i<6;++i)m.addItem(i+1,shapeNames_[i],true,int(selectedBand().shape)==i);
        menu(m,[slot](Editor& e,int id){if(e.model_.selected()==slot)e.model_.shape(Shape(id-1));});
    }
    // In-editor overlay: Figma 125:215, exact anchor below detector.
    static R detectorBounds() noexcept {return rect(643,316,116,56);}
    static R detectorRow(int row) noexcept {return rect(647,320+24.f*row,108,24);}
    static int detectorRowAt(P p) noexcept {for(int i=0;i<2;++i)if(detectorRow(i).contains(p))return i;return -1;}
    void detectorMenu(){
        detectorSlot_=model_.selected();detectorFocus_=selectedBand().detector==Detector::external?1:0;
        detectorMenuOpen_=true;repaint();
    }
    void applyDetector(int row){
        if(row>=0&&row<2&&model_.selected()==detectorSlot_&&selectedBand().present)
            model_.detector(row==0?Detector::internal:Detector::external);
    }
    // Figma V4.5: one machined chassis and one shadow per menu. Rows
    // are flush overlays; no per-row bevel, gradient, border or shadow.
    void drawMenuShell(juce::Graphics& g,R b,Art chassis,const juce::Image& depth){
        shadowArt(g,depth,b,24);
        art(g,chassis,b);
    }
    static void drawMenuKey(juce::Graphics& g,R row,bool selected,bool focused){
        if(selected){
            g.setColour(col(0xff47666a).withAlpha(.73f));g.fillRect(row);
            g.setColour(col(0xff78d4c8));g.fillRect(rect(row.getX(),row.getY()+3,2,18));
        }else if(focused){
            g.setColour(col(0xff69777c).withAlpha(.24f));g.fillRect(row);
        }
    }
    void drawDetectorMenu(juce::Graphics& g){
        if(model_.selected()!=detectorSlot_||!model_.details())return;
        drawMenuShell(g,detectorBounds(),Art::detectorChassis,detectorDepth_);
        const int current=selectedBand().detector==Detector::external?1:0;
        for(int i=0;i<2;++i){
            const auto row=detectorRow(i);drawMenuKey(g,row,i==current,i==detectorFocus_);
            label(g,i==0?"Internal":"External",row.withTrimmedLeft(8).withTrimmedRight(6),10.5f,i==current?col(0xffa9e3dc):ink(),juce::Justification::centredLeft);
        }
    }
    void bandMenu(){
        const int slot=model_.selected();
        juce::PopupMenu m;m.addItem(1,"Band bypass",true,!selectedBand().enabled);m.addItem(2,"Dynamics",gainShape(selectedBand().shape),selectedBand().dynamicsEnabled);
        m.addItem(3,"Solo",true,model_.monitor().solo==model_.selected());m.addItem(4,"Delete band");
        menu(m,[slot](Editor& e,int id){if(e.model_.selected()!=slot)return;if(id==1)e.model_.toggleBand();else if(id==2)e.model_.toggleDynamics();else if(id==3)e.model_.toggleSolo();else if(id==4)e.model_.remove();});
    }
    void numericEdit(int i){
        auto* w=new juce::AlertWindow(names_[std::size_t(i)],"Enter value",juce::MessageBoxIconType::NoIcon);
        w->addTextEditor("value",number(value(i),3));
        w->addButton("Apply",1,juce::KeyPress(juce::KeyPress::returnKey));
        w->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const int slot=model_.selected();
        w->enterModalState(true,juce::ModalCallbackFunction::create([safe=juce::Component::SafePointer<Editor>(this),w,i,slot](int result){
            if(safe&&result==1&&safe->model_.selected()==slot){
                const auto input=w->getTextEditorContents("value").trim().toStdString();
                try{std::size_t used=0;const double v=std::stod(input,&used);
                    if(used==input.size()&&std::isfinite(v))safe->model_.set(params_[std::size_t(i)],v);
                }catch(const std::exception&){}
            }
        }),true);
    }
    static constexpr std::array<const char*,4> presetNames_{"Flat / Reset","Vocal Presence","De-harsh","Low cleanup"};
    static EditorModel::Program presetProgram(int id){
        EditorModel::Program p{};
        auto make=[&](int i,double f,double gain,double q,Shape shape,bool dynamic,double range){
            auto& b=p[std::size_t(i)];b.present=b.enabled=true;b.frequency=f;b.gain=gain;b.q=q;b.shape=shape;
            b.dynamicsEnabled=dynamic;b.range=range;};
        if(id==1){make(0,75,0,.71,Shape::highPass,false,0);make(1,260,-2,1.2,Shape::bell,true,-3);make(2,2800,2,1.1,Shape::bell,true,-3);make(3,11000,1.5,.71,Shape::highShelf,false,0);}
        else if(id==2){make(0,3200,0,2.4,Shape::bell,true,-5);make(1,7100,-1,3,Shape::bell,true,-5);}
        else if(id==3){make(0,65,0,.71,Shape::highPass,false,0);make(1,180,-2,1.3,Shape::bell,true,-4);}
        return p;
    }
    static bool sameBand(const Band& a,const Band& b) noexcept {
        if(a.present!=b.present)return false;if(!a.present)return true;
        const auto eq=[](double x,double y){return std::abs(x-y)<=1.e-8*std::max(1.,std::max(std::abs(x),std::abs(y)));};
        return a.enabled==b.enabled&&a.dynamicsEnabled==b.dynamicsEnabled&&a.shape==b.shape&&a.detector==b.detector&&
            eq(a.frequency,b.frequency)&&eq(a.gain,b.gain)&&eq(a.q,b.q)&&eq(a.range,b.range)&&
            eq(a.threshold,b.threshold)&&eq(a.attackMs,b.attackMs)&&eq(a.releaseMs,b.releaseMs);
    }
    int currentPreset() const noexcept {
        const auto current=model_.program();
        for(int id=0;id<4;++id){const auto preset=presetProgram(id);bool equal=true;
            for(std::size_t i=0;i<bandCount;++i)if(!sameBand(current[i],preset[i])){equal=false;break;}
            if(equal)return id;
        }
        return -1;
    }
    void selectPreset(int id){
        if(!model_.ready())return;id=std::clamp(id,0,3);model_.loadProgram(presetProgram(id));model_.select(id?0:-1);
    }
    int headerCommandAt(P p) const noexcept {
        constexpr std::array<std::array<int,2>,11> areas{{{{252,31}},{{283,32}},{{321,36}},{{358,43}},{{405,33}},{{571,32}},{{441,123}},{{690,40}},{{745,40}},{{801,50}},{{860,28}}}};
        for(int i=0;i<int(areas.size());++i)
            if(rect(areas[i][0],9,areas[i][1],36).contains(p))return i+1;
        return 0;
    }
    bool topClick(P p){
        const int command=headerCommandAt(p);
        if(command==1)model_.undo();
        else if(command==2)model_.redo();
        else if(command==3)model_.swapAB();
        else if(command==4)model_.copyToOther();
        else if(command==5)selectPreset(currentPreset()<0?3:(currentPreset()+3)%4);
        else if(command==6)selectPreset(currentPreset()<0?1:(currentPreset()+1)%4);
        else if(command==7){presetMenuOpen_=true;presetFocus_=std::max(0,currentPreset());}
        else if(command==8)model_.toggleDelta();
        else if(command==9)juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,"Dynamic EQ","Double-click graph: add band. Drag point: frequency/gain. Alt-click: bypass. Wheel: Q. Right-click: band menu. Double-click knob: reset default. Click numeric value: direct entry. Shift: fine. Alt-wheel band: dynamic range. Delete: remove band. Auto: one-shot threshold calibration.");
        else if(command==10){juce::PopupMenu m;for(int i=0;i<4;++i)m.addItem(i+1,number((i+2)*25,0)+"%");menu(m,[](Editor& e,int id){e.zoom_=(id+1)*.25;const int w=juce::roundToInt(960*e.zoom_),h=juce::roundToInt(560*e.zoom_);if(e.requestSize)e.requestSize(w,h);else e.setSize(w,h);});}
        else if(command==11){if(toggleFullscreen)toggleFullscreen();}
        else return false;
        repaint();return true;
    }
    bool footerClick(P p){
        if(p.y<519)return false;
        if(rect(106,519,86,32).contains(p)){if(requestMidiLearn&&model_.selected()>=0)requestMidiLearn(model_.selected());}
        else if(rect(400,519,166,32).contains(p)){
            analyzerMode_=(analyzerMode_+1)%4;
            model_.setSpectrumEnabled(analyzerMode_!=3);
            if(analyzerMode_==3){displaySpectrum_.reset();lastSpectrumMs_=0.;pre_.clear();post_.clear();}
        }else if(rect(684,519,80,32).contains(p)){drag_=Drag::amount;start_=p;startValue_=model_.monitor().amount;}
        else if(rect(783,519,111,32).contains(p)){drag_=Drag::output;start_=p;startValue_=model_.monitor().outputDb;}
        else return false;
        repaint();return true;
    }
    EditorModel model_;
    SpectrumComputer computer_;SpectrumFrame frame_{};Spectrum spectrum_{};
    SpectrumDisplay displaySpectrum_{};double lastSpectrumMs_=0.;
    std::array<juce::Image,std::size_t(Art::count)> images_{};
    juce::Image base_,shellDepth_,advancedDepth_,keyDepth_,quickDepth_,presetDepth_,detectorDepth_;
    juce::Path combined_,staticCurve_,pre_,post_;
    std::array<juce::Path,bandCount> bandPaths_{},bandFills_{},rangePaths_{};
    std::array<armix::ui::meter::LaneState,2> meterState_{};
    armix::ui::meter::PortraitLedPainter meterPainter_;
    bool artworkReady_=false;
    int analyzerMode_=0,knob_=0,presetFocus_=0,hostPower_=0;
    double zoom_=1.,startValue_=0.;
    P start_{},hover_{-1000.f,-1000.f},hoverPaint_{-1000.f,-1000.f},pressPoint_{-1000.f,-1000.f},menuPoint_{-1000.f,-1000.f};
    VisualTween hoverMotion_{},pressMotion_{},selectionMotion_{1.f},quickMotion_{1.f};
    int motionSelected_=-1;
    bool held_=false,menuOpen_=false,presetMenuOpen_=false,detectorMenuOpen_=false,draggingWindow_=false;
    int detectorSlot_=-1,detectorFocus_=0,auditionSlot_=-1,previousSolo_=-1;
    bool auditionSweeping_=false;
    P auditionStart_{};float auditionHzX_=0.f;
    std::function<bool(bool)> setHostPower_;
    std::function<int()> readHostPower_;
    armix::ui::FxCaptionPowerControl power_{"Dynamic EQ power"};
    armix::ui::FloatingCloseButton close_{"Close Dynamic EQ"};
    juce::ComponentDragger windowDrag_;
    MotionTimer motionTimer_{*this};
    Drag drag_=Drag::none;
};
} // namespace armix::builtin_fx::dynamic_eq
