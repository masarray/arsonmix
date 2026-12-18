// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../LiveAudioEngine.h"
#include "../ArSonWindowChrome.h"
#include "../NativeOwnedFloatingWindow.h"
#include "../MixerLedMeter.h"
#include "DlmsWorkspaceLayout.h"
#include "DlmsHardwarePad.h"
#include "AfsViewModel.h"
#include "DlmsCompressorViewModel.h"
#include "DlmsTelemetryViewModel.h"
#include "DlmsWorkspaceViewModel.h"
#include "../../engine/lms/OfflineSpeakerEditor.h"
#include <BinaryData.h>
#include <ARMixReverbInterBinary.h>
#include <charconv>

namespace armix::lms::ui {
// UI owns only selection, gesture and viewport state. Native session owns DSP
// parameters, exact device routes and callback readback. No local audio graph.
class NativeDlmsWorkspace final : public juce::Component, private juce::Timer {
    using Stage=armix::lms::LiveSpeakerOutputStage;
    using R=juce::Rectangle<int>;
    using Editor=armix::lms::OfflineSpeakerEditor;
    using Draft=armix::lms::OfflineSpeakerDraft;
    LiveAudioEngine& engine_;
    DlmsWorkspaceViewModel model_{engine_};
    afs::AfsViewModel afsModel_{engine_};
    DlmsTelemetryViewModel telemetry_{engine_};
    std::unique_ptr<afs::NativeAfsPanel> afsInline_;
    class AfsWindow final : public juce::DocumentWindow {
    public:
        afs::NativeAfsPanel* panel=nullptr;
        std::function<void()> onDismiss;
        explicit AfsWindow(afs::NativeAfsPanel::Submit submit)
            :juce::DocumentWindow("ArSon AFS",juce::Colour(0xff303336),0,true){
            setUsingNativeTitleBar(false);setTitleBarHeight(0);
            setResizable(true,false);setResizeLimits(480,340,1920,1080);
            panel=new afs::NativeAfsPanel(true,std::move(submit));
            setContentOwned(panel,false);centreWithSize(1180,580);
            panel->onClose=[this]{closeButtonPressed();};
        }
        void closeButtonPressed()override{setVisible(false);if(onDismiss)onDismiss();}
    };
    std::unique_ptr<AfsWindow> afsFloat_;
    bool afsInlineActive_=false,hostedRibbon_=false;
    bool floatingAfsVisible()const{return afsFloat_&&afsFloat_->isVisible();}
    R afsBounds()const{
        const int y=(hostedRibbon_?0:dlmsHeaderHeight(getWidth()))+8;
        const int bottom=focus_?getHeight()-footer-6:geo_.bank.y-37;
        const int x=geo_.main.w>0?geo_.graph.x:8;
        return {x,y,std::max(0,getWidth()-x-8),std::max(0,bottom-y)};
    }
    void updateAfsView(){
        if(afsInline_){
            afsInline_->setBounds(afsBounds());afsInline_->setVisible(afsInlineActive_&&!floatingAfsVisible());
            if(afsInline_->isVisible())afsInline_->toFront(false);
        }
        const bool visible=isVisible()&&(afsInlineActive_||floatingAfsVisible());
        afsModel_.setVisible(visible);
        if(visible){
            if(floatingAfsVisible())afsModel_.refresh(*afsFloat_->panel);
            else if(afsInline_)afsModel_.refresh(*afsInline_);
        }
    }
    void closeAfs(){
        afsInlineActive_=false;if(afsFloat_)afsFloat_->setVisible(false);
        updateAfsView();
    }
    void openAfs(bool standalone=false){
        closeDsp();menuId_.clear();
        const auto submit=[this](const afs::NativeAfsPanel::Intent& i){afsModel_.submit(i);updateAfsView();};
        if(!standalone&&afsBounds().getWidth()>=480&&afsBounds().getHeight()>=340){
            if(afsFloat_)afsFloat_->setVisible(false);
            if(!afsInline_){afsInline_=std::make_unique<afs::NativeAfsPanel>(false,submit);addChildComponent(*afsInline_);}
            afsInlineActive_=true;
        }else{
            afsInlineActive_=false;
            if(!afsFloat_){
                afsFloat_=std::make_unique<AfsWindow>(submit);
                afsFloat_->onDismiss=[this]{updateAfsView();repaint();};
            }
            if(auto* owner=floatingOwner.getComponent()){
                armix::ui::placeFloatingEditor(*afsFloat_,*owner,true);
                afsFloat_->setVisible(true);
                armix::ui::attachOwnedFloatingWindow(*afsFloat_,*owner);
                armix::ui::raiseOwnedFloatingWindow(*afsFloat_,*owner);
            }
        }
        updateAfsView();repaint();
    }
    juce::Image cap_,brushed_,editorCap_,speakerAsset_,buttonMetal_,faderSprite_;
    juce::Point<int> pressedAt_{-1,-1},menuHover_{-1,-1},controlHover_{-1,-1};
    R cachedPlot_{};std::vector<double> cachedSplits_;int cachedWays_=0;
    juce::String menuDevice_;
    armix::ui::meter::PortraitLedPainter led_;
    std::array<armix::ui::meter::LaneState,32> lanes_{};
    int rows_=10,mainRows_=10;
    armix::ui::meter::PortraitLedPainter mainLed_;
    std::array<armix::ui::meter::LaneState,2> mainLanes_{};
    std::uint64_t mainEpoch_=0,mainFrame_=0;
    enum class Module { peq, inputPeq, compressor, delay, limiter, routing, outputMap };
    Module module_=Module::peq;
    CompressorGrHistory compHistory_;
    std::uint64_t compEpoch_=0,compPlan_=0,compRevision_=0;
    int compPin_=-1;
    double compLastMs_=-1.;
    armix::ui::meter::PortraitLedPainter compLed_;
    int compLedRows_=0;
    int selectedBand_=0,mapFirst_=0;
    juce::Path moduleCurve_;
    R moduleCurveBounds_{};
    std::uint64_t moduleCurveRevision_=0;
    double moduleCurveRate_=0.;
    Module moduleCurveKind_=Module::routing;
    std::string moduleCurveId_;
    std::array<juce::Path,16> curves_{},fills_{};
    Geometry geo_{};
    Stage::Readback read_{};
    std::uint64_t designRev_=0,gestureRev_=0,menuRev_=0,menuEpoch_=0;
    double graphRate_=0.,lastFrameMs_=-1.,gainStart_=0.;
    int first_=0,offset_=0,split_=-1,selectedSplit_=0,trim_=-1,startY_=0,startOffset_=0,menuScroll_=0,menuSelection_=-1;
    bool knobDrag_=false;double knobStartHz_=0.;
    bool focus_=false,linked_=true,divider_=false;
    std::string trimId_,menuId_,selectedOutput_;
    std::vector<LiveDryRoutingLab::DlmsPort> menuPorts_;
    bool menuExternalAvailable_=false;
    std::optional<armix::device::DlmsWasapiSink::Inventory> menuExternalInventory_;
    std::vector<LiveAudioEngine::DlmsWasapiDevice> menuExternalDevices_;
    juce::String previousWasapiNotice_;

