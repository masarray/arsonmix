// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include <BenderArtwork.h>
#include <functional>
namespace armix::builtin_fx {
namespace bender_ui {
using arsonmix::bender::Motion;using arsonmix::bender::Settings;
// Figma nodes 24:79 / 25:79; source coordinates (1802-wide) are canonical.
// Physical sprites and the chassis are independent; no full GUI screenshot.
inline constexpr int scale=2, width=901, compactHeight=416, expandedHeight=661;
inline constexpr int motionY=802;
inline juce::Rectangle<int> rect(int x,int y,int w,int h){return {x/scale,y/scale,(x+w)/scale-x/scale,(y+h)/scale-y/scale};}
inline juce::Image load(const void* bytes,int size){return juce::ImageCache::getFromMemory(bytes,size);}
// Transparent physical state assets are rendered once at artwork load, on the
// message thread. No sprite generation, allocation or image processing in audio.
inline juce::Image switchImage(const char* data,int bytes,int w,int h){
    auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(data,bytes));
    if(!xml)return {};
    auto drawable=juce::Drawable::createFromSVG(*xml);if(!drawable)return {};
    juce::Image im(juce::Image::ARGB,w,h,true);juce::Graphics g(im);
    drawable->drawWithin(g,im.getBounds().toFloat(),juce::RectanglePlacement::stretchToFit,1.f);
    return im;
}
inline void cleanPocket(juce::Image& dst,juce::Rectangle<int> area){
    if(!dst.isValid())return;
    const auto bounds=dst.getBounds();area=area.getIntersection(bounds.reduced(2));if(area.isEmpty())return;
    const int top=std::max(0,area.getY()-5),bottom=std::min(bounds.getBottom()-1,area.getBottom()+5);
    for(int y=area.getY();y<area.getBottom();++y)for(int x=area.getX();x<area.getRight();++x){
        const float t=float(y-top)/std::max(1,bottom-top);
        const auto a=dst.getPixelAt(x,top),b=dst.getPixelAt(x,bottom);
        const float edge=std::min({1.f,float(x-area.getX())/5.f,float(area.getRight()-1-x)/5.f,float(y-area.getY())/5.f,float(area.getBottom()-1-y)/5.f});
        dst.setPixelAt(x,y,dst.getPixelAt(x,y).interpolatedWith(a.interpolatedWith(b,t),edge));
    }
}
struct Artwork final {
    juce::Image body=load(BenderArtwork::compact_body_png,BenderArtwork::compact_body_pngSize),rail=load(BenderArtwork::expanded_rail_png,BenderArtwork::expanded_rail_pngSize),motion=load(BenderArtwork::motion_body_png,BenderArtwork::motion_body_pngSize);
    juce::Image controls=load(BenderArtwork::compact_controls_png,BenderArtwork::compact_controls_pngSize),motionControls=load(BenderArtwork::motion_controls_png,BenderArtwork::motion_controls_pngSize);
    std::array<juce::Image,4> caps{load(BenderArtwork::pitch_cap_png,BenderArtwork::pitch_cap_pngSize),load(BenderArtwork::formant_cap_png,BenderArtwork::formant_cap_pngSize),load(BenderArtwork::fine_cap_png,BenderArtwork::fine_cap_pngSize),load(BenderArtwork::mix_cap_png,BenderArtwork::mix_cap_pngSize)};
    std::array<juce::Image,4> shadows{load(BenderArtwork::pitch_shadow_png,BenderArtwork::pitch_shadow_pngSize),load(BenderArtwork::formant_shadow_png,BenderArtwork::formant_shadow_pngSize),load(BenderArtwork::fine_shadow_png,BenderArtwork::fine_shadow_pngSize),load(BenderArtwork::mix_shadow_png,BenderArtwork::mix_shadow_pngSize)};
    std::array<std::array<juce::Image,2>,6> switches{{{switchImage(BenderArtwork::active_off_svg,BenderArtwork::active_off_svgSize,179,83),switchImage(BenderArtwork::active_on_svg,BenderArtwork::active_on_svgSize,179,83)},
        {switchImage(BenderArtwork::link_off_svg,BenderArtwork::link_off_svgSize,115,124),switchImage(BenderArtwork::link_on_svg,BenderArtwork::link_on_svgSize,115,124)},
        {switchImage(BenderArtwork::flatten_off_svg,BenderArtwork::flatten_off_svgSize,104,108),switchImage(BenderArtwork::flatten_on_svg,BenderArtwork::flatten_on_svgSize,104,108)},
        {switchImage(BenderArtwork::tab_off_svg,BenderArtwork::tab_off_svgSize,204,84),switchImage(BenderArtwork::tab_on_svg,BenderArtwork::tab_on_svgSize,204,84)},
        {switchImage(BenderArtwork::mode_off_svg,BenderArtwork::mode_off_svgSize,158,79),switchImage(BenderArtwork::mode_on_svg,BenderArtwork::mode_on_svgSize,158,79)},
        {switchImage(BenderArtwork::indicator_off_svg,BenderArtwork::indicator_off_svgSize,56,56),switchImage(BenderArtwork::indicator_on_svg,BenderArtwork::indicator_on_svgSize,56,56)}}};
    Artwork(){
        // Remove stale baked light from the underlying plates; keep the
        // original brushed chassis, legends, panel rims and rotary art.
        if(body.isValid())body=body.createCopy();
        if(rail.isValid())rail=rail.createCopy();
        if(motion.isValid())motion=motion.createCopy();
        cleanPocket(body,{1292,17,190,90});
        cleanPocket(body,{548,245,115,124});
        cleanPocket(body,{1132,459,115,126});
        cleanPocket(body,{282,684,875,108});
        cleanPocket(rail,{282,12,875,108});
        cleanPocket(motion,{596,8,303,94});
        cleanPocket(motion,{746,382,70,73});
        cleanPocket(motion,{1060,382,73,73});
    }
    bool valid()const noexcept{for(const auto& pair:switches)for(const auto& sprite:pair)if(!sprite.isValid())return false;if(!body.isValid()||!rail.isValid()||!motion.isValid()||!controls.isValid()||!motionControls.isValid())return false;for(const auto& i:caps)if(!i.isValid())return false;for(const auto& i:shadows)if(!i.isValid())return false;return true;}
};
inline const Artwork& artwork(){static const Artwork a;return a;} // one UI-thread decoded, shared immutable pack
inline void blit(juce::Graphics& g,const juce::Image& im,juce::Rectangle<int> d,juce::Rectangle<int> s){g.drawImage(im,d.getX(),d.getY(),d.getWidth(),d.getHeight(),s.getX(),s.getY(),s.getWidth(),s.getHeight());}
inline void label(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> r,float size=13.f){g.setColour(juce::Colour(0xffeee5d4));g.setFont(juce::FontOptions(size));g.drawFittedText(text,r,juce::Justification::centred,1);}
inline void display(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> r,float size=14.f){g.setColour(juce::Colour(0xff131518));g.fillRoundedRectangle(r.toFloat(),3.f);label(g,text,r,size);}
class SpriteButton final:public juce::Button {
    const juce::Image* image_=nullptr;const std::array<juce::Image,2>* pair_=nullptr;int family_=-1;juce::Rectangle<int> source_;juce::String live_;int state_=0;bool focused_=false; // 0 original, 1 active, -1 inactive
public:
    explicit SpriteButton(const juce::String& n):Button(n){setWantsKeyboardFocus(true);}
    void sprite(const juce::Image& im,juce::Rectangle<int> s,const std::array<juce::Image,2>* pair=nullptr,int family=-1){image_=&im;source_=s;pair_=pair;family_=family;}
    void readback(const juce::String& caption,int state=0){if(caption!=live_||state!=state_){live_=caption;state_=state;repaint();}}
    void focus(bool selected){if(focused_!=selected){focused_=selected;repaint();}}
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        auto r=getLocalBounds();
        auto inner=r.reduced(std::max(3,r.getWidth()/16),std::max(3,r.getHeight()/7));
        if(pair_){
            const auto& asset=(*pair_)[state_>0?1:0];blit(g,asset,r,asset.getBounds());
            if(live_.isNotEmpty()){auto text=family_==3?inner.withTrimmedLeft(24):inner;label(g,live_,text,family_==3?11.f:12.f);}
        }else{
            if(image_)blit(g,*image_,r,source_);
            // LCD/selector readouts are not illuminated switch states.
            if(live_.isNotEmpty())display(g,live_,inner,std::min(13.f,float(r.getHeight())*.45f));
        }
        if(focused_||hasKeyboardFocus(true)){g.setColour(juce::Colour(0xff9ce6ef).withAlpha(.75f));g.drawRoundedRectangle(r.toFloat().reduced(2.f),4.f,1.f);}
        else if(hover||down){g.setColour(juce::Colours::white.withAlpha(down?.28f:.12f));g.drawRoundedRectangle(r.toFloat().reduced(3.f),4.f,.7f);}
    }
};
class DialSkin final:public juce::LookAndFeel_V4 {
public:
    const juce::Image* image=nullptr;
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float proportion,float start,float end,juce::Slider&)override{
        if(!image||!image->isValid())return;
        const auto b=juce::Rectangle<int>(x,y,w,h);blit(g,*image,b,image->getBounds());
        const float angle=start+proportion*(end-start);const auto c=b.toFloat().getCentre();const float r=std::min(w,h)*.5f;
        const auto a=c+juce::Point<float>(std::sin(angle),-std::cos(angle))*(r*.60f),z=c+juce::Point<float>(std::sin(angle),-std::cos(angle))*(r*.89f);
        const juce::Line<float> line(a,z);g.setColour(juce::Colour(0x88ff4b20));g.drawLine(line,std::max(3.f,r*.075f));g.setColour(juce::Colour(0xffff683f));g.drawLine(line,std::max(1.8f,r*.035f));g.setColour(juce::Colour(0xffffe2bf));g.drawLine(line,std::max(.8f,r*.013f));
    }
};
class Dial final:public juce::Slider {
    DialSkin skin_;
public:
    Dial(){setSliderStyle(RotaryHorizontalVerticalDrag);setTextBoxStyle(NoTextBox,false,0,0);setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);setLookAndFeel(&skin_);setWantsKeyboardFocus(true);}
    ~Dial()override{setLookAndFeel(nullptr);}
    void use(const juce::Image& im){skin_.image=&im;repaint();}
};
inline juce::String note(int n){static constexpr const char* names[]{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};return juce::String(names[(n%12+12)%12])+juce::String(n/12-1);}
inline juce::String hzNote(float hz){return hz>0?note(int(std::lround(69+12*std::log2(hz/440.f)))):juce::String("--");}
} // namespace bender_ui
class BenderNativeEditor final:public juce::AudioProcessorEditor,private juce::Timer {
    using VM=arsonmix::bender::EditorViewModel;
    BenderProcessor& p_;VM vm_;
    const bender_ui::Artwork& art_;
    std::array<bender_ui::Dial,4> voice_;
    std::array<bender_ui::Dial,5> motion_;
    bender_ui::SpriteButton previous_{"Previous preset"},preset_{"Preset"},next_{"Next preset"},power_{"FX power"},ab_{"Compare A/B"},settings_{"Settings"},link_{"Link pitch and formant"},flatten_{"Flatten"},note_{"Flatten note"},expand_{"Edit Motion"};
    std::array<bender_ui::SpriteButton,4> tabs_{{bender_ui::SpriteButton("M1"),bender_ui::SpriteButton("M2"),bender_ui::SpriteButton("Amplitude"),bender_ui::SpriteButton("Pitch tracking")}};
    bender_ui::SpriteButton lfo_{"LFO"},seq_{"Sequencer"},wave_{"Waveform"},sync_{"Sync division"},dest_{"Destination"},tempo_{"Tempo sync"},bipolar_{"Bipolar"};
    std::array<float,108> contour_{};unsigned contourAt_=0;
    std::function<bool(bool)> writePower_;std::function<int()> readPower_;
    bool updating_=false,visibleTelemetry_=false;
    std::uint64_t shownRevision_=0,shownApplied_=0;int shownHost_=-2;
    static juce::String signedText(float v,int digits=2){return (v>0?juce::String("+"):juce::String())+juce::String(v,digits);}
    template<class Fn> void edit(Fn&& fn){if(readPower_&&readPower_()<0)return;auto s=vm_.state();fn(s);(void)vm_.submit(s);refresh();}
    template<class Fn> void choose(bender_ui::SpriteButton& owner,const juce::StringArray& items,int selected,Fn fn){juce::PopupMenu m;for(int i=0;i<items.size();++i)m.addItem(i+1,items[i],true,selected==i);auto safe=juce::Component::SafePointer<BenderNativeEditor>(this);m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&owner),[safe,fn](int r){if(safe!=nullptr&&r>0)fn(*safe,r-1);});}
    void recall(int i){if(!readPower_||readPower_()>=0){vm_.recall(unsigned((i+int(arsonmix::bender::presetNames.size()))%int(arsonmix::bender::presetNames.size())));refresh();}}
    void setExpanded(bool x){vm_.expanded=x;setSize(bender_ui::width,x?bender_ui::expandedHeight:bender_ui::compactHeight);refresh();}
    bool isLfo()const noexcept{return vm_.motionFocus<2;}
    void setMotion(unsigned index,float value){edit([&](auto& s){const auto i=vm_.motionFocus;auto& route=s.routes[i][vm_.destination];if(index==4){route=value;return;}if(i<2){auto& m=s.motion[i];switch(index){case 0:if(m.sync)m.beats=value;else m.rate=value;break;case 1:m.warp=value;break;case 2:m.phase=value/360;break;case 3:m.smooth=value;break;}}
        else if(i==2){if(index==0)s.attackMs=value;else if(index==1)s.releaseMs=value;else if(index==2)s.amLevel=value;}
        else{if(index==0)s.ptSmooth=value;else if(index==1)s.ptReference=value;else if(index==2)s.ptLevel=value;}});}
    void setDial(bender_ui::Dial& d,double lo,double hi,double step,double val){if(d.isMouseButtonDown())return;if(d.getMinimum()!=lo||d.getMaximum()!=hi||d.getInterval()!=step)d.setRange(lo,hi,step);d.setValue(val,juce::dontSendNotification);}
    void refresh(){
        updating_=true;const auto s=vm_.state();const int host=readPower_?readPower_():-1;const bool access=!readPower_||host>=0;shownRevision_=p_.core().port.revision();shownApplied_=p_.core().appliedRevision();shownHost_=host;
        power_.setEnabled(host==0||host==1);power_.readback(host==0?"ACTIVE":host==1?"BYPASS":host==2?"RACK OFF":"--",host==0?1:-1);
        const auto index=vm_.presetIndex();preset_.readback(index<0?"Custom":arsonmix::bender::presetNames[unsigned(index)]);ab_.readback(vm_.isB()?"B / A":"A / B");link_.readback({},s.link?1:-1);flatten_.readback({},s.voice.flatten?1:-1);note_.readback(bender_ui::note(s.voice.flattenNote));expand_.readback(vm_.expanded?"CLOSE MOTION":"EDIT MOTION");
        for(auto& d:voice_)d.setEnabled(access);
        voice_[0].setValue(s.voice.pitch,juce::dontSendNotification);voice_[1].setValue(s.voice.formant,juce::dontSendNotification);if(!voice_[2].isMouseButtonDown())voice_[2].setValue(vm_.fineValue(),juce::dontSendNotification);voice_[3].setValue(s.voice.mix,juce::dontSendNotification);
        const bool enabled[]{s.motion[0].enabled,s.motion[1].enabled,s.amEnabled,s.ptEnabled};static constexpr const char* tabLabels[]{"M1 LFO","M2 LFO","AM ENV","PT F0"};for(unsigned i=0;i<4;++i){tabs_[i].readback(tabLabels[i],enabled[i]?1:-1);tabs_[i].setEnabled(access);tabs_[i].focus(vm_.motionFocus==i&&vm_.expanded);}
        const auto focus=vm_.motionFocus;const auto& m=s.motion[std::min(focus,1u)];lfo_.setEnabled(access&&isLfo());seq_.setEnabled(access&&isLfo());wave_.setEnabled(access&&isLfo());sync_.setEnabled(access&&isLfo()&&m.sync);tempo_.setEnabled(access&&isLfo());bipolar_.setEnabled(access&&isLfo());
        lfo_.readback("LFO",!m.sequence&&isLfo()?1:-1);seq_.readback("SEQ",m.sequence&&isLfo()?1:-1);static constexpr const char* shapes[]{"SINE","TRIANGLE","SAW","SQUARE"};wave_.readback(isLfo()?(m.sequence?juce::String(m.count)+" STEPS":juce::String(shapes[m.shape])):"--");sync_.readback(m.sync&&isLfo()?juce::String(m.beats,2)+" BEATS":"FREE");tempo_.readback({},m.sync&&isLfo()?1:-1);bipolar_.readback({},m.bipolar&&isLfo()?1:-1);static constexpr const char* destinations[]{"PITCH","FORMANT","MIX"};dest_.readback(destinations[vm_.destination]);
        for(auto& d:motion_)d.setEnabled(access);if(isLfo()){setDial(motion_[0],m.sync?.0625:.06,m.sync?32:30,.01,m.sync?m.beats:m.rate);setDial(motion_[1],.01,100,.01,m.warp);setDial(motion_[2],0,360,1,m.phase*360);setDial(motion_[3],0,1,.01,m.smooth);}
        else if(focus==2){setDial(motion_[0],.1,1000,.1,s.attackMs);setDial(motion_[1],.1,1000,.1,s.releaseMs);setDial(motion_[2],0,2,.01,s.amLevel);motion_[3].setEnabled(false);}
        else{setDial(motion_[0],0,1,.01,s.ptSmooth);setDial(motion_[1],-1,1,.01,s.ptReference);setDial(motion_[2],0,2,.01,s.ptLevel);motion_[3].setEnabled(false);}
        const double maximum=vm_.destination==2?1:12;setDial(motion_[4],-maximum,maximum,.01,s.routes[focus][vm_.destination]);
        for(auto* c:std::initializer_list<juce::Component*>{&lfo_,&seq_,&wave_,&sync_,&dest_,&tempo_,&bipolar_,&motion_[0],&motion_[1],&motion_[2],&motion_[3],&motion_[4]})c->setVisible(vm_.expanded);
        updating_=false;repaint();
    }
    void timerCallback()override{
        if(!isShowing()){if(visibleTelemetry_){visibleTelemetry_=false;p_.core().enableTelemetry(false);startTimerHz(5);}return;}
        if(!visibleTelemetry_){visibleTelemetry_=true;p_.core().enableTelemetry(true);startTimerHz(30);}
        contour_[contourAt_++%contour_.size()]=vm_.hz();
        const int host=readPower_?readPower_():-1;
        if(shownRevision_!=p_.core().port.revision()||shownApplied_!=p_.core().appliedRevision()||shownHost_!=host)refresh();
        else {repaint(bender_ui::rect(1174,176,546,182));if(vm_.expanded&&vm_.motionFocus>=2)repaint(bender_ui::rect(166,bender_ui::motionY+133,662,210));}
    }
    void place(bender_ui::SpriteButton& button,int x,int y,int w,int h,bool motion=false,int family=-1){button.sprite(motion?art_.motionControls:art_.controls,{x,y,w,h},family>=0?&art_.switches[unsigned(family)]:nullptr,family);button.setBounds(bender_ui::rect(x,y+(motion?bender_ui::motionY:0),w,h));}
    void graph(juce::Graphics& g,juce::Rectangle<int> r,bool vocal){using namespace bender_ui;g.setColour(juce::Colour(0xff101923));g.fillRect(r);g.setColour(juce::Colour(0xff374758).withAlpha(.45f));for(int i=1;i<24;++i){const float x=r.getX()+i*r.getWidth()/24.f;g.drawVerticalLine(int(x),float(r.getY()),float(r.getBottom()));}for(int i=1;i<4;++i)g.drawHorizontalLine(r.getY()+i*r.getHeight()/4,float(r.getX()),float(r.getRight()));
        juce::Path path;bool started=false;const auto s=vm_.state();const auto focus=vm_.motionFocus;const auto& m=s.motion[std::min(focus,1u)];for(unsigned i=0;i<contour_.size();++i){float v=0;if(vocal){const float hz=contour_[(contourAt_+i)%contour_.size()];if(hz<=0){started=false;continue;}v=std::clamp(std::log2(hz/65.f)/std::log2(900.f/65.f),0.f,1.f)*2-1;}else if(focus<2)v=arsonmix::bender::motionWave(m,float(i)/float(contour_.size()-1));else v=std::clamp(vm_.source(focus),-1.f,1.f);
            const float x=r.getX()+float(i)*(r.getWidth()-1)/float(contour_.size()-1),y=r.getCentreY()-v*(r.getHeight()-4)*.5f;if(!started){path.startNewSubPath(x,y);started=true;}else path.lineTo(x,y);}
        g.setColour(vocal?juce::Colour(0x55ff4d28):juce::Colour(0x5567e9fa));g.strokePath(path,juce::PathStrokeType(4.f));g.setColour(vocal?juce::Colour(0xffff7848):juce::Colour(0xff8df1ff));g.strokePath(path,juce::PathStrokeType(1.4f));
    }
