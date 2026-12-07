// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "KeyControlProcessor.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include <NativeKeyControlArtwork.h>
#include <cmath>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
class KeyControlNativeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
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
        setup(power,"KeyControl power","key.power",[this]{if(retained()&&host.canEdit&&host.canEdit()&&host.toggle)host.toggle();},true);
        for(auto* b:{&down,&up,&reset,&power})addAndMakeVisible(*b);
        power.setToggleable(true);
        wheel.setComponentID("key.wheel");wheel.setTitle("KeyControl pitch wheel");
        wheel.setWantsKeyboardFocus(true);addAndMakeVisible(wheel);
        close.onClick=[this]{if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())window->closeButtonPressed();};
        addAndMakeVisible(close);
        setSize(680,266);refreshHostState();
    }
    void bindHost(Host value){host=std::move(value);refreshHostState();}
    void setHostVisible(bool visible){if(visible){refreshHostState();startTimerHz(30);}else{stopTimer();wheel.cancel();}}
    void refreshHostState(){
        const bool retainedNow=retained();
        const bool editable=retainedNow&&host.canEdit&&host.canEdit()&&!processor.faulted()&&processor.isReady();
        const int accepted=retainedNow?processor.acceptedKey():0;
        const auto bypass=retainedNow&&host.bypass?host.bypass():Bypass::none;
        const bool waiting=retainedNow&&!processor.stateSnapshotQuiescent();
        if(waiting||!editable)wheel.cancel();
        wheel.setEnabled(editable&&!waiting);down.setEnabled(editable&&!waiting&&accepted>-6);
        up.setEnabled(editable&&!waiting&&accepted<6);reset.setEnabled(editable&&!waiting);
        power.setEnabled(editable&&bypass!=Bypass::rack&&bypass!=Bypass::global);
        power.setToggleState(bypass==Bypass::none&&retainedNow,juce::dontSendNotification);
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
        power.setBounds(616,7,26,24);close.setBounds(647,7,24,24);
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff14171a));g.drawImageAt(face(),0,0);
        drawDrum(g,wheel.preview.value_or(float(key)));
        g.setColour(juce::Colour(live?0xfff5bd72:0xffb0aaa1));
        g.setFont(juce::Font(juce::FontOptions(23.f,juce::Font::bold)));
        g.drawText(live?format(key):juce::String::fromUTF8("—"),289,217,38,27,juce::Justification::centred);
    }
    void paintOverChildren(juce::Graphics& g)override{armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,gate);}
