// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "KeyControlProcessor.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include <NativeKeyControlArtwork.h>
#include <cmath>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
// Closed-form damped detent response. Time is supplied by the UI only; the
// render position can never become an audio parameter or a new edit request.
struct KeyControlDetentMotion {
    float from=0.f, to=0.f;
    static constexpr double durationMs=310.;
    float position(double ms) const noexcept {
        if(ms>=durationMs)return to;
        const auto t=float(juce::jmax(0.,ms))*.001f;
        const auto easing=std::exp(-16.f*t)*(std::cos(18.f*t)+(16.f/18.f)*std::sin(18.f*t));
        return juce::jlimit(-6.18f,6.18f,to+(from-to)*easing);
    }
    struct GripPose {float x,y,angle,scaleX,scaleY;};
    GripPose grip(double ms) const noexcept {
        if(ms<=0.||ms>=durationMs||from==to)return {0,0,0,1,1};
        const auto t=float(ms)*.001f;
        // Separate elastic grip, like the approved WebView marker. The
        // kick carries the direction even while the reading stays at ACK.
        const auto stretch=.28f*std::exp(-6.f*t)*std::sin(26.f*t);
        const auto lean=(to>from?1.f:-1.f)*std::exp(-7.f*t)*std::sin(22.f*t);
        return {lean*4.3f,-stretch*13.f,lean*.118f,1.f+stretch*.65f,1.f+stretch};
    }
    float pulse(double ms) const noexcept {
        if(ms<0.||ms>=durationMs)return 0.f;
        return std::exp(-0.014f*float(ms));
    }
};

namespace detail {
// The shell artwork is a composite, not a clean moving part: its crop
// contains the drum lighting. Paint a dedicated solid cap once, using the
// same metal stops and note silhouette as the approved V6.1 WebView grip.
inline const juce::Image& keyControlGripLayer() {
    static const auto layer=[]{
        juce::Image image(juce::Image::ARGB,62,49,true);
        juce::Graphics g(image);
        const auto b=image.getBounds().toFloat().reduced(.5f);
        juce::Path cap;
        cap.addRoundedRectangle(b.getX(),b.getY(),b.getWidth(),b.getHeight(),12.f,17.f,
                                true,true,true,true);
        juce::ColourGradient chrome(juce::Colour(0xffd6d9db),9.f,1.f,
                                   juce::Colour(0xff4b5257),49.f,48.f,false);
        chrome.addColour(.23,juce::Colour(0xff9da4a8));
        chrome.addColour(.56,juce::Colour(0xff6d757a));
        g.setGradientFill(chrome);
        g.fillPath(cap);
        juce::ColourGradient bevel(juce::Colour(0xffecf1f4),0.f,1.f,
                                  juce::Colour(0xff2e3439),0.f,48.f,false);
        bevel.addColour(.30,juce::Colour(0xffb2b9bf));
        g.setGradientFill(bevel);
        g.strokePath(cap,juce::PathStrokeType(1.f));
        {
            juce::Graphics::ScopedSaveState inside(g);
            g.reduceClipRegion(cap);
            juce::ColourGradient shine(juce::Colour(0xa6f7fbff),0.f,2.f,
                                      juce::Colour(0x00f7fbff),0.f,13.f,false);
            g.setGradientFill(shine);
            g.fillRect(5.f,2.f,52.f,11.f);
        }
        auto note=juce::Drawable::parseSVGPath(
            "M25 4v27.5C21.4 29.4 15.8 30 11.7 33c-4.4 3.2-5.5 7.7-2.6 10.2 3.1 2.7 9.7 1.5 13.9-2.1 "
            "3.2-2.7 5-5.8 5-9.8V15c3.3 2.5 8.3 4.8 9.2 8.5.5 2.3-.5 5.1-2.9 7.8 5.8-2.3 8.2-6.2 7-10.4"
            "C39.6 15.4 31.6 13.4 28 4Z");
        note.scaleToFit(17.f,7.f,28.f,33.f,true);
        g.setColour(juce::Colour(0xffabb2b7));
        g.fillPath(note,juce::AffineTransform::translation(0.f,1.f));
        g.setColour(juce::Colour(0xff202428));
        g.fillPath(note);
        g.setColour(juce::Colour(0xffffbd6d));
        g.fillRoundedRectangle(25.f,43.f,12.f,2.f,1.f);
        return image;
    }();
    return layer;
}
} // namespace detail

