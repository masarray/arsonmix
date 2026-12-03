// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "MixerLayoutModel.h"
#include <functional>

namespace armix::native_mixer {
// Message-thread presentation of a single *accepted* channel or EdgeId context.
// Host validates identity/epoch and ACK + snapshot before invoking setAccepted.
// No session mutation or audio thread access in this component.
struct FaderProjection {
    std::uint64_t channel=0, edge=0;
    float db=-60, meterLeft=-60, meterRight=-60;
    bool stereo=false, main=false, available=false, clip=false, readable=false;
    juce::Colour accent{0xff72bbcc};
};
struct FaderIntent {
    std::uint64_t channel,edge;
    float db;
    bool final;
};
class NativeFaderPanel final : public juce::Component {
public:
    explicit NativeFaderPanel(const HardwareArtwork& resources):art(resources) {
        setWantsKeyboardFocus(true);
        setTitle("Channel fader");
        setOpaque(true);
    }
    // Rebinding cancels the previous gesture. Meter-only updates do not cancel it.
    void setAccepted(FaderProjection next) {
        const bool wasDragging=dragging;
        if(next.channel==0)next.available=false;
        if(!std::isfinite(next.meterLeft))next.meterLeft=-60;
        if(!std::isfinite(next.meterRight))next.meterRight=-60;
        next.meterLeft=std::clamp(next.meterLeft,-60.0f,0.0f);
        next.meterRight=std::clamp(next.meterRight,-60.0f,0.0f);
        if(next.channel!=state.channel||next.edge!=state.edge||next.main!=state.main||!next.available)
            cancelGesture();
        if(!std::isfinite(next.db)) {next.db=-60;next.available=false;cancelGesture();}
        next.db=std::clamp(next.db,-60.0f,next.edge?6.0f:12.0f);
        const auto old=state;
        const bool staticChange=old.main!=next.main||old.stereo!=next.stereo||old.accent!=next.accent||old.edge!=next.edge;
        state=next;
        if(staticChange){invalidateDeck();repaint();}
        else {
            if(old.db!=state.db||old.available!=state.available||old.readable!=state.readable||(wasDragging&&!dragging)){repaint(faderDirty());repaint(0,0,getWidth(),43);}
            if(old.meterLeft!=state.meterLeft||old.meterRight!=state.meterRight) repaint(meterDirty());
            if(old.clip!=state.clip) repaint(getWidth()-30,12,24,21);
        }
    }
    std::function<void(FaderIntent)> onIntent;
    void resized() override {cancelGesture();invalidateDeck();}
    void focusLost(FocusChangeType) override {cancelGesture();repaint(faderDirty());repaint(0,0,getWidth(),43);}
    void visibilityChanged() override {if(!isShowing())cancelGesture();}
    void paint(juce::Graphics& g) override {
        // Rebuild only on geometry/material/context changes, never on telemetry.
        if(!deck.isValid()) buildDeck();
        g.setOpacity(1.0f);
        if(deck.isValid())g.drawImageAt(deck,0,0);
        else g.fillAll(juce::Colour(0xff282b2e));
        const auto b=travel();
        if(b.getHeight()<=0||getWidth()<100||getHeight()<130)return;
        const float shown=dragging?draft:state.db;
        const float y=b.getY()+b.getHeight()*(1-faderPercent(shown,state.edge!=0)/100);
        g.setColour(state.accent.withAlpha(0.47f));
        g.fillRect(juce::Rectangle<float>(b.getCentreX()-1.5f,y,3,b.getBottom()-y));
        g.setOpacity(1.0f);
        art.drawImage(g,art.cap(state.main),{b.getCentreX()-13.5f,y-27,27,54});
        g.setColour(state.available?(state.main?juce::Colour(0xffddc1a1):juce::Colour(0xff79d3e3)):juce::Colour(0xff7c8589));
        g.setFont(juce::FontOptions(15.0f));
        g.drawText((state.available||state.readable)?juce::String(shown,1)+" dB":"-- dB",5,6,getWidth()-35,31,juce::Justification::centred);
        g.setColour(state.clip?juce::Colour(0xffd54b42):juce::Colour(0xff57332e));
        g.drawRect(getWidth()-30,12,24,21,1);
        g.setFont(juce::FontOptions(9.0f));
        g.drawText("CLIP",getWidth()-30,12,24,21,juce::Justification::centred);
        drawMeter(g,state.meterLeft,0);
        if(state.stereo)drawMeter(g,state.meterRight,1);
        if(hasKeyboardFocus(true)){g.setColour(juce::Colour(0xff9eddec));g.drawRect(getLocalBounds().reduced(1),1);}
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if(!state.available||!state.channel||!e.mods.isLeftButtonDown()||!travel().expanded(8,27).contains(e.position))return;
        dragging=true;latched=false;draft=state.db;grabKeyboardFocus();
        updateDraft(e,false);
    }
    void mouseDrag(const juce::MouseEvent& e) override {if(dragging)updateDraft(e,false);}
    void mouseUp(const juce::MouseEvent& e) override {
        if(!dragging)return;
        juce::Component::SafePointer<NativeFaderPanel> safe(this);
        updateDraft(e,true);
        if(safe==nullptr)return;
        cancelGesture();repaint(faderDirty());repaint(0,0,getWidth(),43);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if(key==juce::KeyPress::escapeKey){cancelGesture();repaint(faderDirty());repaint(0,0,getWidth(),43);return true;}
        if(!state.available||!state.channel)return false;
        if(key==juce::KeyPress::upKey||key==juce::KeyPress::downKey){
            auto callback=onIntent;
            if(callback)callback({state.channel,state.edge,std::clamp(state.db+(key==juce::KeyPress::upKey?0.1f:-0.1f),-60.0f,state.edge?6.0f:10.0f),true});
            return true;
        }
        return false;
    }
    juce::Rectangle<float> travel() const noexcept {
        return {float(getWidth()-70),70,32,float(std::max(0,getHeight()-103))};
    }
    // Accessible host can use this for cancellation on scene/context switch.
    void cancelGesture() noexcept {dragging=false;latched=false;}
private:
    const HardwareArtwork& art;
    FaderProjection state;
    juce::Image deck;
    float draft=-60;
    bool dragging=false,latched=false;
    void invalidateDeck(){deck={};}
    juce::Rectangle<int> faderDirty() const {return {std::max(0,getWidth()-78),0,std::min(78,getWidth()),getHeight()};}
    juce::Rectangle<int> meterDirty() const {return {3,43,std::max(0,getWidth()-78),std::max(0,getHeight()-49)};}
    void updateDraft(const juce::MouseEvent& e,bool final) {
        const auto b=travel();
        if(b.isEmpty())return;
        const float next=dragFader(e.position.y-b.getY(),b.getHeight(),state.edge!=0,e.mods.isAltDown(),latched);
        if(next!=draft||final){
            draft=next;
            // Interactive movement is local presentation. Final command is never
            // discarded; host may coalesce non-final commands by identity.
            repaint(faderDirty());repaint(0,0,getWidth(),43);
            auto callback=onIntent;
            if(callback)callback({state.channel,state.edge,draft,final});
        }
    }
    void buildDeck() {
        const int w=getWidth(),h=getHeight();
        // Bounded one image per *visible* panel. A very large unqualified host size
        // falls back to solid fill, rather than allocating unbounded memory.
        if(w<100||h<130||w>512||h>2048)return;
        deck=juce::Image(juce::Image::RGB,w,h,true);
        juce::Graphics g(deck);
        art.drawFaderMetal(g,getLocalBounds());
        const auto b=travel();
        auto pocket=b.expanded(0,27);
        art.drawFaderPocket(g,pocket);
        g.setColour(juce::Colour(0xff080e12));g.fillRect(b.withSizeKeepingCentre(5,b.getHeight()));
        g.setColour(juce::Colour(0xff090c0e));g.fillRoundedRectangle(juce::Rectangle<float>(3,6,float(w-6),31),2);
        const juce::Rectangle<float> lens(4,43,float(w-82),float(h-49));
        g.setColour(juce::Colour(0xff061219));g.fillRoundedRectangle(lens,3);
        g.setColour(juce::Colour(0xff111f27));g.drawRoundedRectangle(lens.reduced(.5f),3,1);
        const int bottom=meterBottom(),rows=meterRows();
        for(int lane=0;lane<(state.stereo?2:1);++lane){
            const int x=meterX(lane);
            g.setColour(juce::Colour(0xff02080d));g.fillRect(x-1,bottom-rows*14-1,8,rows*14+2);
            g.setColour(juce::Colour(0xff26343b));
            for(int i=0;i<rows;++i)g.fillRect(x,bottom-(i+1)*14,6,12);
        }
        g.setFont(juce::FontOptions(9.0f));
        const float scaleX=lens.getRight()-25;
        for(int db=0;db>=-60;db-=6){
            const int y=int(std::round(bottom-(1.0f+float(db)/60)*rows*14));
            const bool major=db%12==0;
            g.setColour(juce::Colour(major?0xff9ab5c0:0xff526875));
            g.drawHorizontalLine(y,scaleX,scaleX+(major?5:3));
            if(major)g.drawText(juce::String(db),int(scaleX+6),y-5,18,10,juce::Justification::centredRight);
        }
        g.setFont(juce::FontOptions(9.0f));
        for(float db:faderDb){
            if(state.edge&&db==10)continue;
            const float y=b.getY()+b.getHeight()*(1-faderPercent(db,state.edge!=0)/100);
            g.setColour(juce::Colour(0xffa6c0cc));
            g.drawHorizontalLine(int(std::round(y)),b.getRight()+5,b.getRight()+(db==0?14:10));
            if(db!=6&&db!=-6)g.drawText((db>0?juce::String("+"):juce::String())+juce::String(int(db)),int(b.getRight()+10),int(y)-6,22,12,juce::Justification::centredRight);
        }
    }
    int meterBottom() const noexcept{return getHeight()-15;}
    int meterRows() const noexcept{return std::max(1,(meterBottom()-60)/14);}
    int meterX(int lane) const noexcept{return state.stereo?10+lane*12:19;}
    void drawMeter(juce::Graphics& g,float db,int lane) const {
        const int bottom=meterBottom(),rows=meterRows();
        const int lit=meterSteps(db,rows),x=meterX(lane);
        for(int i=0;i<lit;++i){
            const float ratio=float(i)/float(std::max(1,rows-1));
            const auto green=juce::Colour(0xff39ed79),yellow=juce::Colour(0xffffce26),red=juce::Colour(0xfff74635);
            g.setColour(ratio<.72f?green:ratio<.92f?yellow:red);
            g.fillRect(x,bottom-(i+1)*14,6,12);
        }
    }
};
}