    juce::String notice_;
    // Custom owned inspector; selection and entry are presentation only.
    // All accepted edits still pass through the native session revision.
    std::string dspId_;
    juce::TextEditor numeric_;
    using Field=DlmsWorkspaceViewModel::Field;
    struct KnobGesture {Field field;int band;double base,lo,hi;bool logarithmic;int y;std::uint64_t revision;double last=-1.;bool moved=false,fine=false;};
    std::optional<KnobGesture> dspKnob_;
    struct DelayGesture {double base,range;int x,travel;bool fine;double preview=0.;bool moved=false;};
    std::optional<DelayGesture> delayDrag_;
    struct PlotGesture {int band; juce::Point<int> origin; std::uint64_t revision; double last=-1.; bool moved=false;};
    std::optional<PlotGesture> plotDrag_;
    Field field_=Field::gain;
    int fieldBand_=0;
    std::uint64_t entryRev_=0;
    bool entryActive_=false;
    static juce::Image asset(const char* name){
        for(int i=0;i<BinaryData::namedResourceListSize;++i)
            if(juce::String(BinaryData::getNamedResourceOriginalFilename(BinaryData::namedResourceList[i]))==name){
                int size=0;const auto* bytes=BinaryData::getNamedResource(BinaryData::namedResourceList[i],size);
                return juce::ImageFileFormat::loadFrom(bytes,static_cast<std::size_t>(size));
            }
        return {};
    }
    static R rect(Rect r){return {r.x,r.y,r.w,r.h};}
    static juce::Colour colour(int n){
        constexpr std::array<unsigned,8> v{0xffefa64b,0xff73cf83,0xff4ac8ec,0xffba9af5,0xffe98688,0xff74b9ae,0xffd3ce7a,0xff87a8df};
        return juce::Colour(v[static_cast<std::size_t>(std::max(0,n))%v.size()]);
    }
    static juce::String band(int n,int ways){
        if(ways==4&&n>=0&&n<4){constexpr const char* names[]{"SUB","LOW","MID","HIGH"};return names[n];}
        return "WAY "+juce::String(n+1);
    }
    static void text(juce::Graphics& g,const juce::String& s,R r,float size=12.f,juce::Colour c=juce::Colour(0xffc2d2d8),juce::Justification j=juce::Justification::centredLeft){
        static const auto inter=juce::Typeface::createSystemTypefaceFor(ARMixReverbInter::InterRegular_ttf,static_cast<std::size_t>(ARMixReverbInter::InterRegular_ttfSize));
        g.setColour(c);g.setFont(juce::Font(juce::FontOptions(inter).withHeight(size)));g.drawFittedText(s,r,j,1);
    }
    // V7.3: planar machined surfaces. Light arrives from upper-left.
    // Chamfers are filled facets, never stroked outlines or radial glaze.
    // Geometry is local, bounded and message-thread only; no blur or bitmap allocation.
    static void chamfer(juce::Graphics& g,juce::Rectangle<float> r,float depth,juce::Colour light,juce::Colour shade){
        const float x=r.getX(),y=r.getY(),w=r.getRight(),h=r.getBottom();
        const float b=std::min({depth,r.getWidth()*.075f,r.getHeight()*.075f});
        if(b<=0.f)return;
        juce::Path top,bottom;
        top.startNewSubPath(x,h);top.lineTo(x,y);top.lineTo(w,y);top.lineTo(w-b,y+b);top.lineTo(x+b,y+b);top.lineTo(x+b,h-b);top.closeSubPath();
        bottom.startNewSubPath(x,h);bottom.lineTo(w,h);bottom.lineTo(w,y);bottom.lineTo(w-b,y+b);bottom.lineTo(w-b,h-b);bottom.lineTo(x+b,h-b);bottom.closeSubPath();
        g.setColour(light);g.fillPath(top);g.setColour(shade);g.fillPath(bottom);
    }
    static void face(juce::Graphics& g,R r,juce::Colour c=juce::Colour(0xff364149)){
        if(r.isEmpty())return;
        g.setColour(c);g.fillRect(r);
        chamfer(g,r.toFloat(),1.f,c.interpolatedWith(juce::Colours::white,.13f),c.interpolatedWith(juce::Colours::black,.36f));
    }
    void key(juce::Graphics& g,R r,const juce::String& label,bool on=false,bool enabled=true,juce::Colour tint=juce::Colour(0xff65c8de),bool dark=false,bool selected=false){
        if(r.isEmpty()||!g.clipRegionIntersects(r))return;
        const bool down=enabled&&r.contains(pressedAt_),lit=enabled&&(down||on||selected);
        paintDlmsPadFace(g,r,buttonMetal_,down,on,enabled,tint,dark,selected);
        const auto legend=dlmsKeyCap(r);
        text(g,label,legend,11.5f,lit?tint.interpolatedWith(juce::Colours::white,.29f):juce::Colour(enabled?0xffe0e8eb:0xff849399),juce::Justification::centred);
    }
    void editorKey(juce::Graphics& g,R r,const juce::String& label,bool active=false){
        key(g,r,label,active,true);
    }
    void picker(juce::Graphics& g,R r,const juce::String& label,bool primary=false,bool statusLamp=false){
        if(r.isEmpty())return;
        g.setColour(juce::Colour(primary?0xff28404b:0xff21353f));g.fillRoundedRectangle(r.toFloat(),3.f);
        g.setColour(juce::Colour(primary?0xff59aeba:0xff526c77));g.drawRoundedRectangle(r.toFloat().reduced(.5f),3.f,primary?1.2f:.75f);
        text(g,label,r.withTrimmedRight(statusLamp?30:20).reduced(7,0),13.f,juce::Colour(0xffe5f2f6));
        juce::Path arrow;const float x=float(r.getRight()-12),y=float(r.getCentreY());
        arrow.addTriangle(x-4.f,y-2.f,x+4.f,y-2.f,x,y+3.f);g.setColour(juce::Colour(0xff98cbd7));g.fillPath(arrow);
    }
    void metal(juce::Graphics& g,R r){
        if(r.isEmpty())return;
        const auto body=r.toFloat().reduced(.5f);
        g.setColour(juce::Colour(0x66000000));g.fillRect(body.translated(0.f,2.f));
        g.setColour(juce::Colour(0xff303336));g.fillRect(body);
        if(brushed_.isValid()){juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(r);g.setTiledImageFill(brushed_,0,0,.24f);g.fillRect(r);}
        g.setColour(juce::Colour(0x40212528));g.fillRect(body);
    }
    static void recess(juce::Graphics& g,R r){
        if(r.isEmpty())return;
        const auto rr=r.toFloat();
        g.setColour(juce::Colour(0xff152128));g.fillRect(rr);
        // Inverted facets and a shallow interior occlusion band indicate a milled well.
        chamfer(g,rr,1.25f,juce::Colour(0xff0a1014),juce::Colour(0xff334047));
        const auto inside=rr.reduced(1.f);
        if(!inside.isEmpty()){
            g.setColour(juce::Colour(0x66000000));g.fillRect(inside.withHeight(std::min(2.f,inside.getHeight())));
        }
    }
    static void tile(juce::Graphics& g,R r,const juce::String& label,const juce::String& value,juce::Colour c){
        recess(g,r);text(g,label,r.reduced(4,0),10.f,c);text(g,value,r.reduced(4,0),11.f,juce::Colour(0xffdeeaf0),juce::Justification::centredRight);
    }
    const Draft* design()const noexcept {return model_.design();}
    const Stage::Route* route(const std::string& id)const {return model_.route(id);}
    R plot()const {
        const auto r=rect(geo_.graph);const bool dock=getWidth()<1024&&r.getHeight()>=300;
        return r.withTrimmedLeft(getWidth()<1024?34:51).withTrimmedRight(14)
            .withTrimmedTop(r.getHeight()<180?34:dock?72:46).withTrimmedBottom(r.getHeight()<180?23:dock?64:37);
    }
    R splitCaption(int x)const {return {x-43,plot().getY()-25,86,20};}
    int graphHeaderY()const{return geo_.graph.y-32;}
    bool bankFocus()const{return !focus_&&getWidth()>=544;}
    R strip(int i)const{return {geo_.bank.x+(i-geo_.firstOutput)*geo_.stripPitch,geo_.bank.y,geo_.stripWidth,geo_.bank.h};}
    StripLanes laneLayout(R s)const{return stripLanes(s.getWidth(),s.getHeight());}
    static R within(R s,Rect r){return rect(r).translated(s.getX(),s.getY());}
    R rackRow(int i,int n)const {const auto s=strip(i);return within(s,stripRackKey(laneLayout(s),n));}
    R meterBox(R s)const {return within(s,laneLayout(s).meter);}
    R faderBay(R s)const {return within(s,laneLayout(s).fader);}
    R clipKey(R s)const{return within(s,laneLayout(s).clip);}
    R titleKey(int n)const {return rect(dlmsTitleKey(geo_,getWidth(),bankFocus(),n));}
    R inspectorRect()const{return rect(geo_.inspector);}
    R fader(int i)const {const auto s=strip(i);return within(s,stripFaderTrack(laneLayout(s)));}
    static void identity(juce::Graphics& g,R r,juce::Colour c,juce::Colour bottom){
        if(r.isEmpty())return;
        const auto planar=c.interpolatedWith(bottom,.32f);
        g.setColour(planar);g.fillRect(r);
        chamfer(g,r.toFloat(),1.f,planar.interpolatedWith(juce::Colours::white,.23f),bottom);
    }
    static void pocket(juce::Graphics& g,R r){
        if(r.isEmpty())return;
        g.setColour(juce::Colour(0xff24292d));g.fillRect(r);
        chamfer(g,r.toFloat(),1.25f,juce::Colour(0xff101416),juce::Colour(0xff3c4347));
        const auto inside=r.toFloat().reduced(1.f);
        if(!inside.isEmpty()){g.setColour(juce::Colour(0x55000000));g.fillRect(inside.withWidth(std::min(2.f,inside.getWidth())));}
    }
    AriFaderGeometry capGeometry(int i)const {return stripCapGeometry(laneLayout(strip(i)));}
    int gainTravel(int i)const{return capGeometry(i).travel;}
    int gainY(int i,double gain)const {const auto f=fader(i);const auto c=capGeometry(i);return f.getY()+c.top+juce::roundToInt((6.-std::clamp(gain,-60.,6.))*c.travel/66.);}
    static bool levelTick(int h,int db){return h>=112||db==0||db==-24||db==-48||db==-60;}
    void levelLane(juce::Graphics& g,int x,R b,const armix::ui::meter::LaneState& state,bool main=false){
        const R lane(x-3,b.getY(),16,b.getHeight());
        g.setColour(juce::Colour(0xff080b0d));g.fillRect(lane);
        // Frame masks off each 2px gap; dim cells remain visibly present at silence.
        g.setColour(juce::Colour(0xff20292b));g.fillRect(x+armix::ui::meter::inset,b.getY(),armix::ui::meter::cellWidth,b.getHeight());
        g.setOpacity(1.f);(main?mainLed_:led_).paint(g,float(x),float(b.getY()),state);
    }
    void peakLamp(juce::Graphics& g,R r,const armix::ui::meter::LaneState& state){
        const bool on=state.peakDb>=0.f;
        g.setColour(juce::Colour(on?0xffa83325:0xff281a1a));g.fillRect(r);
        chamfer(g,r.toFloat(),.8f,juce::Colour(on?0xffef8970:0xff301b18),juce::Colour(0xff120d0d));
        text(g,"CLIP",r,9.f,juce::Colour(on?0xffffe0d2:0xffa76b60),juce::Justification::centred);
    }
    void paintOutputMeter(juce::Graphics& g,int i,const OutputPatch& p){
        const auto s=strip(i),b=meterBox(s),f=fader(i),bay=faderBay(s);
        const auto& lane=lanes_[static_cast<std::size_t>(i)];
        const auto lcd=within(s,laneLayout(s).gain);
        if(g.clipRegionIntersects(lcd)){recess(g,lcd);text(g,juce::String(p.gainDb,1)+" dB",lcd,11.f,juce::Colour(0xff98e6f5),juce::Justification::centred);}
        if(g.clipRegionIntersects(clipKey(s)))peakLamp(g,clipKey(s),lane);
        if(g.clipRegionIntersects(b)){
            pocket(g,b);levelLane(g,b.getX()+5,b,lane);
            const int labelX=b.getX()+16,leftW=b.getRight()-labelX-2;
            for(int db:{0,-12,-24,-36,-48,-60}){if(!levelTick(b.getHeight(),db))continue;const int y=b.getY()+6+int((-db)*(b.getHeight()-12)/60);
                text(g,juce::String(db),{labelX,y-6,leftW,12},10.f,juce::Colour(0xffc3d0d4),juce::Justification::centredRight);}
        }
        if(!g.clipRegionIntersects(bay))return;
        // Planar brushed floor, slightly darker than chassis; inverted facets
        // and directional occlusion give depth without a convex gradient.
        g.setColour(juce::Colour(0xff181c1f));g.fillRect(bay);
        if(buttonMetal_.isValid()){juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(bay);
            g.setTiledImageFill(buttonMetal_,0,0,.10f);g.fillRect(bay);}
        chamfer(g,bay.toFloat(),1.5f,juce::Colour(0xff101315),juce::Colour(0xff42494d));
        for(int k=0;k<3;++k){g.setColour(juce::Colours::black.withAlpha(k==0?.40f:.12f));
            g.fillRect(bay.getX()+1,bay.getY()+1+k,bay.getWidth()-2,1);
            g.fillRect(bay.getX()+1+k,bay.getY()+1,1,bay.getHeight()-2);}
        const auto geometry=capGeometry(i);
        const R rail(f.getCentreX()-3,f.getY()+geometry.top,6,geometry.travel);
        g.setColour(juce::Colour(0xff070b0d));g.fillRoundedRectangle(rail.toFloat(),2.f);
        g.setColour(juce::Colour(0xff020405));g.fillRect(rail.reduced(1,0));
        g.setColour(juce::Colour(0xff3a4246));g.fillRect(rail.getX()+5,rail.getY(),1,rail.getHeight());
        const auto scale=within(s,stripGainScale(laneLayout(s)));
        for(int db:{6,0,-12,-24,-36,-48,-60}){if(!ariFaderTick(geometry.travel,db))continue;const int y=gainY(i,db);
            g.setColour(juce::Colour(db==0?0xffaebbc0:0xff68767c));g.fillRect(scale.getX(),y,db==0?5:3,1);
            text(g,(db>0?juce::String("+"):juce::String())+juce::String(db),{scale.getX()+5,y-6,scale.getWidth()-7,12},10.f,juce::Colour(db==0?0xffedf4f5:0xffaebbc0),juce::Justification::centredRight);}
        const int cy=gainY(i,p.gainDb),cw=geometry.width,ch=geometry.height;
        const auto thumb=juce::Rectangle<float>(float(f.getCentreX())-float(cw)*.5f,float(cy-geometry.top+3),float(cw),float(ch));
        if(cap_.isValid()){
            juce::Graphics::ScopedSaveState state(g);g.reduceClipRegion(f);
            // Exact Figma 2x RGBA composite: 23x49 cap at (13,8) within
            // 49x91 logical pixels, including the mixer's long cast shadow.
            // Draw once, no live blur, preserve existing gain detent/travel.
            if(faderSprite_.isValid()){
                const float sx=thumb.getWidth()/23.f,sy=thumb.getHeight()/49.f;
                const juce::Rectangle<float> dst(thumb.getX()-13.f*sx,thumb.getY()-8.f*sy,49.f*sx,91.f*sy);
                g.setOpacity(1.f);
                g.drawImage(faderSprite_,dst,juce::RectanglePlacement::stretchToFit);
            }else{
                g.setOpacity(1.f); // preserve original asset alpha, never inherit shadow opacity
                g.drawImage(cap_,thumb,juce::RectanglePlacement::stretchToFit);
            }
        }
    }
    R mainPeqKey()const {return chainKey(1);}
    R mainMeterBox()const {const auto s=rect(geo_.main);return {s.getCentreX()-32,s.getY()+30,64,mainRows_*14};}
    R muteKey(int i)const {return rackRow(i,4);}
    void hardwareKey(juce::Graphics& g,R dst,int kind,bool on,bool enabled){
        key(g,dst,kind==0?"MUTE":kind==1?"SOLO":"PFL",on,enabled,juce::Colour(kind==0?0xffe97569:0xffefc46f));
    }
    R portPanel(int i)const {auto s=strip(i);const auto a=stripAnatomy(s.getHeight());return {s.getX()+5,s.getY()+a.sourceY,s.getWidth()-10,a.sourceH};}
    R portKey(int i)const {const auto p=portPanel(i);return p.withHeight(stripAnatomy(strip(i).getHeight()).sourceH);}
    R pageKey(int n)const {const int x=getWidth()<480?100:184;return {x+n*34,geo_.bank.y-35,28,dlmsCommandHeight};}
    void pageButton(juce::Graphics& g,R r,bool next){
        const auto tint=juce::Colour(0xff76d9ff);
        key(g,r,"",false,true,tint,true,r.contains(controlHover_));
        const auto cap=dlmsKeyCap(r);
        const float x=float(cap.getCentreX()),y=float(cap.getCentreY()),d=next?1.f:-1.f;
        // Lucide chevron-left/right: M9/15 18 L15/9 12 L9/15 6.
        juce::Path p;p.startNewSubPath(x-3.f*d,y-6.f);p.lineTo(x+3.f*d,y);p.lineTo(x-3.f*d,y+6.f);
        g.setColour(r.contains(controlHover_)||r.contains(pressedAt_)?tint:juce::Colour(0xffb9ccd4));
        g.strokePath(p,juce::PathStrokeType(1.8f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    void rackItem(juce::Graphics& g,R row,const juce::String& label,bool active,bool selected){
        key(g,row,label,active,true,juce::Colour(0xff85c8b3),false,selected);
    }
    R focusKey()const{return bankFocus()?R(getWidth()-144,geo_.bank.y-35,132,dlmsCommandHeight):titleKey(2);}
    R linkKey()const{return titleKey(1);}
    R boundaryRow(int i,int count)const{
        auto in=inspectorRect();
        const int h=std::max(26,std::min(89,(in.getHeight()-34)/std::max(1,count)));
        return {in.getX()+12,in.getY()+33+i*h,in.getWidth()-24,h-3};
    }
    static constexpr int menuHeader=38,menuPitch=36,menuFooter=30;
    int menuRows()const{return std::max(1,std::min(10,(getHeight()-menuHeader-menuFooter-16)/menuPitch));}
    // Flatten all verified destinations into one picker. Keep the direct rows
    // ahead of the async inventory so a newly scanned device never shifts them.
    int externalStartRow()const{return 1+int(menuPorts_.size());}
    int offeredMenuRows()const{return externalStartRow()+int(menuExternalDevices_.size());}
    bool menuRowCurrent(int i)const{
        const auto* active=route(menuId_);
        if(i==0)return !active;
        if(!active||i<0||i>=offeredMenuRows())return false;
        const auto identity=juce::String(active->identity);
        if(i<externalStartRow()){
            const auto& port=menuPorts_[static_cast<std::size_t>(i-1)];
            const auto expected=engine_.dlmsPlaybackBackend()+"|"+menuDevice_+"|"+port.name+"|"+juce::String(port.physical);
            return active->ordinal==port.ordinal&&identity==expected;
        }
        const auto side=externalSide();
        if(side<0||side>1)return false;
        const auto& target=menuExternalDevices_[static_cast<std::size_t>(i-externalStartRow())];
        const auto label=juce::String(target.name.c_str()).replaceCharacter('|','/');
        const auto prefix="WASAPI|"+label+"|"+(side==0?"Left":"Right")+"|"+
            armix::device::WasapiEndpointIdentityGuard::fingerprint(target.id)+"|";
        return identity.startsWith(prefix);
    }
    juce::String retainedMenuOutput()const{
        if(menuId_.empty())return {};
        if(route(menuId_)){
            for(int i=1;i<offeredMenuRows();++i)if(menuRowCurrent(i))return {};
            return outputPortCaption(menuId_);
        }
        const auto& saved=engine_.dlmsLocalIntents();
        const auto it=saved.find(menuId_);
        if(it==saved.end()||it->second.type==armix::lms::LocalOutputIntent::Type::none||
           it->second.device.isEmpty())return {};
        const auto& intent=it->second;
        if(intent.type==armix::lms::LocalOutputIntent::Type::wasapi&&
           std::any_of(menuExternalDevices_.begin(),menuExternalDevices_.end(),[&](const auto& choice){
               return juce::String(choice.id.c_str())==intent.identity&&externalSide()==intent.pin;
           }))return {};
        if(intent.type==armix::lms::LocalOutputIntent::Type::direct&&menuDevice_==intent.device&&
           std::any_of(menuPorts_.begin(),menuPorts_.end(),[&](const auto& port){
               return port.physical==intent.pin&&port.name==intent.port;
           }))return {};
        return outputPortCaption(menuId_);
    }
    int menuItemCount()const{return offeredMenuRows()+(retainedMenuOutput().isNotEmpty()?1:0);}
    int externalSide()const{
        if(const auto* output=model_.output(menuId_))return output->sourceSide;
        return -1;
    }
    bool externalSideAvailable(int i)const{
        const int first=engine_.dlmsWasapiFirstOrdinal(),side=externalSide();
        if(first<0||side<0||side>1||i<externalStartRow()||i>=offeredMenuRows())return false;
        const auto& target=menuExternalDevices_[static_cast<std::size_t>(i-externalStartRow())];
        return engine_.dlmsWasapiDestinationAllowed(target);
    }
    void loadExternalInventory(){
        if(menuExternalInventory_||!menuExternalAvailable_)return;
        auto inventory=engine_.dlmsWasapiInventory();
        if(!inventory)return;
        menuExternalInventory_=std::move(inventory);
        const auto physical=model_.playbackDevice();
        for(const auto& d:menuExternalInventory_->devices)
            if(juce::String(d.name.c_str())!=physical)menuExternalDevices_.push_back(d);
        repaint();
    }
    R menuRow(const R m,int i)const{return {m.getX()+7,m.getY()+menuHeader+(i-menuScroll_)*menuPitch,m.getWidth()-14,menuPitch};}
    R menuRect()const{
        // Reserve one viewport before asynchronous rows append. No anchor or
        // hit rectangle jumps while the operator points at existing rows.
        const int slots=menuExternalAvailable_?menuRows():std::min(menuRows(),std::max(1,menuItemCount()));
        const int width=std::min(440,getWidth()-16),height=menuHeader+menuFooter+menuPitch*slots;
        int x=getWidth()-width-12,y=getHeight()-footer-height;
        if(const auto* d=design())for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i)
            if(d->outputs[static_cast<std::size_t>(i)].outputId==menuId_){const auto anchor=portKey(i);x=anchor.getX();y=anchor.getBottom()+3;
                if(y+height>getHeight()-8&&anchor.getY()-height-3>=8)y=anchor.getY()-height-3;
                break;}
        return {std::clamp(x,8,std::max(8,getWidth()-width-8)),std::clamp(y,8,std::max(8,getHeight()-height-8)),width,height};
    }
    bool menuRowEnabled(int i)const{
        if(i<0||i>=offeredMenuRows())return false;
        if(i==0)return true;
        if(i>=externalStartRow())return externalSideAvailable(i);
        return !menuPorts_[static_cast<std::size_t>(i-1)].occupied;
    }
    R chainKey(int n)const{return rect(dlmsChainKey(getWidth(),n));}
    std::string selectedId()const {
        if(const auto* d=design()){
            for(const auto& p:d->outputs)if(p.outputId==selectedOutput_)return p.outputId;
            if(!d->outputs.empty())return d->outputs[static_cast<std::size_t>(std::clamp(first_,0,int(d->outputs.size())-1))].outputId;
        }return {};
    }
    void prepareCompMeter(){const auto geo=compGeometry();if(module_==Module::compressor&&geo.fits&&geo.rows!=compLedRows_){compLedRows_=geo.rows;compLed_.prepare(compLedRows_,true);}}
    void openDsp(std::string id,Module mode){
        if(id.empty())return;
        closeAfs();dspKnob_.reset();delayDrag_.reset();plotDrag_.reset();cancelEntry();menuId_.clear();dspId_=std::move(id);module_=mode;
        selectedBand_=0;mapFirst_=0;compHistory_.reset();compLastMs_=-1.;rebuild();notice_.clear();repaint();
    }
    void openSelectedDsp(Module mode){openDsp(selectedId(),mode);}
    void followOutput(const std::string& id){
        selectedOutput_=id;
        // System editors keep their scope; output editors follow the operator's selection.
        if(!dspId_.empty()&&dspId_!=id&&(module_==Module::peq||module_==Module::compressor||module_==Module::delay||module_==Module::limiter))openDsp(id,module_);
    }
    void openSelectedPort(){auto id=selectedId();if(!id.empty())openPorts(id);}
    R dspRect()const {
        const int x=geo_.main.w>0?geo_.graph.x:8;
        const int y=graphHeaderY();
        return {x,y,std::max(0,getWidth()-x-8),geo_.graph.h+43};
    }
    CompressorLayout compGeometry()const {auto m=dspRect();return compressorLayout(m.getWidth(),m.getHeight());}
    R compRect(Rect r)const {return rect(r).translated(dspRect().getX(),dspRect().getY());}
    R closeKey()const {auto m=dspRect();if(module_==Module::compressor&&compGeometry().fits)return compRect(compGeometry().close);return {m.getRight()-39,m.getY()+1,30,28};}
    R dspLinkKey()const {auto m=dspRect();if(module_==Module::compressor&&compGeometry().fits)return compRect(compGeometry().link);return {m.getRight()-145,m.getY()+4,100,25};}
    R editorBody()const {return dspRect().reduced(10,0).withTrimmedTop(42).withTrimmedBottom(27);}
    bool isPeq()const noexcept{return module_==Module::peq||module_==Module::inputPeq;}
    const std::vector<ParametricBand>& activePeq(const OutputPatch& p)const{return module_==Module::inputPeq?design()->inputPeq:p.peq;}
    R moduleGraph()const {
        auto b=editorBody();
        if(module_==Module::compressor&&compGeometry().fits)return compRect(compGeometry().graph);
        if(isPeq())return b.getWidth()>=900?b.withWidth(b.getWidth()*62/100).withTrimmedBottom(7):b.withHeight(std::max(60,b.getHeight()-119));
        if(module_==Module::limiter)return b.withWidth(b.getWidth()*(b.getWidth()>=900?62:52)/100).withTrimmedBottom(7);
        return b.withWidth(b.getWidth()*(module_==Module::limiter?52:43)/100).withTrimmedBottom(36);
    }
    R controls()const {
        auto b=editorBody();auto g=moduleGraph();
        if(isPeq()&&b.getWidth()<900)return b.withTrimmedTop(g.getHeight()+7);
        return b.withTrimmedLeft(g.getWidth()+8).withTrimmedBottom(7);
    }
    R gridCell(R b,int i,int cols,int rowHeight,int gap=4)const{
        const int w=std::max(1,(b.getWidth()-(cols-1)*gap)/cols);
        return {b.getX()+(i%cols)*(w+gap),b.getY()+(i/cols)*rowHeight,w,rowHeight-gap};
    }
    bool widePeq()const{return editorBody().getWidth()>=900;}
    R bandKey(int i)const {return gridCell(controls().reduced(7,6),i,8,25,3);}
    R peqValue(int i)const{return gridCell(controls().reduced(7,6).withTrimmedTop(26),i,4,widePeq()?104:59);}
    R peqKnobRect(int i)const{const auto c=peqValue(i);return widePeq()?c.withTrimmedTop(17).withHeight(58):c.withTrimmedTop(16).withWidth(std::min(36,c.getWidth()/3)).withHeight(36);}
    R peqReadout(int i)const{auto c=peqValue(i);if(widePeq())return c.withTrimmedTop(77).withHeight(22).reduced(4,0);return c.withTrimmedTop(19).withHeight(25).withTrimmedLeft(i<3?std::min(42,c.getWidth()*2/5):4).withTrimmedRight(3);}
    R peqAction(int i)const{return gridCell(controls().reduced(7,6).withTrimmedTop(widePeq()?144:84),i,3,23);}
    R compCell(int i)const{return compGeometry().fits?compRect(compGeometry().knobs[static_cast<std::size_t>(i)]):gridCell(controls(),i,2,53);}
    R compValue(int i)const{return compGeometry().fits?compRect(compGeometry().values[static_cast<std::size_t>(i)]):compCell(i).withTrimmedTop(17);}
    R compToggle()const {if(compGeometry().fits)return compRect(compGeometry().toggle);auto g=moduleGraph();return {g.getX(),g.getBottom()+6,g.getWidth(),26};}
    R delayCell(int i)const{return gridCell(editorBody(),i,3,110,8);}
    R delayKnob(int i)const{
        const auto cell=delayCell(i);
        const int side=std::min(66,cell.getWidth());
        return cell.withTrimmedTop(18).withHeight(side).withSizeKeepingCentre(side,side);
    }
    R delayValue(int i)const{return delayCell(i).withTrimmedTop(86).withHeight(23);}
    R delayPanel()const{return editorBody().withTrimmedTop(112);}
    double delayRangeFor(double ms)const{
        if(delayDrag_)return delayDrag_->range;
        if(dspKnob_&&dspKnob_->field==Field::delay)return dspKnob_->hi;
        return delayDisplayRange(ms);
    }
    DelayAlignmentGeometry delayGeometry(double ms)const{
        const auto r=delayPanel();return delayAlignment({r.getX(),r.getY(),r.getWidth(),r.getHeight()},ms,delayRangeFor(ms));
    }
    R polarityKey(bool invert)const{return delayCell(2).withTrimmedTop(invert?61:26).withHeight(29);}
    R ceilingCell()const{return controls().reduced(8,6).withHeight(122);}
    R ceilingKnobRect()const{return ceilingCell().withTrimmedTop(17).withHeight(58).withSizeKeepingCentre(58,58);}
    R ceilingValue()const{return ceilingCell().withTrimmedTop(99).withHeight(22).reduced(4,0);}
    R limitToggle()const{return controls().reduced(8,6).withTrimmedTop(129).withHeight(29);}
    int mapRows()const{return std::max(1,std::min(8,(editorBody().getHeight()-30)/34));}
    R mapRow(int n)const {auto b=editorBody();return {b.getX(),b.getY()+28+n*34,b.getWidth(),33};}
    R mapPort(int n)const{auto b=mapRow(n);return {b.getX()+b.getWidth()*43/100,b.getY()+2,b.getWidth()*36/100,29};}
    const OutputPatch* dspOutput()const{return model_.output(dspId_);}
    void cancelEntry(){entryActive_=false;numeric_.setVisible(false);}
    void closeDsp(){dspKnob_.reset();delayDrag_.reset();plotDrag_.reset();telemetry_.select(-1,-1);cancelEntry();dspId_.clear();module_=Module::peq;rebuild();repaint();}
    void beginEntry(Field field,int band,double value,R r){
        cancelEntry();field_=field;fieldBand_=band;entryRev_=model_.revision();
        entryActive_=true;numeric_.setBounds(r);numeric_.setText(juce::String(value,field==Field::q?3:2),false);
        numeric_.setVisible(true);numeric_.toFront(false);numeric_.grabKeyboardFocus();numeric_.selectAll();
    }
    bool acceptedEdit(bool ok){
        if(!ok){notice_="Design changed or value not accepted";repaint();return false;}
        notice_.clear();rebuild();gestureRev_=model_.revision();repaint();return true;
    }
    bool editDsp(const Editor::Edit& e,std::uint64_t rev){
        const auto* d=design();
        return d&&acceptedEdit(model_.edit(dspId_,module_==Module::inputPeq,linked_,e,rev,rate(*d)));
    }
    bool scalarEdit(Field field,int band,double value,std::uint64_t rev){
        const auto* d=design();
        return d&&acceptedEdit(model_.scalar(dspId_,module_==Module::inputPeq,linked_,field,band,value,rev,rate(*d)));
    }
    void finishEntry(){
        if(!entryActive_)return;
        const auto input=numeric_.getText().trim().toStdString();double value=0.;
        const auto result=std::from_chars(input.data(),input.data()+input.size(),value);
        if(result.ec!=std::errc{}||result.ptr!=input.data()+input.size()||!std::isfinite(value)){notice_="Enter a valid number";repaint();return;}
        if(entryRev_!=model_.revision()){cancelEntry();notice_="Design changed / enter again";repaint();return;}
        if(scalarEdit(field_,fieldBand_,value,entryRev_)){cancelEntry();grabKeyboardFocus();}
    }
    void drawValue(juce::Graphics& g,R r,const juce::String& label,const juce::String& value){
        text(g,label,r.withHeight(16),10.f,juce::Colour(0xffa8bfc9),juce::Justification::centred);
        auto v=r.withTrimmedTop(17);recess(g,v);text(g,value,v,13.f,juce::Colour(0xff99e4f7),juce::Justification::centred);
    }
    void drawDelayKnob(juce::Graphics& g,int i,const juce::String& label,const juce::String& value,float u){
        text(g,label,delayCell(i).withHeight(17),11.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);
        editorKnob(g,delayKnob(i),u,juce::Colour(0xff65d3ec));
        const auto v=delayValue(i);recess(g,v);text(g,value,v,13.f,juce::Colour(0xff99e4f7),juce::Justification::centred);
    }
    R responsePlot()const{if(module_==Module::compressor&&compGeometry().fits)return compRect(compGeometry().slope);return moduleGraph().withTrimmedLeft(32).withTrimmedRight(isPeq()?38:12).withTrimmedTop(isPeq()?28:23).withTrimmedBottom(22);}
    R limiterPlot()const{return moduleGraph().withTrimmedLeft(29).withTrimmedRight(29).withTrimmedTop(43).withTrimmedBottom(23);}
    juce::Point<float> bandPoint(R b,const ParametricBand& band,double sr)const {
        return {float(b.getX()+fractionAt(band.frequencyHz,sr)*b.getWidth()),
                float(b.getY()+(18.-std::clamp(band.gainDb,-18.,18.))*b.getHeight()/36.)};
    }
    static void plotHandle(juce::Graphics& g,juce::Point<float> p,juce::Colour c,bool active){
        const juce::Rectangle<float> dot(p.x-5.f,p.y-5.f,10.f,10.f);
        g.setColour(c.withAlpha(active?.3f:.12f));g.fillEllipse(dot.expanded(active?4.f:2.f));
        g.setColour(c);g.fillEllipse(dot);
        g.setColour(juce::Colour(0xff162027));g.drawEllipse(dot.reduced(1.25f),1.2f);
    }
    void drawModuleGraph(juce::Graphics& g,const OutputPatch& p){
        auto outer=moduleGraph(),b=responsePlot();recess(g,outer);
        const bool eq=isPeq();
        auto label=outer.withHeight(20).reduced(6,0);
        if(module_==Module::compressor&&compGeometry().fits)label.setY(b.getY()-23);
        text(g,eq?"PEQ RESPONSE":module_==Module::compressor?"COMPRESSOR SLOPE":"DIGITAL SAMPLE CEILING",label,10.f);
        const double sr=design()?rate(*design()):48000.;
        const auto rev=model_.revision();
        if(moduleCurveBounds_!=b||moduleCurveRevision_!=rev||moduleCurveKind_!=module_||moduleCurveId_!=p.outputId||moduleCurveRate_!=sr){
            moduleCurveBounds_=b;moduleCurveRevision_=rev;moduleCurveKind_=module_;moduleCurveId_=p.outputId;moduleCurveRate_=sr;moduleCurve_.clear();
            std::array<Biquad,8> bands{};std::size_t count=0;
            if(eq)for(const auto& v:activePeq(p))if(v.enabled&&count<bands.size())bands[count++]=Biquad::peak(sr,v.frequencyHz,v.q,v.gainDb);
            const int samples=std::clamp(b.getWidth(),64,512);
            for(int i=0;i<=samples;++i){
                const double u=double(i)/samples;double db=0.;
                if(eq){
                    const double hz=hzAt(u,sr),w=6.283185307179586*hz/sr,c=std::cos(w),s=std::sin(w),c2=2.*c*c-1.,s2=2.*s*c;
                    for(std::size_t k=0;k<count;++k){const auto& q=bands[k];const double nr=q.b0+q.b1*c+q.b2*c2,ni=q.b1*s+q.b2*s2,dr=1.+q.a1*c+q.a2*c2,di=q.a1*s+q.a2*s2;db+=10.*std::log10(std::max(1.e-20,(nr*nr+ni*ni)/std::max(1.e-20,dr*dr+di*di)));}
                }else{
                    db=-60.+u*60.;
                    if(module_==Module::limiter&&p.limiterEnabled)db=std::min(db,p.ceilingDbfs);
                    if(module_==Module::compressor&&p.compressor.enabled){
                        const auto& c=p.compressor.settings;const double above=db-c.thresholdDb,knee=c.kneeDb,strength=1.-1./c.ratio;
                        double gr=0.;if(knee<.0001||above>=knee*.5)gr=std::max(0.,above)*strength;else if(above>-knee*.5)gr=(above+knee*.5)*(above+knee*.5)*.5/knee*strength;
                        db+=20.*std::log10(std::max(1.e-12,1.-c.mix+c.mix*std::pow(10.,(c.makeupDb-gr)/20.)));
                    }
                }
                const float x=float(b.getX()+u*b.getWidth()),y=float(b.getY()+(eq?(18.-std::clamp(db,-18.,18.))/36.:-std::clamp(db,-60.,0.)/60.)*b.getHeight());
                if(i==0)moduleCurve_.startNewSubPath(x,y);else moduleCurve_.lineTo(x,y);
            }
        }
        for(int n=0;n<=4;++n){const int x=b.getX()+n*b.getWidth()/4,y=b.getY()+n*b.getHeight()/4;g.setColour(juce::Colour(0xff30424b));if(!eq)g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));g.drawHorizontalLine(y,float(b.getX()),float(b.getRight()));}
        if(eq){for(int hz:{20,50,100,200,500,1000,2000,5000,10000,20000})if(hz<=maximumHz(sr)){const int x=b.getX()+juce::roundToInt(fractionAt(hz,sr)*b.getWidth());g.setColour(juce::Colour(0xff30424b));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));}drawSpectrum(g,outer,b,sr);}
        for(int n=0;n<=(eq?4:2);++n){const int db=eq?18-9*n:-30*n;const int y=b.getY()+n*b.getHeight()/(eq?4:2);text(g,juce::String(db),{outer.getX()+1,y-7,27,14},9.f,juce::Colour(0xff94aeb8),juce::Justification::centredRight);}
        if(eq){for(int hz:{20,50,100,200,500,1000,2000,5000,10000,20000})if(hz<=maximumHz(sr)){const int x=b.getX()+juce::roundToInt(fractionAt(hz,sr)*b.getWidth());text(g,hz>=1000?juce::String(hz/1000)+"k":juce::String(hz),{x-15,b.getBottom()+3,30,17},9.f,juce::Colour(0xff94aeb8),juce::Justification::centred);}}
        else{for(int n=0;n<=2;++n)text(g,juce::String(-60+30*n),{b.getX()+n*b.getWidth()/2-15,b.getBottom()+3,30,17},9.f,juce::Colour(0xff94aeb8),juce::Justification::centred);g.setColour(juce::Colour(0xff607581));g.drawLine(float(b.getX()),float(b.getBottom()),float(b.getRight()),float(b.getY()));}
        g.setColour(juce::Colour(0xff65d3ec));g.strokePath(moduleCurve_,juce::PathStrokeType(1.8f));
        if(eq){
            for(std::size_t i=0;i<activePeq(p).size();++i){
                const auto& v=activePeq(p)[i];const auto at=bandPoint(b,v,sr);
                const auto tint=v.enabled?colour(int(i)):juce::Colour(0xff78868d);
                const bool active=int(i)==selectedBand_;
                if(active){g.setColour(tint.withAlpha(.27f));g.drawVerticalLine(juce::roundToInt(at.x),float(b.getY()),float(b.getBottom()));}
                plotHandle(g,at,tint,active);
            }
        } else if(module_==Module::compressor){
            const auto u=(60.+std::clamp(double(p.compressor.settings.thresholdDb),-60.,0.))/60.;
            const juce::Point<float> at(float(b.getX()+u*b.getWidth()),float(b.getBottom()-u*b.getHeight()));
            g.setColour(juce::Colour(0x70f0bc79));g.drawVerticalLine(juce::roundToInt(at.x),float(b.getY()),float(b.getBottom()));
            plotHandle(g,at,juce::Colour(0xfff0bc79),bool(plotDrag_));
        }
    }
    void drawSpectrum(juce::Graphics& g,R outer,R b,double sr){
        const auto& values=telemetry_.spectrum();juce::Path line;
        const double limit=maximumHz(sr),sourceMax=std::min(20000.,sr*.5);
        const float dx=float(b.getWidth()*std::log(sourceMax/20.)/(127.*std::log(limit/20.)));
        const auto y=[&](float v){return float(b.getY())+float(b.getHeight())*(-std::clamp(v,-90.f,0.f)/90.f);};
        const auto value=[&](int i){return values[std::size_t(std::clamp(i,0,127))];};
        const auto slope=[](float a,float z){return a*z<=0.f?0.f:2.f*a*z/(a+z);};
        float lastX=float(b.getX());line.startNewSubPath(lastX,y(values[0]));
        for(int i=0;i<127;++i){
            const float x0=float(b.getX())+dx*float(i),x1=std::min(float(b.getRight()),x0+dx);
            if(x0>=float(b.getRight()))break;
            const float y0=y(value(i)),y1=y(value(i+1)),d=y1-y0;
            const float p=slope(y0-y(value(i-1)),d),q=slope(d,y(value(i+2))-y1);
            line.cubicTo(x0+(x1-x0)/3.f,y0+p/3.f,x1-(x1-x0)/3.f,y1-q/3.f,x1,y1);lastX=x1;
        }
        juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(outer);
        auto fill=line;fill.lineTo(lastX,float(b.getBottom()));fill.lineTo(float(b.getX()),float(b.getBottom()));fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x9944c6c1),0.f,float(b.getY()),juce::Colour(0x041b8995),0.f,float(b.getBottom()),false));g.fillPath(fill);
        g.setColour(juce::Colour(0xff46b9bd));g.strokePath(line,juce::PathStrokeType(1.f));
        text(g,"SPECTRUM / POST",outer.withHeight(20).withTrimmedRight(39),9.f,juce::Colour(0xff91c9d6),juce::Justification::centredRight);
        text(g,"dBFS",outer.withHeight(20).withTrimmedLeft(outer.getWidth()-36),9.f,juce::Colour(0xff91c9d6),juce::Justification::centred);
        for(int n=0;n<=3;++n)text(g,juce::String(-30*n),{b.getRight()+2,b.getY()+n*b.getHeight()/3-7,31,14},9.f,juce::Colour(0xff91c9d6),juce::Justification::centredRight);
    }
    void editorKnob(juce::Graphics& g,R r,float u,juce::Colour tint){
        const float radius=float(std::min(r.getWidth(),r.getHeight()))*.42f,cx=float(r.getCentreX()),cy=float(r.getCentreY());
        if(radius<=2.f)return;u=std::clamp(u,0.f,1.f);
        const float stroke=std::clamp(radius*.15f,2.f,3.6f);
        g.setColour(juce::Colour(0xff080c0f));g.fillEllipse(cx-radius-2.f,cy-radius-1.f,2.f*radius+4.f,2.f*radius+4.f);
        juce::Path arc,position;arc.addCentredArc(cx,cy,radius,radius,0.f,-2.35f,2.35f,true);
        position.addCentredArc(cx,cy,radius,radius,0.f,-2.35f,-2.35f+4.7f*u,true);
        const juce::PathStrokeType ring(stroke,juce::PathStrokeType::curved,juce::PathStrokeType::rounded);
        g.setColour(juce::Colour(0xff354349));g.strokePath(arc,ring);g.setColour(tint);g.strokePath(position,ring);
        const int cap=juce::roundToInt(radius*1.60f);
        if(editorCap_.isValid()){juce::Graphics::ScopedSaveState state(g);g.setOpacity(1.f);g.drawImageWithin(editorCap_,int(cx)-cap/2,int(cy)-cap/2,cap,cap,juce::RectanglePlacement::centred);}
        const float a=-2.35f+4.7f*u;g.setColour(juce::Colour(0xff091013));
        g.drawLine(cx+std::sin(a)*radius*.43f,cy-std::cos(a)*radius*.43f,cx+std::sin(a)*radius*.72f,cy-std::cos(a)*radius*.72f,3.1f);
        g.setColour(juce::Colours::white.withAlpha(.92f));
        g.drawLine(cx+std::sin(a)*radius*.43f,cy-std::cos(a)*radius*.43f,cx+std::sin(a)*radius*.72f,cy-std::cos(a)*radius*.72f,1.6f);
    }
    void drawPeqParameter(juce::Graphics& g,int n,const juce::String& label,const juce::String& value,float u){
        auto c=peqValue(n),v=peqReadout(n);
        text(g,label,c.withHeight(16),10.f,juce::Colour(0xffb5cbd4),juce::Justification::centred);
        if(n<3)editorKnob(g,peqKnobRect(n),u,juce::Colour(0xff65d3ec));
        recess(g,v);text(g,value,v,11.f,juce::Colour(0xffd5edf2),juce::Justification::centred);
    }
    void drawLimiterHistory(juce::Graphics& g,const OutputPatch& p){
        const auto outer=moduleGraph();recess(g,outer);
        const auto b=limiterPlot();
        text(g,"LIMITING HISTORY",outer.withHeight(20).reduced(8,0),10.f);
        text(g,"IN             OUT             GR dB",outer.withHeight(15).translated(0,22),9.f,juce::Colour(0xff9dd6e4),juce::Justification::centred);
        for(int n=0;n<=4;++n){const int y=b.getY()+n*b.getHeight()/4;g.setColour(juce::Colour(0xff30424b));g.drawHorizontalLine(y,float(b.getX()),float(b.getRight()));text(g,juce::String(-15*n),{outer.getX(),y-7,26,14},9.f,juce::Colour(0xff94aeb8),juce::Justification::centredRight);}
        for(int n=0;n<=3;++n){const int x=b.getX()+n*b.getWidth()/3;g.setColour(juce::Colour(0xff30424b));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));text(g,n==3?juce::String("NOW"):juce::String(-6+2*n)+"s",{x-17,b.getBottom()+2,34,16},9.f,juce::Colour(0xff94aeb8),juce::Justification::centred);}
        float range=12.f;for(std::size_t i=0;i<LimiterHistory::capacity;++i){const auto a=telemetry_.limiter().at(i);if(a.valid)range=std::max(range,std::ceil(a.gr/6.f)*6.f);}
        for(int n=0;n<=2;++n)text(g,juce::String(range*n/2.f,0),{b.getRight()+1,b.getY()+n*b.getHeight()/6-7,25,14},9.f,juce::Colour(0xffe3a294),juce::Justification::centredRight);
        for(int k=0;k<3;++k){juce::Path line,fill;bool run=false;float lastX=0.f;
            for(std::size_t i=0;i<LimiterHistory::capacity;++i){const auto a=telemetry_.limiter().at(i);const float x=float(b.getX())+float(b.getWidth())*float(i)/float(LimiterHistory::capacity-1);
                if(!a.valid){if(run){fill.lineTo(lastX,float(b.getBottom()));fill.closeSubPath();run=false;}continue;}
                const float u=k==2?std::clamp(a.gr/range,0.f,1.f)/3.f:-std::clamp(k==0?a.in:a.out,-60.f,0.f)/60.f,y=float(b.getY())+u*float(b.getHeight());
                if(!run){line.startNewSubPath(x,y);fill.startNewSubPath(x,float(b.getBottom()));fill.lineTo(x,y);run=true;}else{line.lineTo(x,y);fill.lineTo(x,y);}lastX=x;
            }
            if(run){fill.lineTo(lastX,float(b.getBottom()));fill.closeSubPath();}
            if(k==1){g.setGradientFill(juce::ColourGradient(juce::Colour(0x8849b6c7),0.f,float(b.getY()),juce::Colour(0x12325e75),0.f,float(b.getBottom()),false));g.fillPath(fill);}
            g.setColour(juce::Colour(k==0?0xffa3b8c4:k==1?0xff6bd5ea:0xfff0a194));g.strokePath(line,juce::PathStrokeType(1.f));
        }
        const float y=float(b.getBottom()+std::clamp(p.ceilingDbfs,-60.,0.)*b.getHeight()/60.);
        g.setColour(juce::Colour(0xa0e3ba78));g.drawHorizontalLine(juce::roundToInt(y),float(b.getX()),float(b.getRight()));
        plotHandle(g,{float(b.getRight()-8),y},juce::Colour(0xffe3ba78),bool(plotDrag_));
    }
    void paintComp(juce::Graphics& g,const OutputPatch& p){
        drawModuleGraph(g,p);
        const auto layout=compGeometry();const auto& c=p.compressor.settings;
        constexpr const char* names[]{"Threshold","Ratio","Attack","Release","Knee","Makeup"};
        const float values[]{c.thresholdDb,c.ratio,c.attackMs,c.releaseMs,c.kneeDb,c.makeupDb};
        constexpr float lo[]{-60.f,1.f,.1f,10.f,0.f,-12.f},hi[]{0.f,20.f,100.f,2000.f,24.f,24.f};
        if(layout.fits)metal(g,compRect(layout.bay));
        for(int n=0;n<6;++n){
            const auto cell=compCell(n);const auto value=compValue(n);
            const auto str=juce::String(values[n],1)+(n==1?" : 1":n==2||n==3?" ms":" dB");
            if(!layout.fits){drawValue(g,cell,names[n],str);continue;}
            text(g,names[n],cell.withHeight(14),10.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);
            const float u=std::clamp((values[n]-lo[n])/(hi[n]-lo[n]),0.f,1.f);
            const int side=std::min(40,std::max(20,value.getY()-cell.getY()-15));
            editorKnob(g,R(cell.getCentreX()-side/2,cell.getY()+14,side,side),u,juce::Colour(0xfff0bc79));
            recess(g,value);text(g,str,value,11.f,juce::Colour(0xffd5edf2),juce::Justification::centred);
        }
        editorKey(g,compToggle(),p.compressor.enabled?"COMP ON":"COMP OFF",p.compressor.enabled);
        if(!layout.fits)return;
        const auto plot=compRect(layout.history),outer=moduleGraph(),meter=compRect(layout.meter),lane=compRect(layout.led);
        text(g,"GAIN REDUCTION",outer.withHeight(19).reduced(10,0),9.f,juce::Colour(0xfff0a194));
        float range=12.f;for(std::size_t i=0;i<CompressorGrHistory::capacity;++i){const auto s=compHistory_.at(i);if(s.valid)range=std::max(range,std::ceil(s.db/6.f)*6.f);}
        for(int j=0;j<2;++j){const int y=j?plot.getBottom():plot.getY();g.setColour(juce::Colour(0xff354b54));g.drawHorizontalLine(y,float(plot.getX()),float(plot.getRight()));text(g,juce::String(j?-range:0.f,0),{outer.getX()+1,y-7,29,14},9.f,juce::Colour(0xffe3a294),juce::Justification::centredRight);}
        text(g,"-6s",{plot.getX()-13,plot.getBottom()+2,30,14},9.f);text(g,"NOW",{plot.getRight()-34,plot.getBottom()+2,34,14},9.f,juce::Colour(0xff9db6c0),juce::Justification::centredRight);
        juce::Path line,fill;bool run=false;float lastX=0.f;
        for(std::size_t i=0;i<CompressorGrHistory::capacity;++i){
            const auto s=compHistory_.at(i);const float x=float(plot.getX())+float(plot.getWidth())*float(i)/float(CompressorGrHistory::capacity-1);
            if(!s.valid){if(run){fill.lineTo(lastX,float(plot.getY()));fill.closeSubPath();run=false;}continue;}
            const float y=float(plot.getY())+float(plot.getHeight())*std::clamp(s.db/range,0.f,1.f);
            if(!run){line.startNewSubPath(x,y);fill.startNewSubPath(x,float(plot.getY()));fill.lineTo(x,y);run=true;}else{line.lineTo(x,y);fill.lineTo(x,y);}lastX=x;
        }
        if(run){fill.lineTo(lastX,float(plot.getY()));fill.closeSubPath();}
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x19ef766b),0,float(plot.getY()),juce::Colour(0x6bf16b60),0,float(plot.getBottom()),false));g.fillPath(fill);g.setColour(juce::Colour(0xfff78f81));g.strokePath(line,juce::PathStrokeType(1.25f));
        recess(g,meter);text(g,"GR",meter.withHeight(20),9.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);
        const auto sample=compHistory_.latest();const bool valid=sample.valid&&compLastMs_>=0.&&juce::Time::getMillisecondCounterHiRes()-compLastMs_<=500.;
        g.setColour(juce::Colour(0xff26343b));g.fillRect(lane.reduced(2,0));
        if(compLedRows_==layout.rows){
            armix::ui::meter::LaneState state;state.lit=valid?compressorLedSteps(sample.db,layout.rows):0;
            juce::Graphics::ScopedSaveState save(g);
            g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,float(lane.getCentreX()),float(lane.getY())+float(layout.rows*14)*.5f));
            compLed_.paint(g,float(lane.getX()),float(lane.getY()),state);
        }
        for(int j=0;j<5;++j)text(g,juce::String(-6*j),{meter.getX()+17,lane.getY()+(lane.getHeight()-14)*j/4,26,12},9.f,juce::Colour(0xffa2b8bf));
        text(g,valid?juce::String(-sample.db,1)+" dB":juce::String("-- dB"),meter.withTrimmedTop(meter.getHeight()-23).withHeight(18),9.f,juce::Colour(0xffd5edf2),juce::Justification::centred);
    }
    void paintDelayAlignment(juce::Graphics& g,const OutputPatch& p){
        const auto r=delayPanel();recess(g,r);
        const double ms=delayDrag_&&delayDrag_->moved?delayDrag_->preview:p.delayMs;
        const auto a=delayGeometry(ms);if(!a.fits)return;
        juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(r);
        const auto path=juce::String(ms*speedOfSoundMetresPerMs,2)+" m";
        const auto header=juce::String(ms,2)+" ms / "+path+(r.getWidth()>=420?" / 343 m/s":"");
        text(g,header,r.withHeight(19).withTrimmedLeft(7).withTrimmedRight(92),11.f,juce::Colour(0xff99e4f7));
        text(g,"0-"+juce::String(a.range,0)+" ms RANGE",r.withHeight(19).withTrimmedLeft(std::max(0,r.getWidth()-90)).reduced(5,0),9.f,juce::Colour(0xff9bbac4),juce::Justification::centredRight);
        const auto ref=rect(a.reference),delayed=rect(a.delayed);
        const auto ink=juce::Colour(0xff6ad7ed),gold=juce::Colour(0xffdfba78);
        text(g,r.getWidth()>=420?"REFERENCE":"REF",ref.translated(0,-14).withHeight(14),9.f,juce::Colour(0xff9bbac4),juce::Justification::centred);
        text(g,"DRAG",delayed.translated(0,-14).withHeight(14),9.f,ink,juce::Justification::centred);
        if(speakerAsset_.isValid()){
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(.82f);g.drawImageWithin(speakerAsset_,ref.getX(),ref.getY(),ref.getWidth(),ref.getHeight(),juce::RectanglePlacement::centred);
            g.setOpacity(1.f);g.drawImageWithin(speakerAsset_,delayed.getX(),delayed.getY(),delayed.getWidth(),delayed.getHeight(),juce::RectanglePlacement::centred);
        }else{
            text(g,"Asset missing",ref,9.f);text(g,"Asset missing",delayed,9.f);
        }
        g.setColour(juce::Colour(0xff56717a));g.drawHorizontalLine(a.rulerY,float(a.start),float(a.end));
        const int steps=a.travel<190?2:5;
        for(int i=0;i<=steps;++i){
            const int x=a.start+(a.travel*i+steps/2)/steps;
            g.drawVerticalLine(x,float(a.rulerY),float(a.rulerY+4));
            text(g,juce::String(a.range*i/steps,0)+" ms",{x-22,a.rulerY+4,44,11},9.f,juce::Colour(0xff91acb4),juce::Justification::centred);
            g.setColour(juce::Colour(0xff56717a));
        }
        g.setColour(gold);g.drawHorizontalLine(a.dimensionY,float(a.start),float(a.current));
        g.drawVerticalLine(a.start,float(a.dimensionY-5),float(a.dimensionY+5));
        g.drawVerticalLine(a.current,float(a.dimensionY-5),float(a.dimensionY+5));
        const int calloutX=std::clamp((a.start+a.current)/2-44,r.getX()+4,r.getRight()-92);
        const R callout(calloutX,a.dimensionY-10,88,19);
        g.setColour(juce::Colour(0xff132832));g.fillRoundedRectangle(callout.toFloat(),3.f);
        text(g,path,callout,12.f,gold,juce::Justification::centred);
    }
    void paintDsp(juce::Graphics& g,const OutputPatch& p){
        const auto m=dspRect();if(m.isEmpty()||!g.clipRegionIntersects(m))return;
        juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(m);
        metal(g,m);
        const bool outputScope=module_==Module::peq||module_==Module::compressor||module_==Module::delay||module_==Module::limiter;
        identity(g,m.withHeight(32),outputScope?colour(p.section):juce::Colour(0xff344a55),juce::Colour(0xff19262d));
        const char* title=module_==Module::inputPeq?"INPUT PEQ":module_==Module::peq?"OUTPUT PEQ":module_==Module::compressor?"COMPRESSOR":module_==Module::delay?"DELAY":module_==Module::limiter?"LIMITER":module_==Module::routing?"ROUTING":"OUTPUT MAP";
        const bool map=module_==Module::routing||module_==Module::outputMap;
        text(g,juce::String(title)+(map?juce::String(" / SYSTEM"):module_==Module::inputPeq?juce::String(" / MAIN L/R"):juce::String(" / ")+band(p.section,design()->ways)+(p.sourceSide?" R":" L")),m.withHeight(32).withTrimmedLeft(10).withTrimmedRight(map?48:154),13.f);
        key(g,closeKey(),"X");if(!map&&module_!=Module::inputPeq)editorKey(g,dspLinkKey(),linked_?"Link L/R":"Independent",linked_);
        if(isPeq()){
            const auto& bands=activePeq(p);drawModuleGraph(g,p);metal(g,controls());
            for(int n=0;n<8;++n)editorKey(g,bandKey(n),juce::String(n+1),n==selectedBand_&&n<int(bands.size()));
            if(selectedBand_>=0&&selectedBand_<int(bands.size())){const auto& q=bands[static_cast<std::size_t>(selectedBand_)];drawPeqParameter(g,0,"Frequency",juce::String(q.frequencyHz,1)+" Hz",float(fractionAt(q.frequencyHz,rate(*design()))));drawPeqParameter(g,1,"Gain",juce::String(q.gainDb,1)+" dB",float((q.gainDb+18.)/36.));drawPeqParameter(g,2,"Q",juce::String(q.q,2),float(std::log(q.q/.1)/std::log(180.)));drawPeqParameter(g,3,"Band state",q.enabled?"ON":"OFF",0.f);}
            else text(g,"Add a PEQ band",controls().withTrimmedTop(32).withHeight(40),12.f);
            editorKey(g,peqAction(0),"+ Add");editorKey(g,peqAction(1),"Delete");editorKey(g,peqAction(2),"Bypass band");
        }else if(module_==Module::compressor){
            paintComp(g,p);
        }else if(module_==Module::delay){
            const double ms=delayDrag_&&delayDrag_->moved?delayDrag_->preview:p.delayMs;
            drawDelayKnob(g,0,"DELAY",juce::String(ms,2)+" ms",float(ms/delayRangeFor(ms)));drawDelayKnob(g,1,"OUTPUT TRIM",juce::String(p.gainDb,1)+" dB",float((p.gainDb+60.)/66.));
            text(g,"POLARITY",delayCell(2).withHeight(17),11.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);
            editorKey(g,polarityKey(false),"NORMAL",!p.polarityInverted);editorKey(g,polarityKey(true),"INVERT",p.polarityInverted);
            paintDelayAlignment(g,p);
        }else if(module_==Module::limiter){
            drawLimiterHistory(g,p);metal(g,controls());const auto c=ceilingCell();text(g,"CEILING",c.withHeight(16),10.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);editorKnob(g,ceilingKnobRect(),float((p.ceilingDbfs+60.)/60.),juce::Colour(0xffe3ba78));recess(g,ceilingValue());text(g,juce::String(p.ceilingDbfs,1)+" dBFS",ceilingValue(),11.f,juce::Colour(0xffd5edf2),juce::Justification::centred);editorKey(g,limitToggle(),p.limiterEnabled?"LIMITER ON":"LIMITER OFF",p.limiterEnabled);text(g,"SAMPLE-PEAK LIMIT",controls().withTrimmedTop(169).withHeight(23),10.f,juce::Colour(0xffc5d6dd),juce::Justification::centred);text(g,"Not driver protection",controls().withTrimmedTop(193).withHeight(22),10.f,juce::Colour(0xffdfba78),juce::Justification::centred);
        }else if(const auto* d=design()){
            auto b=editorBody();recess(g,b);text(g,"OUTPUT / SOURCE",b.withHeight(23).reduced(4,0),10.f);text(g,"PHYSICAL OUTPUT",mapPort(0).translated(0,-25),10.f);text(g,"STATE",b.withHeight(23).withTrimmedLeft(b.getWidth()*80/100),10.f);
            for(int n=0;n<mapRows()&&mapFirst_+n<int(d->outputs.size());++n){const auto& out=d->outputs[static_cast<std::size_t>(mapFirst_+n)];auto row=mapRow(n);const auto* r=route(out.outputId);recess(g,row);text(g,band(out.section,d->ways)+(out.sourceSide?" R":" L"),row.withWidth(row.getWidth()*23/100).reduced(3,0),11.f,colour(out.section));text(g,out.sourceSide?"MAIN R":"MAIN L",row.withTrimmedLeft(row.getWidth()*23/100).withWidth(row.getWidth()*20/100),10.f);picker(g,mapPort(n),outputPortCaption(out.outputId),menuId_==out.outputId);text(g,r?(r->mute?"MUTED":"ASSIGNED"):"UNASSIGNED",row.withTrimmedLeft(row.getWidth()*80/100).reduced(2,0),10.f,juce::Colour(0xffdfba78));}
        }
        const auto status=notice_.isNotEmpty()?notice_:map?juce::String("Scroll output list / select physical port"):read_.failed?juce::String("Preparation failed"):read_.pending?juce::String("Preparing / awaiting native ACK"):(module_==Module::delay?juce::String("Equivalent path at 343 m/s / drag cabinet / Shift fine"):juce::String("Accepted design / click value to edit"));
        text(g,status,m.withTrimmedTop(m.getHeight()-24).reduced(10,0),10.f);
    }
    void dspClick(juce::Point<int> at){
        const auto* p=dspOutput();if(!p){closeDsp();return;}
        if(closeKey().contains(at)){closeDsp();return;}
        if(!dspRect().contains(at))return;
        cancelEntry();Editor::Edit e;const auto rev=model_.revision();
        if(module_!=Module::routing&&module_!=Module::outputMap&&module_!=Module::inputPeq&&dspLinkKey().contains(at)){linked_=!linked_;repaint();return;}
        if(module_==Module::compressor){
            if(compToggle().contains(at)){auto c=p->compressor;c.enabled=!c.enabled;e.compressor=c;editDsp(e,rev);return;}
            const auto& c=p->compressor.settings;const float values[]{c.thresholdDb,c.ratio,c.attackMs,c.releaseMs,c.kneeDb,c.makeupDb};
            constexpr Field fields[]{Field::compThreshold,Field::compRatio,Field::compAttack,Field::compRelease,Field::compKnee,Field::compMakeup};
            for(int n=0;n<6;++n)if(compCell(n).contains(at)){beginEntry(fields[n],0,values[n],compValue(n));return;}return;
        }
        if(module_==Module::delay){
            if(delayCell(0).contains(at))beginEntry(Field::delay,0,p->delayMs,delayValue(0));
            else if(delayCell(1).contains(at))beginEntry(Field::gain,0,p->gainDb,delayValue(1));
            else if(polarityKey(false).contains(at)||polarityKey(true).contains(at)){e.polarityInverted=polarityKey(true).contains(at);editDsp(e,rev);}return;
        }
        if(module_==Module::limiter){
            if(ceilingCell().contains(at))beginEntry(Field::ceiling,0,p->ceilingDbfs,ceilingValue());
            else if(limitToggle().contains(at)){e.limiterEnabled=!p->limiterEnabled;editDsp(e,rev);}return;
        }
        if(module_==Module::routing||module_==Module::outputMap){if(const auto* d=design())for(int n=0;n<mapRows()&&mapFirst_+n<int(d->outputs.size());++n)if(mapPort(n).contains(at)){auto id=d->outputs[static_cast<std::size_t>(mapFirst_+n)].outputId;selectedOutput_=id;openPorts(id);return;}return;}
        auto eq=activePeq(*p);
        for(int n=0;n<8;++n)if(bandKey(n).contains(at)){selectedBand_=n;repaint();return;}
        if(responsePlot().contains(at)&&design()){auto b=responsePlot();const auto sr=rate(*design());double dist=18.;for(std::size_t n=0;n<eq.size();++n){double dx=std::abs(at.x-(b.getX()+fractionAt(eq[n].frequencyHz,sr)*b.getWidth()));if(dx<dist){dist=dx;selectedBand_=int(n);}}repaint();return;}
        if(peqAction(0).contains(at)){if(eq.size()<8){eq.push_back(ParametricBand{});const int next=int(eq.size())-1;e.peq=std::move(eq);if(editDsp(e,rev))selectedBand_=next;}return;}
        if(selectedBand_<0||selectedBand_>=int(eq.size()))return;
        auto& q=eq[static_cast<std::size_t>(selectedBand_)];
        if(peqValue(0).contains(at)){beginEntry(Field::frequency,selectedBand_,q.frequencyHz,peqReadout(0));return;}
        if(peqValue(1).contains(at)){beginEntry(Field::peqGain,selectedBand_,q.gainDb,peqReadout(1));return;}
        if(peqValue(2).contains(at)){beginEntry(Field::q,selectedBand_,q.q,peqReadout(2));return;}
        if(peqAction(1).contains(at)){eq.erase(eq.begin()+selectedBand_);const int next=std::max(0,std::min(selectedBand_,int(eq.size())-1));e.peq=std::move(eq);if(editDsp(e,rev))selectedBand_=next;return;}
        if(peqValue(3).contains(at)||peqAction(2).contains(at)){q.enabled=!q.enabled;e.peq=std::move(eq);editDsp(e,rev);}
    }
    double rate(const Draft& d)const{return read_.sampleRate>0.?read_.sampleRate:d.designRateHz;}
    float xHz(double hz)const{return float(plot().getX()+fractionAt(hz,graphRate_)*plot().getWidth());}
    float yDb(double db)const{return float(plot().getY()+(3.-std::clamp(db,-60.,3.))*plot().getHeight()/63.);}
    bool fresh()const{return lastFrameMs_>=0.&&juce::Time::getMillisecondCounterHiRes()-lastFrameMs_<=250.;}
    void rebuild(){
        const auto* d=design();geo_=embeddedLayout(getWidth(),getHeight(),d?int(d->outputs.size()):0,first_,focus_,offset_,hostedRibbon_);
        if(!dspId_.empty()&&geo_.fits)geo_=contextEditorLayout(geo_,344);
        prepareCompMeter();
        first_=geo_.firstOutput;designRev_=model_.revision();
        if(geo_.fits&&!focus_){const int n=meterRows(geo_.bank.h);if(n!=rows_){rows_=n;led_.prepare(rows_,true);lanes_={};}if(geo_.main.w){const int m=mainMeterRows(geo_.main.h);if(m!=mainRows_){mainRows_=m;mainLed_.prepare(m,true);mainLanes_={};}}}
        if(!geo_.fits||!d){cachedWays_=0;for(auto& p:curves_)p.clear();for(auto& p:fills_)p.clear();return;}
        const auto nextRate=rate(*d);const auto b=plot();
        if(cachedWays_==d->ways&&cachedSplits_==d->crossoverHz&&cachedPlot_==b&&graphRate_==nextRate)return;
        cachedWays_=d->ways;cachedSplits_=d->crossoverHz;cachedPlot_=b;
        for(auto& p:curves_)p.clear();for(auto& p:fills_)p.clear();
        graphRate_=nextRate;auto copy=*d;copy.designRateHz=graphRate_;
        const int samples=std::clamp(b.getWidth()/2,128,768);
        for(int i=0;i<copy.ways&&i<16;++i){
            auto& path=curves_[static_cast<std::size_t>(i)];
            for(int j=0;j<=samples;++j){
                const double f=hzAt(double(j)/samples,graphRate_);
                const float x=float(b.getX())+float(b.getWidth())*float(j)/float(samples);
                const float y=yDb(20.*std::log10(std::max(1.e-8,std::abs(crossoverResponse(copy,i,f)))));
                if(!j)path.startNewSubPath(x,y);else path.lineTo(x,y);
            }
            auto& fill=fills_[static_cast<std::size_t>(i)];fill=path;fill.lineTo(float(b.getRight()),float(b.getBottom()));fill.lineTo(float(b.getX()),float(b.getBottom()));fill.closeSubPath();
        }
    }
    void refresh(){
        if(!menuId_.empty())loadExternalInventory();
        const auto& wasapiNotice=engine_.dlmsWasapiNotice();
        if(wasapiNotice!=previousWasapiNotice_){
            if(wasapiNotice.isNotEmpty()||notice_==previousWasapiNotice_)notice_=wasapiNotice;
            previousWasapiNotice_=wasapiNotice;repaint();
        }
        const auto oldFresh=fresh();
        const auto next=engine_.dlmsReadback();
        const bool structural=next.epoch!=read_.epoch||next.revision!=read_.revision||next.pending!=read_.pending||next.failed!=read_.failed||next.status!=read_.status||designRev_!=model_.revision();const auto now=juce::Time::getMillisecondCounterHiRes();
        const bool advanced=next.frames>0&&(next.frames!=read_.frames||next.appliedRevision!=read_.appliedRevision||next.epoch!=read_.epoch);
        if(next.epoch!=read_.epoch||next.appliedRevision!=read_.appliedRevision)lastFrameMs_=-1.;
        if(advanced)lastFrameMs_=now;read_=next;
        const auto main=engine_.dlmsMainMeter();
        bool mainDirty=false;
        if(!main.valid||main.epoch!=mainEpoch_){mainDirty=mainLanes_[0].lit||mainLanes_[0].peak||mainLanes_[1].lit||mainLanes_[1].peak;mainLanes_={};mainEpoch_=main.epoch;mainFrame_=0;}
        const bool mainNew=main.valid&&main.frame!=mainFrame_;mainFrame_=main.frame;
        mainDirty=mainLanes_[0].observe(mainNew,20.f*std::log10(std::max(1.e-6f,main.left)),now,mainRows_)||mainDirty;
        mainDirty=mainLanes_[1].observe(mainNew,20.f*std::log10(std::max(1.e-6f,main.right)),now,mainRows_)||mainDirty;
        if(designRev_!=model_.revision()||(design()&&rate(*design())!=graphRate_))rebuild();
        if(!dspId_.empty()&&!dspOutput())closeDsp();
        if(module_==Module::compressor&&dspOutput()){
            const auto* r=route(dspId_);const int pin=r?r->ordinal:-1;
            if(compEpoch_!=read_.epoch||compPlan_!=read_.preparedRevision||compRevision_!=read_.appliedRevision||compPin_!=pin){compHistory_.reset();compLastMs_=-1.;compEpoch_=read_.epoch;compPlan_=read_.preparedRevision;compRevision_=read_.appliedRevision;compPin_=pin;}
            const bool valid=r&&!r->mute&&fresh()&&!read_.pending&&!read_.failed&&pin>=0&&pin<Stage::maxPins&&read_.status[static_cast<std::size_t>(pin)]==Stage::Status::live;
            if(!valid){compHistory_.expire();compLastMs_=-1.;}
            else if(advanced&&compHistory_.observe(read_.compressorGr[static_cast<std::size_t>(pin)]))compLastMs_=now;
            if(compLastMs_>=0.&&now-compLastMs_>500.){compHistory_.expire();compLastMs_=-1.;}
        }
        std::array<bool,32> meterDirty{};
        if(auto* d=design())for(std::size_t i=0;i<std::min(d->outputs.size(),lanes_.size());++i){
            auto* r=route(d->outputs[i].outputId);
            const bool live=r&&!r->mute&&r->ordinal>=0&&r->ordinal<Stage::maxPins&&fresh()&&read_.status[static_cast<std::size_t>(r->ordinal)]==Stage::Status::live;
            const float v=live?read_.peak[static_cast<std::size_t>(r->ordinal)]:0.f;
            const auto oldLit=lanes_[i].lit,oldPeak=lanes_[i].peak;const bool oldClip=lanes_[i].peakDb>=0.f;
            lanes_[i].observe(advanced&&live,20.f*std::log10(std::max(1.e-6f,v)),now,rows_);
            meterDirty[i]=oldLit!=lanes_[i].lit||oldPeak!=lanes_[i].peak||oldClip!=(lanes_[i].peakDb>=0.f);
        }
        const auto* selectedRoute=route(dspId_);const int pin=selectedRoute&&!selectedRoute->mute?selectedRoute->ordinal:-1;
        const bool visible=isShowing()&&!dspId_.empty();
        telemetry_.select(visible&&isPeq()?(module_==Module::inputPeq?-2:pin):-1,visible&&module_==Module::limiter?pin:-1);
        telemetry_.refresh(read_,fresh(),now/1000.);
        updateAfsView();
        if(structural||oldFresh!=fresh()){repaint();return;}
        // Telemetry redraws only changed LED/clip regions, never static metal and thumb.
        if(!focus_&&geo_.fits){if(mainDirty&&geo_.main.w>0)repaint(mainMeterBox());for(int i=first_;i<first_+geo_.visibleOutputs;++i)if(meterDirty[static_cast<std::size_t>(i)]){const auto s=strip(i);repaint(meterBox(s));repaint(clipKey(s));}}
        if(!dspId_.empty()&&(isPeq()||module_==Module::limiter||module_==Module::compressor)){repaint(moduleGraph());if(module_==Module::compressor&&compGeometry().fits)repaint(compRect(compGeometry().meter));}
    }
    void timerCallback()override {if(isShowing()||floatingAfsVisible())refresh();else telemetry_.select(-1,-1);}
    bool commit(Draft d,std::uint64_t rev){return acceptedEdit(model_.commit(std::move(d),rev));}
    void moveBoundary(double hz){if(const auto* d=design())acceptedEdit(model_.boundary(split_,hz,gestureRev_,rate(*d),true));}
    void moveGain(double db){
        if(const auto* d=design())acceptedEdit(model_.scalar(trimId_,false,linked_,Field::gain,0,std::clamp(std::round(db*10.)/10.,-60.,6.),gestureRev_,rate(*d)));
    }
    void openPorts(const std::string& id){
        closeAfs();menuId_=id;menuRev_=model_.revision();menuEpoch_=model_.deviceEpoch();
        menuPorts_=model_.ports(id);
        menuExternalAvailable_=engine_.dlmsCanSelectWasapi();
        menuExternalInventory_.reset();menuExternalDevices_.clear();
        menuSelection_=-1;menuHover_={-1,-1};menuScroll_=0;
        menuDevice_=model_.playbackDevice();
        if(menuExternalAvailable_){engine_.scanDlmsWasapi();loadExternalInventory();}
        repaint();
    }
    bool outputMuted(const std::string& id)const{
        if(const auto* r=route(id))return r->mute;
        return engine_.dlmsSavedMute(id);
    }
    juce::String outputPortCaption(const std::string& id)const{
        const auto pending=engine_.dlmsWasapiFeedback(id);
        auto label=juce::String("Select output");
        if(pending.label.isNotEmpty()&&!pending.failed)return pending.label+" (opening)";
        if(const auto* accepted=route(id)){
            const auto endpoint=juce::String(accepted->identity).fromFirstOccurrenceOf("|",false,false);
            label=endpoint.upToFirstOccurrenceOf("|",false,false)+" / "+
                endpoint.fromFirstOccurrenceOf("|",false,false).upToFirstOccurrenceOf("|",false,false);
        }else if(pending.label.isNotEmpty())label=pending.label+" (unavailable)";
        else if(const auto& saved=engine_.dlmsLocalIntents();saved.contains(id)){
            const auto& intent=saved.at(id);
            if(intent.device.isNotEmpty())label=intent.device+" (not connected)";
        }
        return label;
    }
    void chooseMenuRow(int i){
        if(!menuRowEnabled(i))return;
        const auto id=menuId_;
        const auto* owned=route(id);
        const bool muted=outputMuted(id);
        if(i>=externalStartRow()){
            const auto& device=menuExternalDevices_[static_cast<std::size_t>(i-externalStartRow())];
            const bool entered=engine_.selectDlmsWasapi(menuRev_,menuEpoch_,id,device,externalSide(),muted);
            notice_=engine_.dlmsWasapiNotice();
            if(!entered&&notice_.isEmpty())notice_="DLMS output changed; reopen this list";
            if(entered)menuId_.clear();
            refresh();repaint();return;
        }
        bool ok=false;
        if(!i){
            ok=model_.selectPort(menuRev_,menuEpoch_,id,-1,{},muted);
        }else{
            const auto& p=menuPorts_[static_cast<std::size_t>(i-1)];
            if(owned&&owned->ordinal==p.ordinal&&menuEpoch_==model_.deviceEpoch()){
                engine_.keepDlmsDirectRoute(id);ok=true;
            }else ok=model_.selectPort(menuRev_,menuEpoch_,id,p.physical,p.name,muted);
        }
        notice_=ok?juce::String{}:juce::String("Output unavailable / choose another port");menuId_.clear();refresh();
    }

