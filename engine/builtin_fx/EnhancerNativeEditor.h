// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EnhancerProcessor.h"
#include "enhancer/Presets.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include "../../src/MixerLedMeter.h"
#include "../../src/native_mixer/NativeMixerMeterArtwork.h"
#include <NativeEnhancerArtwork.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
// The common window hosts this view. CONTROL publishes only ACKed parameters
// from the retained live insert; neither a closed window nor this view owns DSP.
class EnhancerNativeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    using Parameters=enhancer::Parameters;
    using Reply=std::function<void(bool)>;
    struct Host {
        std::function<bool()> canEdit;
        std::function<bool(Parameters,std::uint64_t,Reply)> submit;
        std::function<armix::ui::BuiltInFxBypass()> bypass;
        std::function<void()> toggle;
        bool detached=false;
    };
    explicit EnhancerNativeEditor(EnhancerProcessor& p):AudioProcessorEditor(p),processor(p),accepted(p.accepted()){
        setOpaque(true);setResizable(true,false);setResizeLimits(590,292,1080,490);
        meterPainter.prepare(meterRows);
        close.useGeq31Lens();
        for(unsigned i=0;i<knobs.size();++i){
            auto& k=knobs[i];auto& v=values[i];
            k.setComponentID(ids[i]);k.setName(labels[i]);k.setTitle(labels[i]);
            k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);k.setLookAndFeel(&look);
            k.setRange(i==5?-12.:0.,i==5?6.:1.,i==5?.1:.01);k.setWantsKeyboardFocus(true);
            const auto initial=Parameters{};
            k.setDoubleClickReturnValue(true,get(initial,i));
            k.onDragStart=[this,i]{dragging[i]=true;};
            k.onDragEnd=[this,i]{dragging[i]=false;update();};
            k.onValueChange=[this,i]{edit(i,float(knobs[i].getValue()));};
            addAndMakeVisible(k);
            v.setColour(juce::Label::textColourId,juce::Colour(0xffcff4ff));
            v.setFont(lcdFont(15.f));v.setJustificationType(juce::Justification::centred);v.setComponentID(juce::String(ids[i])+".lcd");
            v.setInterceptsMouseClicks(false,false);addAndMakeVisible(v);
        }
        for(auto* k:{&prev,&next,&preset,&smart}){
            k->setLookAndFeel(&look);k->setWantsKeyboardFocus(true);addAndMakeVisible(*k);
        }
        addAndMakeVisible(power);
        prev.setTitle("Previous preset");next.setTitle("Next preset");preset.setTitle("Factory preset");
        power.setTitle("Enhancer rack power");smart.setTitle("Smart adaptive protection");
        smart.setComponentID("smart");power.setComponentID("enhancer.power");
        smart.setToggleable(true);
        prev.onClick=[this]{step(-1);};next.onClick=[this]{step(1);};
        preset.onClick=[this]{showPresets();};
        smart.onClick=[this]{auto p=shown();p.smart=!p.smart;request(p);};
        power.onClick=[this]{if(host.toggle)host.toggle();};
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        addAndMakeVisible(close);setSize(910,360);update();
    }
    ~EnhancerNativeEditor()override {
        stopTimer();
        for(auto& k:knobs)k.setLookAndFeel(nullptr);
        for(auto* k:{&prev,&next,&preset,&smart})k->setLookAndFeel(nullptr);
    }
    void bindHost(Host h){host=std::move(h);update();}
    bool choosePreset(unsigned index){
        if(index>=enhancer::presets.size())return false;
        return request(enhancer::presets[index].params);
    }
    void setHostVisible(bool up){
        if(up){update();startTimerHz(24);}else{stopTimer();meters={};dragging.fill(false);knobEdit=false;draft.reset();}
    }
    void paint(juce::Graphics& g)override{
        const auto b=getLocalBounds();
        g.fillAll(juce::Colour(0xff111111));
        const auto cap=b.withHeight(header), body=b.withTrimmedTop(header).withTrimmedBottom(footer);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff212222),0,0,juce::Colour(0xff101111),0,float(header),false));g.fillRect(cap);
        if(const auto* brand=art().brand.get())
            brand->drawWithin(g,cap.withTrimmedLeft(19).withWidth(std::min(155,getWidth()/4)).reduced(0,5).toFloat(),
                juce::RectanglePlacement::centred,1.f);
        g.setColour(juce::Colour(0xff060707));g.drawHorizontalLine(header-1,0.f,float(getWidth()));
        g.drawImage(art().grain,body.toFloat(),juce::RectanglePlacement::stretchToFit);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xe7111213),body.getTopLeft().toFloat(),
            juce::Colour(0xce121415),body.getBottomRight().toFloat(),false));g.fillRect(body);
        for(int x:{body.getX()+9,body.getRight()-15})for(int y:{body.getY()+9,body.getBottom()-15}){
            const auto screw=juce::Rectangle<float>(float(x),float(y),6.f,6.f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe0c289),screw.getTopLeft(),
                juce::Colour(0xff4e3417),screw.getBottomRight(),false));g.fillEllipse(screw);
            g.setColour(juce::Colour(0xff6c502a));g.drawLine(float(x)+1,float(y)+4,float(x)+5,float(y)+2,1.f);
        }
        auto tubes=tubeBounds();
        auto drawTube=[&](juce::Rectangle<int> socket){
            socket=socket.withSizeKeepingCentre(std::min(83,socket.getWidth()),132);
            g.setColour(juce::Colour(0xff0d1010));g.fillRoundedRectangle(socket.toFloat(),17.f);
            g.drawImage(art().cold,socket.toFloat().reduced(3,2),juce::RectanglePlacement::centred);
            if(heater>0.f){
                juce::Graphics::ScopedSaveState optics(g);
                const auto glass=socket.toFloat().reduced(7.f,10.f);
                const auto glow=glass.withSizeKeepingCentre(glass.getWidth(),glass.getHeight()*.58f)
                                     .withCentre({glass.getCentreX(),glass.getY()+glass.getHeight()*.69f});
                // A bounded warm halo beneath the original KT88 artwork.
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xffff8f33).withAlpha(heater*.36f),
                    glow.getCentre(),juce::Colours::transparentBlack,glow.getBottomRight(),true));
                g.fillEllipse(glow);
                g.setOpacity(heater);
                g.drawImage(art().warm,socket.toFloat().reduced(3,2),juce::RectanglePlacement::centred);
            }
        };
        if(g.clipRegionIntersects(tubes)){
            drawTube(tubes.removeFromLeft((tubes.getWidth()-6)/2));tubes.removeFromLeft(6);drawTube(tubes);
        }
        engrave(g,"HARMONIC",col(0,1).withTrimmedTop(13).withHeight(23));
        engrave(g,"SIGNATURE VOICING",col(1,5).withTrimmedTop(13).withHeight(23));
        engrave(g,"MUSICAL FINISHER",col(5,6).withTrimmedTop(13).withHeight(23));
        engrave(g,"OUTPUT",col(6,7).withTrimmedTop(11).withHeight(23));
        for(auto x:{col(0,1).getRight(),col(1,5).getRight(),col(5,6).getRight()}){
            g.setColour(juce::Colour(0xff111111));g.drawVerticalLine(x,float(header+13),float(body.getBottom()-13));
            g.setColour(juce::Colour(0xff46433a));g.drawVerticalLine(x+1,float(header+13),float(body.getBottom()-13));
        }
        for(unsigned i=0;i<5;++i)
            engrave(g,labels[i],values[i].getBounds().translated(0,26).withHeight(13));
        auto foot=b.withTrimmedTop(b.getHeight()-footer);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff29261f),foot.getTopLeft().toFloat(),
            juce::Colour(0xff131413),foot.getBottomLeft().toFloat(),false));g.fillRect(foot);
        for(auto& value:values){
            const auto box=value.getBounds().toFloat();
            g.setColour(juce::Colour(0xff070e11));g.fillRoundedRectangle(box,2.f);
            g.setColour(juce::Colour(0xff1f282c));g.drawRoundedRectangle(box.reduced(.5f),1.5f,1.f);
        }
        engrave(g,message.isEmpty()?juce::String("ARSONMIX"):message,foot.withTrimmedLeft(88).withTrimmedRight(150));
        engrave(g,"TRIM",foot.withTrimmedRight(139).removeFromRight(38));
        const auto meters=col(6,7).withTrimmedTop(38).withTrimmedBottom(25);
        if(g.clipRegionIntersects(meters))paintMeters(g,meters);
    }
    void paintOverChildren(juce::Graphics& g)override{armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),header,state);}
    void resized()override{
        auto top=getLocalBounds().removeFromTop(header);
        auto a=top.withTrimmedRight(15).removeFromRight(56).withSizeKeepingCentre(56,24);
        close.setBounds(a.removeFromRight(close.extent));a.removeFromRight(5);
        power.setBounds(a.removeFromRight(power.extent));
        a=top.withSizeKeepingCentre(std::clamp(getWidth()/3,171,265),29);
        prev.setBounds(a.removeFromLeft(26));next.setBounds(a.removeFromRight(26));preset.setBounds(a);
        for(unsigned i=0;i<5;++i){
            const auto cell=col(i?i:5,i?i+1:6);
            const int d=std::min(i?84:104,cell.getWidth()-7);
            auto r=cell.withSizeKeepingCentre(d,d).translated(0,-19);
            knobs[i].setBounds(r);
            values[i].setBounds(cell.withSizeKeepingCentre(std::min(i?64:82,cell.getWidth()-5),23)
                                  .withY(cell.getBottom()-64));
        }
        auto f=getLocalBounds().removeFromBottom(footer).reduced(17,4);
        smart.setBounds(f.removeFromLeft(62).withSizeKeepingCentre(62,23));
        const auto trimRead=f.removeFromRight(79);
        values[5].setBounds(trimRead.withSizeKeepingCentre(trimRead.getWidth(),23));
        knobs[5].setBounds(f.removeFromRight(42).withSizeKeepingCentre(35,35));
    }