class KeyControlNativeEditor final : public juce::AudioProcessorEditor, private juce::MultiTimer {
    using Bypass=armix::ui::BuiltInFxBypass;
public:
    struct Host {
        std::function<bool()> retained,canEdit;
        std::function<bool(int,std::uint64_t)> submit;
        std::function<Bypass()> bypass;
        std::function<void()> toggle;
    };
    explicit KeyControlNativeEditor(KeyControlProcessor& p):AudioProcessorEditor(p),processor(p),wheel(*this) {
        setOpaque(true);
        setup(down,"Lower one semitone","key.down",[this]{step(-1);});
        setup(up,"Raise one semitone","key.up",[this]{step(1);});
        setup(reset,"Reset pitch","key.reset",[this]{send(0);});
        power.setComponentID("key.power");
        power.onClick=[this]{if(retained()&&host.canEdit&&host.canEdit()&&host.toggle)host.toggle();};
        for(auto* b:{&down,&up,&reset})addAndMakeVisible(*b);
        addAndMakeVisible(power);
        wheel.setComponentID("key.wheel");wheel.setTitle("KeyControl pitch wheel");
        wheel.setWantsKeyboardFocus(true);addAndMakeVisible(wheel);
        close.onClick=[this]{if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())window->closeButtonPressed();};
        addAndMakeVisible(close);
        setSize(680,266);refreshHostState();
    }
    void bindHost(Host value){host=std::move(value);refreshHostState();}
    void setHostVisible(bool visible){
        hostVisible=visible;
        if(visible){refreshHostState();startTimer(stateTimer,33);}
        else{stopTimer(stateTimer);stopDetent();releasePreview.reset();wheel.cancel();}
    }
    void refreshHostState(){
        const bool retainedNow=retained();
        const bool editable=retainedNow&&host.canEdit&&host.canEdit()&&!processor.faulted()&&processor.isReady();
        const int accepted=retainedNow?processor.acceptedKey():0;
        const auto bypass=retainedNow&&host.bypass?host.bypass():Bypass::none;
        const bool waiting=retainedNow&&!processor.stateSnapshotQuiescent();
        if(waiting||!editable)wheel.cancel();
        if(!retainedNow||bypass!=Bypass::none){stopDetent();releasePreview.reset();}
        if(accepted!=key&&live&&editable&&hostVisible&&bypass==Bypass::none){
            const auto beginning=releasePreview.value_or(currentDrum());
            moveDrum(beginning,accepted);
        }else if(!waiting&&releasePreview){
            if(hostVisible&&editable&&bypass==Bypass::none)moveDrum(*releasePreview,accepted);
            else releasePreview.reset();
        }
        wheel.setEnabled(editable&&!waiting);down.setEnabled(editable&&!waiting&&accepted>-6);
        up.setEnabled(editable&&!waiting&&accepted<6);reset.setEnabled(editable&&!waiting);
        power.present(armix::ui::captionPowerFromReadback(retainedNow,bypass),
            editable&&bool(host.toggle)&&bypass!=Bypass::rack&&bypass!=Bypass::global);
        if(accepted!=key||bypass!=gate||retainedNow!=live||waiting!=pending){
            key=accepted;gate=bypass;live=retainedNow;pending=waiting;
            wheel.setDescription(live?format(key)+" semitones":"No active KeyControl insert");
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent& e)override{
        moving=e.mods.isLeftButtonDown()&&e.y<37;
        if(moving)if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())
            dragger.startDraggingComponent(window,e);
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(moving)if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())
            dragger.dragComponent(window,e,nullptr);
    }
    void mouseUp(const juce::MouseEvent&)override{moving=false;}
    void resized()override{
        down.setBounds(18,79,62,116);up.setBounds(600,79,62,116);
        wheel.setBounds(90,56,500,140);reset.setBounds(423,213,70,36);
        power.setBounds(618,7,power.extent,power.extent);close.setBounds(647,7,close.extent,close.extent);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff14171a));g.drawImageAt(chassis(),0,0);
        const bool lit=live&&gate==Bypass::none;
        const auto impulse=lit&&detentActive?detent.pulse(detentElapsed()):0.f;
        drawDrum(g,wheel.preview.value_or(releasePreview.value_or(currentDrum())),lit,impulse);
        drawGrip(g,detent.grip(lit&&detentActive?detentElapsed():0.));
        g.setFont(juce::Font(juce::FontOptions(23.f,juce::Font::bold)));
        if(lit)drawLamp(g,format(key),{289,217,38,27},1.f,impulse);
        else{
            g.setColour(juce::Colour(0xffb0aaa1));
            g.drawText(live?format(key):juce::String::fromUTF8("—"),289,217,38,27,juce::Justification::centred);
        }
    }
    void paintOverChildren(juce::Graphics& g)override{armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,gate);}
