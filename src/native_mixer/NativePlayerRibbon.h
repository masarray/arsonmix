// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryPanels.h"

namespace armix::native_mixer {
// The ribbon is a view on the existing PlayerStateProjection and dispatcher.
// It doesn't open a deck, run a timer, load tracks, or infer accepted playback.
class NativePlayerRibbon final : public juce::Component {
    class RevealKey : public juce::TextButton {
    public:
        using juce::TextButton::TextButton;
        void focusGained(FocusChangeType cause) override {
            juce::TextButton::focusGained(cause);
            auto* v=findParentComponentOfClass<juce::Viewport>();
            if(!v||v->getViewedComponent()!=getParentComponent())return;
            const auto area=v->getViewArea(),b=getBounds();
            if(b.getX()<area.getX())v->setViewPosition(b.getX(),0);
            else if(b.getRight()>area.getRight())v->setViewPosition(b.getRight()-area.getWidth(),0);
        }
    };
    class Key final : public RevealKey {
    public:
        Key(const char* caption, const char* path, int iconSize, bool filled, bool disc)
            : RevealKey(juce::String::fromUTF8(caption)),size(iconSize),circle(disc) {
            glyph=makeGlyph(path,iconSize,filled);
            setTitle(juce::String::fromUTF8(caption));
        }
        void setPause(bool pause){
            if(pause==showPause)return;
            showPause=pause;setTitle(pause?"Pause":"Play");repaint();
        }
    private:
        static std::unique_ptr<juce::Drawable> makeGlyph(const char* path,int size,bool fill){
            const auto extent=juce::String(size);
            auto text="<svg xmlns=\"http://www.w3.org/2000/svg\" width=\""+extent+"\" height=\""+extent+
                "\" viewBox=\"0 0 24 24\" preserveAspectRatio=\"xMidYMid meet\" fill=\""+juce::String(fill?"#e2f5fb":"none")+
                "\" stroke=\""+juce::String(fill?"none":"#b3d0da")+
                "\" stroke-width=\"1.65\" stroke-linejoin=\"round\" stroke-linecap=\"round\">"+path+"</svg>";
            if(auto xml=juce::parseXML(text))return juce::Drawable::createFromSVG(*xml);
            return {};
        }
        void paintButton(juce::Graphics& g,bool hover,bool down) override {
            const auto box=getLocalBounds().toFloat().reduced(.5f);
            const auto radius=box.getHeight()/2.f;
            const bool active=isEnabled()&&(showPause||getToggleState());
            const bool optical=hover||hasKeyboardFocus(false);
            auto upper=juce::Colour(active?0xff2e7584:circle?0xff526a77:0xff223741);
            auto lower=juce::Colour(active?0xff22505f:circle?0xff2a414d:0xff15232b);
            if(optical&&isEnabled())upper=upper.brighter(.17f);
            if(down&&isEnabled())upper=upper.darker(.18f);
            if(circle||active||optical||down){
                const auto alpha=isEnabled()?1.f:.55f;
                g.setGradientFill(juce::ColourGradient(upper.withAlpha(alpha),box.getTopLeft(),
                    lower.withAlpha(alpha),box.getBottomLeft(),false));
                g.fillRoundedRectangle(box,radius);
                g.setColour(juce::Colour(active?0xffa4d5df:circle?0xff7996a3:0xff4c6875).withAlpha(alpha));
                g.drawRoundedRectangle(box.reduced(.4f),radius-.4f,1.f);
            }
            const float opacity=isEnabled()?1.f:.55f;
            const float x=(getWidth()-size)*.5f,y=(getHeight()-size)*.5f;
            if(showPause){
                static const auto pause=makeGlyph(
                    "<rect x=\"7\" y=\"5\" width=\"4\" height=\"14\" rx=\"1\"/><rect x=\"14\" y=\"5\" width=\"4\" height=\"14\" rx=\"1\"/>",19,true);
                if(pause)pause->drawAt(g,x,y,opacity);
            }else if(glyph)glyph->drawAt(g,x,y,opacity);
        }
        const int size;
        const bool circle;
        bool showPause=false;
        std::unique_ptr<juce::Drawable> glyph;
    };
    static std::unique_ptr<juce::Drawable> smallStrokeSvg(const char* path){
        const auto svg=juce::String(R"(<svg xmlns="http://www.w3.org/2000/svg" width="14" height="14" viewBox="0 0 24 24" preserveAspectRatio="xMidYMid meet" fill="none" stroke="#a2c5d1" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round">)")+path+"</svg>";
        if(auto xml=juce::parseXML(svg))return juce::Drawable::createFromSVG(*xml);
        return {};
    }
    class Chrome final : public juce::Component {
    public:
        void setCompact(bool next){if(compact!=next){compact=next;repaint();}}
        void paint(juce::Graphics& g) override {
            const auto seam=[&](int x){
                g.setColour(juce::Colour(0xff394850));g.drawVerticalLine(x,6.f,33.f);
            };
            seam(159);seam(compact?386:583);
            if(!compact){seam(753);seam(893);}
            auto options=juce::Rectangle<float>(compact?393.f:595.f,5.f,compact?69.f:142.f,29.f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff172329),options.getTopLeft(),
                                                  juce::Colour(0xff101a20),options.getBottomLeft(),false));
            g.fillRoundedRectangle(options,14.5f);
            g.setColour(juce::Colour(0xff425962));g.drawRoundedRectangle(options.reduced(.4f),14.f,1.f);
            static const auto music=smallStrokeSvg(R"(<path d="M9 18V5l12-2v13M9 18c0 2-3 3-4.5 2S3 17 5 16s4-1 4 2zm12-2c0 2-3 3-4.5 2S15 15 17 14s4-1 4 2z"/>)");
            if(music)music->drawAt(g,166.f,12.f,1.f);
            if(!compact){
                static const auto speaker=smallStrokeSvg(R"(<path d="M3 9v6h4l5 4V5L7 9H3zm13 0a4 4 0 0 1 0 6m3-9a8 8 0 0 1 0 12"/>)");
                if(speaker)speaker->drawAt(g,763.f,12.f,1.f);
            }
        }
    private:
        bool compact=false;
    };
    class SliderLook final : public NativePanelLook {
        int getSliderThumbRadius(juce::Slider&) override {return 6;}
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,juce::Slider::SliderStyle,
                              juce::Slider& slider) override {
            const float cy=y+h*.5f, left=float(x),right=std::max(left,float(x+w));
            const float thumb=juce::jlimit(left,right,pos);
            g.setColour(juce::Colour(0xff536e78));g.fillRoundedRectangle({left,cy-2.5f,right-left,5.f},2.5f);
            g.setColour(juce::Colour(slider.isEnabled()?0xff36cce5:0xff577381));
            g.fillRoundedRectangle({left,cy-2.5f,thumb-left,5.f},2.5f);
            g.setColour(juce::Colour(slider.isEnabled()?0xffd6f4fa:0xff81949c));g.fillEllipse(thumb-5.5f,cy-5.5f,11.f,11.f);
        }
    };