private:
    static constexpr int header=51,footer=51,meterRows=14;
    static juce::Font lcdFont(float height){
        using namespace NativeEnhancerArtworkBinary;
        static const auto face=juce::Typeface::createSystemTypefaceFor(Doto_ttf,Doto_ttfSize);
        return face?juce::Font(juce::FontOptions(face).withHeight(height)):
                    juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),height,juce::Font::bold));
    }
    inline static constexpr std::array<const char*,6> ids{"amount","bass","body","detail","width","trimDb"};
    inline static constexpr std::array<const char*,6> labels{"ENHANCE","BASS","BODY","DETAIL","WIDTH","TRIM"};
    struct Art{
        juce::Image cold,warm,knob,grain;
        std::unique_ptr<juce::Drawable> brand;
    };
    static juce::Image goldCap(juce::Image source){
        // Bake the approved WebView sRGB color transform once on asset decode.
        if(!source.isValid())return source;
        const float angle=-juce::MathConstants<float>::pi/18.f;
        const float c=std::cos(angle),s=std::sin(angle);
        const auto unit=[](float value){return juce::jlimit(0.f,1.f,value);};
        for(int y=0;y<source.getHeight();++y)for(int x=0;x<source.getWidth();++x){
            const auto p=source.getPixelAt(x,y);
            if(p.isTransparent())continue;
            const auto r=p.getFloatRed(),g=p.getFloatGreen(),b=p.getFloatBlue();
            const float sr=unit(.393f*r+.769f*g+.189f*b),sg=unit(.349f*r+.686f*g+.168f*b),sb=unit(.272f*r+.534f*g+.131f*b);
            const float l=.213f*sr+.715f*sg+.072f*sb;
            const float u=unit(l+1.85f*(sr-l)),v=unit(l+1.85f*(sg-l)),w=unit(l+1.85f*(sb-l));
            const float rr=(.213f+.787f*c-.213f*s)*u+(.715f-.715f*c-.715f*s)*v+(.072f-.072f*c+.928f*s)*w;
            const float gg=(.213f-.213f*c+.143f*s)*u+(.715f+.285f*c+.140f*s)*v+(.072f-.072f*c-.283f*s)*w;
            const float bb=(.213f-.213f*c-.787f*s)*u+(.715f-.715f*c+.715f*s)*v+(.072f+.928f*c+.072f*s)*w;
            source.setPixelAt(x,y,juce::Colour::fromFloatRGBA(unit(rr*1.16f),unit(gg*1.16f),unit(bb*1.16f),p.getFloatAlpha()));
        }
        return source;
    }
    static const Art& art(){
        using namespace NativeEnhancerArtworkBinary;
        static const auto resources=[]{
            auto load=[](const void* bytes,int length){return juce::ImageFileFormat::loadFrom(bytes,size_t(length));};
            auto x=juce::parseXML(juce::String::fromUTF8(enhancer_wordmark_svg,enhancer_wordmark_svgSize));
            return Art{load(kt88cold_png,kt88cold_pngSize),load(kt88warm_png,kt88warm_pngSize),
                goldCap(load(enhancer_knob_png,enhancer_knob_pngSize)),load(geq31brushedmetal_jpg,geq31brushedmetal_jpgSize),
                x?juce::Drawable::createFromSVG(*x):nullptr};
        }();
        return resources;
    }
    class Look final : public juce::LookAndFeel_V4 {
    public:
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down)override{
            auto r=b.getLocalBounds().toFloat().reduced(.5f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(down?0xff16120d:over?0xff403428:0xff25221c),r.getTopLeft(),
                 juce::Colour(0xff10100e),r.getBottomLeft(),false));g.fillRoundedRectangle(r,3);
            g.setColour(juce::Colour(b.hasKeyboardFocus(false)?0xffe0c17f:0xff6a5633));g.drawRoundedRectangle(r,3,1);
        }
        void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool)override{
            g.setColour(juce::Colour(!b.isEnabled()?0xff756e5e:b.getToggleState()?0xfff3d391:0xffc6a46c));
            g.setFont(juce::FontOptions(12.f,juce::Font::bold));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(2),juce::Justification::centred,1);
        }
        bool lampsOn=true;
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s)override{
            const float d=float(std::min(w,h));auto r=juce::Rectangle<float>(float(x),float(y),float(w),float(h)).withSizeKeepingCentre(d,d).reduced(2);
            if(r.isEmpty())return;
            auto c=r.getCentre();const auto rad=r.getWidth()/2;
            g.setColour(juce::Colour(0xff0a0e10));g.fillEllipse(r);
            auto cap=r.reduced(rad*.26f);g.setColour(juce::Colour(0xb8000000));g.fillEllipse(cap.translated(1.f,3.f));
            {
                juce::Graphics::ScopedSaveState saved(g);
                juce::Path face;face.addEllipse(cap);g.reduceClipRegion(face);
                // Keep the metal cap at full opacity after painting its contact shadow.
                g.setOpacity(1.f);
                g.drawImage(art().knob,cap.expanded(cap.getWidth()*.13f),juce::RectanglePlacement::stretchToFit);
            }
            const auto angle=start+(end-start)*pos;
            constexpr int cells=21;
            const int lit=lampsOn&&pos>0.f?std::min(cells,juce::roundToInt(pos*float(cells-1))+1):0;
            juce::Path inactive,active;
            for(int j=0;j<cells;++j){
                const float turn=start+(end-start)*float(j)/float(cells-1);
                const float a=rad*.87f;
                const auto centre=c.getPointOnCircumference(a,turn);
                const juce::Point<float> delta{std::cos(turn)*rad*.052f,std::sin(turn)*rad*.052f};
                auto& path=j<lit?active:inactive;
                path.startNewSubPath(centre-delta);
                path.lineTo(centre+delta);
            }
            const auto stroke=[&](const juce::Path& p,float width,juce::uint32 ink){
                if(p.isEmpty())return;
                g.setColour(juce::Colour(ink));
                g.strokePath(p,juce::PathStrokeType(width,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            };
            const float unit=std::clamp(rad/40.f,.40f,1.30f);
            stroke(inactive,2.0f*unit,lampsOn?0xff30454e:0xff263033);
            // No blur, intermediate bitmap or timer: draw halo, blue emitter
            // and white-hot core as three clipped strokes on the same path.
            stroke(active,7.0f*unit,0x971078e5);
            stroke(active,3.75f*unit,0xff30c8ff);
            stroke(active,1.70f*unit,0xffddf9ff);
            const auto tip=c.getPointOnCircumference(rad*.58f,angle);
            const auto inner=c.getPointOnCircumference(rad*.38f,angle);
            g.setColour(juce::Colour(0xff2c1a09));g.drawLine(juce::Line<float>(tip,inner),2);
            if(s.hasKeyboardFocus(false)){g.setColour(juce::Colour(0x66bceeff));g.drawEllipse(r.reduced(1),1);}
        }
    } look;
    EnhancerProcessor& processor;Host host;
    std::array<juce::Slider,6> knobs;
    std::array<juce::Label,6> values;
    juce::TextButton prev{juce::String::fromUTF8("\xe2\x80\xb9")},next{juce::String::fromUTF8("\xe2\x80\xba")},preset{"Factory preset"},
        smart{"SMART"};
    armix::ui::FxCaptionPowerControl power{"Enhancer rack power",armix::ui::FxCaptionPowerFace::geq31Figma};
    armix::ui::FloatingCloseButton close{"Close Enhancer"};
    Parameters accepted;std::optional<Parameters> flight,draft;
    armix::ui::BuiltInFxBypass state=armix::ui::BuiltInFxBypass::none;
    juce::String message;
    std::uint64_t draftBase=0,flightRevision=0;
    armix::ui::meter::PortraitLedPainter meterPainter;
    std::array<armix::ui::meter::LaneState,2> meters{};
    float heater=0.f;
    juce::Rectangle<int> tubeBounds()const{return col(0,1).reduced(4,0).withTrimmedTop(44).withHeight(132);}
    bool syncing=false;
    static float get(Parameters p,unsigned i){
        switch(i){case 0:return p.amount;case 1:return p.bass;case 2:return p.body;case 3:return p.detail;
            case 4:return p.width;default:return p.trimDb;}
    }
    static bool same(Parameters a,Parameters b){
        for(unsigned i=0;i<6;++i)if(get(a,i)!=get(b,i))return false;
        return a.smart==b.smart;
    }
    Parameters shown()const{return draft.value_or(flight.value_or(accepted));}
    juce::Rectangle<int> col(int left,int right)const{
        const auto area=getLocalBounds().withTrimmedTop(header).withTrimmedBottom(footer).reduced(19,0);
        constexpr std::array<int,8> edges{0,197,303,407,511,617,768,872};
        auto x=[&](int c){return area.getX()+area.getWidth()*edges[std::size_t(c)]/872;};
        return area.withX(x(left)).withWidth(x(right)-x(left));
    }
    static void engrave(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> r){
        g.setColour(juce::Colour(0xffc9c5bb));g.setFont(juce::FontOptions(10.f,juce::Font::bold));
        g.drawFittedText(text,r,juce::Justification::centred,1,.8f);
    }
    std::array<bool,ids.size()> dragging{};
    bool knobEdit=false;
    bool gestureActive()const{
        return std::any_of(dragging.begin(),dragging.end(),[](bool value){return value;});
    }
    void setMessage(juce::String next){
        if(message==next)return;
        message=std::move(next);
        repaint(getLocalBounds().removeFromBottom(footer).withTrimmedLeft(88).withTrimmedRight(150));
    }
    void edit(unsigned i,float v){
        if(syncing)return;
        knobEdit=true;
        auto p=shown();switch(i){case 0:p.amount=v;break;case 1:p.bass=v;break;case 2:p.body=v;break;
            case 3:p.detail=v;break;case 4:p.width=v;break;default:p.trimDb=v;break;}
        request(p);
    }
    bool request(Parameters p){
        if(!host.canEdit||!host.canEdit()||!p.valid()){update();return false;}
        if(!same(p,shown())){
            if(!draft)draftBase=flight?flightRevision:processor.revision();
            draft=p;
        }
        // Detached edits have a synchronous CONTROL receipt. Do not lose
        // the final knob turn when the user closes before the next UI tick.
        setMessage({});
        if(host.detached)drain();
        update();return !host.detached||message.isEmpty();
    }
    void drain(){
        if(!draft||flight||!host.submit)return;
        if(!host.canEdit||!host.canEdit()){draft.reset();update();return;}
        const auto nextValue=*draft;draft.reset();
        if(draftBase!=processor.revision()){
            setMessage("State changed; adjust again");update();return;
        }
        if(same(nextValue,accepted))return;
        if(draftBase==std::numeric_limits<std::uint64_t>::max())return;
        flight=nextValue;flightRevision=draftBase+1;
        const auto completion=[safe=juce::Component::SafePointer<EnhancerNativeEditor>(this)](bool ok){
            if(!safe)return;
            safe->flight.reset();
            if(!ok){safe->draft.reset();safe->setMessage("Edit not accepted");}
            safe->update();
        };
        if(!host.submit(nextValue,draftBase,completion)){
            flight.reset();setMessage("Mixer busy; try again");update();
        }
    }
    int factoryIndex(Parameters p)const{
        for(std::size_t i=0;i<enhancer::presets.size();++i)if(same(enhancer::presets[i].params,p))return int(i);
        return -1;
    }
    void step(int delta){
        const int n=int(enhancer::presets.size()), i=factoryIndex(shown());
        choosePreset(unsigned((i<0?(delta>0?0:n-1):(i+delta+n)%n)));
    }
    void showPresets(){
        auto menu=armix::native_mixer::makeMixerSvgMenu();const int i=factoryIndex(shown());
        for(std::size_t n=0;n<enhancer::presets.size();++n)
            menu.addItem(int(n+1),juce::String(std::string(enhancer::presets[n].name)),true,i==int(n));
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset),[safe=juce::Component::SafePointer<EnhancerNativeEditor>(this)](int choice){
            if(safe&&safe->isShowing()&&choice>0)safe->choosePreset(unsigned(choice-1));
        });
    }
    void update(){
        accepted=processor.accepted();const auto p=shown();
        const bool available=host.canEdit&&host.canEdit();
        const auto previous=state;
        state=host.bypass?host.bypass():armix::ui::BuiltInFxBypass::none;
        const bool lamps=state==armix::ui::BuiltInFxBypass::none;
        if(previous!=state){
            meters={};
            look.lampsOn=lamps;
            for(auto& k:knobs)k.repaint();
            for(auto& v:values)v.setVisible(lamps);
            repaint(0,header,getWidth(),getHeight()-header);
        }
        // Cosmetic only: the approved V6 heat curve reads confirmed values,
        // not the drag draft, PCM activity, Smart or a perpetual animation.
        const auto heat=juce::jlimit(0.f,1.f,accepted.amount*
            (.45f*accepted.bass+.15f*accepted.body+.40f*accepted.detail));
        const float nextHeater=lamps&&host.canEdit?.22f+.78f*std::sqrt(heat):0.f;
        if(heater!=nextHeater){heater=nextHeater;repaint(tubeBounds());}
        juce::ScopedValueSetter<bool> guard(syncing,true);
        for(unsigned i=0;i<knobs.size();++i){
            auto& k=knobs[i];
            if(!dragging[i]&&!k.isMouseButtonDown())k.setValue(get(p,i),juce::dontSendNotification);
            k.setEnabled(available);
            const auto v=k.getValue();
            values[i].setText(i==5?juce::String(v,1)+" dB":juce::String(juce::roundToInt(v*100))+"%",juce::dontSendNotification);
        }
        const bool drag=gestureActive();
        if(!drag&&!draft&&!flight)knobEdit=false;
        if(!drag&&!knobEdit){
            const auto index=factoryIndex(p);
            const auto label=index<0?juce::String("Custom"):juce::String(std::string(enhancer::presets[std::size_t(index)].name));
            if(preset.getButtonText()!=label)preset.setButtonText(label);
        }
        smart.setToggleState(p.smart,juce::dontSendNotification);
        power.present(armix::ui::captionPowerFromReadback(bool(host.bypass),state),
            available&&bool(host.toggle)&&state!=armix::ui::BuiltInFxBypass::global&&state!=armix::ui::BuiltInFxBypass::rack);
        for(auto* b:{&prev,&next,&preset,&smart})b->setEnabled(available);
    }
    void paintMeters(juce::Graphics& g,juce::Rectangle<int> cell){
        using namespace armix::ui::meter;
        namespace artMeter=armix::native_mixer::meter_art;
        const auto well=cell.withSizeKeepingCentre(std::min(88,cell.getWidth()),cell.getHeight()).toFloat();
        if(well.getWidth()<30.f||well.getHeight()<50.f)return;
        constexpr float designWidth=76.f,designHeight=226.f;
        constexpr int top=7,height=meterRows*pitch;
        juce::Graphics::ScopedSaveState placement(g);
        g.addTransform(juce::AffineTransform::scale(well.getWidth()/designWidth,well.getHeight()/designHeight)
                                .translated(well.getX(),well.getY()));
        artMeter::box(g,{0.f,0.f,designWidth,designHeight},31,artMeter::Trim::matteBlack);
        g.setFont(lcdFont(11.f));
        for(int i=0;i<=5;++i){
            const int y=top+int(std::lround(float(i*height)/5.f));
            g.setColour(juce::Colour(0xff869da4));
            g.drawHorizontalLine(y,34.f,39.f);
            g.setColour(juce::Colour(0xffc6e6ec));
            g.drawText(juce::String(-12*i),juce::Rectangle<int>{42,y-6,27,12},juce::Justification::centredLeft);
        }
        const bool lamps=state==armix::ui::BuiltInFxBypass::none;
        for(std::size_t side=0;side<meters.size();++side){
            const int x=5+int(side)*12;
            artMeter::lane(g,x,top,height,artMeter::Trim::matteBlack);
            meterPainter.paint(g,float(x),float(top),lamps?meters[side]:LaneState{});
            g.setColour(juce::Colour(0xffa6cbd4));
            g.drawText(side?"R":"L",juce::Rectangle<int>{x-2,top+height+2,14,12},juce::Justification::centred);
        }
        const auto held=std::max(meters[0].peakDb,meters[1].peakDb);
        g.setColour(juce::Colour(0xffd0f0fa));
        g.setFont(lcdFont(11.f));
        g.drawFittedText(lamps&&held>-120.f?juce::String(held,1)+" dBFS":juce::String("-"),
                         juce::Rectangle<int>{33,top+height+8,41,13},juce::Justification::centred,1);
    }
    void timerCallback()override{
        enhancer::Insert::Observation o;
        const bool fresh=processor.pollObservation(o)&&o.epoch==processor.epoch();
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto db=[](float peak){return std::isfinite(peak)&&peak>0.f?20.f*std::log10(peak):-120.f;};
        bool changed=false;
        if(state!=armix::ui::BuiltInFxBypass::none||(fresh&&o.bypassed)){
            changed=meters[0].peak||meters[1].peak||meters[0].lit||meters[1].lit;
            meters={};
        }else{
            changed=meters[0].observe(fresh,fresh?db(o.peakL):-120.f,now,meterRows);
            changed=meters[1].observe(fresh,fresh?db(o.peakR):-120.f,now,meterRows)||changed;
        }
        if(!host.detached&&host.canEdit&&host.canEdit())processor.requestObservation();
        if(changed)repaint(col(6,7));
        update();drain();
    }
};
inline juce::AudioProcessorEditor* EnhancerProcessor::createEditor(){return new EnhancerNativeEditor(*this);}
} // namespace armix::builtin_fx