public:
    explicit NativeDlmsWorkspace(LiveAudioEngine& engine):engine_(engine),cap_(asset("FADER-ARI-SILVER.png")),brushed_(asset("dlms-v71-brushed.png")),editorCap_(asset("afs-v3-steel-cap.png")),speakerAsset_(asset("dlms-v72-speaker-skeleton.png")),buttonMetal_(darkenDlmsPadPhoto(asset("geq31_brushed_metal.jpg"))),faderSprite_(asset("dlms-v76-ari-cast-2x.png")){
        setOpaque(true);setWantsKeyboardFocus(true);
        addChildComponent(numeric_);numeric_.setMultiLine(false);numeric_.setInputRestrictions(24,"0123456789.-+eE");
        numeric_.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff0b171d));
        numeric_.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd5edf2));
        numeric_.onReturnKey=[this]{finishEntry();};numeric_.onEscapeKey=[this]{cancelEntry();grabKeyboardFocus();repaint();};
        led_.prepare(10,true);mainLed_.prepare(10,true);
    }
    juce::Component::SafePointer<juce::Component> floatingOwner;
    std::function<void()> onExit;
    std::function<void()> onTuningFocusChanged;
    bool tuningFocused()const noexcept{return focus_;}
    std::function<bool(const juce::KeyPress&)> onZoomKey;
    void setHostedRibbon(bool hosted){
        if(hostedRibbon_==hosted)return;
        hostedRibbon_=hosted;resized();repaint();
    }
    void selectHostedSection(unsigned section){
        if(!hostedRibbon_||!isShowing()||!design()||!geo_.fits)return;
        if(section!=2)closeAfs();
        switch(section){
            case 0:closeDsp();break;
            case 1:openSelectedDsp(Module::inputPeq);break;
            case 2:openAfs();break;
            case 3:openSelectedDsp(Module::routing);break;
            default:break;
        }
        grabKeyboardFocus();
    }
    void present(){
        if(!design())commit(Editor::newStereoFourWay(),model_.revision());
        setVisible(true);toFront(false);grabKeyboardFocus();refresh();startTimerHz(24);
    }
    void dismiss(){focus_=false;pressedAt_={-1,-1};stopTimer();closeAfs();menuId_.clear();closeDsp();split_=trim_=-1;divider_=false;setVisible(false);}
    void visibilityChanged()override{if(!isShowing()){pressedAt_={-1,-1};telemetry_.select(-1,-1);}}
    void resized()override {
        // Geometry invalidates active drag coordinates, not the typed value.
        pressedAt_={-1,-1};dspKnob_.reset();delayDrag_.reset();plotDrag_.reset();split_=trim_=-1;knobDrag_=divider_=false;rebuild();updateAfsView();
        if(entryActive_){
            R target;
            switch(field_){
                case Field::boundary:if(const auto* d=design();d&&fieldBand_>=0&&fieldBand_<int(d->crossoverHz.size()))target=splitCaption(juce::roundToInt(xHz(d->crossoverHz[std::size_t(fieldBand_)])));break;
                case Field::frequency:target=peqReadout(0);break;
                case Field::peqGain:target=peqReadout(1);break;
                case Field::q:target=peqReadout(2);break;
                case Field::delay:target=delayValue(0);break;
                case Field::gain:target=delayValue(1);break;
                case Field::ceiling:target=ceilingValue();break;
                case Field::compThreshold:target=compValue(0);break;
                case Field::compRatio:target=compValue(1);break;
                case Field::compAttack:target=compValue(2);break;
                case Field::compRelease:target=compValue(3);break;
                case Field::compKnee:target=compValue(4);break;
                case Field::compMakeup:target=compValue(5);break;
            }
            if(!target.isEmpty()&&getLocalBounds().contains(target))numeric_.setBounds(target);
            else cancelEntry(); // no valid visible target; never commit an invisible edit
        }
        menuScroll_=std::clamp(menuScroll_,0,std::max(0,menuItemCount()-menuRows()));
    }