public:
    NativePlayerRibbon(){
        viewport.setViewedComponent(&content,false);viewport.setScrollBarsShown(false,true,false,true);viewport.setScrollBarThickness(5);
        viewport.getHorizontalScrollBar().setColour(juce::ScrollBar::thumbColourId,juce::Colour(0xff76868e));
        addAndMakeVisible(viewport);
        for(auto* c: {&previous,&play,&next,&stop,&loop,&mode,&queue,&add})content.addAndMakeVisible(*c);
        for(auto* c:{&open,&pads}){
            content.addAndMakeVisible(*c);c->setLookAndFeel(&buttons);panelRibbonGlass(*c);
            c->getProperties().set("armixGlassPill",true);c->getProperties().set("armixDesktopV6",true);
        }
        open.getProperties().set("armixRibbonIconLeading",true);
        openGlyph=smallStrokeSvg(R"(<path d="M14 3h7v7m0-7-11 11M21 14v7H3V3h7"/>)");
        if(openGlyph){openGlyph->setInterceptsMouseClicks(false,false);open.addAndMakeVisible(*openGlyph);openGlyph->setTopLeftPosition(12,8);}
        content.addAndMakeVisible(track);content.addAndMakeVisible(time);
        for(auto* c:{&track,&time}){
            c->setFont(juce::FontOptions(11.f));c->setColour(juce::Label::textColourId,juce::Colour(0xffbcd6e1));
            c->setInterceptsMouseClicks(false,false);
        }
        for(auto* c:{&seek,&volume}){
            content.addAndMakeVisible(*c);c->setSliderStyle(juce::Slider::LinearHorizontal);c->setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            c->setLookAndFeel(&sliders);c->setWantsKeyboardFocus(true);
        }
        seek.setTitle("Seek through song");volume.setTitle("Player level before channel effects");
        seek.setRange(0.,1.,.01);volume.setRange(0.,100.,1.);
        open.onClick=[this]{send("nativeAuxPlayer");};pads.onClick=[this]{send("nativeAuxSoundPad");};
        previous.onClick=[this]{if(previous.isEnabled())send("playerPlayNow",current-1);};
        play.onClick=[this]{if(play.isEnabled())send(playing?"playerPause":"playerPlay");};
        next.onClick=[this]{if(next.isEnabled())send("playerNext");};
        stop.onClick=[this]{if(stop.isEnabled())send("playerStop");};
        loop.onClick=[this]{if(loop.isEnabled())send("playerLoopToggle",!loopOn);};
        mode.onClick=[this]{if(mode.isEnabled())send("playerPlaybackMode",!autoNext);};
        queue.onClick=[this]{if(queue.isEnabled())send("nativeAuxPlayerQueue");};
        add.onClick=[this]{if(add.isEnabled())send("playerAdd");};
        seek.onDragStart=[this]{seekDragging=true;startGeneration=generation;};
        seek.onDragEnd=[this]{
            const auto requested=seek.getValue();
            const bool valid=seekDragging&&seek.isEnabled()&&startGeneration.isNotEmpty()&&startGeneration==generation;
            seekDragging=false;startGeneration.clear();
            if(valid)send("playerSeek",requested);
            sync();
        };
        seek.onValueChange=[this]{if(!syncing&&!seekDragging&&!seek.isMouseButtonDown()&&seek.isEnabled())send("playerSeek",seek.getValue());};
        volume.onDragStart=[this]{volumeDragging=true;lastLevelSent=-1.;lastLevelMs=0;};
        volume.onDragEnd=[this]{
            const bool valid=volumeDragging&&volume.isEnabled();volumeDragging=false;
            if(valid&&!juce::approximatelyEqual(lastLevelSent,volume.getValue()))send("playerVolume",volume.getValue());
            sync();
        };
        volume.onValueChange=[this]{
            if(syncing||!volume.isEnabled())return;
            const auto now=juce::Time::getMillisecondCounter();
            if(!volumeDragging||now-lastLevelMs>=32){
                lastLevelMs=now;lastLevelSent=volume.getValue();send("playerVolume",lastLevelSent);
            }
        };
        sync();
    }
    ~NativePlayerRibbon() override {
        viewport.setViewedComponent(nullptr);for(auto* c:{&seek,&volume})c->setLookAndFeel(nullptr);
        for(auto* c:{&open,&pads})c->setLookAndFeel(nullptr);
    }
    std::function<void(juce::var)> dispatch;
    void setActive(bool active){
        if(active==activeView)return;
        activeView=active;setVisible(active);
        // A tab change, reshow, or new session must not reuse a stale slider gesture.
        ready=false;playing=false;pending=false;trackCount=0;current=-1;duration=position=0;
        generation.clear();startGeneration.clear();seekDragging=volumeDragging=false;song.clear();
        loopOn=autoNext=busy=false;level=50;
        sync();
    }
    bool active()const noexcept{return activeView;}
    void receive(const juce::var& snapshot){
        if(!activeView)return;
        const auto t=snapshot.getProperty("transport",{});
        ready=snapshot.getProperty("schema",{})==juce::var("arsonmix.player.v1")&&t.isObject()
            &&snapshot.getProperty("trackCount",{}).isInt();
        trackCount=ready?juce::jmax(0,int(snapshot.getProperty("trackCount",0))):0;
        current=ready?int(snapshot.getProperty("current",-1)):-1;
        playing=ready&&t.getProperty("state",{})==juce::var("PLAYING");
        pending=ready&&(int(snapshot.getProperty("pending",-1))>=0||bool(t.getProperty("transitionPending",false))
            ||bool(t.getProperty("crossfading",false))||t.getProperty("state",{})==juce::var("PREPARING"));
        loopOn=ready&&bool(snapshot.getProperty("loopAB",false));
        autoNext=ready&&bool(snapshot.getProperty("autoNext",false));busy=ready&&bool(snapshot.getProperty("libraryBusy",false));
        const auto number=[&](const char* key,double fallback){const auto v=double(t.getProperty(key,fallback));return ready&&std::isfinite(v)?v:fallback;};
        duration=juce::jmax(0.,number("durationSeconds",0.));position=juce::jlimit(0.,duration,number("currentSeconds",0.));
        level=juce::jlimit(0.,100.,number("volumePercent",50.));
        generation=ready?t.getProperty("generation",{}).toString():juce::String{};
        song=ready?t.getProperty("title",{}).toString().substring(0,160):juce::String{};
        sync();
    }
    void resized() override {
        const bool compact=getWidth()<850;
        const auto bodyWidth=compact?648:1088;
        content.setCompact(compact);
        viewport.setBounds(getLocalBounds());
        content.setSize(std::max(bodyWidth,getWidth()),getHeight()-(getWidth()<bodyWidth?5:0));
        previous.setBounds(16,5,28,28);play.setBounds(51,3,32,32);next.setBounds(90,5,28,28);stop.setBounds(125,8,22,22);
        track.setBounds(184,6,compact?59:109,26);time.setBounds(compact?240:293,6,84,26);
        seek.setBounds(compact?310:380,7,compact?75:195,24);
        loop.setBounds(compact?398:600,8,29,23);mode.setBounds(compact?429:631,8,29,23);
        queue.setVisible(!compact);queue.setBounds(671,8,29,23);
        add.setVisible(!compact);add.setBounds(702,8,29,23);
        volume.setVisible(!compact);volume.setBounds(782,7,102,24);
        open.setBounds(compact?462:903,4,108,30);pads.setBounds(compact?576:1019,6,69,27);
    }
    void paint(juce::Graphics& g) override {armix::ribbon_glass::drawDesktopRibbon(g,getLocalBounds());}