public:
    explicit BenderNativeEditor(BenderProcessor& p):AudioProcessorEditor(p),p_(p),vm_(p.core()),art_(bender_ui::artwork()){
        using namespace bender_ui;for(auto* b:std::initializer_list<SpriteButton*>{&previous_,&preset_,&next_,&power_,&ab_,&settings_,&link_,&flatten_,&note_,&expand_,&tabs_[0],&tabs_[1],&tabs_[2],&tabs_[3],&lfo_,&seq_,&wave_,&sync_,&dest_,&tempo_,&bipolar_})addAndMakeVisible(*b);
        for(unsigned i=0;i<4;++i){auto& d=voice_[i];addAndMakeVisible(d);d.use(art_.caps[i]);d.setName(i==0?"Pitch":i==1?"Formant":i==2?"Fine cents":"Mix");d.setRange(i<2?-12:i==2?-100:0,i<2?12:i==2?100:1,i==2?1:.01);d.onValueChange=[this,i]{if(updating_||(readPower_&&readPower_()<0))return;if(i==2)vm_.fine(float(voice_[i].getValue()));else vm_.setVoice(i==3?2:i,float(voice_[i].getValue()));repaint();};}
        voice_[2].onDragStart=[this]{vm_.beginFine();};voice_[2].onDragEnd=[this]{vm_.endFine();refresh();};
        for(unsigned i=0;i<5;++i){addAndMakeVisible(motion_[i]);motion_[i].use(art_.caps[0]);motion_[i].setName(i==0?"Rate / attack":i==1?"Warp / release":i==2?"Phase / level":i==3?"Smooth":"Route depth");motion_[i].onValueChange=[this,i]{if(!updating_)setMotion(i,float(motion_[i].getValue()));};}
        previous_.onClick=[this]{recall(vm_.presetIndex()-1);};next_.onClick=[this]{recall(vm_.presetIndex()+1);};preset_.onClick=[this]{juce::StringArray a;for(auto n:arsonmix::bender::presetNames)a.add(n);choose(preset_,a,vm_.presetIndex(),[](auto& e,int i){e.recall(i);});};
        ab_.onClick=[this]{if(!readPower_||readPower_()>=0){vm_.swapAB();refresh();}};power_.onClick=[this]{const int v=readPower_?readPower_():-1;if((v==0||v==1)&&writePower_)writePower_(v==0);refresh();};
        link_.onClick=[this]{edit([](auto& s){s.link=!s.link;});};flatten_.onClick=[this]{edit([](auto& s){s.voice.flatten=!s.voice.flatten;});};note_.onClick=[this]{juce::StringArray a;for(int n=36;n<=59;++n)a.add(bender_ui::note(n));choose(note_,a,vm_.state().voice.flattenNote-36,[](auto& e,int i){e.edit([i](auto& s){s.voice.flattenNote=36+i;});});};
        settings_.onClick=[this]{
            juce::StringArray items;int selected=-1;const float current=vm_.state().tempo;
            for(std::size_t i=0;i<VM::manualTempos.size();++i){
                const int bpm=VM::manualTempos[i];
                items.add("Manual tempo "+juce::String(bpm)+" BPM");
                if(current==float(bpm))selected=int(i);
            }
            choose(settings_,items,selected,[](BenderNativeEditor& editor,int index){
                if(editor.readPower_&&editor.readPower_()<0)return;
                if(editor.vm_.setManualTempo(index))editor.refresh();
            });
        };
        expand_.onClick=[this]{setExpanded(!vm_.expanded);};for(unsigned i=0;i<4;++i)tabs_[i].onClick=[this,i]{const bool toggle=vm_.motionFocus==i&&vm_.expanded;vm_.motionFocus=i;if(toggle)edit([i](auto& s){if(i<2)s.motion[i].enabled=!s.motion[i].enabled;else if(i==2)s.amEnabled=!s.amEnabled;else s.ptEnabled=!s.ptEnabled;});setExpanded(true);};
        lfo_.onClick=[this]{if(isLfo())edit([this](auto& s){s.motion[vm_.motionFocus].sequence=false;});};seq_.onClick=[this]{if(isLfo())edit([this](auto& s){s.motion[vm_.motionFocus].sequence=true;});};
        wave_.onClick=[this]{if(!isLfo())return;const auto m=vm_.state().motion[vm_.motionFocus];juce::StringArray a;if(m.sequence){for(int i=2;i<=16;++i)a.add(juce::String(i)+" steps");choose(wave_,a,int(m.count)-2,[](auto& e,int i){if(e.isLfo())e.edit([&](auto& s){s.motion[e.vm_.motionFocus].count=unsigned(i+2);});});}else choose(wave_,{"Sine","Triangle","Saw","Square"},int(m.shape),[](auto& e,int i){if(e.isLfo())e.edit([&](auto& s){s.motion[e.vm_.motionFocus].shape=unsigned(i);});});};
        sync_.onClick=[this]{if(isLfo())choose(sync_,{"1/64 bar","1/32 bar","1/16 bar","1/8 bar","1/4 bar","1/2 bar","1 bar","2 bars","4 bars","8 bars"},-1,[](auto& e,int i){if(e.isLfo())e.edit([&](auto& s){s.motion[e.vm_.motionFocus].beats=std::exp2(float(i-4));});});};
        dest_.onClick=[this]{choose(dest_,{"Pitch","Formant","Mix"},int(vm_.destination),[](auto& e,int i){e.vm_.destination=unsigned(i);e.refresh();});};tempo_.onClick=[this]{if(isLfo())edit([this](auto& s){auto& m=s.motion[vm_.motionFocus];m.sync=!m.sync;});};bipolar_.onClick=[this]{if(isLfo())edit([this](auto& s){auto& m=s.motion[vm_.motionFocus];m.bipolar=!m.bipolar;});};
        setSize(width,compactHeight);refresh();startTimerHz(5);
    }
    ~BenderNativeEditor()override{stopTimer();p_.core().enableTelemetry(false);}
    bool artworkReady()const noexcept{return art_.valid();}
    void bindHostPower(std::function<bool(bool)> write,std::function<int()> read){writePower_=std::move(write);readPower_=std::move(read);refresh();}
    void paint(juce::Graphics& g)override{
        using namespace bender_ui;const auto s=vm_.state();g.fillAll(juce::Colours::black);if(!art_.valid()){label(g,"FLUX artwork unavailable",getLocalBounds(),16);return;}
        if(vm_.expanded){blit(g,art_.body,rect(0,0,1802,672),{0,0,1802,672});blit(g,art_.rail,rect(0,672,1802,130),art_.rail.getBounds());blit(g,art_.motion,rect(0,motionY,1802,519),art_.motion.getBounds());}
        else blit(g,art_.body,rect(0,0,1802,832),art_.body.getBounds());
        constexpr int shadow[4][4]={{173,247,306,306},{744,266,262,262},{555,463,104,104},{1452,451,142,142}};for(unsigned i=0;i<4;++i)blit(g,art_.shadows[i],rect(shadow[i][0],shadow[i][1],shadow[i][2],shadow[i][3]),art_.shadows[i].getBounds());
        const auto lcd=[&](int x,int y,int w,int h,const juce::String& str,float font){blit(g,art_.controls,rect(x,y,w,h),{x,y,w,h});display(g,str,rect(x+24,y+18,w-48,h-36),font);};
        lcd(205,552,251,74,signedText(s.voice.pitch)+" st",18);lcd(756,553,236,73,signedText(s.voice.formant)+" st",18);lcd(1603,485,138,70,juce::String(s.voice.mix*100,0)+"%",13);lcd(1577,176,143,55,hzNote(vm_.hz()),13);graph(g,rect(1174,226,535,132),true);
        static constexpr const char* sources[]{"M1","M2","AM","PT"};static constexpr const char* dests[]{"PITCH","FORMANT","MIX"};display(g,juce::String(sources[vm_.motionFocus])+" > "+dests[vm_.destination],rect(1202,707,229,53),12);
        if(vm_.pending())label(g,"PENDING",rect(1280,104,200,21),9);
        if(vm_.expanded){graph(g,rect(166,motionY+133,662,210),false);const auto i=vm_.motionFocus;const auto& m=s.motion[std::min(i,1u)];const char* names[5]={"RATE","WARP","PHASE","SMOOTH","DEPTH"};std::array<juce::String,5> val;
            if(i<2){val={m.sync?juce::String(m.beats,2)+" b":juce::String(m.rate,2)+" Hz",juce::String(m.warp,2),juce::String(m.phase*360,0)+" deg",juce::String(m.smooth*100,0)+"%",{}};}
            else if(i==2){names[0]="ATTACK";names[1]="RELEASE";names[2]="LEVEL";names[3]="--";val={juce::String(s.attackMs,1)+" ms",juce::String(s.releaseMs,1)+" ms",juce::String(s.amLevel,2),"--",{}};}
            else{names[0]="SMOOTH";names[1]="REF";names[2]="LEVEL";names[3]="--";val={juce::String(s.ptSmooth*100,0)+"%",signedText(s.ptReference),juce::String(s.ptLevel,2),"--",{}};}
            val[4]=signedText(s.routes[i][vm_.destination]*(vm_.destination==2?100:1))+(vm_.destination==2?"%":" st");constexpr int xs[]{881,1056,1230,1403,1577};for(int j=0;j<5;++j){if(i>=2)display(g,names[j],rect(xs[j],motionY+111,143,39),11);blit(g,art_.motionControls,rect(xs[j],motionY+294,143,58),{xs[j],294,143,58});display(g,val[j],rect(xs[j]+12,motionY+304,119,37),12);}display(g,val[4],rect(1507,motionY+394,163,54),12);if(i>=2)display(g,i==2?"AM ENVELOPE":"PT TRACKING",rect(72,motionY+22,490,55),13);
        }
    }
    void resized()override{
        using namespace bender_ui;place(previous_,704,25,90,78);place(preset_,794,25,380,78);place(next_,1174,25,92,78);place(power_,1298,20,179,83,false,0);place(ab_,1502,24,147,78);place(settings_,1674,24,82,79);place(link_,548,245,115,124,false,1);place(flatten_,1139,468,104,108,false,2);place(note_,1246,483,153,75);place(expand_,1460,695,268,79);constexpr int tabX[]{294,510,723,936};for(int i=0;i<4;++i)place(tabs_[i],tabX[i],692,204,84,false,3);
        voice_[0].setBounds(rect(183,255,287,287));voice_[1].setBounds(rect(751,274,249,249));voice_[2].setBounds(rect(559,467,95,95));voice_[3].setBounds(rect(1458,457,131,131));
        place(lfo_,604,15,158,79,true,4);place(seq_,761,15,130,79,true,4);place(wave_,1138,20,241,71,true);place(sync_,1529,21,188,70,true);place(dest_,364,387,295,70,true);place(tempo_,753,392,56,56,true,5);place(bipolar_,1069,392,56,56,true,5);constexpr int x[]{895,1070,1244,1417,1591};for(int i=0;i<5;++i)motion_[i].setBounds(rect(x[i],motionY+175,115,115));
    }
    void mouseDown(const juce::MouseEvent& e)override{mouseDrag(e);}
    void mouseDrag(const juce::MouseEvent& e)override{using namespace bender_ui;if(!vm_.expanded||!isLfo())return;const auto r=rect(166,motionY+133,662,210);if(!r.contains(e.getPosition()))return;edit([&](auto& s){auto& m=s.motion[vm_.motionFocus];if(!m.sequence)return;const float u=float(e.x-r.getX())/r.getWidth();const unsigned i=std::min(m.count-1,unsigned(std::max(0.f,u)*m.count));m.steps[i]=std::clamp(2.f*float(r.getBottom()-e.y)/r.getHeight()-1.f,-1.f,1.f);});}
};
inline juce::AudioProcessorEditor* BenderProcessor::createEditor(){return new BenderNativeEditor(*this);}
} // namespace armix::builtin_fx