#if defined(ARMIX_DLMS_FIELD_SMOKE)
    // Same compiled native component, isolated from device/session startup.
    // Evidence is native BODY raster + logical edit, not HWND or physical FAT.
    static int fieldQualification(const juce::File& output,const juce::String& source){
        if(output.createDirectory().failed())return 1;
        // Match production heap ownership; large PCM blocks never use UI stack.
        auto engineOwner=std::make_unique<LiveAudioEngine>();
        auto& engine=*engineOwner;
        auto viewOwner=std::make_unique<NativeDlmsWorkspace>(engine);
        auto& view=*viewOwner;
        if(!view.faderSprite_.isValid()||view.faderSprite_.getWidth()!=98||view.faderSprite_.getHeight()!=182||!view.buttonMetal_.isValid()||!view.brushed_.isValid()||!view.cap_.isValid()||view.cap_.getWidth()!=36||view.cap_.getHeight()!=77||!view.editorCap_.isValid()||!view.speakerAsset_.isValid()||view.speakerAsset_.getWidth()!=180||view.speakerAsset_.getHeight()!=240)return 2;
        if(!engine.replaceDlmsDesign(engine.dlmsDesignRevision(),Editor::newStereoFourWay()))return 3;
        const auto save=[&](const char* name,int w,int h,bool focus,bool){
            view.focus_=focus;view.setSize(w,h);view.rebuild();
            if(!view.geo_.fits||view.plot().getWidth()<=0||view.plot().getHeight()<=0||(!focus&&view.geo_.visibleOutputs<=0))return false;
            auto raster=view.createComponentSnapshot(view.getLocalBounds(),true,1.f);
            if(!raster.isValid()||raster.getWidth()!=w||raster.getHeight()!=h)return false;
            juce::PNGImageFormat png;auto stream=output.getChildFile(juce::String(name)+".png").createOutputStream();
            if(!stream||!png.writeImageToStream(raster,*stream))return false;
            stream->flush();
            juce::JPEGImageFormat jpeg;jpeg.setQuality(.8f);
            auto jpg=output.getChildFile(juce::String(name)+".jpg").createOutputStream();
            const int width=std::min(w,1280),height=std::max(1,h*width/w);
            return jpg&&jpeg.writeImageToStream(raster.rescaled(width,height,juce::Graphics::highResamplingQuality),*jpg);
        };
        if(!save("default-50-50",956,998,false,false)||!save("full-height",1920,1020,false,false)||!save("full-height-dock",716,1012,false,false)||!save("desktop",1920,944,false,false)||!save("compact-figma",1280,766,false,false)||!save("compact",1024,692,false,false)||
           !save("workarea",1366,652,false,false)||!save("browser-dock-956",956,936,false,false)||!save("browser-dock-716",716,936,false,false)||!save("browser-dock-544-tall",544,936,false,false)||!save("browser-dock-544",544,652,false,false)||!save("browser-dock-288",288,576,false,false)||!save("filter",1024,692,false,true)||
           !save("focus",1366,652,true,false))return 4;
        view.focus_=false;view.setSize(1024,692);view.rebuild();
        bool returned=false;view.onExit=[&returned]{returned=true;};view.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        if(!returned)return 35;
        view.onExit={};
        view.handlePress(view.portKey(0).getCentre());
        if(view.menuId_!="OUT-1"||view.externalStartRow()!=1||!view.menuRowEnabled(0))return 45;
        // Synthetic current device with all pins reserved by the mixer.
        // A click cannot call the global driver or create a phantom route.
        view.menuDevice_="Fixture Speakers";
        view.menuPorts_={{0,0,"Output 1",true},{1,1,"Output 2",true}};
        view.menuExternalDevices_={{L"Fixture USB speakers",L"sample-device-id"}};
        if(view.externalStartRow()!=3||view.menuItemCount()!=4||
           !view.menuRowEnabled(0)||view.menuRowEnabled(1)||view.menuRowEnabled(2)||view.menuRowEnabled(3))return 46;
        if(!save("device-menu",544,652,false,false))return 50;
        const auto menu=view.menuRect();
        const auto firstDevice=view.menuRow(menu,1);
        if(!view.getLocalBounds().contains(menu)||!menu.contains(firstDevice)||firstDevice.getHeight()!=menuPitch)return 51;
        view.handlePress(firstDevice.getCentre());
        if(view.menuId_!="OUT-1"||view.route("OUT-1")||view.externalSide()!=0)return 47;
        if(!save("device-selected",544,652,false,false))return 54;
        engine.loadDlmsLocalIntents({{"OUT-1",{armix::lms::LocalOutputIntent::Type::wasapi,
            "Saved Speakers","saved-endpoint-id",{},0,false}}});
        if(view.retainedMenuOutput()!="Saved Speakers (not connected)"||
           view.menuItemCount()!=5||view.menuRowEnabled(4))return 55;
        view.chooseMenuRow(4);
        if(view.menuId_!="OUT-1"||view.route("OUT-1"))return 56;
        engine.loadDlmsLocalIntents({});
        view.menuId_.clear();view.menuDevice_.clear();view.menuPorts_.clear();view.menuExternalDevices_.clear();view.notice_.clear();
        view.handlePress(view.muteKey(0).getCentre());
        if(!engine.dlmsSavedMute("OUT-1")||!view.menuId_.empty()||view.route("OUT-1"))return 48;
        view.handlePress(view.muteKey(0).getCentre());
        if(engine.dlmsSavedMute("OUT-1"))return 49;
        view.handlePress(view.rackRow(0,0).getCentre());
        if(view.dspId_!="OUT-1"||view.module_!=Module::peq)return 9;
        // Exercise ordinary outside click and output selection without a synthetic close.
        view.setSize(1366,936);view.rebuild();
        view.handlePress({1,view.getHeight()-1});
        if(view.module_!=Module::peq||view.dspId_!="OUT-1")return 36;
        view.handlePress(view.strip(1).withHeight(20).getCentre());
        if(view.module_!=Module::peq||view.dspId_!="OUT-2")return 37;
        view.handlePress(view.rackRow(0,1).getCentre());
        if(view.dspId_!="OUT-1"||view.module_!=Module::compressor)return 10;
        view.handlePress(view.compToggle().getCentre());
        if(!view.dspOutput()||!view.dspOutput()->compressor.enabled)return 11;
        view.handlePress(view.compToggle().getCentre());
        if(view.dspOutput()->compressor.enabled)return 12;
        if(!save("comp-default-50-50",956,936,false,false))return 22;
        {
            const auto b=view.responsePlot();const float threshold=view.dspOutput()->compressor.settings.thresholdDb;
            const auto u=(60.+threshold)/60.;
            const juce::Point<int> hit(juce::roundToInt(b.getX()+u*b.getWidth()),juce::roundToInt(b.getBottom()-u*b.getHeight()));
            const auto dx=std::max(6,b.getWidth()/10)*(threshold>-10.f?-1:1);
            if(!view.beginPlotDrag(hit))return 47;
            view.dragPlot(hit.translated(dx,0),true);view.plotDrag_.reset();
            if(std::abs(view.dspOutput()->compressor.settings.thresholdDb-threshold)<.001f||
               view.dspOutput()->compressor.enabled)return 48;
        }
        if(view.geo_.bank.y-35<view.dspRect().getBottom()+4)return 33;
        view.handlePress(view.rackRow(0,2).getCentre());
        if(view.module_!=Module::delay||view.dspId_!="OUT-1")return 13;
        view.beginEntry(Field::delay,0,2.5,view.delayValue(0));
        view.numeric_.setText("3.25",false);view.setSize(1008,936);
        if(!view.entryActive_||view.numeric_.getText()!="3.25"||view.numeric_.getBounds()!=view.delayValue(0))return 38;
        view.cancelEntry();
        Editor::Edit edit;edit.delayMs=2.5;edit.gainDb=-3.;
        if(!view.editDsp(edit,engine.dlmsDesignRevision())||!view.dspOutput()||view.dspOutput()->delayMs!=2.5||view.dspOutput()->gainDb!=-3.)return 5;
        // Real native gesture goes through the existing canonical scalar intent.
        const auto alignment=view.delayGeometry(view.dspOutput()->delayMs);
        if(!alignment.fits)return 39;
        const auto dragStart=rect(alignment.delayed).getCentre();
        if(!view.beginDelayDrag(dragStart,false))return 40;
        const int dx=alignment.travel/4;const auto expected=delayDragValue(2.5,dx,alignment.travel,alignment.range,false);
        view.dragDelay(dragStart.x+dx,false);
        if(!view.delayDrag_||!view.delayDrag_->moved||view.dspOutput()->delayMs!=2.5||
           std::abs(view.delayDrag_->preview-expected)>.001)return 43;
        if(!view.scalarEdit(Field::gain,0,-2.,engine.dlmsDesignRevision()))return 44;
        view.dragDelay(dragStart.x+dx,true);view.delayDrag_.reset();
        if(!view.dspOutput()||std::abs(view.dspOutput()->delayMs-expected)>.001||view.dspOutput()->gainDb!=-2.)return 41;
        if(!view.scalarEdit(Field::delay,0,2.5,engine.dlmsDesignRevision()))return 42;
        if(!save("delay",544,652,false,false))return 6;
        view.closeDsp();view.handlePress(view.rackRow(view.geo_.firstOutput,3).getCentre());
        if(view.module_!=Module::limiter||!view.dspOutput())return 14;
        const auto wasEnabled=view.dspOutput()->limiterEnabled;view.handlePress(view.limitToggle().getCentre());
        if(view.dspOutput()->limiterEnabled==wasEnabled)return 15;
        if(!save("limiter",544,652,false,false))return 16;
        {
            const auto b=view.limiterPlot();const auto ceiling=view.dspOutput()->ceilingDbfs;
            const juce::Point<int> hit(b.getRight()-8,juce::roundToInt(b.getBottom()+ceiling*b.getHeight()/60.));
            const auto dy=std::max(6,b.getHeight()/10)*(ceiling<-50.?-1:1);
            if(!view.beginPlotDrag(hit))return 49;
            view.dragPlot(hit.translated(0,dy),true);view.plotDrag_.reset();
            if(std::abs(view.dspOutput()->ceilingDbfs-ceiling)<.001||
               view.dspOutput()->limiterEnabled==wasEnabled)return 50;
        }
        view.openSelectedDsp(Module::peq);if(view.module_!=Module::peq)return 17;
        view.handlePress(view.peqAction(0).getCentre());if(view.dspOutput()->peq.empty())return 18;
        if(!view.scalarEdit(Field::frequency,0,1200.,engine.dlmsDesignRevision())||view.dspOutput()->peq[0].frequencyHz!=1200.)return 28;
        const int knobY=view.peqKnobRect(1).getCentreY();if(!view.beginDspKnob(view.peqKnobRect(1).getCentre()))return 29;
        view.dragDspKnob(knobY-24,true);view.dspKnob_.reset();if(view.dspOutput()->peq[0].gainDb<=0.)return 30;
        const auto beforePlot=view.dspOutput()->peq[0];
        const auto plot=view.responsePlot();
        const auto point=view.bandPoint(plot,beforePlot,view.rate(*view.design())).roundToInt();
        if(!view.beginPlotDrag(point))return 45;
        const auto target=point.translated(plot.getWidth()/12,-std::max(5,plot.getHeight()/8));
        view.dragPlot(target,true);view.plotDrag_.reset();
        if(view.dspOutput()->peq[0].frequencyHz<=beforePlot.frequencyHz||
           view.dspOutput()->peq[0].gainDb<=beforePlot.gainDb||
           view.dspOutput()->peq[0].q!=beforePlot.q)return 46;
        if(!save("peq",544,652,false,false))return 19;
        for(const int width:{528,700,1008}){view.setSize(width+16,692);view.rebuild();if(!view.dspRect().contains(view.peqAction(2))||!view.controls().contains(view.peqAction(2)))return 32;}
        view.closeDsp();view.handlePress(view.chainKey(1).getCentre());if(view.module_!=Module::inputPeq)return 25;
        view.closeDsp();view.handlePress(view.mainPeqKey().getCentre());if(view.module_!=Module::inputPeq||view.dspId_.empty())return 34;
        view.handlePress(view.peqAction(0).getCentre());if(view.design()->inputPeq.size()!=1)return 26;
        if(!save("input-peq",700,692,false,false))return 27;
        view.closeDsp();view.handlePress(view.chainKey(0).getCentre());if(view.module_!=Module::routing)return 20;
        if(!save("output-map",544,652,false,false))return 21;
        if(view.mapPort(0).getHeight()<29||!view.editorBody().contains(view.mapPort(view.mapRows()-1)))return 51;
        view.closeDsp();
        if(!engine.dlmsRoutes().empty())return 7;
        // Render the real AFS analyzer output from a reproducible multi-tone PCM fixture,
        // not a decorative hand-authored spectrum and never a runtime fallback.
        auto analyzer=std::make_unique<armix::lms::afs::Analysis>();
        std::array<float,armix::lms::afs::Analysis::hop> testL{},testR{};
        constexpr std::array<double,12> freqs{55.,83.,127.,193.,311.,487.,761.,1181.,1847.,2897.,4547.,7117.};
        for(int block=0;block<16;++block){for(std::size_t i=0;i<testL.size();++i){double value=0.;const double time=(block*testL.size()+i)/48000.;
            for(std::size_t k=0;k<freqs.size();++k)value+=.065/std::sqrt(double(k+1))*std::sin(2.*std::numbers::pi*freqs[k]*time+double(k));
            testL[i]=float(value);testR[i]=-testL[i];}
            analyzer->push(testL,testR,false,true);
        }
        const auto measuredSpectrum=analyzer->programSpectrum();
        const auto saveAfs=[&](const char* name,int w,int h,bool standalone){
            afs::NativeAfsPanel panel(standalone,{});panel.setSize(w,h);
            if(!panel.artworkReady())return false;
            using AfsPanel=afs::NativeAfsPanel;
            if(AfsPanel::rangeLabel(0)[6]!=0x2013||AfsPanel::rangeLabel(1)[7]!=0x2013||
               AfsPanel::scopeLabel()[9]!=0x00b7||AfsPanel::filterListLabel(false)[12]!=0x203a||
               AfsPanel::filterListLabel(true)[0]!=0x2039)return false;
            afs::NativeAfsPanel::Snapshot fixture;fixture.available=true;fixture.mode=afs::NativeAfsPanel::Mode::live;fixture.scopeGeneration=1;fixture.revision=1;fixture.status="TEST FIXTURE / NO HARDWARE";
            constexpr std::array<armix::lms::afs::NotchSpec,5> specs{{{437.2,6.,3.79},{867.4,12.,7.52},{1642.8,9.,14.23},{2783.1,15.,24.11},{6317.6,7.,54.74}}};
            for(int i=0;i<5;++i){const int slot=i<3?i:i+9;const auto n=armix::lms::afs::prepare(specs[std::size_t(i)],48000.);if(!n)return false;fixture.slots[std::size_t(slot)]={*n,std::uint64_t(i+1),i<3,i<3};}
            panel.setReadback(std::move(fixture));if(!panel.seedMeasuredSpectrumForSmoke(measuredSpectrum))return false;
            const auto raster=panel.createComponentSnapshot(panel.getLocalBounds(),true,1.f);
            juce::PNGImageFormat png;auto stream=output.getChildFile(juce::String(name)+".png").createOutputStream();
            if(!raster.isValid()||!stream||!png.writeImageToStream(raster,*stream))return false;
            stream->flush();juce::JPEGImageFormat jpeg;jpeg.setQuality(.85f);auto jpg=output.getChildFile(juce::String(name)+".jpg").createOutputStream();return jpg&&jpeg.writeImageToStream(raster,*jpg);
        };
        if(!saveAfs("afs-standalone",1180,580,true)||!saveAfs("afs-wide",1904,430,false)||!saveAfs("afs-dock",528,366,false)||!saveAfs("afs-standalone-compact",760,600,true)||!saveAfs("afs-split",700,396,false))return 22;
        view.setVisible(true);view.setSize(1920,944);view.rebuild();view.openAfs();if(!view.afsInlineActive_||!view.afsInline_||!view.afsInline_->artworkReady())return 23;
        if(!save("afs-full-dlms",1920,944,false,false)||!save("afs-dock-dlms",544,936,false,false))return 24;
        view.closeAfs();
        return output.getChildFile("report.txt").replaceWithText("DLMS_NATIVE_BODY_SMOKE_PASS "+source+" / offline design and render only")?0:8;
    }