private:
    static juce::String clock(double seconds){
        const int s=int(std::clamp(seconds,0.,359999.));
        return juce::String(s/60).paddedLeft('0',2)+":"+juce::String(s%60).paddedLeft('0',2);
    }
    void sync(){
        juce::ScopedValueSetter<bool> guard(syncing,true);
        const bool can=activeView&&ready, has=can&&trackCount>0, settled=!pending;
        play.setPause(playing);play.setEnabled(can&&(playing||(has&&settled)));
        previous.setEnabled(has&&settled&&current>0&&current<trackCount);
        next.setEnabled(has&&settled);stop.setEnabled(can);
        loop.setEnabled(has&&settled);mode.setEnabled(can&&settled);queue.setEnabled(can);add.setEnabled(can&&!busy);
        loop.setToggleState(loopOn,juce::dontSendNotification);mode.setToggleState(autoNext,juce::dontSendNotification);
        seek.setEnabled(can&&settled&&duration>0.&&generation.isNotEmpty());volume.setEnabled(can);
        if(!seekDragging&&!seek.isMouseButtonDown()){
            if(!juce::approximatelyEqual(seek.getMaximum(),std::max(.01,duration)))seek.setRange(0.,std::max(.01,duration),.01);
            seek.setValue(position,juce::dontSendNotification);
        }
        if(!volumeDragging&&!volume.isMouseButtonDown())volume.setValue(level,juce::dontSendNotification);
        track.setText(song.isEmpty()?"No music loaded":song,juce::dontSendNotification);
        time.setText(clock(position)+" / "+clock(duration),juce::dontSendNotification);
    }
    void send(const char* action,const juce::var& value={}){
        if(activeView&&dispatch){auto q=auxiliaryCommand(action);q.getDynamicObject()->setProperty("value",value);dispatch(q);}
    }
    NativePanelLook buttons;
    SliderLook sliders;
    Chrome content;
    juce::Viewport viewport;
    Key previous{"Previous song",R"(<rect x="4" y="5" width="3" height="14" rx="1"/><path d="M20 5 9 12l11 7z"/>)",16,true,true};
    Key play{"Play",R"(<path d="M8 5v14l12-7z"/>)",19,true,true};
    Key next{"Next song",R"(<rect x="17" y="5" width="3" height="14" rx="1"/><path d="M4 5l11 7-11 7z"/>)",16,true,true};
    Key stop{"Stop Player",R"(<rect x="5" y="5" width="14" height="14" rx="2"/>)",12,true,true};
    Key loop{"Loop A–B",R"(<path d="m17 3 4 4-4 4m4-4H8a5 5 0 0 0-5 5m4 9-4-4 4-4m-4 4h13a5 5 0 0 0 5-5"/>)",15,false,false};
    Key mode{"Playback mode",R"(<path d="m17 3 4 4-4 4m4-4H8a5 5 0 0 0-5 5m4 9-4-4 4-4m-4 4h13a5 5 0 0 0 5-5"/><path d="M10 12h4"/>)",15,false,false};
    Key queue{"Queue",R"(<path d="M3 5h17M3 10h17M3 15h10m3 0 5 3-5 3z"/>)",15,false,false};
    Key add{"Open audio files",R"(<path d="M3 6h7l2 2h9v11H3z"/>)",15,false,false};
    RevealKey open{"Open Player"},pads{"SoundPad"};
    std::unique_ptr<juce::Drawable> openGlyph;
    juce::Label track,time;
    juce::Slider seek,volume;
    bool activeView=false,ready=false,playing=false,pending=false,loopOn=false,autoNext=false,busy=false;
    bool syncing=false,seekDragging=false,volumeDragging=false;
    int trackCount=0,current=-1;
    double duration=0,position=0,level=50,lastLevelSent=-1.;
    juce::uint32 lastLevelMs=0;
    juce::String generation,startGeneration,song;
};
} // namespace armix::native_mixer
