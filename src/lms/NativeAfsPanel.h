// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "AfsV3Layout.h"
#include "AfsSpectrumPresentation.h"
#include "../../engine/lms/AfsPrecisionNotch.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <ARMixReverbInterBinary.h>
#include <functional>
#include <vector>
#include <utility>

namespace armix::lms::ui::afs {
// One reusable native view; the host supplies authoritative snapshots and
// receives intents. No local accepted DSP state, device calls or mock spectrum.
class NativeAfsPanel final : public juce::Component, private juce::Timer {
public:
    using Filter=armix::lms::afs::PreparedNotch;
    enum class Mode {fixed,live,hold,detect,bypass};
    enum class Action {profile,sensitivity,range,lift,settings,ringout,freeze,remove,clearLive,history};
    struct Row { Filter filter{}; std::uint64_t generation{}; bool fixed{},frozen{}; };
    // Explicit Unicode code points: do not rely on narrow-literal decoding
    // across MSVC, JUCE and source serialization.
    static juce::String rangeLabel(int choice){
        const auto dash=juce::String::charToString(0x2013);
        if(choice==1)return juce::String("160 Hz ")+dash+" 8 kHz";
        if(choice==2)return juce::String("500 Hz ")+dash+" 8 kHz";
        return juce::String("80 Hz ")+dash+" 16 kHz";
    }
    static juce::String scopeLabel(){return juce::String("MAIN L/R ")+juce::String::charToString(0x00b7)+" PRE-CROSSOVER";}
    static juce::String filterListLabel(bool focused){
        return focused?juce::String::charToString(0x2039)+" SPECTRUM":juce::String("FILTER LIST ")+juce::String::charToString(0x203a);
    }
    struct Snapshot {
        std::array<Row,24> slots{};
        std::uint64_t scopeGeneration{},revision{};
        double rate=48000.;
        Mode mode=Mode::bypass;
        SpectrumSource source=SpectrumSource::pre;
        juce::String profile="MUSIC",sensitivity="0 dB",range=rangeLabel(0),lift="2 min",status="NOT CONNECTED";
        bool available=false;
        juce::StringArray history;
    };
    struct Intent {
        enum class Kind {mode,spectrum,action} kind{};
        int value{},slot=-1;
        std::uint64_t scopeGeneration{},slotGeneration{};
        int choice=-1;
    };
    using Submit=std::function<void(const Intent&)>;
private:
    struct KeySkin {juce::Image left,middle,right;};
    using Rect=juce::Rectangle<float>;
    Snapshot state_{};
    Submit submit_;
    Layout geo_{};
    SpectrumPresentation spectrum_;
    juce::Image metal_,cap_,close_,background_;
    float backgroundScale_=0.f;
    float rasterScale()const noexcept{return std::clamp(juce::Component::getApproximateScaleFactorForComponent(this),1.f,2.f);}
    std::array<std::array<KeySkin,2>,4> keys_{};
    juce::Path response_;
    std::array<juce::Point<float>,24> markers_{};
    int selected_=-1,first_=0;
    std::vector<int> rows_;
    bool standalone_=false,listFocus_=false,fresh_=false;
    int menuAction_=-1;
    juce::StringArray menuItems_;
    Rect menuBounds_{};
    Intent menuIntent_{};
    juce::ComponentDragger dragger_;
    bool titleDrag_=false;
    static Rect rect(Box b){return {b.x,b.y,b.w,b.h};}
    static juce::Colour color(unsigned rgb){return juce::Colour(0xff000000u|rgb);}
    static juce::Image asset(const char* name){
        for(int i=0;i<BinaryData::namedResourceListSize;++i)
            if(juce::String(BinaryData::getNamedResourceOriginalFilename(BinaryData::namedResourceList[i]))==name){
                int size=0;const auto* bytes=BinaryData::getNamedResource(BinaryData::namedResourceList[i],size);
                return juce::ImageFileFormat::loadFrom(bytes,static_cast<std::size_t>(size));
            }
        return {};
    }
    static juce::Font font(float size){
        static const auto face=juce::Typeface::createSystemTypefaceFor(ARMixReverbInter::InterRegular_ttf,static_cast<std::size_t>(ARMixReverbInter::InterRegular_ttfSize));
        // JUCE total line height is not CSS/Figma em size. Match visible Inter glyphs.
        return juce::Font(juce::FontOptions(face).withHeight(size*1.12f));
    }
    static void text(juce::Graphics& g,const juce::String& s,Rect r,float size=10.f,unsigned rgb=0xcad9de,juce::Justification j=juce::Justification::centredLeft){
        g.setFont(font(size));g.setColour(color(rgb));g.drawText(s,r,j,false);
    }
    static void gradient(juce::Graphics& g,Rect r,unsigned top,unsigned bottom,float radius){
        g.setGradientFill(juce::ColourGradient(color(top),0,r.getY(),color(bottom),0,r.getBottom(),false));
        g.fillRoundedRectangle(r,radius);
    }
    void metal(juce::Graphics& g,Rect r){
        juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(r.getSmallestIntegerContainer());
        g.setColour(color(0x303336));g.fillRect(r);
        if(metal_.isValid()){g.setTiledImageFill(metal_,int(r.getX()),int(r.getY()),1.f);g.fillRect(r);}
        juce::ColourGradient shade(juce::Colour(0xc735383b),0,r.getY(),juce::Colour(0xd9282b2e),0,r.getBottom(),false);
        shade.addColour(.4,juce::Colour(0xcf2e3134));g.setGradientFill(shade);g.fillRect(r);
    }
    static void glass(juce::Graphics& g,Rect r){
        if(r.isEmpty())return;
        g.setColour(juce::Colours::black.withAlpha(.4f));g.fillRoundedRectangle(r.translated(0,2),4);
        juce::ColourGradient gr(color(0x071115),0,r.getY(),color(0x162d35),0,r.getBottom(),false);
        gr.addColour(.6,color(0x12232a));g.setGradientFill(gr);g.fillRoundedRectangle(r,4);
        // Figma inset shadow: retain the recess rather than a flat bordered card.
        for(int i=0;i<4;++i){g.setColour(juce::Colours::black.withAlpha(.20f-float(i)*.04f));g.drawRoundedRectangle(r.reduced(1.f+float(i)),3,1);}
        g.setColour(color(0x74838b));g.drawRoundedRectangle(r.reduced(.5f),4,1);
    }
    static void drawImage(juce::Graphics& g,const juce::Image& i,Rect r){
        if(i.isValid()&&!r.isEmpty())g.drawImage(i,r,juce::RectanglePlacement::stretchToFit);
    }
    void key(juce::Graphics& g,Box b,const juce::String& caption,bool active=false,bool enabled=true){
        auto r=rect(b);if(r.isEmpty())return;
        const int h=int(b.h),idx=h==19?0:h==21?1:h==22?2:3;
        const auto& k=keys_[static_cast<std::size_t>(idx)][active?1u:0u];
        juce::Graphics::ScopedSaveState save(g);if(!enabled)g.setOpacity(.48f);
        // Source exports include -2px horizontal / +4px bottom shadow.
        // 6 logical-pixel edge slices preserve the original corner geometry.
        auto dst=Rect(r.getX()-2,r.getY(),r.getWidth()+4,r.getHeight()+4);
        if(k.left.isValid()&&k.middle.isValid()&&k.right.isValid()){
            drawImage(g,k.left,dst.removeFromLeft(6));auto right=dst.removeFromRight(6);
            drawImage(g,k.middle,dst);drawImage(g,k.right,right);
        }else{ // Missing assets are visible as unavailable, not silently replaced.
            g.setColour(color(0x142027));g.fillRect(r);
            g.setColour(color(0x74838b));g.drawRect(r);
        }
        text(g,caption,r,10,active?0xe7fdff:0xc9d6da,juce::Justification::centred);
    }
    double maxHz()const{return std::clamp(state_.rate*.5,100.,20000.);}
    float xHz(double hz)const{
        auto p=rect(geo_.plot);return p.getX()+p.getWidth()*float(std::log(std::clamp(hz,20.,maxHz())/20.)/std::log(maxHz()/20.));
    }
    float yDb(double db)const{return geo_.plot.y+geo_.plot.h*float(std::clamp(-db/24.,0.,1.));}
    float yRta(float db)const{return geo_.plot.y+geo_.plot.h*std::clamp(-db/60.f,0.f,1.f);}
    double combined(double hz)const{
        if(state_.mode==Mode::bypass)return 0.;
        double d=0.;for(const auto& s:state_.slots)if(s.filter.enabled)d+=armix::lms::afs::responseDb(s.filter,hz,state_.rate);return d;
    }
    void rebuildResponse(){
        response_.clear();if(geo_.plot.w<=0||geo_.plot.h<=0)return;
        std::vector<double> freq;freq.reserve(2100);
        const int steps=std::clamp(int(geo_.plot.w*2),256,2000);
        for(int i=0;i<=steps;++i)freq.push_back(20.*std::pow(maxHz()/20.,double(i)/steps));
        for(const auto& s:state_.slots)if(s.filter.enabled){const auto f=s.filter.spec.hz,b=s.filter.spec.bandwidthHz;
            for(int k=-8;k<=8;++k)freq.push_back(std::clamp(f+b*k/8.,20.,maxHz()));}
        std::sort(freq.begin(),freq.end());
        for(std::size_t i=0;i<freq.size();++i){const auto x=xHz(freq[i]),y=yDb(combined(freq[i]));if(!i)response_.startNewSubPath(x,y);else response_.lineTo(x,y);}
        for(std::size_t i=0;i<state_.slots.size();++i)if(state_.slots[i].filter.enabled){const auto f=state_.slots[i].filter.spec.hz;markers_[i]={xHz(f),yDb(combined(f))};}
    }
    void rebuildRows(){
        rows_.clear();for(int i=0;i<24;++i)if(state_.slots[static_cast<std::size_t>(i)].filter.enabled)rows_.push_back(i);
        if(std::find(rows_.begin(),rows_.end(),selected_)==rows_.end())selected_=rows_.empty()?-1:rows_.front();
        first_=std::clamp(first_,0,std::max(0,int(rows_.size())-visibleRows()));
        if(geo_.compact&&!geo_.listFocus&&selected_>=0){auto it=std::find(rows_.begin(),rows_.end(),selected_);first_=int(it-rows_.begin());}
    }
    int rowHeight()const{return geo_.wide?std::clamp(int((geo_.list.h-94)/5),17,31):geo_.listFocus?24:17;}
    int visibleRows()const{
        if(geo_.compact&&!geo_.listFocus)return 1;
        auto h=geo_.rows.h;if(geo_.selected.h>0)h=std::min(h,geo_.selected.y-geo_.rows.y-38);
        return std::max(1,std::min(geo_.wide?5:24,int(h/float(rowHeight()))));
    }
    void rebuildBackground(){
        background_={};if(!geo_.fits||getWidth()<=0||getHeight()<=0)return;
        const float scale=rasterScale();backgroundScale_=scale;
        background_=juce::Image(juce::Image::ARGB,int(std::ceil(getWidth()*scale)),int(std::ceil(getHeight()*scale)),true);
        juce::Graphics g(background_);g.addTransform(juce::AffineTransform::scale(scale));metal(g,getLocalBounds().toFloat());g.setColour(color(0x66747c));g.drawRect(getLocalBounds().toFloat());
        auto t=rect(geo_.title);juce::ColourGradient rail(color(0x53646e),0,t.getY(),color(0x19282f),0,t.getBottom(),false);rail.addColour(.08,color(0x394b54));g.setGradientFill(rail);g.fillRoundedRectangle(t,2);g.setColour(color(0x687e89));g.drawRoundedRectangle(t.reduced(.5f),2,1);
        auto c=rect(geo_.controls);metal(g,c);g.setColour(color(0x65737a));g.drawRoundedRectangle(c.reduced(.5f),3,1);
        glass(g,rect(geo_.graph));glass(g,rect(geo_.list));
        if(geo_.plot.w<=0)return;
        for(int d:{0,6,12,18,24}){float y=yDb(-d);g.setColour(color(d?0x30454d:0x738c94).withAlpha(.7f));g.drawLine(geo_.plot.x,y,geo_.plot.x+geo_.plot.w,y,1);
            text(g,juce::String(-d),{geo_.graph.x+4,y-7,28,14},9,0xd4c3a1,juce::Justification::centredRight);
            text(g,juce::String(int(-d*2.5)),{geo_.plot.x+geo_.plot.w+5,y-7,30,14},9,0x91d7df);}
        for(int f:{20,50,100,200,500,1000,2000,5000,10000,20000}){
            if(f>maxHz()||(geo_.graph.w<550&&(f==50||f==200||f==2000||f==10000)))continue;
            float x=xHz(f);g.setColour(color(0x30454d).withAlpha(.55f));g.drawLine(x,geo_.plot.y,x,geo_.plot.y+geo_.plot.h,1);
            text(g,f>=1000?juce::String(f/1000)+"k":juce::String(f),{x-18,geo_.plot.y+geo_.plot.h+3,36,15},9,0xa6bbc4,juce::Justification::centred);}
        text(g,"dB",{geo_.graph.x+4,geo_.graph.y+23,28,14},9,0xd4c3a1,juce::Justification::centredRight);
        text(g,"dBFS",{geo_.plot.x+geo_.plot.w+3,geo_.graph.y+23,34,14},9,0x91d7df);
    }
    void send(Intent::Kind kind,int value,int choice=-1){
        if(!submit_||!state_.available)return;
        auto generation=selected_>=0?state_.slots[static_cast<std::size_t>(selected_)].generation:0;
        submit_({kind,value,selected_,state_.scopeGeneration,generation,choice});
    }
    void openAction(int action,Box anchor){
        menuItems_.clear();menuAction_=action;
        switch(static_cast<Action>(action)){
            case Action::profile:menuItems_={"MUSIC","MIXED","SPEECH"};break;
            case Action::sensitivity:menuItems_={"-6 dB","0 dB","+6 dB"};break;
            case Action::range:menuItems_={rangeLabel(0),rangeLabel(1),rangeLabel(2)};break;
            case Action::lift:menuItems_={"OFF","30 sec","2 min","5 min","10 min"};break;
            case Action::history:menuItems_=state_.history;if(menuItems_.isEmpty())menuItems_.add("No captured events");break;
            case Action::settings:menuItems_={"Profile: "+state_.profile,"Sensitivity: "+state_.sensitivity,"Range: "+state_.range,"Live lift: "+state_.lift,"Fixed filters saved / live filters temporary"};break;
            case Action::ringout:menuItems_={"Start fixed capture (no gain change)","Cancel"};break;
            case Action::remove:menuItems_={"Remove selected filter","Cancel"};break;
            case Action::clearLive:menuItems_={"Clear live filters","Cancel"};break;
            default:send(Intent::Kind::action,action);menuAction_=-1;return;
        }
        // Confirmation applies to the exact occupant that opened the menu.
        menuIntent_={Intent::Kind::action,action,selected_,state_.scopeGeneration,selected_>=0?state_.slots[std::size_t(selected_)].generation:0,-1};
        const float w=std::min(float(getWidth()-16),action==int(Action::settings)||action==int(Action::history)?310.f:256.f);
        const float h=std::min(float(getHeight()-16),float(menuItems_.size()*21+12));
        menuBounds_={std::clamp(anchor.x,8.f,std::max(8.f,float(getWidth())-w-8)),std::max(8.f,anchor.y-h-4),w,h};
        repaint();
    }
    double now()const{return juce::Time::getMillisecondCounterHiRes()/1000.;}
    void timerCallback()override{
        if(!isShowing()||geo_.graph.w<=0||state_.source==SpectrumSource::off)return;
        const auto time=now();const bool isFresh=spectrum_.fresh(time),changed=spectrum_.advance(time);
        if(changed||isFresh!=fresh_)repaint(rect(geo_.graph).getSmallestIntegerContainer());
        fresh_=isFresh;
    }
    void syncTimer(){if(isShowing()&&geo_.graph.w>0&&state_.source!=SpectrumSource::off){if(!isTimerRunning())startTimerHz(30);}else stopTimer();}
public:
    std::function<void()> onClose;
    explicit NativeAfsPanel(bool standalone,Submit submit):submit_(std::move(submit)),standalone_(standalone){
        metal_=asset("dlms-v71-brushed.png");cap_=asset("afs-v3-steel-cap.png");close_=asset("afs-v3-close.png");
        const std::array<int,4> heights{19,21,22,25};
        for(std::size_t i=0;i<heights.size();++i)for(int j=0;j<2;++j){
            auto name="afs-v3-key-"+juce::String(heights[i])+(j?"-active.png":"-idle.png");
            auto img=asset(name.toRawUTF8());if(img.isValid()&&img.getWidth()>24){
                auto& k=keys_[i][static_cast<std::size_t>(j)];const int w=img.getWidth(),h=img.getHeight();
                k.left=img.getClippedImage({0,0,12,h});k.middle=img.getClippedImage({12,0,w-24,h});k.right=img.getClippedImage({w-12,0,12,h});
            }
        }
        rows_.reserve(24);setWantsKeyboardFocus(true);
    }
    bool artworkReady()const noexcept{
        if(!metal_.isValid()||!cap_.isValid()||!close_.isValid())return false;
        for(const auto& p:keys_)for(const auto& k:p)if(!k.middle.isValid())return false;return true;
    }
    void setReadback(Snapshot next){
        const bool curve=state_.scopeGeneration!=next.scopeGeneration||state_.revision!=next.revision||state_.rate!=next.rate||state_.mode!=next.mode;
        const bool rate=state_.rate!=next.rate;
        if(!std::isfinite(next.rate)||next.rate<8000.||next.rate>384000.)next.rate=48000.;
        if(state_.source!=next.source||state_.scopeGeneration!=next.scopeGeneration)fresh_=false;
        state_=std::move(next);
        spectrum_.select(state_.source,state_.scopeGeneration);
        rebuildRows();if(rate)rebuildBackground();if(curve)rebuildResponse();syncTimer();repaint();
    }
    bool setSpectrum(const SpectrumPresentation::Frame& f){return spectrum_.accept(f);}
#if defined(ARMIX_DLMS_FIELD_SMOKE)
    // Actual native renderer fixture; only compiled in FIELD smoke builds.
    bool seedMeasuredSpectrumForSmoke(const SpectrumPresentation::Values& values){
        const auto t=now();if(!setSpectrum({values,state_.source,state_.scopeGeneration,1,t}))return false;
        spectrum_.advance(t);spectrum_.advance(t+.24);fresh_=spectrum_.fresh(t+.24);
        return fresh_&&*std::max_element(spectrum_.values().begin(),spectrum_.values().end())>-45.f;
    }
#endif
    void visibilityChanged()override{syncTimer();}
    void parentHierarchyChanged()override{syncTimer();}
    void resized()override{menuAction_=-1;geo_=layout(getWidth(),getHeight(),standalone_,listFocus_);rebuildRows();rebuildBackground();rebuildResponse();syncTimer();}
    void paint(juce::Graphics& g)override{
        if(!geo_.fits){g.fillAll(color(0x303336));text(g,"Expand AFS workspace",getLocalBounds().toFloat(),12);return;}
        if(std::abs(backgroundScale_-rasterScale())>.01f)rebuildBackground();
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        drawImage(g,background_,getLocalBounds().toFloat());
        const bool enabled=state_.available;
        const float titleWidth=geo_.wide?std::min(380.f,geo_.modes[0].x-16.f):geo_.title.w-44;
        text(g,"ARSON AFS  /  ADAPTIVE FEEDBACK SUPPRESSION",{10,3,titleWidth,24},geo_.wide?12.f:11.f,0xe5edf0);
        if(geo_.wide&&geo_.modes[0].x>590)text(g,scopeLabel(),{400,3,geo_.modes[0].x-410,24},11,0xbacfd6);
        const char* modes[]{"FIXED","LIVE","HOLD","DETECT","BYPASS"};
        for(int i=0;i<5;++i)key(g,geo_.modes[static_cast<std::size_t>(i)],modes[i],enabled&&int(state_.mode)==i,enabled);
        if(standalone_)drawImage(g,close_,rect(geo_.close));
        if(geo_.graph.w>0){
            text(g,"SPECTRUM / RESPONSE",{geo_.graph.x+10,geo_.graph.y+3,geo_.graph.w-150,19},10,0xdce8eb);
            const char* sources[]{"PRE","POST","OFF"};
            for(int i=0;i<3;++i)key(g,geo_.rta[static_cast<std::size_t>(i)],sources[i],int(state_.source)==i,enabled);
            juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(rect(geo_.plot).getSmallestIntegerContainer());
            if(state_.source!=SpectrumSource::off){
                const auto& v=spectrum_.values();juce::Path line;
                const float dx=geo_.plot.w/float(v.size()-1);
                line.startNewSubPath(geo_.plot.x,yRta(v[0]));
                for(std::size_t i=1;i<v.size();++i){const float x=geo_.plot.x+dx*float(i),prev=x-dx;
                    line.cubicTo(prev+dx/3.f,yRta(v[i-1]+SpectrumPresentation::tangent(v,i-1)/3.f),x-dx/3.f,yRta(v[i]-SpectrumPresentation::tangent(v,i)/3.f),x,yRta(v[i]));}
                auto fill=line;fill.lineTo(geo_.plot.x+geo_.plot.w,geo_.plot.y+geo_.plot.h);fill.lineTo(geo_.plot.x,geo_.plot.y+geo_.plot.h);fill.closeSubPath();
                // Optics follow the measured crest, not a gain boost or invented signal.
                const float bottom=geo_.plot.y+geo_.plot.h,crest=std::min(bottom-1.f,yRta(*std::max_element(v.begin(),v.end())));
                juce::ColourGradient gr(color(0x64e5eb).withAlpha(.66f),0,crest,color(0x15364d).withAlpha(.08f),0,bottom,false);gr.addColour(.42,color(0x2595b3).withAlpha(.36f));g.setGradientFill(gr);g.fillPath(fill);
                if(*std::max_element(v.begin(),v.end())>-60.f){g.setColour(color(0x64e5eb).withAlpha(.16f));g.strokePath(line,juce::PathStrokeType(3.4f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));}
                if(*std::max_element(v.begin(),v.end())>-60.f){g.setColour(color(0x8be9ef));g.strokePath(line,juce::PathStrokeType(1.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));}
                if(!fresh_)text(g,"NO FRESH RTA",rect(geo_.plot).withHeight(20).reduced(4,0),10,0x91aab6,juce::Justification::centredRight);
            }
            g.setColour(color(0xf2ddad));g.strokePath(response_,juce::PathStrokeType(1.6f));
            if(state_.mode!=Mode::bypass)for(int i:rows_){const auto& s=state_.slots[static_cast<std::size_t>(i)];const auto marker=markers_[static_cast<std::size_t>(i)];const auto x=marker.x,y=marker.y;if(i==selected_){g.setColour(color(0x9adcf0).withAlpha(.18f));g.fillEllipse(x-6.5f,y-6.5f,13,13);}
                const float rad=i==selected_?3.5f:2.5f;g.setColour(color(s.fixed?0x88cce8:0xe6b779));g.fillEllipse(x-rad,y-rad,rad*2,rad*2);}
        }
        const auto l=rect(geo_.list);text(g,"CAPTURED FILTERS",{l.getX()+10,l.getY()+2,l.getWidth()-90,19},10,0xdbe8ed);
        text(g,juce::String(int(rows_.size())).paddedLeft('0',2)+" / 24",{l.getRight()-80,l.getY()+2,70,19},10,0xbce2da,juce::Justification::centredRight);
        if(geo_.compact||geo_.listFocus)text(g,filterListLabel(geo_.listFocus),{l.getRight()-181,l.getY()+2,94,19},9,0x9ee3e9,juce::Justification::centredRight);
        constexpr std::array<float,6> col{.02f,.12f,.32f,.53f,.70f,.85f},cw{.10f,.20f,.21f,.17f,.15f,.14f};
        const char* heads[]{"ID","TYPE","Hz","CUT dB","BW Hz","STATE"};
        auto cell=[&](int i,float y,float h){return Rect(l.getX()+l.getWidth()*col[i],y,l.getWidth()*cw[i]-4,h);};
        for(int i=0;i<6;++i)text(g,heads[i],cell(i,l.getY()+23,15),9,0x8faab5,i>=2&&i<=4?juce::Justification::centredRight:juce::Justification::centredLeft);
        const int rh=rowHeight(),visible=visibleRows();
        {juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(rect(geo_.rows).getSmallestIntegerContainer());
        for(int n=0;n<visible&&n+first_<int(rows_.size());++n){const int i=rows_[static_cast<std::size_t>(n+first_)];const auto& s=state_.slots[static_cast<std::size_t>(i)];const auto& f=s.filter.spec;const float y=geo_.rows.y+n*rh;
            g.setColour(color(i==selected_?0x304b56:n%2?0x17282e:0x111f25));g.fillRect(Rect(l.getX()+5,y,l.getWidth()-10,float(rh-1)));
            const juce::String vals[]{juce::String(i+1).paddedLeft('0',2),s.fixed?"FIXED":"LIVE",juce::String(f.hz,1),juce::String(-f.depthDb,1),juce::String(f.bandwidthHz,2),s.fixed||s.frozen?"LOCK":"CUT"};
            for(int k=0;k<6;++k)text(g,vals[k],cell(k,y,float(rh-1)),k==2?11.f:10.f,k==1||k==5?(s.fixed?0x86c4e4:0xe3b674):0xd4e1e6,k>=2&&k<=4?juce::Justification::centredRight:juce::Justification::centredLeft);
        }}
        if(geo_.wide){
            const float yy=std::min(l.getBottom()-51,geo_.rows.y+visible*rh+8),pitch=(l.getWidth()-35)/24;
            int fixed=0,live=0;for(int i=0;i<24;++i){const auto& s=state_.slots[static_cast<std::size_t>(i)];if(s.filter.enabled)(s.fixed?fixed:live)++;
                Rect lamp(l.getX()+10+i*pitch+(i>=12?7:0),yy,pitch-3,9);gradient(g,lamp,s.filter.enabled?(s.fixed?0xb8eafa:0xf2d193):0x25353d,s.filter.enabled?(s.fixed?0x3c7c9d:0x9b672c):0x25353d,1);g.setColour(color(0x485961));g.drawRect(lamp);}
            text(g,"FIXED "+juce::String(fixed).paddedLeft('0',2)+" / 12",{l.getX()+10,yy+12,l.getWidth()/2-10,15},10,0x8ec4e1);
            text(g,"LIVE "+juce::String(live).paddedLeft('0',2)+" / 12",{l.getCentreX(),yy+12,l.getWidth()/2-10,15},10,0xe1b778,juce::Justification::centredRight);
        }
        if(selected_>=0&&geo_.selected.h>0){const auto s=state_.slots[static_cast<std::size_t>(selected_)].filter.spec;auto r=rect(geo_.selected);glass(g,r);
            text(g,"SELECTED FILTER "+juce::String(selected_+1).paddedLeft('0',2),r.withHeight(23).reduced(10,0),11,0xa7d5e6);
            const char* labels[]{"CENTER FREQUENCY","ATTENUATION","ABS. BANDWIDTH","Q (ABS -3 dB)"};
            const juce::String values[]{juce::String(s.hz,1)+" Hz",juce::String(-s.depthDb,1)+" dB",juce::String(s.bandwidthHz,2)+" Hz",juce::String(s.hz/s.bandwidthHz,1)};
            for(int i=0;i<4;++i){auto row=r.withY(r.getY()+28+i*23).withHeight(20).reduced(10,0);text(g,labels[i],row,10,0x91aab6);text(g,values[i],row,12,0xd6edf0,juce::Justification::centredRight);}
        }
        if(geo_.listFocus&&selected_>=0){
            const auto& f=state_.slots[static_cast<std::size_t>(selected_)].filter.spec;
            const auto y=std::max(geo_.rows.y+visible*rh+6,l.getBottom()-45.f);
            text(g,"SELECTED "+juce::String(selected_+1).paddedLeft('0',2)+" "+juce::String::charToString(0x00b7)+" "+juce::String(f.hz,1)+" Hz / "+juce::String(-f.depthDb,1)+" dB / Q "+juce::String(f.hz/f.bandwidthHz,1),{l.getX()+10,y,l.getWidth()-20,20},10,0xb9d9e2);
        }
        if(geo_.wide){
            const char* labels[]{"PROFILE","SENSITIVITY","DETECT RANGE","LIVE LIFT","SOUNDCHECK","FILTER","","",""};
            const juce::String vals[]{state_.profile,state_.sensitivity,state_.range,state_.lift,"RING-OUT","FREEZE","REMOVE","CLEAR LIVE","HISTORY"};
            for(int i=0;i<9;++i){auto b=geo_.actions[static_cast<std::size_t>(i)];auto x=b.x-(i==1?33.f:0.f);text(g,labels[i],{x,geo_.controls.y+3,b.w+(i==1?33.f:0.f),16},9,0xa4b8c1);key(g,b,vals[i],i==0,enabled);}
            drawImage(g,cap_,{130,geo_.controls.y+23,29,29});
        }else{
            const juce::String vals[]{state_.profile,state_.sensitivity,state_.range,state_.lift,"SETTINGS","RING-OUT","FREEZE","REMOVE","CLEAR LIVE","HISTORY"};
            for(int i=0;i<10;++i)key(g,geo_.actions[static_cast<std::size_t>(i)],vals[i],i==0,enabled);
        }
        text(g,scopeLabel()+"  |  "+(enabled?(artworkReady()?state_.status:state_.status+" / ARTWORK MISSING"):juce::String("NOT CONNECTED")),rect(geo_.footer),9,0xaebfc6);
        if(menuAction_>=0){glass(g,menuBounds_);juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(menuBounds_.getSmallestIntegerContainer());
            for(int i=0;i<menuItems_.size();++i){auto row=Rect(menuBounds_.getX()+6,menuBounds_.getY()+6+i*21,menuBounds_.getWidth()-12,21);if(row.getBottom()>menuBounds_.getBottom())break;
                if(i%2){g.setColour(color(0x243840));g.fillRect(row);}text(g,menuItems_[i],row.reduced(4,0),11);}
        }
    }
    void mouseDown(const juce::MouseEvent& e)override{
        const auto p=e.position;grabKeyboardFocus();
        if(menuAction_>=0){const int action=menuAction_,row=int((p.y-menuBounds_.getY()-6)/21);const bool inside=menuBounds_.contains(p)&&row>=0&&row<menuItems_.size();menuAction_=-1;repaint();
            if(inside&&submit_){if(action<=int(Action::lift)){menuIntent_.choice=row;submit_(menuIntent_);}else if(row==0&&(action==int(Action::ringout)||action==int(Action::remove)||action==int(Action::clearLive)))submit_(menuIntent_);}return;
        }
        if(standalone_&&rect(geo_.close).contains(p)){if(onClose)onClose();return;}
        for(int i=0;i<5;++i)if(rect(geo_.modes[static_cast<std::size_t>(i)]).contains(p)){send(Intent::Kind::mode,i);return;}
        if(standalone_&&rect(geo_.title).contains(p)){if(auto* top=getTopLevelComponent();top&&top!=this){titleDrag_=true;dragger_.startDraggingComponent(top,e);}return;}
        for(int i=0;i<3;++i)if(rect(geo_.rta[static_cast<std::size_t>(i)]).contains(p)){send(Intent::Kind::spectrum,i);return;}
        auto l=rect(geo_.list);if((geo_.compact||geo_.listFocus)&&Rect(l.getRight()-181,l.getY()+2,94,19).contains(p)){listFocus_=!listFocus_;resized();repaint();return;}
        if(rect(geo_.rows).contains(p)){const int row=first_+int((p.y-geo_.rows.y)/rowHeight());if(row>=0&&row<int(rows_.size())){selected_=rows_[static_cast<std::size_t>(row)];repaint();}return;}
        for(int i=0;i<10;++i)if(rect(geo_.actions[static_cast<std::size_t>(i)]).contains(p)){if(state_.available)openAction(geo_.wide&&i>=4?i+1:i,geo_.actions[std::size_t(i)]);return;}
    }
    void mouseDrag(const juce::MouseEvent& e)override {if(titleDrag_)if(auto* top=getTopLevelComponent();top&&top!=this)dragger_.dragComponent(top,e,nullptr);}
    void mouseUp(const juce::MouseEvent&)override {titleDrag_=false;}
    bool keyPressed(const juce::KeyPress& k)override {if(k==juce::KeyPress::escapeKey&&menuAction_>=0){menuAction_=-1;repaint();return true;}return false;}
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w)override{
        if(!rect(geo_.list).contains(e.position)||w.deltaY==0||rows_.empty())return;
        first_=std::clamp(first_+(w.deltaY<0?1:-1),0,std::max(0,int(rows_.size())-visibleRows()));repaint(rect(geo_.list).getSmallestIntegerContainer());
    }
};
} // namespace armix::lms::ui::afs