#endif
    void paint(juce::Graphics& g)override {
        g.fillAll(juce::Colour(0xff17191b));
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        const auto* d=design();if(!geo_.fits){key(g,{8,4,std::min(100,std::max(1,getWidth()-16)),dlmsCommandHeight},"Mixer");text(g,"Enlarge mixer for DLMS",{14,38,getWidth()-28,44},14.f);return;}
        if(!hostedRibbon_)metal(g,{8,4,getWidth()-16,dlmsHeaderHeight(getWidth())-2});
        if(d&&!hostedRibbon_){
            key(g,chainKey(3),"Crossover",!afsInlineActive_&&dspId_.empty());
            key(g,chainKey(1),"Input EQ",!dspId_.empty()&&module_==Module::inputPeq);
            key(g,chainKey(2),"AFS",afsInlineActive_||floatingAfsVisible());
            key(g,chainKey(0),"Routing",!dspId_.empty()&&module_==Module::routing);
        }
        if(!afsInlineActive_&&dspId_.empty()&&g.clipRegionIntersects(R(8,graphHeaderY(),getWidth()-16,geo_.graph.y-graphHeaderY()+geo_.graph.h+11))){
        const int titleY=graphHeaderY();
        metal(g,{8,titleY,getWidth()-16,geo_.graph.y-titleY+geo_.graph.h+11});
        identity(g,{9,titleY+1,getWidth()-18,32},juce::Colour(0xff344a55),juce::Colour(0xff19262d));
        key(g,linkKey(),linked_?"Link L/R":"Independent",linked_,true,juce::Colour(0xff73efbb),true,linkKey().contains(controlHover_));
        if(!bankFocus())key(g,focusKey(),focus_?"Outputs":"Focus",focus_,true,juce::Colour(0xff83c8ff),true,focusKey().contains(controlHover_));

        const auto title=juce::String("Crossover");
        const int titleX=geo_.main.w>0?geo_.graph.x+4:18;
        const int titleEnd=(bankFocus()?linkKey().getX():focusKey().getX())-6;
        text(g,title,{titleX,titleY+2,std::max(1,std::min(110,titleEnd-titleX)),27},14.f,juce::Colour(0xffdeeaf0));
        if(titleEnd-titleX>=260)text(g,"LR4 / 24 dB/oct",{titleX+112,titleY+2,148,27},11.f,juce::Colour(0xffa0b5bf));
        if(!d){text(g,notice_,rect(geo_.graph));return;}
        const auto box=rect(geo_.graph),b=plot();g.setColour(juce::Colour(0xff030608));g.fillRect(box);
        for(int db:{0,-6,-12,-24,-36,-48,-60}){g.setColour(juce::Colour(db==0?0xff657984:0xff2c424c));g.drawHorizontalLine(juce::roundToInt(yDb(db)),float(b.getX()),float(b.getRight()));text(g,juce::String(db),{box.getX()+2,juce::roundToInt(yDb(db))-8,std::max(1,b.getX()-box.getX()-8),16},11.f,juce::Colour(0xff9bb4bd),juce::Justification::centredRight);}
        for(int f:{20,50,100,200,500,1000,2000,5000,10000,20000})if(f<=maximumHz(graphRate_)){const int x=juce::roundToInt(xHz(f));g.setColour(juce::Colour(0xff30444c));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));text(g,f>=1000?juce::String(f/1000)+"k":juce::String(f),{x-19,b.getBottom()+4,38,18},11.f,juce::Colour(0xffa7bac2),juce::Justification::centred);}
        {juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(b);for(int i=0;i<d->ways&&i<16;++i){g.setGradientFill(juce::ColourGradient(colour(i).withAlpha(.55f),0.f,float(b.getY()),colour(i).withAlpha(.04f),0.f,float(b.getBottom()),false));g.fillPath(fills_[static_cast<std::size_t>(i)]);}for(int i=0;i<d->ways&&i<16;++i){g.setColour(colour(i));g.strokePath(curves_[static_cast<std::size_t>(i)],juce::PathStrokeType(2.2f));}}
        for(std::size_t i=0;i<d->crossoverHz.size();++i){const int x=juce::roundToInt(xHz(d->crossoverHz[i]));g.setColour(juce::Colour(0xffadbec4));g.drawVerticalLine(x,float(b.getY()),float(b.getBottom()));g.setColour(int(i)==selectedSplit_?juce::Colour(0xffe8f7fa):juce::Colour(0xffadbec4));g.fillEllipse(float(x)-5.5f,yDb(-6.02)-5.5f,11.f,11.f);g.setColour(juce::Colour(0xff344a55));g.fillEllipse(float(x)-4.f,yDb(-6.02)-4.f,8.f,8.f);text(g,d->crossoverHz[i]>=1000.?juce::String(d->crossoverHz[i]/1000.,2)+" kHz":juce::String(d->crossoverHz[i],0)+" Hz",splitCaption(x),12.f,juce::Colour(0xffe4edef),juce::Justification::centred);}
        for(int i=0;i<d->ways;++i){const double lo=i?d->crossoverHz[static_cast<std::size_t>(i-1)]:20.,hi=i+1<d->ways?d->crossoverHz[static_cast<std::size_t>(i)]:maximumHz(graphRate_);text(g,band(i,d->ways),{juce::roundToInt(xHz(std::sqrt(lo*hi)))-44,box.getY()+(getWidth()<1024&&box.getHeight()>=300?16:1),88,22},13.f,colour(i),juce::Justification::centred);}
        } // AFS is a real child view, not an overlaid fake graph.
        if(!d)return;
        if(!focus_){
            const auto bank=rect(geo_.bank),main=rect(geo_.main);
            if(!main.isEmpty()&&g.clipRegionIntersects(main)){
                metal(g,main);
                text(g,"MAIN OUT",main.withHeight(26),13.f,juce::Colour(0xff9ed9ce),juce::Justification::centred);
                const auto mb=mainMeterBox();pocket(g,mb);
                const int left=mb.getX()+5,right=mb.getX()+22;
                levelLane(g,left,mb,mainLanes_[0],true);levelLane(g,right,mb,mainLanes_[1],true);
                for(int db:{0,-12,-24,-36,-48,-60}){if(!levelTick(mb.getHeight(),db))continue;const int y=mb.getY()+6+int((-db)*(mb.getHeight()-12)/60);
                    text(g,juce::String(db),{right+14,y-6,std::max(1,mb.getRight()-right-16),12},10.f,juce::Colour(0xffc3d0d4),juce::Justification::centredRight);}
            }
            metal(g,{8,bank.getY()-35,getWidth()-16,31});
            text(g,getWidth()<480?"Outputs":"Speaker outputs",{18,bank.getY()-35,getWidth()<480?80:164,31},13.f);
            const auto page=pageKey(1);
            const bool paged=geo_.visibleOutputs<int(d->outputs.size());
            if(paged){pageButton(g,pageKey(0),false);pageButton(g,page,true);}
            const int countX=paged?page.getRight()+7:184,countEnd=bankFocus()?focusKey().getX()-5:getWidth()-10;
            const auto assigned=std::count_if(d->outputs.begin(),d->outputs.end(),[this](const auto& p){return route(p.outputId)!=nullptr;});
            const auto count=paged?juce::String(first_+1)+"-"+juce::String(first_+geo_.visibleOutputs)+" / "+juce::String(int(d->outputs.size())):
                juce::String(int(assigned))+" / "+juce::String(int(d->outputs.size()))+" assigned";
            text(g,count,{countX,bank.getY()-33,std::max(1,std::min(220,countEnd-countX)),26},getWidth()<480?10.f:12.f,juce::Colour(0xffa0b5bf));
            if(bankFocus())key(g,focusKey(),"Focus tuning",false,true,juce::Colour(0xff83c8ff),true,focusKey().contains(controlHover_));
            g.setColour(juce::Colour(0xff111416));g.fillRoundedRectangle(rect(geo_.splitter).toFloat(),2.f);
            juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(bank);
            const auto selected=selectedId();
            for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i){
                const auto& p=d->outputs[static_cast<std::size_t>(i)];const auto s=strip(i);const auto* r=route(p.outputId);
                if(!g.clipRegionIntersects(s))continue;
                const auto a=stripAnatomy(s.getHeight());const auto accent=colour(p.section);
                const auto speaker=band(p.section,d->ways)+(p.sourceSide?" R":" L");
                metal(g,s);identity(g,s.reduced(1,0).withHeight(a.identity),accent,accent.withMultipliedBrightness(.42f));
                const auto identityRow=s.withHeight(a.identity);
                text(g,juce::String(i+1).paddedLeft('0',2),identityRow.withTrimmedLeft(8).withWidth(30),10.f,juce::Colour(0xffdeeaf0));
                text(g,speaker,identityRow.withTrimmedLeft(39).withTrimmedRight(7),13.f,juce::Colour(0xffdeeaf0),juce::Justification::centred);
                if(p.outputId==selected){g.setColour(accent.brighter(.18f));g.fillEllipse(float(s.getRight()-11),float(s.getY()+a.identity/2-2),4.f,4.f);}
                const bool editing=dspId_==p.outputId;
                rackItem(g,rackRow(i,0),"PEQ",!p.peq.empty(),editing&&module_==Module::peq);
                rackItem(g,rackRow(i,1),"COMP",p.compressor.enabled,editing&&module_==Module::compressor);
                rackItem(g,rackRow(i,2),"DELAY",p.delayMs>0.,editing&&module_==Module::delay);
                rackItem(g,rackRow(i,3),"LIMITER",p.limiterEnabled,editing&&module_==Module::limiter);
                paintOutputMeter(g,i,p);
                hardwareKey(g,muteKey(i),0,outputMuted(p.outputId),true);
                auto port=portKey(i);
                juce::String status="UNASSIGNED";
                if(r){status="PENDING";if(r->mute)status="MUTED";else if(read_.failed)status="FAILED";else if(read_.pending||read_.appliedRevision!=read_.revision)status="PENDING";else if(fresh()&&r->ordinal>=0&&r->ordinal<Stage::maxPins){switch(read_.status[static_cast<std::size_t>(r->ordinal)]){case Stage::Status::live:status="LIVE";break;case Stage::Status::occupied:status="PORT IN USE";break;case Stage::Status::missing:status="PORT MISSING";break;default:break;}}else status="NO PCM";}
                const auto feedback=engine_.dlmsWasapiFeedback(p.outputId);
                const bool opening=feedback.label.isNotEmpty()&&!feedback.failed;
                const bool unavailable=feedback.label.isNotEmpty()&&feedback.failed&&!r;
                const auto label=outputPortCaption(p.outputId);
                picker(g,port,label,menuId_==p.outputId,r!=nullptr&&!opening);
                if(r||opening||unavailable){
                    const auto c=opening?0xffdfba78:unavailable?0xffe39477:
                        status=="LIVE"?0xff70c58a:status=="MUTED"?0xffc2a16c:0xffe39477;
                    g.setColour(juce::Colour(c));g.fillEllipse(float(port.getRight()-25),float(port.getCentreY()-2),4.f,4.f);
                }
            }
        }
        text(g,notice_.isNotEmpty()?notice_:(read_.pending?"Preparing speaker settings":read_.failed?"Speaker preparation failed":""),{10,getHeight()-26,getWidth()-20,24},11.f);
        if(!afsInlineActive_&&dspId_.empty()&&g.clipRegionIntersects(inspectorRect())){auto in=inspectorRect();recess(g,in);text(g,"Frequency",in.withHeight(30).reduced(12,0),13.f);
            for(int i=0;i<int(d->crossoverHz.size());++i){
                const auto row=boundaryRow(i,int(d->crossoverHz.size()));
                if(row.getBottom()>in.getBottom())break;
                const int side=std::min({64,row.getHeight(),std::max(1,row.getWidth()-74)});
                editorKnob(g,{row.getX(),row.getCentreY()-side/2,side,side},float(fractionAt(d->crossoverHz[static_cast<std::size_t>(i)],graphRate_)),colour(i));
                const auto labels=row.withTrimmedLeft(side+8);
                text(g,band(i,d->ways)+" / "+band(i+1,d->ways),labels.withHeight(17),11.f,colour(i));
                const auto value=labels.withTrimmedTop(18).withHeight(std::min(25,std::max(1,row.getHeight()-18)));
                recess(g,value);text(g,juce::String(d->crossoverHz[static_cast<std::size_t>(i)],1)+" Hz",value,14.f,juce::Colour(0xff95e4f8),juce::Justification::centred);
                // Filter family is stated once in the header.
            }}
        if(const auto* p=dspOutput())paintDsp(g,*p);
        if(!menuId_.empty())paintRouteMenu(g);
    }
    void paintRouteMenu(juce::Graphics& g){
        const auto m=menuRect();
        if(!g.clipRegionIntersects(m))return;
        const auto* selected=model_.output(menuId_);
        const auto sectionColour=selected?colour(selected->section):juce::Colour(0xff79c9df);
        face(g,m,juce::Colour(0xff303a42));
        const auto heading=m.reduced(2,2).withHeight(menuHeader-3);
        g.setColour(juce::Colour(0xff3c4952));g.fillRect(heading);
        g.setColour(sectionColour);g.fillRect(heading.getX(),heading.getY(),3,heading.getHeight());
        const auto caption=selected?band(selected->section,design()->ways)+(selected->sourceSide?" R":" L"):juce::String("SELECT OUTPUT");
        text(g,caption,heading.reduced(12,0),14.f,juce::Colour(0xfff0f7fa));
        text(g,"Audio output",heading.withTrimmedLeft(100).reduced(11,0),12.f,juce::Colour(0xffd5e5ec),juce::Justification::centredRight);
        const auto driver=engine_.dlmsPlaybackBackend();
        const auto retained=retainedMenuOutput();
        const int offered=offeredMenuRows();
        for(int i=menuScroll_;i<std::min(offered+(retained.isNotEmpty()?1:0),menuScroll_+menuRows());++i){
            const auto row=menuRow(m,i);
            const bool displayOnly=i==offered;
            const bool external=i>=externalStartRow()&&!displayOnly,used=!menuRowEnabled(i);
            const bool current=displayOnly?route(menuId_)!=nullptr:menuRowCurrent(i);
            const bool highlighted=i==menuSelection_||row.contains(menuHover_);
            if(highlighted&&!used){
                g.setColour(juce::Colour(0xff4b6674));g.fillRect(row.reduced(0,1));
            }
            juce::String label,tag;
            if(displayOnly)label=retained;
            else if(i==0)label="Unassign";
            else if(external){
                const auto& device=menuExternalDevices_[static_cast<std::size_t>(i-externalStartRow())];
                label=juce::String(device.name.c_str());
                tag=engine_.dlmsWasapiSharesMonitor(device)?"SUM MON":
                    engine_.dlmsWasapiSharesExt(device)?"SUM EXT":
                    externalSide()==0?"WASAPI L":"WASAPI R";
            }else{
                const auto& port=menuPorts_[static_cast<std::size_t>(i-1)];
                label=menuDevice_.isEmpty()?port.name:menuDevice_+" / "+port.name;
                tag=port.sharesExternal?"SUM EXT":driver=="ASIO"?"ASIO":driver.startsWith("Windows Audio")?"WASAPI":"Direct";
            }
            auto bounds=row.reduced(11,0);
            if(current&&i!=0)tag=outputMuted(menuId_)?"MUTED":"IN USE";
            else if(used&&!displayOnly)tag="RESERVED";
            if(current&&i!=0){
                const auto marker=bounds.removeFromLeft(18).getCentre().toFloat();
                juce::Path tick;
                tick.startNewSubPath(marker.x-4.f,marker.y);
                tick.lineTo(marker.x-1.f,marker.y+3.f);
                tick.lineTo(marker.x+5.f,marker.y-3.f);
                g.setColour(sectionColour);
                g.strokePath(tick,juce::PathStrokeType(1.5f));
            }
            if(tag.isNotEmpty())text(g,tag,bounds.removeFromRight(std::min(86,bounds.getWidth()/3)),12.f,
                juce::Colour(used?0xfff2cf8a:0xffc8dae1),juce::Justification::centredRight);
            text(g,label,bounds.withTrimmedRight(5),15.f,juce::Colour(used?0xffbacbd2:0xfff2f8fb));
        }
        const int rows=offered+(retained.isNotEmpty()?1:0);
        juce::String footerText=rows>menuRows()?"Scroll for more / Esc to close":
            offered==1?"No verified output ports":"MAIN stays unchanged / Esc to close";
        if(menuExternalAvailable_){
            if(!menuExternalInventory_)footerText="Looking for Windows output devices…";
            else if(menuExternalInventory_->error.isNotEmpty())footerText=menuExternalInventory_->error;
        }
        const auto foot=m.withTrimmedTop(m.getHeight()-menuFooter).reduced(12,0);
        g.setColour(juce::Colour(0xff51616a));g.drawHorizontalLine(foot.getY(),float(foot.getX()),float(foot.getRight()));
        text(g,footerText,foot,12.f,juce::Colour(0xffcddde4));

    }
    bool beginDelayDrag(juce::Point<int> at,bool fine){
        const auto* p=dspOutput();if(!p||module_!=Module::delay||!menuId_.empty())return false;
        const auto a=delayGeometry(p->delayMs);
        if(!a.fits||!rect(a.delayed).contains(at))return false;
        cancelEntry();delayDrag_=DelayGesture{p->delayMs,a.range,at.x,a.travel,fine};return true;
    }
    void dragDelay(int x,bool final){
        if(!delayDrag_)return;
        auto& d=*delayDrag_;
        if(!d.moved&&std::abs(x-d.x)<2)return;
        d.moved=true;d.preview=delayDragValue(d.base,x-d.x,d.travel,d.range,d.fine);
        if(!final){repaint(delayPanel());repaint(delayCell(0));return;}
        if(const auto* p=dspOutput();p&&std::abs(d.preview-p->delayMs)>.000001){
            // Read current design at release: unrelated readback/edits don't own the pointer.
            // A concurrent edit to this same value still wins over a stale gesture.
            if(std::abs(p->delayMs-d.base)<.000001)scalarEdit(Field::delay,0,d.preview,model_.revision());
            else notice_="Delay changed while dragging";
        }
    }
    bool beginPlotDrag(juce::Point<int> at){
        const auto* p=dspOutput();const auto* d=design();
        if(!p||!d||!menuId_.empty())return false;
        const auto b=module_==Module::limiter?limiterPlot():responsePlot();
        if(b.isEmpty()||!b.expanded(4).contains(at))return false;
        int selected=-1;
        if(isPeq()){
            float distance=14.f;
            const auto& bands=activePeq(*p);
            for(int i=0;i<int(bands.size());++i){
                const auto dist=at.toFloat().getDistanceFrom(bandPoint(b,bands[std::size_t(i)],rate(*d)));
                if(dist<distance){selected=i;distance=dist;}
            }
            if(selected<0)return false;
            selectedBand_=selected;
        }else if(module_==Module::compressor){
            const auto threshold=std::clamp(double(p->compressor.settings.thresholdDb),-60.,0.);
            const double u=(60.+threshold)/60.;
            if(at.toFloat().getDistanceFrom({float(b.getX()+u*b.getWidth()),float(b.getBottom()-u*b.getHeight())})>14.f)return false;
        }else if(module_==Module::limiter){
            const float y=float(b.getBottom()+std::clamp(p->ceilingDbfs,-60.,0.)*b.getHeight()/60.);
            if(std::abs(float(at.y)-y)>12.f)return false;
        }else return false;
        cancelEntry();plotDrag_=PlotGesture{selected,at,model_.revision()};repaint(moduleGraph());return true;
    }
    void dragPlot(juce::Point<int> at,bool final){
        if(!plotDrag_)return;
        auto& drag=*plotDrag_;
        const auto* p=dspOutput();const auto* d=design();
        if(!p||!d||drag.revision!=model_.revision()){plotDrag_.reset();return;}
        if(!drag.moved&&at.getDistanceFrom(drag.origin)<3)return;
        const double now=juce::Time::getMillisecondCounterHiRes();
        if(!final&&drag.last>=0.&&now-drag.last<40.)return;
        const auto b=module_==Module::limiter?limiterPlot():responsePlot();
        if(b.isEmpty())return;
        drag.moved=true;drag.last=now;
        const auto x=std::clamp(double(at.x-b.getX())/b.getWidth(),0.,1.);
        const auto y=std::clamp(double(at.y-b.getY())/b.getHeight(),0.,1.);
        bool ok=false;
        if(isPeq()){
            auto eq=activePeq(*p);
            if(drag.band<0||drag.band>=int(eq.size()))return;
            auto& band=eq[std::size_t(drag.band)];
            const auto frequency=std::min(hzAt(x,rate(*d)),std::min(maximumHz(rate(*d)),maximumHz(d->designRateHz))*.999);
            const auto gain=18.-36.*y;
            if(std::abs(band.frequencyHz-frequency)<.001&&std::abs(band.gainDb-gain)<.001)return;
            band.frequencyHz=frequency;band.gainDb=gain;
            Editor::Edit e;e.peq=std::move(eq);ok=editDsp(e,drag.revision);
        } else if(module_==Module::compressor){
            const auto threshold=60.*(x-1.);
            if(std::abs(threshold-p->compressor.settings.thresholdDb)<.001)return;
            ok=scalarEdit(Field::compThreshold,0,threshold,drag.revision);
        } else if(module_==Module::limiter){
            const auto ceiling=-60.*y;
            if(std::abs(ceiling-p->ceilingDbfs)<.001)return;
            ok=scalarEdit(Field::ceiling,0,ceiling,drag.revision);
        }
        if(ok)drag.revision=model_.revision();
    }
    bool beginDspKnob(juce::Point<int> at,bool fine=false){
        const auto* p=dspOutput();const auto* d=design();if(!p||!d||!menuId_.empty()||!dspRect().contains(at))return false;
        const auto arm=[&](Field field,int band,double base,double lo,double hi,bool log){
            cancelEntry();dspKnob_=KnobGesture{field,band,base,lo,hi,log,at.y,model_.revision()};dspKnob_->fine=fine&&field==Field::delay;return true;
        };
        if(isPeq()&&selectedBand_>=0&&selectedBand_<int(activePeq(*p).size())){
            const auto& b=activePeq(*p)[std::size_t(selectedBand_)];
            if(peqKnobRect(0).contains(at))return arm(Field::frequency,selectedBand_,b.frequencyHz,20.,std::min(maximumHz(rate(*d)),maximumHz(d->designRateHz))*.999,true);
            if(peqKnobRect(1).contains(at))return arm(Field::peqGain,selectedBand_,b.gainDb,-18.,18.,false);
            if(peqKnobRect(2).contains(at))return arm(Field::q,selectedBand_,b.q,.1,18.,true);
        }else if(module_==Module::compressor){
            const auto& c=p->compressor.settings;
            constexpr Field fields[]{Field::compThreshold,Field::compRatio,Field::compAttack,Field::compRelease,Field::compKnee,Field::compMakeup};
            const double values[]{c.thresholdDb,c.ratio,c.attackMs,c.releaseMs,c.kneeDb,c.makeupDb};
            constexpr double lo[]{-60.,1.,.1,10.,0.,-12.},hi[]{0.,20.,100.,2000.,24.,24.};
            for(int n=0;n<6;++n)if(compGeometry().fits&&compCell(n).withTrimmedTop(14).withHeight(38).contains(at))return arm(fields[n],0,values[n],lo[n],hi[n],n==1||n==2||n==3);
        }else if(module_==Module::limiter&&ceilingKnobRect().contains(at))return arm(Field::ceiling,0,p->ceilingDbfs,-60.,0.,false);
        else if(module_==Module::delay){
            if(delayKnob(0).expanded(5,0).getIntersection(delayCell(0)).contains(at))return arm(Field::delay,0,p->delayMs,0.,delayDisplayRange(p->delayMs),false);
            if(delayKnob(1).expanded(5,0).getIntersection(delayCell(1)).contains(at))return arm(Field::gain,0,p->gainDb,-60.,6.,false);
        }
        return false;
    }
    void dragDspKnob(int y,bool final){
        if(!dspKnob_)return;
        auto& k=*dspKnob_;
        if(k.revision!=model_.revision()){dspKnob_.reset();return;}
        if(!k.moved&&std::abs(k.y-y)<5)return;
        const double now=juce::Time::getMillisecondCounterHiRes();
        if(!final&&k.last>=0.&&now-k.last<40.)return;
        k.moved=true;k.last=now;
        const double delta=double(k.y-y)/240.;
        const double value=k.field==Field::delay?delayDragValue(k.base,k.y-y,240,k.hi,k.fine):k.logarithmic?k.base*std::pow(k.hi/k.lo,delta):k.base+delta*(k.hi-k.lo);
        if(k.field==Field::delay){if(const auto* p=dspOutput();p&&std::abs(value-p->delayMs)<.000001)return;}
        if(scalarEdit(k.field,k.band,std::clamp(value,k.lo,k.hi),k.revision))k.revision=model_.revision();
    }
    void mouseDown(const juce::MouseEvent& e)override {grabKeyboardFocus();pressedAt_=e.getPosition();repaint(R(pressedAt_.x-145,pressedAt_.y-45,290,90));if(!beginDelayDrag(e.getPosition(),e.mods.isShiftDown())&&!beginPlotDrag(e.getPosition())&&!beginDspKnob(e.getPosition(),e.mods.isShiftDown()))handlePress(e.getPosition());}
    void handlePress(juce::Point<int> at){
        if(!geo_.fits&&R(8,4,std::min(100,std::max(1,getWidth()-16)),dlmsCommandHeight).contains(at)){pressedAt_={-1,-1};if(onExit)onExit();return;}
        if(!menuId_.empty()){const auto m=menuRect();if(m.contains(at)){
            if(at.y>=m.getY()+menuHeader&&at.y<m.getBottom()-menuFooter)chooseMenuRow(menuScroll_+(at.y-m.getY()-menuHeader)/menuPitch);
            return;
        }menuId_.clear();repaint();}
        if(!hostedRibbon_&&geo_.fits&&chainKey(0).contains(at)){openSelectedDsp(Module::routing);return;}
        if(!dspId_.empty()&&dspRect().contains(at)){dspClick(at);return;}
        if(entryActive_)cancelEntry();
        const auto* d=design();gestureRev_=model_.revision();
        if(!d){if(R(12,6,136,26).contains(at))commit(Editor::newStereoFourWay(),gestureRev_);return;}
        if(!geo_.fits)return;
        if(!hostedRibbon_)for(int n:{1,2,3})if(chainKey(n).contains(at)){
            if(n!=2)closeAfs();
            switch(n){case 0:openSelectedDsp(Module::routing);break;
                case 1:openSelectedDsp(Module::inputPeq);break;
                case 2:openAfs();break;
                case 3:closeDsp();repaint();break;
                case 4:openSelectedDsp(Module::peq);break;case 5:openSelectedDsp(Module::delay);break;
                case 6:openSelectedDsp(Module::compressor);break;case 7:openSelectedDsp(Module::limiter);break;
                case 8:openSelectedDsp(Module::outputMap);break;}return;
        }
        if(afsInlineActive_&&afsBounds().contains(at))return;
        if(focusKey().contains(at)){focus_=!focus_;rebuild();repaint();if(onTuningFocusChanged)onTuningFocusChanged();return;}if(linkKey().contains(at)){linked_=!linked_;repaint();return;}
        if(!focus_&&rect(geo_.splitter).expanded(0,4).contains(at)){divider_=true;startY_=at.y;startOffset_=offset_;return;}
        if(dspId_.empty()&&plot().contains(at)){double nearest=18.;for(int i=0;i<int(d->crossoverHz.size());++i){const auto dist=std::abs(double(xHz(d->crossoverHz[static_cast<std::size_t>(i)]))-at.x);if(dist<nearest){split_=selectedSplit_=i;nearest=dist;}}return;}
        if(dspId_.empty())for(int i=0;i<int(d->crossoverHz.size());++i){auto row=boundaryRow(i,int(d->crossoverHz.size()));if(row.getBottom()<=inspectorRect().getBottom()&&row.contains(at)){split_=selectedSplit_=i;knobDrag_=true;knobStartHz_=d->crossoverHz[static_cast<std::size_t>(i)];startY_=at.y;return;}}
        if(focus_)return;
        if(geo_.visibleOutputs<int(d->outputs.size())&&(pageKey(0).contains(at)||pageKey(1).contains(at))){first_=pageBank(geo_,pageKey(0).contains(at)?-1:1);rebuild();repaint();return;}
        
        for(int i=first_;i<std::min(int(d->outputs.size()),first_+geo_.visibleOutputs);++i)if(strip(i).contains(at)){const auto& p=d->outputs[static_cast<std::size_t>(i)];followOutput(p.outputId);repaint();if(rackRow(i,0).contains(at)||rackRow(i,1).contains(at)||rackRow(i,2).contains(at)||rackRow(i,3).contains(at)){
            const auto mode=rackRow(i,0).contains(at)?Module::peq:rackRow(i,1).contains(at)?Module::compressor:rackRow(i,2).contains(at)?Module::delay:Module::limiter;
            openDsp(p.outputId,mode);}else if(portKey(i).contains(at))openPorts(p.outputId);else if(muteKey(i).contains(at)){if(auto* r=route(p.outputId)){const bool muted=!r->mute;
                if(!model_.mute(gestureRev_,p.outputId,muted))notice_="Route no longer current";
                refresh();}else {engine_.updateDlmsPendingMute(p.outputId,!outputMuted(p.outputId));repaint(muteKey(i));}}else if(faderBay(strip(i)).contains(at)){trim_=i;trimId_=p.outputId;gainStart_=p.gainDb;startY_=at.y;}return;}
    }
    void mouseDoubleClick(const juce::MouseEvent& e)override {
        if(!hostedRibbon_&&chainKey(2).contains(e.getPosition())&&design()){openAfs(true);return;}
        if(afsInlineActive_||!dspId_.empty()||!menuId_.empty())return;
        const auto* d=design();if(!d||!geo_.fits)return;
        const auto at=e.getPosition();
        for(int i=0;i<int(d->crossoverHz.size());++i){
            const int x=juce::roundToInt(xHz(d->crossoverHz[static_cast<std::size_t>(i)]));
            const auto value=splitCaption(x);
            if(value.contains(at)||boundaryRow(i,int(d->crossoverHz.size())).contains(at)){
                split_=-1;knobDrag_=false;selectedSplit_=i;beginEntry(Field::boundary,i,d->crossoverHz[static_cast<std::size_t>(i)],value);return;
            }
        }
    }
    void mouseDrag(const juce::MouseEvent& e)override {if(delayDrag_){dragDelay(e.x,false);return;}if(plotDrag_){dragPlot(e.getPosition(),false);return;}if(dspKnob_){dragDspKnob(e.y,false);return;}if(divider_){offset_=startOffset_+e.y-startY_;rebuild();repaint();return;}if(split_>=0){moveBoundary(knobDrag_?knobStartHz_*std::exp2(double(startY_-e.y)/96.):hzAt(double(e.x-plot().getX())/std::max(1,plot().getWidth()),graphRate_));return;}if(trim_>=0)moveGain(gainStart_+double(startY_-e.y)*66./gainTravel(trim_));}
    void mouseUp(const juce::MouseEvent& e)override {const auto pressed=pressedAt_;pressedAt_={-1,-1};repaint(R(pressed.x-145,pressed.y-45,290,90));if(delayDrag_){dragDelay(e.x,true);delayDrag_.reset();repaint(dspRect());}if(plotDrag_){dragPlot(e.getPosition(),true);plotDrag_.reset();repaint(moduleGraph());}if(dspKnob_){dragDspKnob(e.y,true);dspKnob_.reset();}split_=trim_=-1;divider_=knobDrag_=false;trimId_.clear();}
    void updateControlHover(juce::Point<int> at){
        if(at==controlHover_)return;
        const auto old=controlHover_;controlHover_=at;
        if(!geo_.fits)return;
        for(const auto r:{focusKey(),linkKey(),pageKey(0),pageKey(1)})
            if(r.contains(old)!=r.contains(at))repaint(r);
    }
    void mouseMove(const juce::MouseEvent& e)override {
        updateControlHover(menuId_.empty()?e.getPosition():juce::Point<int>{-1,-1});
        if(menuId_.empty())return;
        const auto m=menuRect();
        if(m.contains(menuHover_)||m.contains(e.getPosition())){menuHover_=e.getPosition();repaint(m);}
    }
    void mouseExit(const juce::MouseEvent&)override {updateControlHover({-1,-1});if(!menuId_.empty()){menuHover_={-1,-1};repaint(menuRect());}}
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w)override {
        if(!menuId_.empty()){menuScroll_=std::clamp(menuScroll_+(w.deltaY<0?3:-3),0,std::max(0,menuItemCount()-menuRows()));repaint();return;}
        if(!dspId_.empty()&&dspRect().contains(e.getPosition())){if((module_==Module::routing||module_==Module::outputMap)&&design()&&w.deltaY!=0.f){mapFirst_=std::clamp(mapFirst_+(w.deltaY<0?1:-1),0,std::max(0,int(design()->outputs.size())-mapRows()));repaint();}return;}
        if(!focus_){const auto delta=std::abs(w.deltaX)>std::abs(w.deltaY)?w.deltaX:w.deltaY;if(delta!=0.f){first_=pageBank(geo_,delta<0?-1:1);rebuild();repaint();}}
    }
    bool keyPressed(const juce::KeyPress& k)override {
        if(onZoomKey&&onZoomKey(k))return true;
        if(k==juce::KeyPress::escapeKey&&!menuId_.empty()){menuId_.clear();repaint();return true;}
        if(!menuId_.empty()){
            if(k==juce::KeyPress::returnKey){
                if(menuSelection_>=0)chooseMenuRow(menuSelection_);
                return true;
            }
            if(k==juce::KeyPress::upKey||k==juce::KeyPress::downKey){
                const int step=k==juce::KeyPress::upKey?-1:1;
                for(int i=menuSelection_+step;i>=0&&i<menuItemCount();i+=step)if(menuRowEnabled(i)){
                    menuSelection_=i;
                    menuScroll_=std::clamp(menuScroll_,std::max(0,i-menuRows()+1),i);
                    repaint(menuRect());break;
                }
                return true;
            }
            return false;
        }
        if(!dspId_.empty()){if(k==juce::KeyPress::escapeKey){closeDsp();return true;}return false;}
        if(k==juce::KeyPress::escapeKey&&afsInlineActive_){closeAfs();repaint();return true;}
        if(k==juce::KeyPress::escapeKey){if(onExit)onExit();return true;}
        const auto* d=design();if(!d||d->crossoverHz.empty())return false;
        if(k==juce::KeyPress::leftKey||k==juce::KeyPress::rightKey){
            selectedSplit_=std::clamp(selectedSplit_+(k==juce::KeyPress::leftKey?-1:1),0,int(d->crossoverHz.size())-1);repaint();return true;
        }
        if(k==juce::KeyPress::upKey||k==juce::KeyPress::downKey){
            split_=std::clamp(selectedSplit_,0,int(d->crossoverHz.size())-1);gestureRev_=model_.revision();
            moveBoundary(d->crossoverHz[static_cast<std::size_t>(split_)]*std::exp2((k==juce::KeyPress::upKey?1.:-1.)*(k.getModifiers().isShiftDown()?1./120.:1./12.)));
            split_=-1;return true;
        }
        return false;
    }
};

// One physical host rectangle and one logical workspace. JUCE transforms
// both painting and pointer coordinates; no per-control scale bookkeeping.
class NativeDlmsViewport final : public juce::Component {
public:
    explicit NativeDlmsViewport(NativeDlmsWorkspace& body):body_(body){addChildComponent(body_);}
    void setZoom(double factor){
        const auto next=std::clamp(factor,.5,2.);
        if(next==zoom_)return;
        zoom_=next;resized();
    }
    void resized()override{
        // Local DLMS fit: keep the requested zoom when it fits; prevent blank
        // child workspace when the actual parent is shorter than its usable geometry.
        if(getWidth()<=0||getHeight()<=0)return;
        const auto effective=std::min({zoom_,double(getWidth())/288.,double(getHeight())/576.});
        body_.setTransform(juce::AffineTransform::scale(float(effective)));
        body_.setBounds(0,0,int(std::ceil(getWidth()/effective)),int(std::ceil(getHeight()/effective)));
    }
private:
    NativeDlmsWorkspace& body_;
    double zoom_=1.;
};
} // namespace armix::lms::ui
