// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "../EmbeddedInterLookAndFeel.h"
#include "MixerLayoutModel.h"
#include <array>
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
    std::uint64_t meterEpoch=0,meterWorkspace=0,roster=0;
    bool authorized=false,inFlight=false,logicalOnly=false;
};
struct FaderIntent {
    std::uint64_t channel,edge;
    float db;
    bool final;
};
class NativeFaderPanel final : public juce::Component,private juce::Timer {
public:
    explicit NativeFaderPanel(const HardwareArtwork& resources):art(resources) {
        setWantsKeyboardFocus(true);
        setTitle("Channel fader");
        setOpaque(true);
        clipReset.setComponentID("mixer.fader.clip-reset");
        clipReset.setTitle("Reset channel clip indicator");
        clipReset.setWantsKeyboardFocus(true);
        clipReset.onClick=[this]{
            if(!clipLatched)return;
            clipLatched=false;
            clipReset.setToggleState(false,juce::dontSendNotification);
            repaint(meterClipDirty());
        };
        addAndMakeVisible(clipReset);
    }
    // Rebinding cancels the previous gesture. Meter-only updates do not cancel it.
    void setAccepted(FaderProjection next,double now=juce::Time::getMillisecondCounterHiRes()) {
        const auto previousFace=displayedDb();
        if(next.channel==0)next.available=false;
        if(!std::isfinite(next.meterLeft))next.meterLeft=-60;
        if(!std::isfinite(next.meterRight))next.meterRight=-60;
        next.meterLeft=std::clamp(next.meterLeft,-60.0f,0.0f);
        next.meterRight=std::clamp(next.meterRight,-60.0f,0.0f);
        if(next.channel!=state.channel||next.edge!=state.edge||next.main!=state.main||
           next.meterEpoch!=state.meterEpoch||next.meterWorkspace!=state.meterWorkspace||
           next.roster!=state.roster||next.logicalOnly!=state.logicalOnly||
           (!next.available&&!next.authorized))cancelGesture();
        // The bank tracks this exact ChannelId/EdgeId in its queue and ACK
        // gate. An unrelated FX/pan/route request cannot hold the fader face.
        if(awaiting&&!next.inFlight)finishPreview();
        if(!std::isfinite(next.db)) {next.db=-60;next.available=false;cancelGesture();}
        next.db=std::clamp(next.db,-60.0f,next.edge?6.0f:12.0f);
        const auto old=state;
        const bool resetMeter=old.channel!=next.channel||old.stereo!=next.stereo||old.main!=next.main||
            old.meterEpoch!=next.meterEpoch||old.meterWorkspace!=next.meterWorkspace||old.logicalOnly!=next.logicalOnly;
        const auto wasLatched=clipLatched;
        if(resetMeter||next.logicalOnly||!next.channel)clipLatched=false;
        if(!next.logicalOnly&&next.channel&&next.clip&&(resetMeter||!old.clip))clipLatched=true;
        clipReset.setEnabled(bool(next.channel)&&!next.logicalOnly);
        clipReset.setMainFace(next.main);
        if(wasLatched!=clipLatched)clipReset.setToggleState(clipLatched,juce::dontSendNotification);
        const bool staticChange=old.main!=next.main||old.stereo!=next.stereo||old.accent!=next.accent||old.edge!=next.edge;
        state=next;
        const bool meterChanged=updateMeters(now,resetMeter);
        if(staticChange){invalidateDeck();repaint();}
        else {
            if(previousFace!=displayedDb()||(old.available||old.authorized)!=(state.available||state.authorized)||
               old.readable!=state.readable)repaintFace();
            if(meterChanged)repaint(meterDirty());
            if(wasLatched!=clipLatched)repaint(meterClipDirty());
        }
    }
    std::function<void(FaderIntent)> onIntent;
    std::function<void()> onFocus;
    float displayedDb()const noexcept{return dragging||awaiting?draft:state.db;}
    // Called from the existing message-thread refresh. With settled LEDs
    // there is no work; no reprojection, state reads or repaint at idle.
    void advanceMeterHold(){
        if(meters[0].held==meters[0].live&&meters[1].held==meters[1].live)return;
        if(updateMeters(juce::Time::getMillisecondCounterHiRes(),false))repaint(meterDirty());
    }
    void resized() override {
        clipReset.setBounds(getWidth()-32,12,25,21);
        cancelGesture();invalidateDeck();
        if(rowsForMeter()!=meterRows){updateMeters(juce::Time::getMillisecondCounterHiRes(),true);repaint(meterDirty());}
    }
    void focusGained(FocusChangeType) override {if(onFocus)onFocus();}
    void focusLost(FocusChangeType) override {if(dragging){cancelGesture();repaintFace();}}
    void visibilityChanged() override {if(!isShowing())cancelGesture();}
    void paint(juce::Graphics& g) override {
        // Rebuild only on geometry/material/context changes, never on telemetry.
        if(!deck.isValid()) buildDeck();
        g.setOpacity(1.0f);
        if(deck.isValid())g.drawImageAt(deck,0,0);
        else g.fillAll(juce::Colour(0xff282b2e));
        const auto b=travel();
        if(b.getHeight()<=0||getWidth()<100||getHeight()<130)return;
        const float shown=displayedDb();
        const float y=b.getY()+b.getHeight()*(1-faderPercent(shown,state.edge!=0)/100);
        // Meter-only and readout-only invalidations do not build gradients.
        if(g.clipRegionIntersects(b.expanded(3.f,27.f).getSmallestIntegerContainer())){
            drawFaderSlotLight(g,b,y);
            juce::Graphics::ScopedSaveState wellClip(g);
            // The moving shadow belongs to the recess, not the dB ruler.
            g.reduceClipRegion(b.expanded(3.f,27.f).getSmallestIntegerContainer());
            art.drawFaderCap(g,{b.getCentreX(),y},state.main);
        }
        const juce::Rectangle<int> readout(5,6,getWidth()-35,31);
        if(g.clipRegionIntersects(readout)){
            const bool readable=state.available||state.authorized||state.readable;
            const auto colour=juce::Colour(!readable?0xff7c8589:state.main?0xffddc1a1:0xff98e6f5);
            const auto text=readable?juce::String(shown,1)+" dB":"-- dB";
            const auto just=juce::Justification::centred;
            g.setFont(readoutFont());
            g.setColour(colour);g.drawText(text,readout,just);
        }
        drawClipLamps(g);
        drawMeter(g,0);
        if(state.stereo)drawMeter(g,1);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if(!state.available||!state.channel||!e.mods.isLeftButtonDown()||!travel().expanded(8,27).contains(e.position))return;
        if(e.getNumberOfClicks()>1)return; // Reset once on the double-click, not another rail jump.
        const auto shown=displayedDb();finishPreview();dragging=true;latched=false;draft=shown;
        if(isShowing())grabKeyboardFocus();
        updateDraft(e,false);
    }
    void mouseDrag(const juce::MouseEvent& e) override {if(dragging)updateDraft(e,false);}
    void mouseUp(const juce::MouseEvent& e) override {
        if(!dragging)return;
        // Keep the last dragged position through the final correlated ACK
        // and subsequent readback, rather than flashing the old accepted dB.
        dragging=false;awaiting=bool(onIntent);
        if(awaiting)startTimer(2500);
        updateDraft(e,true);
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if(!state.available||!state.channel||!e.mods.isLeftButtonDown()||
           e.mouseWasDraggedSinceMouseDown()||!travel().expanded(8,27).contains(e.position))return;
        cancelGesture();
        if(auto callback=onIntent){
            draft=0.f;awaiting=true;startTimer(2500);
            repaintFace();
            callback({state.channel,state.edge,0.f,true});
        }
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
        const auto columns=levelFaderColumns(getWidth());
        return {float(columns.faderX),70,float(columns.faderWidth),float(std::max(0,getHeight()-103))};
    }
    // Accessible host can use this for cancellation on scene/context switch.
    void cancelGesture() noexcept {dragging=false;latched=false;finishPreview();}
private:
    class ClipReset final:public juce::Button{
    public:
        ClipReset():juce::Button("CLIP"){setToggleable(true);setClickingTogglesState(false);}
        void setMainFace(bool main){if(mainFace!=main){mainFace=main;repaint();}}
    private:
        bool mainFace=false;
        void paintButton(juce::Graphics& g,bool hovered,bool down) override {
            const auto b=getLocalBounds().toFloat().reduced(.5f);
            const bool clip=getToggleState();
            const auto base=juce::Colour(clip?0xffe8473a:0xff281916);
            g.setColour(down?base.darker(.18f):hovered?base.brighter(.12f):base);
            g.fillRoundedRectangle(b,2.f);
            g.setColour(juce::Colour(clip?0xffff8c7b:mainFace?0xff96664c:0xff57332e));
            g.drawRoundedRectangle(b,2.f,1.f);
            g.setColour(juce::Colour(clip?0xfff9efeb:0xffb97f70));
            g.setFont(juce::FontOptions(9.f));
            g.drawText("CLIP",b,juce::Justification::centred);
            if(hasKeyboardFocus(false)){
                const auto c=b.getCentre();
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x3a9de6f3),c,
                    juce::Colours::transparentBlack,c.translated(b.getWidth()*.55f,0),true));
                g.fillRoundedRectangle(b.reduced(1.f),1.5f);
            }
        }
    } clipReset;
    bool clipLatched=false;
    const HardwareArtwork& art;
    FaderProjection state;
    juce::Image deck,meterRamp,meterGrille;
    // Approved /preview/ V51, mixer-meter-display.css + paintMeter. All
    // positions are logical pixels; the overlay never moves with the signal.
    static constexpr int meterPitch=14,meterCell=12,meterWidth=6,laneWidth=10;
    static constexpr int boxY=43,opticalShift=1,meterTop=boxY+19+opticalShift;
    struct MeterFace {
        int live=0,held=0;
        double until=0,lastRelease=0;
    };
    std::array<MeterFace,2> meters{};
    int meterRows=0;
    bool updateMeters(double now,bool reset) noexcept {
        meterRows=rowsForMeter();
        bool changed=false;
        for(std::size_t i=0;i<meters.size();++i){
            auto& face=meters[i];
            const auto old=face;
            const int level=state.channel&&(i==0||state.stereo)
                ?meterSteps(i==0?state.meterLeft:state.meterRight,meterRows):0;
            if(reset)face={};
            face.live=level;
            if(level>face.held){
                face.held=level;face.until=now+850;face.lastRelease=now;
            }else if(face.held>level&&now>face.until){
                const auto elapsed=(now-std::max(face.until,face.lastRelease))/120;
                const auto released=static_cast<int>(std::min(double(face.held-level),elapsed));
                if(released>0){face.held-=released;face.lastRelease=now;}
            }
            changed=changed||face.live!=old.live||face.held!=old.held;
        }
        return changed;
    }
    float draft=-60;
    bool dragging=false,latched=false,awaiting=false;
    void repaintFace(){repaint(faderDirty());repaint(0,0,getWidth(),43);}
    void finishPreview()noexcept{if(awaiting){awaiting=false;stopTimer();}}
    void timerCallback()override{finishPreview();repaintFace();}
    void invalidateDeck(){deck={};meterRamp={};meterGrille={};}
    juce::Rectangle<int> faderDirty() const {
        const int x=std::max(0,levelFaderColumns(getWidth()).faderX-12);
        return {x,0,std::max(0,getWidth()-x),getHeight()};
    }
    juce::Rectangle<int> meterDirty() const {
        const auto columns=levelFaderColumns(getWidth());
        return {columns.meterX,boxY,columns.meterWidth,std::max(0,getHeight()-boxY-2)};
    }
    void updateDraft(const juce::MouseEvent& e,bool final) {
        const auto b=travel();
        if(b.isEmpty())return;
        const float next=dragFader(e.position.y-b.getY(),b.getHeight(),state.edge!=0,e.mods.isAltDown(),latched);
        if(final)latched=false;
        if(next!=draft||final){
            draft=next;
            // Interactive movement is local presentation. Final command is never
            // discarded; host may coalesce non-final commands by identity.
            repaint(faderDirty());repaint(0,0,getWidth(),43);
            auto callback=onIntent;
            if(callback)callback({state.channel,state.edge,draft,final});
        }
    }
    static void drawFaderSlotWalls(juce::Graphics& g,juce::Rectangle<float> slot) {
        g.setColour(juce::Colour(0x3a80939d));g.fillRect(slot.withWidth(1.f));
        g.setColour(juce::Colour(0xff020508));g.fillRect(slot.withLeft(slot.getRight()-1.f));
    }
    void drawFaderSlotLight(juce::Graphics& g,juce::Rectangle<float> travel,float capY)const{
        // Approved WebView fader-box::after: one machined slot, dark above
        // the cap, channel tint below, and a smooth roll-off at the foot.
        const auto slot=travel.withSizeKeepingCentre(5.f,travel.getHeight()).withTop(capY);
        if(slot.getHeight()<=1.f)return;
        const float knee=travel.getY()+.85f*travel.getHeight();
        const auto foot=juce::Colour(0xff0a222e);
        const auto low=juce::Colour(0xff174354);
        const auto light=state.accent.interpolatedWith(juce::Colour(0xff164959),.44f);
        const auto start=capY<knee?light:low.interpolatedWith(foot,
            juce::jlimit(0.f,1.f,(capY-knee)/(travel.getBottom()-knee)));
        juce::ColourGradient gradient(start,slot.getTopLeft(),foot,slot.getBottomLeft(),false);
        if(knee>capY)gradient.addColour((knee-capY)/slot.getHeight(),low);
        g.setGradientFill(gradient);g.fillRect(slot);
        drawFaderSlotWalls(g,slot);
    }
    void buildDeck() {
        const int w=getWidth(),h=getHeight();
        // Bounded one image per *visible* panel. A very large unqualified host size
        // falls back to solid fill, rather than allocating unbounded memory.
        if(w<100||h<130||w>512||h>2048)return;
        deck=juce::Image(juce::Image::RGB,w,h,true);
        juce::Graphics g(deck);
        art.drawFaderDeck(g,getLocalBounds());
        const auto b=travel();
        auto pocket=b.expanded(0,27);
        art.drawFaderPocket(g,pocket);
        const auto slot=b.withSizeKeepingCentre(5,b.getHeight());
        g.setColour(juce::Colour(0xff030a10));g.fillRect(slot);
        drawFaderSlotWalls(g,slot);
        g.setColour(juce::Colour(0xff090c0e));g.fillRoundedRectangle(juce::Rectangle<float>(3,6,float(w-6),31),2);
        buildMeterArtwork(g);
        const auto columns=levelFaderColumns(w);
        const auto scale=faderScaleLegend(columns,w);
        for(float db:faderDb){
            if(state.edge&&db==10)continue;
            const float y=b.getY()+b.getHeight()*(1-faderPercent(db,state.edge!=0)/100);
            const auto rowY=juce::roundToInt(y);
            const bool major=db!=-6&&(db!=6||state.edge),unity=db==0;
            g.setColour(juce::Colour(unity?0xffa6c0cc:major?0xffa6c0cc:0xff7494a3));
            g.fillRect(scale.tickX,rowY,unity?scale.accentTick:major?scale.majorTick:2,1);
            if(major){
                g.setFont(scaleFont());
                g.setColour(juce::Colour(unity?0xfff0fbff:0xffd3e2e9));
                const auto text=(db>0?juce::String("+"):juce::String())+juce::String(int(db));
                drawScaleLabel(g,text,scale,rowY);
            }
        }
    }
    static const juce::Font& readoutFont(){
        static const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,false,true);
        return font;
    }
    static const juce::Font& scaleFont(){
        // Semibold keeps 8–10px numbers legible with JUCE's grayscale
        // antialiasing, without copying ClearType's coloured fringes.
        static const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f,true,true);
        return font;
    }
    static void drawScaleLabel(juce::Graphics& g,const juce::String& text,ScaleLegend scale,int row){
        if(scale.labelRight<=scale.labelX)return;
        g.drawFittedText(text,scale.labelX,row-5,scale.labelRight-scale.labelX,11,
                        juce::Justification::centredRight,1,.6f);
    }
    // A fill whose bottom edge touches a one-pixel tick would end on
    // the prior raster row. Lower the full stack while keeping the ruler fixed.
    // Figma 37:4108 uses a 310px lens, 19px top inset and a 277px
    // aperture in the 359px deck. Keep the owner's one-pixel optical
    // offset so the last lit pixel meets, rather than precedes, -60.
    int meterBottom() const noexcept{return getHeight()-20+opticalShift;}
    int meterHeight() const noexcept{return std::max(0,meterBottom()-meterTop);}
    int rowsForMeter() const noexcept{return meterHeight()/meterPitch;}
    int meterX(int lane) const noexcept {
        // Center the mono lane or the 10 + 3 + 10 stereo bank in the well.
        const auto columns=levelFaderColumns(getWidth());
        const int center=state.stereo?(columns.wellWidth-2*laneWidth-3+1)/2+lane*(laneWidth+3)
                                     :(columns.wellWidth-laneWidth)/2;
        return columns.meterX+1+center;
    }
    juce::Rectangle<int> meterClipDirty() const {
        return {meterX(0),boxY+8,state.stereo?2*laneWidth+3:laneWidth,8};
    }
    void drawClipLamps(juce::Graphics& g) const {
        // Same one or two recessed lamps as the assembled /preview/.
        // Keep the stationary portrait LED overlay and peak hold independent.
        for(int lane=0;lane<(state.stereo?2:1);++lane){
            const auto b=juce::Rectangle<float>(float(meterX(lane)),float(boxY+8),float(laneWidth),7.f);
            const auto top=juce::Colour(clipLatched?0xffff9c8a:0xff441b1b);
            const auto bottom=juce::Colour(clipLatched?0xffa71019:0xff1d1113);
            juce::ColourGradient tint(top,b.getTopLeft(),bottom,b.getBottomLeft(),false);
            if(clipLatched)tint.addColour(.55,juce::Colour(0xfff2372f));
            g.setGradientFill(tint);g.fillRoundedRectangle(b,1.f);
            g.setColour(juce::Colour(clipLatched?0xffff8575:0xff58332f));
            g.drawRoundedRectangle(b.reduced(.5f),.75f,1.f);
        }
    }
    void buildMeterArtwork(juce::Graphics& g) {
        const int height=meterHeight(),bottom=meterBottom();
        const auto columns=levelFaderColumns(getWidth());
        const juce::Rectangle<float> lens(float(columns.meterX),float(boxY),float(columns.meterWidth),float(getHeight()-boxY-6));
        // WebView has two optical surfaces: a black numeral rail and
        // a separate blue-black LED well, not one cyan instrument slab.
        g.setColour(juce::Colour(0xff0a1013));g.fillRoundedRectangle(lens,5);
        g.setColour(juce::Colour(0xff314b57));g.drawRoundedRectangle(lens.reduced(.5f),4.5f,1);
        auto well=lens.withWidth(float(columns.wellWidth)).reduced(1,1);
        g.setColour(juce::Colour(0xff06121a));g.fillRoundedRectangle(well,4);
        g.setColour(juce::Colour(0xff16252e));g.drawRoundedRectangle(well.reduced(.5f),3.5f,1.f);
        g.setColour(juce::Colour(0xff020609));
        g.fillRect(lens.getX()+columns.wellWidth,lens.getY()+3.f,1.f,lens.getHeight()-6.f);
        for(int lane=0;lane<(state.stereo?2:1);++lane){
            const int x=meterX(lane);
            g.setColour(juce::Colour(0xff030b11));g.fillRect(x,meterTop,laneWidth,height);
            g.setColour(juce::Colour(0xff20303a));g.fillRect(x,meterTop,1,height);
            g.setColour(juce::Colours::black);g.fillRect(x+laneWidth-1,meterTop,1,height);
            g.setColour(juce::Colour(0xff26343b));g.fillRect(x+2,meterTop,meterWidth,height);
        }
        // Paint the continuously colored bed and stationary etched mask once
        // per deck geometry, not per level telemetry or for each L/R lane.
        meterRamp=juce::Image(juce::Image::RGB,meterWidth,height,true);
        juce::Graphics ramp(meterRamp);
        juce::ColourGradient spectrum(juce::Colour(0xff139b3d),0,float(height),
            juce::Colour(0xffe83e2e),0,0,false);
        spectrum.addColour(.24,juce::Colour(0xff37d443));spectrum.addColour(.43,juce::Colour(0xff68ed35));
        spectrum.addColour(.62,juce::Colour(0xffcce732));spectrum.addColour(.74,juce::Colour(0xfff1d82d));
        spectrum.addColour(.85,juce::Colour(0xffffab22));spectrum.addColour(.94,juce::Colour(0xfff87824));
        ramp.setGradientFill(spectrum);ramp.fillAll();
        meterGrille=juce::Image(juce::Image::ARGB,meterWidth,height,true);
        juce::Graphics grille(meterGrille);
        juce::ColourGradient edge(juce::Colour(0x16ffffff),0,0,juce::Colour(0x88000000),float(meterWidth),0,false);
        edge.addColour(.44,juce::Colours::transparentBlack);
        grille.setGradientFill(edge);grille.fillAll();
        grille.setColour(juce::Colour(0xff02070b));
        for(int y=height-meterPitch;y+meterPitch-meterCell>0;y-=meterPitch)
            grille.fillRect(0,y,meterWidth,meterPitch-meterCell);
        const auto scale=meterScaleLegend(columns);
        const int scaleX=scale.tickX;
        for(int db:{0,-6,-12,-18,-24,-36,-48,-60}){
            const int y=int(std::round((bottom-opticalShift)-(1.0f+float(db)/60)*height));
            const bool major=db%12==0;
            g.setColour(juce::Colour(db==0?0xffcdebf3:major?0xffa5c0cc:0xff72929f));
            g.fillRect(scaleX,y,db==0?scale.accentTick:major?scale.majorTick:2,1);
            if(major){
                g.setColour(juce::Colour(db==0?0xfff0fbff:0xffc8dce4));
                g.setFont(scaleFont());
                drawScaleLabel(g,juce::String(db),scale,y);
            }
        }
    }
    void drawMeter(juce::Graphics& g,std::size_t lane) const {
        if(!meterRamp.isValid()||!meterGrille.isValid()||meterRows<=0)return;
        const int bottom=meterBottom(),x=meterX(int(lane))+2;
        const auto& face=meters[lane];
        g.setOpacity(1.f);
        const auto reveal=[&](int top,int height){
            juce::Graphics::ScopedSaveState stateGuard(g);
            if(g.reduceClipRegion(x,top,meterWidth,height))g.drawImageAt(meterRamp,x,meterTop);
        };
        if(face.live>0)reveal(bottom-face.live*meterPitch,face.live*meterPitch);
        g.drawImageAt(meterGrille,x,meterTop);
        // A single full portrait cell from the identical fixed-height ramp,
        // separate from the existing CLIP lamp and above the live mask.
        if(face.held>0){
            const int row=std::min(meterRows-1,face.held);
            reveal(bottom-row*meterPitch-meterCell,meterCell);
        }
    }
};
}
