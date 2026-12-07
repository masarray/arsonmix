// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqEditorModel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <DynamicEqArtworkData.h>
#include <functional>
#include <iterator>
#include <string>
#include <exception>

namespace armix::builtin_fx::dynamic_eq {
// Native content only: the host owns window chrome, lifetime and audio.
// Coordinates follow approved Figma 27:168 / 27:401 (960x560 logical px).
// No WebView, no standard JUCE knob widgets and no new audio device.
class Editor final : public juce::Component, private juce::Timer {
public:
    explicit Editor(Session& s):model_(s){
        setOpaque(true);setWantsKeyboardFocus(true);
        loadArtwork();buildBase();releaseBakedArtwork();setSize(960,560);
    }
    ~Editor() override {stopTimer();model_.close();if(onClosed)onClosed();}
    std::function<void()> onClosed;
    std::function<void(int,int)> requestSize;
    std::function<void()> toggleFullscreen; // supplied by owned host window
    std::function<void(int)> requestMidiLearn; // supplied by host mapping service
    bool artworkReady() const noexcept {return artworkReady_;}
    void visibilityChanged() override {updateLifecycle();}
    void parentHierarchyChanged() override {updateLifecycle();}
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
    }
    void mouseDown(const juce::MouseEvent& e) override {
        grabKeyboardFocus();pointerDown(logical(e.position),e.mods,e.getNumberOfClicks());
    }
    void mouseDrag(const juce::MouseEvent& e) override {pointerDrag(logical(e.position));}
    void mouseUp(const juce::MouseEvent&) override {pointerUp();}
private:
    // The smoke fixture exercises the exact production pointer routing,
    // not a second implementation or direct writes to DSP parameters.
    friend struct EditorQualification;
    void pointerDown(juce::Point<float> p,juce::ModifierKeys mods,int clicks) {
        if(drag_!=Drag::none)model_.endGesture();
        drag_=Drag::none;repaint();
        if(mods.isPopupMenu()){
            const int h=hitBand(p);
            if(h>=0){model_.select(h);bandMenu();}
            return;
        }
        if(topClick(p))return;
        if(footerClick(p))return;
        if(model_.selected()>=0&&selectedBand().present){
            if(quickBounds().contains(p)){
                auto q=quickBounds();if(rect(q.getX()+121,q.getY()+7,63,25).contains(p))model_.toggleBand();
                return;
            }
            if(model_.details()&&rect(493,243,250,104).contains(p)){
                if(rect(643,289,88,27).contains(p)){detectorMenu();return;}
                for(int i=5;i<7;++i)if(knobRect(i).expanded(4,12).contains(p)){startKnob(i,p);return;}
                return;
            }
            if(rect(183,357,560,120).contains(p)){
                if(rect(207,381,68,24).contains(p))model_.toggleBand();
                else if(rect(531,381,77,23).contains(p))model_.toggleDynamics();
                else if(rect(207,412,90,27).contains(p))shapeMenu();
                else if(rect(674,417,57,34).contains(p))model_.toggleDetails();
                else if(rect(610,380,50,24).contains(p))model_.calibrate();
                else if(rect(254,447,52,22).contains(p))model_.toggleSolo();
                else for(int i=0;i<5;++i)if(knobRect(i).expanded(5,12).contains(p)){startKnob(i,p);break;}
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
    void pointerDrag(juce::Point<float> p) {
        if(drag_==Drag::band)model_.move(xHz(p.x),yDb(p.y));
        else if(drag_==Drag::range)model_.set(Param::range,yDb(p.y)-selectedBand().gain);
        else if(drag_==Drag::knob){
            const double d=(start_.y-p.y)*.006;
            model_.set(params_[std::size_t(knob_)],fromNorm(knob_,startValue_+d));
        }else if(drag_==Drag::amount)model_.setAmount(startValue_+(start_.y-p.y)*.01);
        else if(drag_==Drag::output)model_.setOutput(startValue_+(start_.y-p.y)*.12);
        repaint();
    }
    void pointerUp() {
        if(drag_!=Drag::none)model_.endGesture();
        drag_=Drag::none;repaint();
    }
public:
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto p=logical(e.position);
        if(model_.selected()>=0){
            for(int i=0;i<7;++i){
                if(i>=5&&!model_.details())continue;
                if(knobRect(i).expanded(5,15).contains(p)){
                    numericEdit(i);return;
                }
            }
        }
        if(rect(690,521,80,28).contains(p))model_.setAmount(1.);
        if(rect(785,521,105,28).contains(p))model_.setOutput(0.);
    }
    void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& wheel) override {
        const auto p=logical(e.position);repaint();
        if(model_.selected()>=0&&selectedBand().present){
            for(int i=0;i<7;++i){
                if(i>=5&&!model_.details())continue;
                if(knobRect(i).expanded(5,10).contains(p)){
                    model_.set(params_[std::size_t(i)],fromNorm(i,norm(i)+wheel.deltaY*.08));return;
                }
            }
        }
        const int h=hitBand(p);
        if(h>=0){model_.select(h);model_.set(EditorModel::Param::q,selectedBand().q*std::exp(wheel.deltaY*.4));}
    }
    bool keyPressed(const juce::KeyPress& k) override {
        repaint();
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
        freq,gain,q,range,threshold,attack,release,bandOn,bandOff,dynOn,dynOff,dynPaused,quick,
        lens1,lens2,lens3,lens4,lens5,lens6,meterIdle,meterShade,legendPre,legendPost,legendLive,recess,count};
    static constexpr const char* resources_[]={
        "ambient_svg","grid_svg","header_svg","footer_svg","shell_svg","selector_svg","bell_svg","detail_svg","advanced_svg",
        "freq_svg","gain_svg","q_svg","range_svg","threshold_svg","attack_svg","release_svg",
        "band_on_svg","band_off_svg","dyn_on_svg","dyn_off_svg","dyn_paused_svg","quick_svg",
        "lens1_svg","lens2_svg","lens3_svg","lens4_svg","lens5_svg","lens6_svg",
        "meter_idle_svg","meter_shade_svg","legend_pre_svg","legend_post_svg","legend_live_svg","recess_svg"};
    static_assert(std::size(resources_)==std::size_t(Art::count));
    static constexpr std::array<Param,7> params_{Param::frequency,Param::gain,Param::q,Param::range,Param::threshold,Param::attack,Param::release};
    static constexpr std::array<const char*,7> names_{"FREQ","GAIN","Q","RANGE","THR","ATT","REL"};
    static constexpr std::array<Art,7> knobArts_{Art::freq,Art::gain,Art::q,Art::range,Art::threshold,Art::attack,Art::release};
    static constexpr std::array<std::uint32_t,6> colours_{0xffefb878,0xfff58bb0,0xff9aa8fa,0xff7ee7d9,0xffb993ef,0xff83ccf7};
    static constexpr const char* shapeNames_[]={"Bell","Low Shelf","High Shelf","High Pass","Low Pass","Notch"};
    static R rect(float x,float y,float w,float h) noexcept {return {x,y,w,h};}
    static R plot() noexcept {return rect(49,63,828,420);}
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
        label(g,"Dynamic EQ",rect(32,19,174,27),18.f,ink(),juce::Justification::centredLeft);
        label(g,"12 dB",rect(856,47,47,17),10.f,ink());
        art(g,Art::legendPre,rect(634,57,19,5));label(g,"Static",rect(653,49,36,17),9.5f,muted());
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
        if(isShowing()){model_.open();model_.setSpectrumEnabled(analyzerMode_!=3);if(!isTimerRunning())startTimerHz(30);}
        else{stopTimer();drag_=Drag::none;model_.close();if(onClosed)onClosed();spectrum_={};displaySpectrum_.reset();lastSpectrumMs_=0.;pre_.clear();post_.clear();meterDb_.fill(-120.f);holdDb_.fill(-120.f);holdTicks_={};}
    }
    void timerCallback() override {
        const bool changed=model_.refresh();
        MeterFrame mf;const bool meter=model_.readMeter(mf);
        bool meterChanged=false;
        for(std::size_t i=0;i<2;++i){
            const float old=meterDb_[i],held=holdDb_[i];
            const float db=meter?float(20.*std::log10(std::max(1.e-6,double(mf.peak[i])))):-120.f;
            meterDb_[i]=std::max(db,std::max(-120.f,old-.8f));
            if(db>=held&&db>-120.f){holdDb_[i]=db;holdTicks_[i]=30;}
            else if(holdTicks_[i])--holdTicks_[i];
            else holdDb_[i]=std::max(meterDb_[i],std::max(-120.f,held-.8f));
            meterChanged|=old!=meterDb_[i]||held!=holdDb_[i];
        }
        bool fresh=model_.readSpectrum(frame_)&&analyzerMode_!=3;
        if(fresh){
            computer_.compute(frame_,spectrum_);
            const double now=juce::Time::getMillisecondCounterHiRes();
            displaySpectrum_.update(spectrum_,lastSpectrumMs_>0.?(now-lastSpectrumMs_)*.001:1./30.);
            lastSpectrumMs_=now;updateSpectrumPaths();
        }
        if(changed)updateEqPaths();
        if(changed||fresh||meterChanged||drag_!=Drag::none)repaint();
    }
    void updateEqPaths(){
        const auto& s=model_.snapshot();combined_.clear();staticCurve_.clear();
        auto nominal=s;
        for(auto& b:nominal.bands)b=nominalBand(b.settings,s.sampleRate);
        for(auto& p:bandPaths_)p.clear();
        for(auto& p:rangePaths_)p.clear();
        dashedStatic_.clear();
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
        const float dash[]={4.f,4.f};
        juce::PathStrokeType(1.f).createDashedStroke(dashedStatic_,staticCurve_,dash,2);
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
    static void filledCurve(juce::Graphics& g,const juce::Path& p,float baseline,juce::Colour colour){
        if(p.isEmpty())return;
        auto fill=p;const auto b=p.getBounds();fill.lineTo(b.getRight(),baseline);fill.lineTo(b.getX(),baseline);fill.closeSubPath();
        g.setColour(colour.withAlpha(.12f));g.fillPath(fill);
        g.setColour(colour.withAlpha(.7f));g.strokePath(p,juce::PathStrokeType(1.f));
    }
    void drawGraph(juce::Graphics& g){
        juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(plot().toNearestInt());
        if(analyzerMode_==0||analyzerMode_==1)spectrumCurve(g,pre_,false);
        if(analyzerMode_==0||analyzerMode_==2)spectrumCurve(g,post_,true);
        for(std::size_t i=0;i<bandCount;++i){
            filledCurve(g,bandPaths_[i],230.312f,bandColour(i));
            if(!rangePaths_[i].isEmpty()){
                g.setColour(bandColour(i).withAlpha(.18f));g.fillPath(rangePaths_[i]);
                g.setColour(bandColour(i).withAlpha(.4f));g.strokePath(rangePaths_[i],juce::PathStrokeType(.6f));
            }
        }
        g.setColour(col(0xff9fb8c7).withAlpha(.55f));
        g.fillPath(dashedStatic_);
        g.setColour(col(0xffcceaf5).withAlpha(.14f));g.strokePath(combined_,juce::PathStrokeType(6.f));
        g.setColour(col(0xffd8f4ff));g.strokePath(combined_,juce::PathStrokeType(2.1f));
        for(std::size_t i=0;i<bandCount;++i){
            const auto b=model_.band(i);if(!b.present)continue;
            const auto p=point(b);
            const auto a=static_cast<Art>(std::size_t(Art::lens1)+i%6);
            art(g,a,rect(p.x-18,p.y-18,36,36),b.enabled?1.f:.36f);
            if(int(i)==model_.selected()){
                g.setColour(accent());g.drawEllipse(rect(p.x-11,p.y-11,22,22),1.2f);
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
    static juce::Colour meterColour(int i){
        static constexpr std::array<float,8> pos{0.f,.24f,.43f,.62f,.74f,.85f,.94f,1.f};
        static constexpr std::array<std::uint32_t,8> rgb{0xff139b3d,0xff37d443,0xff68ed35,0xffcce732,0xfff1d82d,0xffffab22,0xfff87824,0xffe83e2e};
        const float v=float(i)/29.f;
        for(std::size_t j=1;j<pos.size();++j)if(v<=pos[j])return col(rgb[j-1]).interpolatedWith(col(rgb[j]),(v-pos[j-1])/(pos[j]-pos[j-1]));
        return col(rgb.back());
    }
    void drawMeters(juce::Graphics& g){
        for(int ch=0;ch<2;++ch){
            const float db=meterDb_[std::size_t(ch)];
            const int cells=std::clamp(int(std::ceil((db+60.)/2.)),0,30);
            const float x=919.f+10.f*ch;
            for(int i=0;i<cells;++i){
                g.setColour(meterColour(i));
                g.fillRect(rect(x+2,471.f-14.f*i,6,12));
            }
            const int held=std::clamp(int(std::ceil((holdDb_[std::size_t(ch)]+60.f)/2.f)),0,30);
            if(held>cells){g.setColour(meterColour(held-1));g.fillRect(rect(x+2,471.f-14.f*(held-1),6,12));}
            art(g,Art::meterShade,rect(x,63,10,420));
        }
        const float peak=std::max(holdDb_[0],holdDb_[1]);
        label(g,peak>-120.f?number(peak):juce::String::fromUTF8("-\xe2\x88\x9e"),rect(912,47,34,16),9.5f,ink());
    }
    void drawHeader(juce::Graphics& g){
        label(g,juce::String::fromUTF8("\xe2\x86\xb6"),rect(252,16,32,22),17.f);label(g,juce::String::fromUTF8("\xe2\x86\xb7"),rect(282,16,32,22),17.f);
        label(g,model_.abIndex()==0?"A/B":"B/A",rect(321,17,36,22),11.f);
        label(g,"Copy",rect(358,17,40,22),11.f);
        label(g,juce::String::fromUTF8("\xe2\x80\xb9"),rect(405,16,33,22),17.f);label(g,juce::String::fromUTF8("\xe2\x80\xba"),rect(571,16,32,22),17.f);
        label(g,presetNames_[std::size_t(preset_)],rect(441,16,123,24),12.f);
        g.setColour(model_.fxEnabled()?col(0xffb4dc8f):muted().withAlpha(.5f));g.fillEllipse(rect(633,24,6,6));
        label(g,model_.fxEnabled()?"FX ON":"FX OFF",rect(640,17,48,22),9.5f);
        label(g,"Delta",rect(690,17,40,22),11.f,model_.monitor().delta?accent():muted());
        label(g,"Help",rect(745,17,40,22),11.f,muted());
        label(g,number(100.*zoom_,0)+"%",rect(801,17,50,22),11.f);
        label(g,juce::String::fromUTF8("\xe2\x9b\xb6"),rect(904,16,28,22),15.f,toggleFullscreen?ink():muted().withAlpha(.5f));
        label(g,analyzerMode_==0?"PRE / POST":analyzerMode_==1?"PRE":analyzerMode_==2?"POST":"ANALYZER OFF",rect(49,48,105,17),8.5f,muted(),juce::Justification::centredLeft);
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
        const auto b=knobRect(i);art(g,knobArts_[std::size_t(i)],b);
        const float x=b.getCentreX(),y=b.getCentreY(),r=b.getWidth()*.44f;
        constexpr float start=-2.35f,end=2.35f;
        const float angle=start+float(std::clamp(norm(i),0.,1.))*(end-start);
        juce::Path arc;arc.addCentredArc(x,y,r,r,0,start,angle,true);
        g.setColour(accent());g.strokePath(arc,juce::PathStrokeType(1.1f));
        g.setColour(ink());g.drawLine(x+std::sin(angle)*r*.52f,y-std::cos(angle)*r*.52f,
                                       x+std::sin(angle)*r*.78f,y-std::cos(angle)*r*.78f,1.1f);
        label(g,names_[std::size_t(i)],rect(x-28,b.getBottom()+1,56,13),9.2f,muted());
        label(g,valueText(i),rect(x-34,b.getBottom()+14,68,14),10.5f);
    }
    void drawInspector(juce::Graphics& g){
        const auto b=selectedBand();const auto i=std::size_t(model_.selected());
        art(g,Art::shell,rect(183,357,560,120));
        art(g,b.enabled?Art::bandOn:Art::bandOff,b.enabled?rect(204,379.5f,74,30):rect(207,381,68,24));
        const Art dyn=!b.dynamicsEnabled?Art::dynOff:!b.enabled?Art::dynPaused:Art::dynOn;
        art(g,dyn,dyn==Art::dynOn?rect(528,379.5f,83,29):rect(531,381,77,23));
        label(g,juce::String(int(i+1)).paddedLeft('0',2),rect(277,380,27,24),11.f,accent());
        art(g,Art::selector,rect(207,412,90,27));
        if(b.shape==Shape::bell)art(g,Art::bell,rect(215,419,24,13));
        label(g,shapeNames_[std::size_t(b.shape)],rect(240,414,49,22),10.f);
        label(g,juce::String::fromUTF8("\xe2\x8c\x84"),rect(282,415,13,20),11.f,muted());
        label(g,"Stereo",rect(204,446,45,21),10.5f,muted());
        label(g,"Solo",rect(257,446,42,21),10.5f,model_.monitor().solo==int(i)?accent():muted());
        for(int k=0;k<5;++k)drawKnob(g,k);
        label(g,"Manual",rect(611,380,49,24),10.f,muted());
        const auto reduction=model_.snapshot().bands[i].dynamicDb;
        label(g,signedDb(reduction),rect(670,376,62,23),10.5f,accent());
        g.setColour(col(0xff10202a));g.fillRoundedRectangle(rect(677,401,50,4),2);
        g.setColour(accent());g.fillRoundedRectangle(rect(677,401,50.f*float(std::min(1.,std::abs(reduction)/std::max(.1,std::abs(b.range)))),4),2);
        art(g,Art::detail,rect(673,417,60,38));
        label(g,model_.details()?juce::String::fromUTF8("Details \xe2\x8c\x84"):juce::String::fromUTF8("Details \xe2\x8c\x83"),rect(677,419,52,30),9.5f,ink());
    }
    void drawAdvanced(juce::Graphics& g){
        art(g,Art::advanced,rect(493,243,250,104));
        label(g,"DYNAMICS DETAILS",rect(507,247,170,18),10.5f,ink(),juce::Justification::centredLeft);
        drawKnob(g,5);drawKnob(g,6);
        label(g,"Detector",rect(643,268,88,16),10.f,muted(),juce::Justification::centredLeft);
        art(g,Art::selector,rect(643,289,88,27));
        const auto b=selectedBand();
        const bool external=b.detector==Detector::external;
        label(g,external?"External":"Internal",rect(649,291,64,22),10.5f);
        label(g,juce::String::fromUTF8("\xe2\x8c\x84"),rect(715,291,13,22),11.f,muted());
        label(g,external&&!model_.snapshot().externalAvailable?"SC missing":"Timing: manual",rect(642,320,93,18),9.5f,external&&!model_.snapshot().externalAvailable?col(0xffefb878):muted());
    }
    R quickBounds() const {
        const auto p=point(selectedBand());
        float x=std::clamp(p.x+19.f,52.f,679.f),y=std::clamp(p.y-32.f,66.f,291.f);
        if(model_.details()&&rect(493,243,250,104).intersects(rect(x,y,196,58)))y=178.f;
        return rect(x,y,196,58);
    }
    void drawQuick(juce::Graphics& g){
        const auto b=selectedBand();const auto q=quickBounds();
        g.setColour(col(0xff263a47));g.fillRoundedRectangle(q,5);
        label(g,valueText(0),rect(q.getX()+11,q.getY()+6,96,21),13.f,ink(),juce::Justification::centredLeft);
        label(g,valueText(1),rect(q.getX()+11,q.getY()+31,67,20),10.5f,accent(),juce::Justification::centredLeft);
        label(g,"Q "+number(b.q,2),rect(q.getX()+71,q.getY()+31,47,20),10.f,muted());
        if(b.enabled)art(g,Art::quick,rect(q.getX()+117,q.getY()+5,71,33));
        else art(g,Art::bandOff,rect(q.getX()+121,q.getY()+7,63,25));
        label(g,!b.enabled?"BYPASSED":b.dynamicsEnabled?"DYNAMIC":"STATIC",rect(q.getX()+121,q.getY()+34,63,15),8.f,accent());
    }
    void drawFooter(juce::Graphics& g){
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
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
            [safe=juce::Component::SafePointer<Editor>(this),f](int id){if(safe&&id){f(*safe,id);safe->repaint();}});
    }
    void shapeMenu(){
        const int slot=model_.selected();
        juce::PopupMenu m;for(int i=0;i<6;++i)m.addItem(i+1,shapeNames_[i],true,int(selectedBand().shape)==i);
        menu(m,[slot](Editor& e,int id){if(e.model_.selected()==slot)e.model_.shape(Shape(id-1));});
    }
    void detectorMenu(){
        const int slot=model_.selected();
        juce::PopupMenu m;m.addItem(1,"Internal",true,selectedBand().detector==Detector::internal);
        m.addItem(2,"External",true,selectedBand().detector==Detector::external);
        menu(m,[slot](Editor& e,int id){if(e.model_.selected()==slot)e.model_.detector(id==1?Detector::internal:Detector::external);});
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
    static constexpr std::array<const char*,4> presetNames_{"Custom","Vocal Presence","De-harsh","Low cleanup"};
    void selectPreset(int id){
        preset_=std::clamp(id,0,3);EditorModel::Program p{};
        auto make=[&](int i,double f,double gain,double q,Shape shape,bool dynamic,double range){
            auto& b=p[std::size_t(i)];b.present=b.enabled=true;b.frequency=f;b.gain=gain;b.q=q;b.shape=shape;
            b.dynamicsEnabled=dynamic;b.range=range;};
        if(preset_==1){make(0,75,0,.71,Shape::highPass,false,0);make(1,260,-2,1.2,Shape::bell,true,-3);make(2,2800,2,1.1,Shape::bell,true,-3);make(3,11000,1.5,.71,Shape::highShelf,false,0);}
        else if(preset_==2){make(0,3200,0,2.4,Shape::bell,true,-5);make(1,7100,-1,3,Shape::bell,true,-5);}
        else if(preset_==3){make(0,65,0,.71,Shape::highPass,false,0);make(1,180,-2,1.3,Shape::bell,true,-4);}
        model_.loadProgram(p);model_.select(preset_?0:-1);
    }
    bool topClick(P p){
        if(p.y<9||p.y>45)return false;
        if(rect(252,9,31,36).contains(p))model_.undo();
        else if(rect(283,9,32,36).contains(p))model_.redo();
        else if(rect(321,9,36,36).contains(p))model_.swapAB();
        else if(rect(358,9,43,36).contains(p))model_.copyToOther();
        else if(rect(405,9,33,36).contains(p))selectPreset((preset_+3)%4);
        else if(rect(571,9,32,36).contains(p))selectPreset((preset_+1)%4);
        else if(rect(441,9,123,36).contains(p)){juce::PopupMenu m;for(int i=0;i<4;++i)m.addItem(i+1,presetNames_[std::size_t(i)],true,i==preset_);menu(m,[](Editor& e,int id){e.selectPreset(id-1);});}
        else if(rect(626,9,62,36).contains(p))model_.toggleFx();
        else if(rect(690,9,40,36).contains(p))model_.toggleDelta();
        else if(rect(745,9,40,36).contains(p))juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,"Dynamic EQ","Double-click graph: add band. Drag point: frequency/gain. Alt-click: bypass. Wheel: Q. Right-click: band menu. Double-click knob: numeric entry. Delete: remove band. Auto: one-shot threshold calibration.");
        else if(rect(801,9,50,36).contains(p)){juce::PopupMenu m;for(int i=0;i<4;++i)m.addItem(i+1,number((i+2)*25,0)+"%");menu(m,[](Editor& e,int id){e.zoom_=(id+1)*.25;const int w=juce::roundToInt(960*e.zoom_),h=juce::roundToInt(560*e.zoom_);if(e.requestSize)e.requestSize(w,h);else e.setSize(w,h);});}
        else if(rect(904,9,28,36).contains(p)){if(toggleFullscreen)toggleFullscreen();}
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
    juce::Image base_;
    juce::Path combined_,staticCurve_,dashedStatic_,pre_,post_;
    std::array<juce::Path,bandCount> bandPaths_{},rangePaths_{};
    std::array<float,2> meterDb_{-120.f,-120.f},holdDb_{-120.f,-120.f};
    std::array<unsigned,2> holdTicks_{};
    bool artworkReady_=false;
    int analyzerMode_=0,preset_=0,knob_=0;
    double zoom_=1.,startValue_=0.;
    P start_{};
    Drag drag_=Drag::none;
};
} // namespace armix::builtin_fx::dynamic_eq