private:
    struct Button final:juce::Button {
        Button():juce::Button(""){}
        bool powerFace=false;
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            auto b=getLocalBounds().toFloat().reduced(.5f);
            if(powerFace){
                const bool active=getToggleState();
                const auto c=juce::Colour(active?0xff76f0b9:0xffe99b9f);
                auto top=juce::Colour(active?0xff335c51:0xff533b42);
                if(hover)top=top.brighter(.14f);
                if(pressed)top=top.darker(.23f);
                g.setGradientFill(juce::ColourGradient(top,0,0,top.darker(.30f),0,b.getHeight(),false));g.fillRoundedRectangle(b,4);
                g.setColour(c.withAlpha(isEnabled()?.95f:.46f));
                juce::Path p;p.addCentredArc(13,12,5,5,0,.58f,juce::MathConstants<float>::twoPi-.58f,true);
                g.strokePath(p,juce::PathStrokeType(1.4f));g.drawLine(13,5,13,12,1.4f);
            }else if(hover||pressed||hasKeyboardFocus(false)){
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
            if(e.mods.isLeftButtonDown()&&isEnabled()){grabKeyboardFocus();anchor=owner.key;preview=float(anchor);armed=true;}
        }
        void mouseDrag(const juce::MouseEvent& e)override{
            if(!armed)return;
            preview=juce::jlimit(-6.f,6.f,float(anchor)-float(e.getDistanceFromDragStartX())/72.8f);
            owner.repaint(90,80,500,116);
        }
        void mouseUp(const juce::MouseEvent& e)override{
            if(!armed)return;
            if(e.getNumberOfClicks()>1){cancel();return;}
            const int value=e.getDistanceFromDragStart()<4&&e.y>=24?
                juce::jlimit(-6,6,anchor+int(std::lround(std::asin(juce::jlimit(-.999f,.999f,(e.position.x-250.f)/242.5f))/.30f))):
                int(std::lround(*preview));
            cancel();owner.send(value);
        }
        void mouseDoubleClick(const juce::MouseEvent&)override{cancel();owner.send(0);}
        void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails& d)override{
            const float value=std::abs(d.deltaY)>=std::abs(d.deltaX)?d.deltaY:d.deltaX;
            if(!d.isInertial&&value!=0)owner.step(value>0?-1:1);
        }
        void cancel(){if(!armed)return;armed=false;preview.reset();owner.repaint(90,80,500,116);}
        KeyControlNativeEditor& owner;
        std::optional<float> preview;
        int anchor=0;
        bool armed=false;
    };
    void timerCallback()override{refreshHostState();}
    void step(int delta){send(juce::jlimit(-6,6,key+delta));}
    void send(int requested){
        if(!host.submit||!host.canEdit||!host.canEdit()||!retained()||
           !processor.stateSnapshotQuiescent()||requested==processor.acceptedKey())return;
        (void)host.submit(requested,processor.acceptedRevision());refreshHostState();
    }
    bool retained()const{return host.retained&&host.retained();}
    static juce::String format(int n){return n>0?"+"+juce::String(n):n<0?juce::String::fromUTF8("−")+juce::String(-n):"0";}
    static const juce::Image& face(){
        static const auto img=juce::ImageFileFormat::loadFrom(NativeKeyControlArtworkBinary::key_v61_face_png,NativeKeyControlArtworkBinary::key_v61_face_pngSize);
        return img;
    }
    static void setup(Button& b,const char* title,const char* id,std::function<void()> invoke,bool powerFace=false){
        b.setComponentID(id);b.setButtonText(title);b.setTitle(title);b.setWantsKeyboardFocus(true);
        b.onClick=std::move(invoke);b.powerFace=powerFace;
    }
    void drawDrum(juce::Graphics& g,float value){
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(92,82,496,112);
        // The grip is baked from the approved artwork; preserve its occlusion.
        g.excludeClipRegion({308,82,64,27});
        constexpr float c=340.f,r=242.5f,stepAngle=.30f;
        const float half=r*std::sin(stepAngle*.5f);
        juce::ColourGradient light(juce::Colour(0x00e9a54a),c-half-3,0,juce::Colour(0x00e9a54a),c+half+3,0,false);
        light.addColour(.5,juce::Colour(0x26e9a54a));g.setGradientFill(light);g.fillRect(c-half-3,82.f,2*half+6,112.f);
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
            g.setColour(juce::Colour(0xffb1b9bf).interpolatedWith(juce::Colour(0xffffcb82),hot).withAlpha(std::pow(z,.85f)));
            auto font=juce::Font(juce::FontOptions(26.f*(.76f+.24f*z),juce::Font::bold));
            font.setHorizontalScale(z);g.setFont(font);
            g.drawText(format(i),int(std::lround(x))-28,124,56,35,juce::Justification::centred);
        }
        juce::ColourGradient shade(juce::Colours::black,92,0,juce::Colours::black,588,0,false);
        shade.addColour(.07,juce::Colour(0xbb000000));shade.addColour(.25,juce::Colours::transparentBlack);
        shade.addColour(.75,juce::Colours::transparentBlack);shade.addColour(.93,juce::Colour(0xbb000000));
        g.setGradientFill(shade);g.fillRect(92,82,496,112);
        g.setColour(juce::Colour(0x9ae7a251));
        for(float side:{-1.f,1.f})g.drawVerticalLine(int(std::lround(c+side*half)),84,192);
    }
    KeyControlProcessor& processor;
    Host host;
    Button down,up,reset,power;
    Wheel wheel;
    armix::ui::FloatingCloseButton close;
    Bypass gate=Bypass::none;
    juce::ComponentDragger dragger;
    int key=0;
    bool live=false,pending=false,moving=false;
};
inline juce::AudioProcessorEditor* KeyControlProcessor::createEditor(){return new KeyControlNativeEditor(*this);}
}
