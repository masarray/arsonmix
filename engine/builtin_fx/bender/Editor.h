// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorViewModel.h"
#include "../../../src/ArSonWindowChrome.h"
#include "../../../src/ArSonFloatingCloseButton.h"
#include "../../../src/FxCaptionPowerControl.h"
#include <BenderArtwork.h>
#include <functional>
namespace armix::builtin_fx {
namespace bender_ui {
using arsonmix::bender::Motion;using arsonmix::bender::Settings;
// Figma FLUX V3.6 P0 70:210 / 70:550; 1802-wide master coordinates.
// Physical sprites and the chassis are independent; no full GUI screenshot.
inline constexpr int scale=2, width=901, compactHeight=416, expandedHeight=661;
inline constexpr int motionY=802, cornerRadius=28; // Figma 56 source px at 2x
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
// Static master PNGs contain only chassis, fixed legends and fixed scales.
// No runtime pixel restoration, atlas crops, or compact/expanded seams.
struct Artwork final {
    juce::Image body=load(BenderArtwork::compact_plate_v36_png,BenderArtwork::compact_plate_v36_pngSize),expanded=load(BenderArtwork::expanded_plate_v36_png,BenderArtwork::expanded_plate_v36_pngSize);
    juce::Image header_idle=load(BenderArtwork::header_idle_png,BenderArtwork::header_idle_pngSize);
    juce::Image header_on=load(BenderArtwork::header_on_png,BenderArtwork::header_on_pngSize);
    juce::Image header_hover=load(BenderArtwork::header_hover_png,BenderArtwork::header_hover_pngSize);
    juce::Image header_pressed=load(BenderArtwork::header_pressed_png,BenderArtwork::header_pressed_pngSize);
    juce::Image preset_face=load(BenderArtwork::preset_face_png,BenderArtwork::preset_face_pngSize);
    juce::Image prev=load(BenderArtwork::prev_png,BenderArtwork::prev_pngSize);
    juce::Image next=load(BenderArtwork::next_png,BenderArtwork::next_pngSize);
    juce::Image settings=load(BenderArtwork::settings_png,BenderArtwork::settings_pngSize);
    juce::Image arrow_down=load(BenderArtwork::arrow_down_png,BenderArtwork::arrow_down_pngSize);
    juce::Image flatten_selector=load(BenderArtwork::flatten_selector_png,BenderArtwork::flatten_selector_pngSize);
    juce::Image pitch_glass=load(BenderArtwork::pitch_glass_png,BenderArtwork::pitch_glass_pngSize);
    juce::Image formant_glass=load(BenderArtwork::formant_glass_png,BenderArtwork::formant_glass_pngSize);
    juce::Image note_glass=load(BenderArtwork::note_glass_png,BenderArtwork::note_glass_pngSize);
    juce::Image mix_glass=load(BenderArtwork::mix_glass_png,BenderArtwork::mix_glass_pngSize);
    juce::Image motion_glass=load(BenderArtwork::motion_glass_png,BenderArtwork::motion_glass_pngSize);
    juce::Image wave_face=load(BenderArtwork::wave_face_png,BenderArtwork::wave_face_pngSize);
    juce::Image sync_face=load(BenderArtwork::sync_face_png,BenderArtwork::sync_face_pngSize);
    juce::Image dest_face=load(BenderArtwork::dest_face_png,BenderArtwork::dest_face_pngSize);
    juce::Image expand_face=load(BenderArtwork::expand_face_png,BenderArtwork::expand_face_pngSize);
    juce::Image route_face=load(BenderArtwork::route_face_png,BenderArtwork::route_face_pngSize);
    // Isolated P1 Figma export masters: fixed glass/grid and blank menu faces.
    juce::Image vocal_grid=load(BenderArtwork::vocal_grid_png,BenderArtwork::vocal_grid_pngSize);
    juce::Image motion_grid=load(BenderArtwork::motion_grid_png,BenderArtwork::motion_grid_pngSize);
    juce::Image menu_shell=load(BenderArtwork::menu_shell_png,BenderArtwork::menu_shell_pngSize);
    juce::Image menu_hover=load(BenderArtwork::menu_hover_png,BenderArtwork::menu_hover_pngSize);
    juce::Image menu_selected=load(BenderArtwork::menu_selected_png,BenderArtwork::menu_selected_pngSize);
    juce::Image neutral_cobalt_cap=load(BenderArtwork::neutral_cobalt_cap_png,BenderArtwork::neutral_cobalt_cap_pngSize);
    std::array<juce::Image,3> close{load(BenderArtwork::close_idle_png,BenderArtwork::close_idle_pngSize),load(BenderArtwork::close_hover_png,BenderArtwork::close_hover_pngSize),load(BenderArtwork::close_pressed_png,BenderArtwork::close_pressed_pngSize)};
    std::array<juce::Image,4> shadows{load(BenderArtwork::pitch_shadow_png,BenderArtwork::pitch_shadow_pngSize),load(BenderArtwork::formant_shadow_png,BenderArtwork::formant_shadow_pngSize),load(BenderArtwork::fine_shadow_png,BenderArtwork::fine_shadow_pngSize),load(BenderArtwork::mix_shadow_png,BenderArtwork::mix_shadow_pngSize)};
    std::array<std::array<juce::Image,2>,6> switches{{{header_idle,header_on},
        {switchImage(BenderArtwork::link_off_svg,BenderArtwork::link_off_svgSize,115,124),switchImage(BenderArtwork::link_on_svg,BenderArtwork::link_on_svgSize,115,124)},
        {switchImage(BenderArtwork::flatten_off_svg,BenderArtwork::flatten_off_svgSize,104,108),switchImage(BenderArtwork::flatten_on_svg,BenderArtwork::flatten_on_svgSize,104,108)},
        {switchImage(BenderArtwork::tab_off_svg,BenderArtwork::tab_off_svgSize,204,84),switchImage(BenderArtwork::tab_on_svg,BenderArtwork::tab_on_svgSize,204,84)},
        {switchImage(BenderArtwork::mode_off_svg,BenderArtwork::mode_off_svgSize,158,79),switchImage(BenderArtwork::mode_on_svg,BenderArtwork::mode_on_svgSize,158,79)},
        {switchImage(BenderArtwork::indicator_off_svg,BenderArtwork::indicator_off_svgSize,56,56),switchImage(BenderArtwork::indicator_on_svg,BenderArtwork::indicator_on_svgSize,56,56)}}};
    bool valid()const noexcept{
        if(body.getWidth()!=1802||body.getHeight()!=832||expanded.getWidth()!=1802||expanded.getHeight()!=1321)return false;
        for(const auto* im:{&header_idle,&header_on,&header_hover,&header_pressed,&preset_face,&prev,&next,&settings,&arrow_down,&flatten_selector,&pitch_glass,&formant_glass,&note_glass,&mix_glass,&motion_glass,&wave_face,&sync_face,&dest_face,&expand_face,&route_face,&neutral_cobalt_cap})if(!im->isValid())return false;
        if(vocal_grid.getWidth()!=543||vocal_grid.getHeight()!=132||motion_grid.getWidth()!=662||motion_grid.getHeight()!=210
           ||menu_shell.getWidth()!=420||menu_shell.getHeight()!=420||menu_hover.getWidth()!=400||menu_hover.getHeight()!=52
           ||menu_selected.getWidth()!=400||menu_selected.getHeight()!=52)return false;
        for(const auto& im:close)if(im.getWidth()!=82||im.getHeight()!=78)return false;
        for(const auto& pair:switches)for(const auto& im:pair)if(!im.isValid())return false;
        for(const auto& im:shadows)if(!im.isValid())return false;
        return true;
    }
};
inline const Artwork& artwork(){static const Artwork a;return a;} // one UI-thread decoded, shared immutable pack
inline void blit(juce::Graphics& g,const juce::Image& im,juce::Rectangle<int> d,juce::Rectangle<int> s){g.drawImage(im,d.getX(),d.getY(),d.getWidth(),d.getHeight(),s.getX(),s.getY(),s.getWidth(),s.getHeight());}
inline void label(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> r,float size=13.f,float alpha=1.f){g.setColour(juce::Colour(0xffeee5d4).withAlpha(alpha));g.setFont(juce::FontOptions(size));g.drawFittedText(text,r,juce::Justification::centred,1);}
// Keep JUCE's modal menu navigation, scrolling, accessibility and dismissal;
// only the appearance is replaced. Shared immutable artwork and a stable
// LookAndFeel lifetime outlive asynchronous popups and editor close/reopen.
class HardwareMenuSkin final:public juce::LookAndFeel_V4 {
    const Artwork& art_=artwork();
public:
    void drawPopupMenuBackground(juce::Graphics& g,int w,int h)override{
        // Nine-slice the exported frame: fixed metal edge/corners at any list height.
        const int edge=std::min({7,w/2,h/2});const int src=14;
        const int dx[]{0,edge,w-edge,w},dy[]{0,edge,h-edge,h};
        const int sx[]{0,src,420-src,420},sy[]{0,src,420-src,420};
        for(int y=0;y<3;++y)for(int x=0;x<3;++x)
            if(dx[x+1]>dx[x]&&dy[y+1]>dy[y])
                blit(g,art_.menu_shell,{dx[x],dy[y],dx[x+1]-dx[x],dy[y+1]-dy[y]},
                     {sx[x],sy[y],sx[x+1]-sx[x],sy[y+1]-sy[y]});
    }
    int getPopupMenuBorderSize()override{return 5;}
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int,int& w,int& h)override{
        w=std::max(170,int(text.length())*7+28);h=separator?8:26;
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& area,bool separator,bool active,
                           bool highlighted,bool selected,bool,const juce::String& text,const juce::String&,
                           const juce::Drawable*,const juce::Colour*)override{
        if(separator)return;
        const auto r=area.reduced(1,1);
        if(selected||highlighted){const auto& im=selected?art_.menu_selected:art_.menu_hover;blit(g,im,r,im.getBounds());}
        // Keep selected mark and keyboard hover independent, even on one item.
        if(selected&&highlighted){g.setColour(juce::Colour(0xffe3af83));g.drawHorizontalLine(r.getBottom()-2,float(r.getX()+12),float(r.getRight()-5));}
        g.setColour(juce::Colour(0xffeee5d4).withAlpha(active?1.f:.43f));g.setFont(juce::FontOptions(12.f));
        g.drawFittedText(text,r.withTrimmedLeft(15).withTrimmedRight(8),juce::Justification::centredLeft,1);
    }
    void drawPopupMenuUpDownArrow(juce::Graphics& g,int w,int h,bool up)override{
        g.setColour(juce::Colour(0xff151b23));g.fillRect(0,0,w,h);
        const int size=std::min({14,w,h});const juce::Rectangle<int> r((w-size)/2,(h-size)/2,size,size);
        if(up)g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,float(r.getCentreX()),float(r.getCentreY())));
        blit(g,art_.arrow_down,r,art_.arrow_down.getBounds());
    }
};
inline HardwareMenuSkin& hardwareMenuSkin(){static HardwareMenuSkin skin;return skin;}
class SpriteButton final:public juce::Button {
    const juce::Image* face_=nullptr;const juce::Image* hover_=nullptr;const juce::Image* pressed_=nullptr;const juce::Image* arrow_=nullptr;
    const std::array<juce::Image,2>* pair_=nullptr;int family_=-1,arrows_=0;juce::String live_;int state_=0;bool focused_=false;
public:
    explicit SpriteButton(const juce::String& n):Button(n){setWantsKeyboardFocus(true);setMouseCursor(juce::MouseCursor::PointingHandCursor);}
    void face(const juce::Image& im,const juce::Image* arrow=nullptr,int arrows=0){face_=&im;pair_=nullptr;family_=-1;arrow_=arrow;arrows_=arrows;hover_=pressed_=nullptr;}
    void states(const std::array<juce::Image,2>& pair,int family,const juce::Image* hover=nullptr,const juce::Image* pressed=nullptr){pair_=&pair;family_=family;face_=nullptr;arrow_=nullptr;arrows_=0;hover_=hover;pressed_=pressed;}
    void readback(const juce::String& caption,int state=0){if(caption!=live_||state!=state_){live_=caption;state_=state;repaint();}}
    void focus(bool selected){if(focused_!=selected){focused_=selected;repaint();}}
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        juce::Graphics::ScopedSaveState guard(g);auto r=getLocalBounds();
        const auto* face=pair_?&(*pair_)[state_>0?1:0]:face_;
        if(state_<=0){if(down&&pressed_)face=pressed_;else if(hover&&hover_)face=hover_;}
        const float alpha=isEnabled()?((down&&!pressed_)? .84f:1.f):.43f;
        g.setOpacity(alpha);if(face&&face->isValid())blit(g,*face,r,face->getBounds());
        auto inner=r.reduced(6,3);if(family_==3)inner=inner.withTrimmedLeft(24);
        if(arrow_&&arrows_>0)inner=inner.withTrimmedRight(arrows_==2?15:24);
        if(live_.isNotEmpty())label(g,live_,inner,family_==3?11.f:12.f,alpha);
        if(arrow_&&arrows_>0){
            g.setOpacity(alpha);const int size=arrows_==2?10:15;const int x=r.getRight()-(arrows_==2?20:26);
            const int y=r.getCentreY()-size/2;
            if(arrows_==2){
                {juce::Graphics::ScopedSaveState rotate(g);const auto up=juce::Rectangle<int>(x,y-6,size,size);
                 g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::pi,float(up.getCentreX()),float(up.getCentreY())));blit(g,*arrow_,up,arrow_->getBounds());}
                blit(g,*arrow_,{x,y+6,size,size},arrow_->getBounds());
            }else blit(g,*arrow_,{x,y,size,size},arrow_->getBounds());
        }
        // Selection and power are independent: only the selected motion source
        // has a narrow under-light. Never paint a state rectangle over artwork.
        if(focused_){const float w=std::min(24.f,float(r.getWidth())*.35f),x=float(r.getCentreX())-w*.5f,y=float(r.getBottom())-2.f;g.setColour(juce::Colour(0x88ff8c4c));g.drawLine(x,y,x+w,y,2.f);}
        // Keyboard focus uses a quiet warm face illumination, never a cyan
        // underline or outline. Keep JUCE focus/navigation and the separate
        // selected-motion amber locator intact.
        if(isEnabled()&&hasKeyboardFocus(true)&&!down){
            g.setColour(juce::Colour(0x18eee5d4));
            g.fillRoundedRectangle(r.toFloat().reduced(5.f,4.f),3.f);
        }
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
    armix::ui::FloatingCloseButton close_{"Close FLUX editor"};
    armix::ui::FxCaptionPowerControl power_{"FX power"};
    juce::ComponentDragger windowDrag_;bool draggingWindow_=false,draggingSequence_=false;unsigned sequenceGestureSource_=0;
    bender_ui::SpriteButton previous_{"Previous preset"},preset_{"Preset"},next_{"Next preset"},ab_{"Compare A/B"},settings_{"Settings"},link_{"Link pitch and formant"},flatten_{"Flatten"},note_{"Flatten note"},expand_{"Edit Motion"};
    std::array<bender_ui::SpriteButton,4> tabs_{{bender_ui::SpriteButton("M1"),bender_ui::SpriteButton("M2"),bender_ui::SpriteButton("Amplitude"),bender_ui::SpriteButton("Pitch tracking")}};
    bender_ui::SpriteButton lfo_{"LFO"},seq_{"Sequencer"},wave_{"Waveform"},sync_{"Sync division"},dest_{"Destination"},tempo_{"Tempo sync"},bipolar_{"Bipolar"};
    std::array<float,108> contour_{},amHistory_{},ptHistory_{};
    std::array<float,2> phaseReadback_{};
    unsigned contourAt_=0,historyCount_=0,idleTelemetryTicks_=0;
    std::uint32_t lastTelemetry_=0;
    bool telemetryFresh_=false;
    std::function<bool(bool)> writePower_;std::function<int()> readPower_;
    bool updating_=false,visibleTelemetry_=false;
    std::uint64_t shownRevision_=0,shownApplied_=0;int shownHost_=-2;
    static juce::String signedText(float v,int digits=2){return (v>0?juce::String("+"):juce::String())+juce::String(v,digits);}
    template<class Fn> void edit(Fn&& fn){if(readPower_&&readPower_()<0)return;auto s=vm_.state();fn(s);(void)vm_.submit(s);refresh();}
    template<class Fn> void choose(bender_ui::SpriteButton& owner,const juce::StringArray& items,int selected,Fn fn){
        juce::PopupMenu m;m.setLookAndFeel(&bender_ui::hardwareMenuSkin());
        for(int i=0;i<items.size();++i)m.addItem(i+1,items[i],true,selected==i);
        auto safe=juce::Component::SafePointer<BenderNativeEditor>(this);
        auto target=juce::Component::SafePointer<bender_ui::SpriteButton>(&owner);
        const int count=items.size();const unsigned focus=vm_.motionFocus;
        const bool sequence=vm_.state().motion[std::min(focus,1u)].sequence;
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&owner)
            .withMinimumWidth(std::max(210,owner.getWidth())).withMaximumNumColumns(1)
            .withStandardItemHeight(26).withInitiallySelectedItem(selected>=0?selected+1:0),
            [safe,target,count,focus,sequence,fn](int result){
                if(safe==nullptr||target==nullptr||result<1||result>count||!safe->isShowing()
                   ||!target->isEnabled()||!target->isShowing())return;
                // Motion menus must never commit to a different selected source.
                if((target.getComponent()==&safe->wave_||target.getComponent()==&safe->sync_)&&safe->vm_.motionFocus!=focus)return;
                if(target.getComponent()==&safe->wave_&&safe->vm_.state().motion[std::min(focus,1u)].sequence!=sequence)return;
                fn(*safe,result-1);
            });
    }
    void recall(int i){if(!readPower_||readPower_()>=0){vm_.recall(unsigned((i+int(arsonmix::bender::presetNames.size()))%int(arsonmix::bender::presetNames.size())));refresh();}}
    void setExpanded(bool x){if(x!=vm_.expanded)juce::PopupMenu::dismissAllActiveMenus();vm_.expanded=x;setSize(bender_ui::width,x?bender_ui::expandedHeight:bender_ui::compactHeight);refresh();}
    bool isLfo()const noexcept{return vm_.motionFocus<2;}
    void setMotion(unsigned index,float value){edit([&](auto& s){const auto i=vm_.motionFocus;auto& route=s.routes[i][vm_.destination];if(index==4){route=value;return;}if(i<2){auto& m=s.motion[i];switch(index){case 0:if(m.sync)m.beats=value;else m.rate=value;break;case 1:m.warp=value;break;case 2:m.phase=value/360;break;case 3:m.smooth=value;break;}}
        else if(i==2){if(index==0)s.attackMs=value;else if(index==1)s.releaseMs=value;else if(index==2)s.amLevel=value;}
        else{if(index==0)s.ptSmooth=value;else if(index==1)s.ptReference=value;else if(index==2)s.ptLevel=value;}});}
    void setDial(bender_ui::Dial& d,double lo,double hi,double step,double val){if(d.isMouseButtonDown())return;if(d.getMinimum()!=lo||d.getMaximum()!=hi||d.getInterval()!=step)d.setRange(lo,hi,step);d.setValue(val,juce::dontSendNotification);}
    void refresh(){
        updating_=true;const auto s=vm_.state();const int host=readPower_?readPower_():-1;const bool access=!readPower_||host>=0;shownRevision_=p_.core().port.revision();shownApplied_=p_.core().appliedRevision();shownHost_=host;
        const auto gate=armix::ui::builtInFxBypass(host>=0,host==1,host==2,false);
        power_.present(armix::ui::captionPowerFromReadback(host>=0,gate),host==0||host==1);
        const auto index=vm_.presetIndex();preset_.readback(index<0?"Custom":arsonmix::bender::presetNames[unsigned(index)]);ab_.readback(vm_.isB()?"B / A":"A / B",vm_.isB()?1:-1);link_.readback({},s.link?1:-1);flatten_.readback({},s.voice.flatten?1:-1);note_.readback(bender_ui::note(s.voice.flattenNote));expand_.readback(vm_.expanded?"CLOSE MOTION":"EDIT MOTION");
        for(auto* b:std::initializer_list<bender_ui::SpriteButton*>{&previous_,&preset_,&next_,&ab_,&settings_,&link_,&flatten_,&note_})b->setEnabled(access);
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
        if(!isShowing()){if(visibleTelemetry_){visibleTelemetry_=false;telemetryFresh_=false;p_.core().enableTelemetry(false);startTimerHz(5);}return;}
        if(!visibleTelemetry_){
            visibleTelemetry_=true;contour_.fill(0);amHistory_.fill(0);ptHistory_.fill(0);contourAt_=historyCount_=idleTelemetryTicks_=0;
            lastTelemetry_=vm_.telemetryRevision();telemetryFresh_=false;p_.core().enableTelemetry(true);startTimerHz(30);
        }
        const auto revision=vm_.telemetryRevision();const bool fresh=revision!=lastTelemetry_;
        const bool wasFresh=telemetryFresh_;
        if(fresh){
            lastTelemetry_=revision;idleTelemetryTicks_=0;telemetryFresh_=true;
            contour_[contourAt_]=vm_.hz();amHistory_[contourAt_]=vm_.source(2);ptHistory_[contourAt_]=vm_.source(3);
            for(unsigned i=0;i<2;++i)phaseReadback_[i]=vm_.motionPhase(i);
            contourAt_=unsigned((contourAt_+1)%contour_.size());historyCount_=std::min(historyCount_+1,unsigned(contour_.size()));
        }else if(idleTelemetryTicks_<4){++idleTelemetryTicks_;if(idleTelemetryTicks_==4)telemetryFresh_=false;}
        const int host=readPower_?readPower_():-1;
        if(shownRevision_!=p_.core().port.revision()||shownApplied_!=p_.core().appliedRevision()||shownHost_!=host)refresh();
        else if(fresh||wasFresh!=telemetryFresh_){
            repaint(bender_ui::rect(1166,176,554,182));
            // Static disabled LFO/sequence has no playhead to animate.
            if(vm_.expanded&&(vm_.motionFocus>=2||vm_.state().motion[vm_.motionFocus].enabled||wasFresh!=telemetryFresh_))
                repaint(bender_ui::rect(166,bender_ui::motionY+133,662,210));
        }
    }
    void placeFace(bender_ui::SpriteButton& b,const juce::Image& im,int x,int y,int w,int h,bool motion=false,int arrows=0){b.face(im,arrows?&art_.arrow_down:nullptr,arrows);b.setBounds(bender_ui::rect(x,y+(motion?bender_ui::motionY:0),w,h));}
    void placeSwitch(bender_ui::SpriteButton& b,int family,int x,int y,int w,int h,bool motion=false){b.states(art_.switches[unsigned(family)],family,family==0?&art_.header_hover:nullptr,family==0?&art_.header_pressed:nullptr);b.setBounds(bender_ui::rect(x,y+(motion?bender_ui::motionY:0),w,h));}
    void graph(juce::Graphics& g,juce::Rectangle<int> r,bool vocal){
        using namespace bender_ui;
        const auto glassBounds=vocal?rect(1166,226,543,132):r;
        if(!g.clipRegionIntersects(glassBounds))return;
        juce::Graphics::ScopedSaveState guard(g);
        const auto& grid=vocal?art_.vocal_grid:art_.motion_grid;
        // Eight source pixels of blank glass at left cover the old chassis's
        // residual glow; the graph's coordinate system itself is unchanged.
        blit(g,grid,glassBounds,grid.getBounds());g.reduceClipRegion(r);
        const auto s=vm_.state();const auto focus=vm_.motionFocus;const auto& m=s.motion[std::min(focus,1u)];
        const auto ink=juce::Colour(vocal?0xffff7848:0xff8df1ff);
        const auto xAt=[&](float u){return float(r.getX())+std::clamp(u,0.f,1.f)*float(r.getWidth()-1);};
        const auto yAt=[&](float v){return float(r.getCentreY())-std::clamp(v,-1.f,1.f)*float(r.getHeight()-4)*.5f;};
        const bool showPhase=!vocal&&focus<2&&m.enabled&&telemetryFresh_&&!vm_.pending();
        const float rawPhase=focus<2?phaseReadback_[focus]:0.f;
        const float cycle=rawPhase-std::floor(rawPhase);
        const float shifted=cycle+m.phase;
        const float stepPhase=std::pow(shifted-std::floor(shifted),m.warp);
        if(!vocal&&focus<2&&m.sequence){
            // Uniform editable cells represent programmed values, not warped time.
            // The live cursor uses the same phase/warp mapping as motionWave().
            const float cell=float(r.getWidth())/float(m.count);
            for(unsigned i=0;i<m.count;++i){
                const float l=float(r.getX())+i*cell+1.f,rr=float(r.getX())+(i+1)*cell-1.f;
                const float y=yAt(m.steps[i]),zero=yAt(0);
                const juce::Rectangle<float> fill(l,std::min(y,zero),std::max(1.f,rr-l),std::max(1.f,std::abs(y-zero)));
                if(std::abs(y-zero)>.01f){g.setGradientFill(juce::ColourGradient(ink.withAlpha(.28f),l,y,ink.withAlpha(.05f),l,zero,false));g.fillRect(fill);}
                g.setColour(ink.withAlpha(.72f));g.drawLine(l,y,rr,y,1.5f);
                if(i>0){g.setColour(juce::Colour(0x774b6070));g.drawVerticalLine(int(l-1.f),float(r.getY()),float(r.getBottom()));}
            }
            if(showPhase){const float x=xAt(stepPhase);g.setColour(ink.withAlpha(.85f));g.drawVerticalLine(int(x),float(r.getY()),float(r.getBottom()));}
            return;
        }
        juce::Path line,area;bool started=false;float lastX=0,lastY=0;const auto count=unsigned(contour_.size());
        const auto finishArea=[&]{if(started&&vocal){area.lineTo(lastX,float(r.getBottom()));area.closeSubPath();}started=false;};
        for(unsigned i=0;i<count;++i){
            float v=0;
            if(vocal||focus>=2){
                if(i<count-historyCount_){finishArea();continue;}
                const unsigned at=(contourAt_+i)%count;
                if(vocal){const float hz=contour_[at];if(hz<=0){finishArea();continue;}v=std::clamp(std::log2(hz/65.f)/std::log2(900.f/65.f),0.f,1.f)*2-1;}
                else v=std::clamp((focus==2?amHistory_[at]:ptHistory_[at])*.5f,-1.f,1.f);
            }else v=arsonmix::bender::motionWave(m,float(i)/float(count-1));
            const float x=xAt(float(i)/float(count-1)),y=yAt(v);
            if(!started){line.startNewSubPath(x,y);if(vocal){area.startNewSubPath(x,float(r.getBottom()));area.lineTo(x,y);}started=true;}
            else{line.lineTo(x,y);if(vocal)area.lineTo(x,y);}
            lastX=x;lastY=y;
        }
        const bool endpoint=started;finishArea();
        if(vocal){g.setGradientFill(juce::ColourGradient(ink.withAlpha(.22f),float(r.getX()),float(r.getY()),ink.withAlpha(.04f),float(r.getX()),float(r.getBottom()),false));g.fillPath(area);}
        g.setColour(ink.withAlpha(.23f));g.strokePath(line,juce::PathStrokeType(3.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        g.setColour(ink);g.strokePath(line,juce::PathStrokeType(1.3f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        if(showPhase){lastX=xAt(cycle);lastY=yAt(arsonmix::bender::motionWave(m,cycle));g.setColour(ink.withAlpha(.65f));g.drawVerticalLine(int(lastX),float(r.getY()),float(r.getBottom()));}
        if(showPhase||(vocal&&endpoint&&telemetryFresh_)||(!vocal&&focus>=2&&endpoint&&telemetryFresh_)){
            g.setColour(ink.brighter(.35f));g.fillEllipse(lastX-2.4f,lastY-2.4f,4.8f,4.8f);
        }
    }
public:
    explicit BenderNativeEditor(BenderProcessor& p):AudioProcessorEditor(p),p_(p),vm_(p.core()),art_(bender_ui::artwork()){
        using namespace bender_ui;for(auto* b:std::initializer_list<SpriteButton*>{&previous_,&preset_,&next_,&ab_,&settings_,&link_,&flatten_,&note_,&expand_,&tabs_[0],&tabs_[1],&tabs_[2],&tabs_[3],&lfo_,&seq_,&wave_,&sync_,&dest_,&tempo_,&bipolar_})addAndMakeVisible(*b);
        addAndMakeVisible(power_);addAndMakeVisible(close_);close_.setName("Close editor");close_.setComponentID("flux.close");
        close_.onClick=[this]{juce::PopupMenu::dismissAllActiveMenus();if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        for(unsigned i=0;i<4;++i){auto& d=voice_[i];addAndMakeVisible(d);d.use(art_.neutral_cobalt_cap);d.setName(i==0?"Pitch":i==1?"Formant":i==2?"Fine cents":"Mix");d.setRange(i<2?-12:i==2?-100:0,i<2?12:i==2?100:1,i==2?1:.01);d.onValueChange=[this,i]{if(updating_||(readPower_&&readPower_()<0))return;if(i==2)vm_.fine(float(voice_[i].getValue()));else vm_.setVoice(i==3?2:i,float(voice_[i].getValue()));repaint();};}
        voice_[2].onDragStart=[this]{vm_.beginFine();};voice_[2].onDragEnd=[this]{vm_.endFine();refresh();};
        for(unsigned i=0;i<5;++i){addAndMakeVisible(motion_[i]);motion_[i].use(art_.neutral_cobalt_cap);motion_[i].setName(i==0?"Rate / attack":i==1?"Warp / release":i==2?"Phase / level":i==3?"Smooth":"Route depth");motion_[i].onValueChange=[this,i]{if(!updating_)setMotion(i,float(motion_[i].getValue()));};}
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
        sync_.onClick=[this]{if(isLfo()){
            const float beats=vm_.state().motion[vm_.motionFocus].beats;int selected=-1;
            for(int i=0;i<10;++i)if(std::abs(beats-std::exp2(float(i-4)))<.0001f)selected=i;
            choose(sync_,{"1/64 bar","1/32 bar","1/16 bar","1/8 bar","1/4 bar","1/2 bar","1 bar","2 bars","4 bars","8 bars"},selected,
                [](auto& e,int i){if(e.isLfo())e.edit([&](auto& s){s.motion[e.vm_.motionFocus].beats=std::exp2(float(i-4));});});
        }};
        dest_.onClick=[this]{choose(dest_,{"Pitch","Formant","Mix"},int(vm_.destination),[](auto& e,int i){e.vm_.destination=unsigned(i);e.refresh();});};tempo_.onClick=[this]{if(isLfo())edit([this](auto& s){auto& m=s.motion[vm_.motionFocus];m.sync=!m.sync;});};bipolar_.onClick=[this]{if(isLfo())edit([this](auto& s){auto& m=s.motion[vm_.motionFocus];m.bipolar=!m.bipolar;});};
        setSize(width,compactHeight);refresh();startTimerHz(5);
    }
    ~BenderNativeEditor()override{stopTimer();p_.core().enableTelemetry(false);}
    bool artworkReady()const noexcept{return art_.valid();}
    // Owned host visibility is authoritative: no hidden UI timer or telemetry.
    // Standalone editor retains its existing visibility polling fallback.
    void setHostVisible(bool visible){
        if(!visible){stopTimer();visibleTelemetry_=false;telemetryFresh_=false;p_.core().enableTelemetry(false);return;}
        if(!isTimerRunning())startTimerHz(5);
        timerCallback();
    }
#if defined(ARMIX_BENDER_FIELD_SMOKE)
    void fieldPoll(){timerCallback();}
    bool fieldTimerRunning()const{return isTimerRunning();}
#endif
    void bindHostPower(std::function<bool(bool)> write,std::function<int()> read){writePower_=std::move(write);readPower_=std::move(read);refresh();}
    void paint(juce::Graphics& g)override{
        using namespace bender_ui;const auto s=vm_.state();g.fillAll(juce::Colours::black);if(!art_.valid()){label(g,"FLUX artwork unavailable",getLocalBounds(),16);return;}
        const auto& plate=vm_.expanded?art_.expanded:art_.body;
        blit(g,plate,getLocalBounds(),plate.getBounds());
        constexpr int shadow[4][4]={{173,247,306,306},{744,266,262,262},{555,463,104,104},{1452,451,142,142}};for(unsigned i=0;i<4;++i)blit(g,art_.shadows[i],rect(shadow[i][0],shadow[i][1],shadow[i][2],shadow[i][3]),art_.shadows[i].getBounds());
        const auto lcd=[&](const juce::Image& im,int x,int y,int w,int h,const juce::String& str,float font){auto b=rect(x,y,w,h);if(!g.clipRegionIntersects(b))return;blit(g,im,b,im.getBounds());label(g,str,b.reduced(6,3),font);};
        lcd(art_.pitch_glass,205,552,251,74,signedText(s.voice.pitch)+" st",18);lcd(art_.formant_glass,756,553,236,73,signedText(s.voice.formant)+" st",18);lcd(art_.mix_glass,1603,485,138,70,juce::String(s.voice.mix*100,0)+"%",13);lcd(art_.note_glass,1577,176,143,55,hzNote(telemetryFresh_?vm_.hz():0.f),13);graph(g,rect(1174,226,535,132),true);
        static constexpr const char* sources[]{"M1","M2","AM","PT"};static constexpr const char* dests[]{"PITCH","FORMANT","MIX"};lcd(art_.route_face,1202,707,229,53,juce::String(sources[vm_.motionFocus])+" > "+dests[vm_.destination],11);
        if(vm_.pending())label(g,"PENDING",rect(1280,104,200,21),9);
        if(vm_.expanded&&g.clipRegionIntersects(rect(0,motionY,1802,519))){graph(g,rect(166,motionY+133,662,210),false);const auto i=vm_.motionFocus;const auto& m=s.motion[std::min(i,1u)];const char* names[5]={"RATE","WARP","PHASE","SMOOTH","DEPTH"};std::array<juce::String,5> val;
            if(i<2){val={m.sync?juce::String(m.beats,2)+" b":juce::String(m.rate,2)+" Hz",juce::String(m.warp,2),juce::String(m.phase*360,0)+" deg",juce::String(m.smooth*100,0)+"%",{}};}
            else if(i==2){names[0]="ATTACK";names[1]="RELEASE";names[2]="LEVEL";names[3]="--";val={juce::String(s.attackMs,1)+" ms",juce::String(s.releaseMs,1)+" ms",juce::String(s.amLevel,2),"--",{}};}
            else{names[0]="SMOOTH";names[1]="REF";names[2]="LEVEL";names[3]="--";val={juce::String(s.ptSmooth*100,0)+"%",signedText(s.ptReference),juce::String(s.ptLevel,2),"--",{}};}
            val[4]=signedText(s.routes[i][vm_.destination]*(vm_.destination==2?100:1))+(vm_.destination==2?"%":" st");constexpr int xs[]{881,1056,1230,1403,1577};for(int j=0;j<5;++j){label(g,names[j],rect(xs[j],motionY+111,143,39),11);lcd(art_.motion_glass,xs[j],motionY+294,143,58,val[j],12);}label(g,val[4],rect(1507,motionY+394,163,54),12);label(g,i==0?(m.sequence?"M1   STEP SEQUENCER":"M1   MOTION GENERATOR"):i==1?(m.sequence?"M2   STEP SEQUENCER":"M2   MOTION GENERATOR"):i==2?"AM ENVELOPE / NORM":"PT TRACKING / NORM",rect(82,motionY+34,465,40),12);
        }
    }
    void paintOverChildren(juce::Graphics& g) override {
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds().reduced(14),35,
            armix::ui::builtInFxBypass(shownHost_>=0,shownHost_==1,shownHost_==2,false));
    }
    void resized()override{
        using namespace bender_ui;
        placeFace(previous_,art_.prev,704,21,62,78);placeFace(preset_,art_.preset_face,772,21,420,78,false,1);placeFace(next_,art_.next,1198,21,62,78);
        power_.setBounds(rect(1273,21,146,78).withSizeKeepingCentre(24,24));placeSwitch(ab_,0,1431,21,146,78);placeFace(settings_,art_.settings,1590,21,62,78);close_.setBounds(rect(1667,21,82,78).withSizeKeepingCentre(24,24));
        placeSwitch(link_,1,548,245,115,124);placeSwitch(flatten_,2,1139,468,104,108);placeFace(note_,art_.flatten_selector,1246,483,153,75,false,2);placeFace(expand_,art_.expand_face,1460,695,268,79);
        constexpr int tabX[]{294,510,723,936};for(int i=0;i<4;++i)placeSwitch(tabs_[i],3,tabX[i],692,204,84);
        voice_[0].setBounds(rect(183,255,287,287));voice_[1].setBounds(rect(751,274,249,249));voice_[2].setBounds(rect(559,467,95,95));voice_[3].setBounds(rect(1458,457,131,131));
        placeSwitch(lfo_,4,604,15,158,79,true);placeSwitch(seq_,4,761,15,130,79,true);placeFace(wave_,art_.wave_face,1138,20,240,72,true,1);placeFace(sync_,art_.sync_face,1529,21,188,72,true,1);placeFace(dest_,art_.dest_face,364,387,295,72,true,1);placeSwitch(tempo_,5,753,392,56,56,true);placeSwitch(bipolar_,5,1069,392,56,56,true);
        constexpr int x[]{895,1070,1244,1417,1591};for(int i=0;i<5;++i)motion_[i].setBounds(rect(x[i],motionY+175,115,115));
    }
    void mouseDown(const juce::MouseEvent& e)override{
        using namespace bender_ui;draggingWindow_=draggingSequence_=false;
        if(e.mods.isLeftButtonDown()&&e.eventComponent==this&&rect(18,12,1731,91).contains(e.getPosition()))if(auto* w=findParentComponentOfClass<juce::DocumentWindow>()){
            windowDrag_.startDraggingComponent(w,e);draggingWindow_=true;return;
        }
        if(e.mods.isLeftButtonDown()&&vm_.expanded&&isLfo()&&vm_.state().motion[vm_.motionFocus].sequence
            &&rect(166,motionY+133,662,210).contains(e.getPosition())){
            sequenceGestureSource_=vm_.motionFocus;draggingSequence_=true;mouseDrag(e);
        }
    }
    void mouseUp(const juce::MouseEvent&)override{draggingWindow_=draggingSequence_=false;}
    void mouseDrag(const juce::MouseEvent& e)override{
        if(draggingWindow_){if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())windowDrag_.dragComponent(w,e,nullptr);return;}
        using namespace bender_ui;if(!draggingSequence_||!vm_.expanded||!isLfo()||vm_.motionFocus!=sequenceGestureSource_)return;
        const auto r=rect(166,motionY+133,662,210);if(!r.contains(e.getPosition()))return;
        if(!vm_.state().motion[sequenceGestureSource_].sequence){draggingSequence_=false;return;}
        edit([&](auto& s){auto& m=s.motion[sequenceGestureSource_];if(!m.sequence)return;
            const float u=float(e.x-r.getX())/r.getWidth();const unsigned i=std::min(m.count-1,unsigned(std::max(0.f,u)*m.count));
            m.steps[i]=std::clamp(2.f*float(r.getCentreY()-e.y)/float(r.getHeight()-4),-1.f,1.f);
        });
    }
};
inline juce::AudioProcessorEditor* BenderProcessor::createEditor(){return new BenderNativeEditor(*this);}
} // namespace armix::builtin_fx