private:
    struct Button final:juce::Button {
        Button():juce::Button(""){}
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            auto b=getLocalBounds().toFloat().reduced(.5f);
            if(hover||pressed||hasKeyboardFocus(false)){
                g.setColour(juce::Colour(pressed?0x57000000:0x18ffe1a7));g.fillRoundedRectangle(b.reduced(1.f),6);
            }
        }
    };
    struct Wheel final:juce::Component {
        explicit Wheel(KeyControlNativeEditor& o):owner(o){}
        bool hitTest(int x,int y)override{return y>=24||(x>=219&&x<281);}
        bool keyPressed(const juce::KeyPress& k)override{
            const auto code=k.getKeyCode();
            if(code==juce::KeyPress::leftKey||code==juce::KeyPress::downKey){owner.step(-1);return true;}
            if(code==juce::KeyPress::rightKey||code==juce::KeyPress::upKey){owner.step(1);return true;}
            if(k.getTextCharacter()=='0'){owner.send(0);return true;}
            if(code==juce::KeyPress::homeKey){owner.send(-6);return true;}
            if(code==juce::KeyPress::endKey){owner.send(6);return true;}
            if(code==juce::KeyPress::escapeKey&&preview){cancel();return true;}
            return false;
        }
        void mouseDown(const juce::MouseEvent& e)override{
            if(e.mods.isLeftButtonDown()&&isEnabled()){
                grabKeyboardFocus();anchor=owner.key;start=owner.currentDrum();
                owner.stopDetent();preview=start;armed=true;
            }
        }
        void mouseDrag(const juce::MouseEvent& e)override{
            if(!armed)return;
            const auto linear=juce::jlimit(-6.f,6.f,start-float(e.getDistanceFromDragStartX())/72.8f);
            preview=linear-.105f*std::sin(juce::MathConstants<float>::twoPi*linear);
            owner.repaint(drumArea);
        }
        void mouseUp(const juce::MouseEvent& e)override{
            if(!armed)return;
            if(e.getNumberOfClicks()>1){cancel();return;}
            const int value=e.getDistanceFromDragStart()<4&&e.y>=24?
                juce::jlimit(-6,6,anchor+int(std::lround(std::asin(juce::jlimit(-.999f,.999f,(e.position.x-250.f)/242.5f))/.30f))):
                int(std::lround(*preview));
            owner.releasePreview=preview;
            cancel();owner.send(value);
        }
        void mouseDoubleClick(const juce::MouseEvent&)override{cancel();owner.send(0);}
        void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& d)override{
            const float value=std::abs(d.deltaY)>=std::abs(d.deltaX)?d.deltaY:d.deltaX;
            if(!d.isInertial&&value!=0)owner.step(value>0?-1:1);
        }
        void cancel(){if(!armed)return;armed=false;preview.reset();owner.repaint(drumArea);}
        KeyControlNativeEditor& owner;
        std::optional<float> preview;
        int anchor=0;
        float start=0.f;
        bool armed=false;
    };
    static constexpr int stateTimer=1, motionTimer=2;
    inline static const juce::Rectangle<int> drumArea{90,80,500,116};
    inline static const juce::Rectangle<int> gripArea{295,44,90,75};
    inline static const juce::Rectangle<int> gripInk{309,56,62,49};
    inline static const juce::Rectangle<int> readoutArea{286,214,44,33};
    double detentElapsed()const noexcept{return juce::Time::getMillisecondCounterHiRes()-detentStart;}
    float currentDrum()const noexcept{return detentActive?detent.position(detentElapsed()):float(key);}
    void stopDetent(){stopTimer(motionTimer);detentActive=false;}
    void moveDrum(float from,int to){
        releasePreview.reset();
        // No perpetual animation; the native rack's normal readback timer
        // retains its cadence. Only the drum and LCD are damaged per frame.
        if(std::abs(from-float(to))<.006f){stopDetent();repaint(drumArea);return;}
        detent={from,float(to)};detentStart=juce::Time::getMillisecondCounterHiRes();
        detentActive=true;startTimer(motionTimer,16);
    }
    void timerCallback(int timer)override{
        if(timer==stateTimer){refreshHostState();return;}
        if(detentElapsed()>=KeyControlDetentMotion::durationMs)stopDetent();
        repaint(drumArea);repaint(gripArea);repaint(readoutArea);
    }
    static void drawLamp(juce::Graphics& g,const juce::String& caption,
                         juce::Rectangle<int> ink,float strength,float impulse){
        g.setColour(juce::Colour(0xffff8e23).withAlpha(strength*(.13f+.14f*impulse)));
        for(const auto offset:{juce::Point<int>{-2,0},juce::Point<int>{2,0},juce::Point<int>{0,-2},juce::Point<int>{0,2}})
            g.drawText(caption,ink.translated(offset.x,offset.y),juce::Justification::centred);
        g.setColour(juce::Colour(0xffffb04b).withAlpha(strength*.38f));
        g.drawText(caption,ink.translated(0,1),juce::Justification::centred);
        g.setColour(juce::Colour(0xffffd394).withAlpha(strength));
        g.drawText(caption,ink,juce::Justification::centred);
    }
    void step(int delta){send(juce::jlimit(-6,6,key+delta));}
    void send(int requested){
        if(!host.submit||!host.canEdit||!host.canEdit()||!retained()||
           !processor.stateSnapshotQuiescent()||requested==processor.acceptedKey()){
            refreshHostState();return;
        }
        (void)host.submit(requested,processor.acceptedRevision());refreshHostState();
    }
    bool retained()const{return host.retained&&host.retained();}
    static juce::String format(int n){return n>0?"+"+juce::String(n):n<0?juce::String::fromUTF8("−")+juce::String(-n):"0";}
    static const juce::Image& face(){
        static const auto img=juce::ImageFileFormat::loadFrom(NativeKeyControlArtworkBinary::key_v61_face_png,NativeKeyControlArtworkBinary::key_v61_face_pngSize);
        return img;
    }
    // Build the two layers once from the approved PNG. The horizontally
    // brushed background and drum are reconstructed behind the old grip.
    static const juce::Image& chassis(){
        static const auto layer=[]{
            auto img=face().createCopy();
            if(!img.isValid())return img;
            juce::Graphics g(img);
            constexpr int x=295,y=53,w=90,h=63;
            g.drawImage(face(),x,y,w,h,x-w,y,w,h);
            return img;
        }();
        return layer;
    }
    static void drawGrip(juce::Graphics& g,const KeyControlDetentMotion::GripPose& pose){
        constexpr float x=340.f,y=87.f; // optical anchor near bottom of grip
        juce::Graphics::ScopedSaveState scoped(g);
        g.addTransform(juce::AffineTransform::scale(pose.scaleX,pose.scaleY,x,y)
            .followedBy(juce::AffineTransform::rotation(pose.angle,x,y))
            .translated(pose.x,pose.y));
        g.setColour(juce::Colour(0x72000000));
        g.fillRoundedRectangle(gripInk.toFloat().translated(0.f,3.f).reduced(1.f),13.f);
        // JUCE images use the current brush opacity. The translucent contact
        // shadow must never be inherited by the solid metal cap above it.
        g.setOpacity(1.f);
        g.drawImageAt(detail::keyControlGripLayer(),gripInk.getX(),gripInk.getY());
    }
    static void setup(Button& b,const char* title,const char* id,std::function<void()> invoke){
        b.setComponentID(id);b.setButtonText(title);b.setTitle(title);b.setWantsKeyboardFocus(true);
        b.onClick=std::move(invoke);
    }
    void drawDrum(juce::Graphics& g,float value,bool lit,float impulse){
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(92,82,496,112);
        constexpr float c=340.f,r=242.5f,stepAngle=.30f;
        const float half=r*std::sin(stepAngle*.5f);
        if(lit){
            const auto amber=juce::Colour(0xffffa33c);
            const auto clear=amber.withAlpha(0.f);
            juce::ColourGradient light(clear,c-half-3,0,clear,c+half+3,0,false);
            light.addColour(.18,amber.withAlpha(.065f));
            light.addColour(.50,amber.withAlpha(.20f+.13f*impulse));
            light.addColour(.82,amber.withAlpha(.065f));
            g.setGradientFill(light);g.fillRect(c-half-3,82.f,2*half+6,112.f);
        }
        for(int i=-7;i<=6;++i){
            const float theta=(float(i)+.5f-value)*stepAngle;
            if(std::abs(theta)>=1.55f)continue;
            const float x=c+r*std::sin(theta),z=std::cos(theta);
            g.setColour(juce::Colour(0xff000000).withAlpha(.14f+.33f*z));g.drawVerticalLine(int(x),82,194);
            g.setColour(juce::Colour(0xffc8d2dc).withAlpha(.09f*z));g.drawVerticalLine(int(x)+1,82,194);
        }
        for(int i=-6;i<=6;++i){
            const float delta=float(i)-value,theta=delta*stepAngle;
            if(std::abs(theta)>=1.55f)continue;
            const float x=c+r*std::sin(theta),z=std::cos(theta),hot=std::exp(-5.29f*delta*delta);
            const auto opacity=std::pow(z,.85f);
            const juce::Rectangle<int> ink{int(std::lround(x))-28,124,56,35};
            auto font=juce::Font(juce::FontOptions(26.f*(.76f+.24f*z),juce::Font::bold));
            font.setHorizontalScale(z);g.setFont(font);
            const auto caption=format(i);
            g.setColour(juce::Colour(0xffb9c1c8).withAlpha(opacity));
            g.drawText(caption,ink,juce::Justification::centred);
            if(lit&&hot>.025f)drawLamp(g,caption,ink,hot*opacity,impulse);
            g.setColour((lit&&hot>.5f?juce::Colour(0xffffc170):juce::Colour(0xff6e777d)).withAlpha(opacity));
            g.fillRoundedRectangle(x-z,116.f,z*2.f,3.f,.7f);
            g.fillRoundedRectangle(x-z,168.f,z*2.f,3.f,.7f);
        }
        juce::ColourGradient shade(juce::Colours::black,92,0,juce::Colours::black,588,0,false);
        shade.addColour(.07,juce::Colour(0xbb000000));shade.addColour(.25,juce::Colours::transparentBlack);
        shade.addColour(.75,juce::Colours::transparentBlack);shade.addColour(.93,juce::Colour(0xbb000000));
        g.setGradientFill(shade);g.fillRect(92,82,496,112);
        for(float side:{-1.f,1.f}){
            const auto x=c+side*half;
            if(lit){
                g.setColour(juce::Colour(0xffff9f3e).withAlpha(.14f+.22f*impulse));
                g.fillRect(x-2.f,84.f,4.f,108.f);
            }
            g.setColour(lit?juce::Colour(0xd9ffc475):juce::Colour(0x647a756f));
            g.drawVerticalLine(int(std::lround(x)),84,192);
        }
    }
    KeyControlProcessor& processor;
    Host host;
    Button down,up,reset;
    armix::ui::FxCaptionPowerControl power{"KeyControl power"};
    Wheel wheel;
    armix::ui::FloatingCloseButton close;
    Bypass gate=Bypass::none;
    juce::ComponentDragger dragger;
    int key=0;
    bool live=false,pending=false,moving=false,hostVisible=false,detentActive=false;
    KeyControlDetentMotion detent;
    double detentStart=0.;
    std::optional<float> releasePreview;
};
inline juce::AudioProcessorEditor* KeyControlProcessor::createEditor(){return new KeyControlNativeEditor(*this);}
}
