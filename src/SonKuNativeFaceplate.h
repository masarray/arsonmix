// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Presentation-only pilot. No processor ownership, PCM, mailbox consumer or
// WebView in this file. The host supplies an identity-verified read/submit API.
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <ARMixReverbInterBinary.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <deque>
#include "NativeOwnedFloatingWindow.h"
#include "NativeBuiltInFxBypassOverlay.h"
#include "ArSonFloatingCloseButton.h"

namespace armix::ui {
inline juce::Image sonkuArtwork(const char* name) {
    int size=0;
    const auto* data=BinaryData::getNamedResource(name,size);
    return data&&size>0?juce::ImageCache::getFromMemory(data,size):juce::Image{};
}
inline juce::Colour sonkuColour(unsigned rgb) {return juce::Colour(0xff000000u|rgb);}
inline double sonkuAngle(double x) {x=std::fmod(x,360.0);return x<0?x+360:x;}
inline double sonkuDelta(double a,double b) {return std::remainder(a-b,360.0);}
inline double sonkuNumber(const juce::var& s,const char* k,double fallback=0) {
    const auto v=s.getProperty(k,fallback);
    const auto n=static_cast<double>(v);
    return std::isfinite(n)?n:fallback;
}
// Bridge settings are flat native scalar values; no JSON allocation.
inline bool sonkuSettingsEqual(const juce::var& a,const juce::var& b){
    const auto* x=a.getDynamicObject();const auto* y=b.getDynamicObject();
    return x&&y&&x->getProperties()==y->getProperties();
}
} // namespace armix::ui
#include "SonKuFlagshipV2Skin.h"
namespace armix::ui {
struct SonKuNativeViewState {
    juce::var settings, context;
    juce::String channel, applied, inFlight;
    double azimuth=0;
    bool valid=false, powered=false, bypassed=false, rackOff=false, busy=true;
};

class SonKuNativeStage final : public juce::Component {
public:
    SonKuNativeStage() : room_(sonkuArtwork(sonkuFlagshipV2Enabled()?"room_png":"sonku_v12_room_3d_png")),
        speaker_(sonkuArtwork("sonku_v12_speaker_approved_png")),
        listener_(sonkuArtwork("sonku_v12_listener_preview_png")) {
        setOpaque(true);setWantsKeyboardFocus(true);setTitle("Binaural speaker field");
    }
    bool ready() const {return room_.isValid()&&speaker_.isValid()&&listener_.isValid();}
    std::function<void(double)> onAzimuth;
    void pose(double az,double spread,double yaw,bool enabled) {
        enabled_=enabled;if(!enabled_)cancelGesture();if(drag_>=0)return;
        setPose(az,spread,yaw);
    }
    void resized() override {displayed_=points();repaint();}
    void cancelGesture() noexcept {drag_=-1;dragPhase_.reset();}
    void paint(juce::Graphics& g) override {
        g.fillAll(sonkuColour(0x071116));if(!ready())return;
        const auto area=viewport();
        g.drawImage(room_,area,juce::RectanglePlacement::stretchToFit);
        const auto& p=displayed_;
        const auto draw=[&](int i){
            if(g.clipRegionIntersects(p[i].rect.getSmallestIntegerContainer().expanded(2)))
                g.drawImage(speaker_,p[i].rect,juce::RectanglePlacement::stretchToFit);
        };
        const int backIndex=p[0].depth>=p[1].depth?0:1, frontIndex=1-backIndex;
        if(p[backIndex].depth>=0)draw(backIndex);
        if(p[frontIndex].depth>=0)draw(frontIndex);
        const auto s=scale();
        const juce::Rectangle<float> listenerBounds(area.getX()+202.f*s,area.getY()+115.f*s,156.f*s,170.f*s);
        if(g.clipRegionIntersects(listenerBounds.getSmallestIntegerContainer().expanded(2)))
            g.drawImage(listener_,listenerBounds,juce::RectanglePlacement::stretchToFit);
        if(p[backIndex].depth<0)draw(backIndex);
        if(p[frontIndex].depth<0)draw(frontIndex);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if(!enabled_||!e.mods.isLeftButtonDown()||scale()<=0)return;
        const auto& p=displayed_;const int n=p[0].depth<p[1].depth?0:1;
        drag_=p[n].rect.contains(e.position)?n:p[1-n].rect.contains(e.position)?1-n:-1;
        if(drag_>=0){
            dragOffset_=sonkuDelta(azimuth_-yaw_+(drag_==0?-spread_*.5:spread_*.5),pointerAzimuth(e.position));
            grabKeyboardFocus();
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(drag_<0||scale()<=0)return;
        dragPhase_=sonkuAngle(pointerAzimuth(e.position)+dragOffset_+yaw_-(drag_==0?-spread_*.5:spread_*.5));
        setPose(*dragPhase_,spread_,yaw_);
    }
    void mouseUp(const juce::MouseEvent&) override {
        const auto a=dragPhase_;dragPhase_.reset();drag_=-1;
        if(a&&enabled_&&onAzimuth)onAzimuth(std::remainder(*a,360.));
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if(!enabled_||!onAzimuth)return false;
        const bool negative=key.getKeyCode()==juce::KeyPress::leftKey||key.getKeyCode()==juce::KeyPress::downKey;
        const bool positive=key.getKeyCode()==juce::KeyPress::rightKey||key.getKeyCode()==juce::KeyPress::upKey;
        if(!negative&&!positive)return false;
        onAzimuth(std::remainder(azimuth_+(negative?-1.:1.)*(key.getModifiers().isShiftDown()?10.:1.),360.));return true;
    }
private:
    struct Point {juce::Rectangle<float> rect;double depth=0;};
    float scale()const{return juce::jmin(getWidth()/560.f,getHeight()/315.f);}
    juce::Rectangle<float> viewport()const{return getLocalBounds().toFloat().withSizeKeepingCentre(560.f*scale(),315.f*scale());}
    double pointerAzimuth(juce::Point<float> pt)const{
        const auto v=viewport();const auto s=scale();
        return sonkuAngle(std::atan2((pt.x-v.getX()-280*s)/(188*s),
            -(pt.y-v.getY()-171*s)/(64*s))*180./juce::MathConstants<double>::pi);
    }
    void setPose(double az,double spread,double yaw) {
        az=sonkuAngle(az);if(az==azimuth_&&spread==spread_&&yaw==yaw_)return;
        const auto old=displayed_;azimuth_=az;spread_=spread;yaw_=yaw;displayed_=points();
        for(std::size_t i=0;i<displayed_.size();++i){
            const auto dirty=old[i].rect.getUnion(displayed_[i].rect)
                .getSmallestIntegerContainer().expanded(2).getIntersection(getLocalBounds());
            if(!dirty.isEmpty())repaint(dirty);
        }
    }
    std::array<Point,2> displayed_{};
    std::array<Point,2> points() const {
        // Approved canonical projectPair: 560x315 camera coordinates.
        struct Pose {double x=0,y=0,depth=0,k=0;};
        std::array<Pose,2> p{};
        constexpr double pi=juce::MathConstants<double>::pi;
        for(int i=0;i<2;++i){
            const auto a=(azimuth_-yaw_+(i?1:-1)*spread_*.5)*pi/180.;
            const auto d=std::cos(a),k=1./(1.+.22*d);
            p[i]={280.+188.*std::sin(a)*k,171.-64.*d*k,d,k};
        }
        const auto dx=p[1].x-p[0].x,dy=p[1].y-p[0].y,dist=std::hypot(dx,dy);
        const auto a=(azimuth_-yaw_)*pi/180.,d=std::cos(a),k=1./(1.+.22*d);
        const auto tx=188.*(d+.22)*k*k,ty=64.*std::sin(a)*k*k,n=std::hypot(tx,ty);
        const auto ux=dist>1e-8?dx/dist:tx/n,uy=dist>1e-8?dy/dist:ty/n;
        const auto halfScale=(p[0].k+p[1].k)*.5;
        const auto gap=std::min((42.*halfScale+4.)/std::max(std::abs(ux),1e-8),
            (64.64*halfScale+4.)/std::max(std::abs(uy),1e-8));
        const auto t=juce::jlimit(0.,1.,(std::abs(p[0].depth-p[1].depth)-.035)/.115);
        const auto minDist=12.+(std::max(12.,gap)-12.)*(1.-t*t*(3.-2.*t));
        if(dist<minDist){const auto offset=(minDist-dist)*.5;
            p[0].x-=ux*offset;p[0].y-=uy*offset;p[1].x+=ux*offset;p[1].y+=uy*offset;}
        const auto v=viewport();const auto s=scale();std::array<Point,2> result{};
        for(int i=0;i<2;++i){
            const auto w=static_cast<float>(42.*p[i].k*s),h=static_cast<float>(64.64*p[i].k*s);
            result[i]={{v.getX()+static_cast<float>(p[i].x*s)-w*.5f,v.getY()+static_cast<float>(p[i].y*s)-h*.5f,w,h},p[i].depth};
        }
        return result;
    }
    juce::Image room_,speaker_,listener_;
    double azimuth_=0,spread_=60,yaw_=0,dragOffset_=0;
    bool enabled_=false;int drag_=-1;std::optional<double> dragPhase_;
};

class SonKuNativeLook final : public juce::LookAndFeel_V4 {
public:
    SonKuNativeLook() {
        if(sonkuFlagshipV2Enabled())flagship_=std::make_unique<SonKuFlagshipV2Skin>();
        if(!flagship_){
        // The original SonKu WebView V12 artwork is the visual authority.
        // No Guitar FX substitution, screenshot crop or generated gold cap.
        cap_=sonkuArtwork("sonku_v12_knob_png").createCopy();
        thumb_=sonkuArtwork("sonku_v12_pan_slider_png");
        if(cap_.isValid()){
            // CSS filter: sepia(1) saturate(1.48) hue-rotate(350deg)
            // brightness(1.16). Apply once to the ORIGINAL 96x96 PNG.
            // Clamp each filter stage, preserve alpha.
            const auto clip=[](double v){return juce::jlimit(0.,1.,v);};
            const auto matrix=[&](std::array<double,3> p,const std::array<double,9>& a){
                return std::array<double,3>{clip(a[0]*p[0]+a[1]*p[1]+a[2]*p[2]),
                    clip(a[3]*p[0]+a[4]*p[1]+a[5]*p[2]),clip(a[6]*p[0]+a[7]*p[1]+a[8]*p[2])};};
            constexpr double sat=1.48;
            const double angle=350.*juce::MathConstants<double>::pi/180.,c=std::cos(angle),s=std::sin(angle);
            const std::array<double,9> sepia={.393,.769,.189,.349,.686,.168,.272,.534,.131};
            const std::array<double,9> saturation={.213+.787*sat,.715-.715*sat,.072-.072*sat,
                .213-.213*sat,.715+.285*sat,.072-.072*sat,.213-.213*sat,.715-.715*sat,.072+.928*sat};
            const std::array<double,9> hue={.213+.787*c-.213*s,.715-.715*c-.715*s,.072-.072*c+.928*s,
                .213-.213*c+.143*s,.715+.285*c+.140*s,.072-.072*c-.283*s,
                .213-.213*c-.787*s,.715-.715*c+.715*s,.072+.928*c+.072*s};
            for(int y=0;y<cap_.getHeight();++y)for(int x=0;x<cap_.getWidth();++x){
                const auto src=cap_.getPixelAt(x,y);
                if(src.getAlpha()==0)continue;
                auto p=matrix(matrix(matrix({src.getFloatRed(),src.getFloatGreen(),src.getFloatBlue()},sepia),saturation),hue);
                cap_.setPixelAt(x,y,juce::Colour::fromFloatRGBA(float(clip(p[0]*1.16)),float(clip(p[1]*1.16)),float(clip(p[2]*1.16)),src.getFloatAlpha()));
            }
        }
        // Native raster translation of the existing .skv12-key rules.
        // Source CSS: 148deg transport gradient, 180deg grouped keys,
        // dark border, inset highlight and contact shadow. Cache once.
        constexpr int w[]={151,69,48,46}, height[]={35,29,24,24};
        for(int row=0;row<4;++row)for(int state=0;state<5;++state){
            const int dw=w[row]*2,dh=height[row]*2;
            auto& key=keys_[row][state];key=juce::Image(juce::Image::ARGB,dw,dh,true);
            juce::Graphics g(key);g.addTransform(juce::AffineTransform::scale(2.f));
            const float W=float(w[row]),H=float(height[row]);
            const bool pressed=state==2||state==3;
            const float offset=pressed?(row==0?.5f:1.f):0.f;
            const float radius=row==0?5.f:4.f;
            const auto bounds=juce::Rectangle<float>(.5f,.5f+offset,W-1.f,H-3.f);
            juce::Path path;path.addRoundedRectangle(bounds,radius);
            juce::DropShadow(juce::Colours::black.withAlpha(pressed?.35f:.57f),pressed?1:2,{0,pressed?1:2}).drawForPath(g,path);
            g.setColour(sonkuColour(row==0?0x171b1d:0x101315));g.fillRoundedRectangle(bounds.translated(0,pressed?.5f:2.f),radius);
            const float theta=148.f*juce::MathConstants<float>::pi/180.f;
            const float dx=std::sin(theta),dy=-std::cos(theta);
            const float extent=(std::abs(dx)*bounds.getWidth()+std::abs(dy)*bounds.getHeight())*.5f;
            const auto centre=bounds.getCentre();
            const auto from=row==0?centre-juce::Point<float>(dx,dy)*extent:bounds.getTopLeft();
            const auto to=row==0?centre+juce::Point<float>(dx,dy)*extent:bounds.getBottomLeft();
            juce::ColourGradient gradient(sonkuColour(row==0?0x797a75:0x72736d),from.x,from.y,
                sonkuColour(row==0?0x282c2c:0x2a2e2c),to.x,to.y,false);
            gradient.addColour(row==0?.07:.16,sonkuColour(row==0?0x555956:0x535650));
            gradient.addColour(row==0?.52:.86,sonkuColour(row==0?0x363a38:0x383b38));
            g.setGradientFill(gradient);g.fillPath(path);
            g.setColour(sonkuColour(row==0?0x0b0e10:0x0d1113));g.strokePath(path,juce::PathStrokeType(1.f));
            g.setColour(juce::Colours::white.withAlpha(row==0?.33f:.23f));
            g.drawHorizontalLine(juce::roundToInt(bounds.getY()+1.f),bounds.getX()+radius,bounds.getRight()-radius);
            g.setColour(juce::Colours::black.withAlpha(.45f));
            g.drawHorizontalLine(juce::roundToInt(bounds.getBottom()-1.f),bounds.getX()+radius,bounds.getRight()-radius);
            if(state==4){g.setColour(juce::Colours::black.withAlpha(.16f));g.fillPath(path);}
        }
        // Source CSS .skv12-well / .skv12-knob-body / .skv12-cap:
        // 70px dial, inset 4% well, 9% body, asymmetric cap inset 4/4/7%.
        // Fixed light and physical shadow are baked into one static raster.
        dialBase_=juce::Image(juce::Image::ARGB,150,150,true);
        {
            juce::Graphics g(dialBase_);g.addTransform(juce::AffineTransform::scale(2.f));
            const auto base=juce::Rectangle<float>(2.5f,2.5f,70.f,70.f);
            const auto well=base.reduced(2.8f),body=base.reduced(6.3f);
            g.setColour(juce::Colours::white.withAlpha(.07f));g.fillEllipse(well.translated(0,1));
            g.setColour(sonkuColour(0x141718));g.fillEllipse(well);
            juce::Path bodyPath;bodyPath.addEllipse(body);
            juce::DropShadow(juce::Colours::black.withAlpha(.67f),6,{1,4}).drawForPath(g,bodyPath);
            const float theta=145.f*juce::MathConstants<float>::pi/180.f;
            const float dx=std::sin(theta),dy=-std::cos(theta);
            const auto centre=body.getCentre();const float extent=(std::abs(dx)+std::abs(dy))*body.getWidth()*.5f;
            const auto a=centre-juce::Point<float>(dx,dy)*extent,b=centre+juce::Point<float>(dx,dy)*extent;
            juce::ColourGradient material(sonkuColour(0x4b4c47),a.x,a.y,sonkuColour(0x101111),b.x,b.y,false);
            material.addColour(.43,sonkuColour(0x191b1c));g.setGradientFill(material);g.fillPath(bodyPath);
            const auto cap=juce::Rectangle<float>(body.getX()+body.getWidth()*.04f,body.getY()+body.getHeight()*.04f,
                body.getWidth()*.92f,body.getHeight()*.89f);
            juce::Path capPath;capPath.addEllipse(cap);
            juce::DropShadow(juce::Colours::black.withAlpha(.6f),2,{0,1}).drawForPath(g,capPath);
            g.setColour(sonkuColour(0x715221));g.fillPath(capPath);
            if(cap_.isValid()){
                const juce::Graphics::ScopedSaveState save(g);
                g.reduceClipRegion(capPath);
                const auto image=cap.withSizeKeepingCentre(cap.getWidth()*1.26f,cap.getHeight()*1.26f);
                g.drawImage(cap_,image,juce::RectanglePlacement::centred);
            }
            g.setColour(sonkuColour(0x30454e).withAlpha(.88f));
            for(const auto& tick:tickGeometry_)g.drawLine(tick[0]*.75f,tick[1]*.75f,tick[2]*.75f,tick[3]*.75f,2.1f);
        }
        }
        setColour(juce::TextButton::textColourOffId,sonkuColour(0xc6cdca));
        setColour(juce::TextButton::textColourOnId,sonkuColour(0xe7c49a));
        setColour(juce::ComboBox::backgroundColourId,sonkuColour(0x151b19));
        setColour(juce::ComboBox::textColourId,sonkuColour(0xe3e8e4));
        setColour(juce::ComboBox::outlineColourId,sonkuColour(0x626760));
        setColour(juce::PopupMenu::backgroundColourId,sonkuColour(0x222724));
        setColour(juce::PopupMenu::textColourId,sonkuColour(0xe3e8e4));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,sonkuColour(0x354349));
        setColour(juce::PopupMenu::highlightedTextColourId,sonkuColour(0xe7d1ae));
        if(flagship_){
            setColour(juce::ComboBox::textColourId,sonkuColour(0xe7eef0));
            setColour(juce::PopupMenu::backgroundColourId,sonkuColour(0x19232b));
            setColour(juce::PopupMenu::textColourId,sonkuColour(0xc5d2d9));
            setColour(juce::PopupMenu::highlightedBackgroundColourId,sonkuColour(0x23434b));
            setColour(juce::PopupMenu::highlightedTextColourId,sonkuColour(0xb9f6ff));
        }
    }
    bool ready()const noexcept{if(flagship_)return flagship_->ready();return cap_.isValid()&&thumb_.isValid()&&dialBase_.isValid()&&keys_[0][0].isValid()&&keys_[3][3].isValid();}
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,
                              bool hover,bool down) override {
        if(flagship_&&SonKuFlagshipV2Skin::headerButton(b)){flagship_->drawHeaderButton(g,b,hover,down);return;}
        if(b.getComponentID()=="sonku.power"){
            const auto bounds=b.getLocalBounds().toFloat().reduced(.5f);
            const auto ink=sonkuColour(!b.isEnabled()?0x6b7981:b.getToggleState()?0x73d9d0:0xa6b6bd);
            g.setColour(sonkuColour(down?0x263941:hover?0x21323a:0x1c262d));
            g.fillRoundedRectangle(bounds,5.f);
            g.setColour(sonkuColour(hover?0x4c6870:0x34464e));g.drawRoundedRectangle(bounds,5.f,1.f);
            const auto cx=bounds.getCentreX(),cy=bounds.getCentreY();
            g.setColour(ink);
            {juce::Path ring;ring.addCentredArc(cx,cy+.5f,5.5f,5.5f,0.f,.63f,juce::MathConstants<float>::twoPi-.63f,true);
                g.strokePath(ring,juce::PathStrokeType(1.8f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                g.drawLine(cx,cy-7.5f,cx,cy-1.f,1.8f);
            }
            return;
        }
        if(flagship_&&SonKuFlagshipV2Skin::keyRow(b)>=0){flagship_->drawKey(g,b,hover,down);return;}
        const int row=metalKeyRow(b);
        if(row>=0){
            const int state=!b.isEnabled()?4:down?2:b.getToggleState()?3:hover?1:0;
            const auto& image=keys_[static_cast<std::size_t>(row)][static_cast<std::size_t>(state)];
            if(image.isValid()){
                g.drawImage(image,b.getLocalBounds().toFloat(),juce::RectanglePlacement::stretchToFit);
                if(hover&&state==3){g.setColour(juce::Colours::white.withAlpha(.035f));g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(2.f),4.f);}
                if(b.hasKeyboardFocus(false)){g.setColour(sonkuColour(0xffc16e));g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(3.f),3.f,1.f);}
                return;
            }
        }
        const auto r=b.getLocalBounds().toFloat().reduced(.7f);
        g.setGradientFill(juce::ColourGradient(sonkuColour(down?0x242724:hover?0x555a55:0x474c47),
            r.getX(),r.getY(),sonkuColour(b.getToggleState()?0x3a382b:0x222824),r.getX(),r.getBottom(),false));
        g.fillRoundedRectangle(r,4);g.setColour(sonkuColour(0x141916));g.drawRoundedRectangle(r,4,1);
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool hover,bool down) override {
        if(flagship_&&SonKuFlagshipV2Skin::headerButton(b)){flagship_->drawHeaderButtonText(g,b);return;}
        if(flagship_&&SonKuFlagshipV2Skin::keyRow(b)>=0){flagship_->drawKeyText(g,b);return;}
        const int row=metalKeyRow(b);
        if(b.getComponentID()=="sonku.power")return;
        if(row<0){juce::LookAndFeel_V4::drawButtonText(g,b,hover,down);return;}
        const bool selected=b.getToggleState();
        const auto font=juce::Font(juce::FontOptions(row==0?11.f:10.f,juce::Font::bold));
        g.setFont(font);
        const auto label=b.getButtonText();
        // State is accepted readback, never a speculative toggle on click.
        const auto ink=sonkuColour(!b.isEnabled()?(selected?0xb39d7e:0x929a9e):selected?0xe7c49a:0xe1e3e4);
        const int textShift=row==0?4:row==1?3:3;
        auto bounds=b.getLocalBounds().translated(textShift,-1).reduced(5,1);
        g.setColour(juce::Colours::black.withAlpha(.7f));g.drawFittedText(label,bounds.translated(0,1),juce::Justification::centred,1);
        g.setColour(ink);g.drawFittedText(label,bounds,juce::Justification::centred,1);
        // V12 grouped room and size keys both have left-aligned LEDs.
        // Keep the LED adjacent to the centered caption, like the source faceplate.
        // Fixed positions for the four known captions avoid per-paint text measurement.
        const float cx=row==0?(label=="ORBIT"?54.f:label=="STATIC"?51.f:
            label=="CLOCKWISE"?42.f:36.f):row>=2?5.f:7.f;
        const float cy=static_cast<float>(b.getHeight())*.5f-1.f;
        g.setColour(sonkuColour(0x101417));g.fillEllipse(cx-2.5f,cy-2.5f,5,5);
        g.setColour(selected?sonkuColour(row==0?0xf8c48b:0xf1c58b):sonkuColour(0x171d1f));g.fillEllipse(cx-1.6f,cy-1.6f,3.2f,3.2f);
    }
    void drawLabel(juce::Graphics& g,juce::Label& label) override {
        if(flagship_&&label.getComponentID()=="sonku.lcd"){flagship_->drawDisplay(g,label);return;}
        juce::LookAndFeel_V4::drawLabel(g,label);
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool pressed,int,int,int,int,juce::ComboBox& box) override {
        if(flagship_){flagship_->drawHeaderCombo(g,w,h,pressed,box);return;}
        const auto bounds=juce::Rectangle<float>(.5f,.5f,float(w)-1.f,float(h)-1.f);
        g.setColour(sonkuColour(0x111719));g.fillRoundedRectangle(bounds,4.f);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x30383b),0,1,sonkuColour(0x1e2528),0,float(h),false));
        g.fillRoundedRectangle(bounds.reduced(1.f),3.f);
        g.setColour(sonkuColour(pressed?0x82918e:0x515a5c));g.drawRoundedRectangle(bounds,4.f,1.f);
        const float cx=float(w)-13.f,cy=float(h)*.5f;
        juce::Path arrow;arrow.startNewSubPath(cx-4,cy-2);arrow.lineTo(cx,cy+2);arrow.lineTo(cx+4,cy-2);
        g.setColour(sonkuColour(box.isEnabled()?0xb9d3cc:0x687778));g.strokePath(arrow,juce::PathStrokeType(1.4f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    juce::Font getComboBoxFont(juce::ComboBox&) override {return flagship_?SonKuFlagshipV2Skin::headerFont(11.f):juce::Font(juce::FontOptions(11.f));}
    juce::Font getPopupMenuFont() override {return flagship_?SonKuFlagshipV2Skin::headerFont(13.f):juce::LookAndFeel_V4::getPopupMenuFont();}
    void positionComboBoxText(juce::ComboBox& box,juce::Label& label) override {
        label.setBounds(7,1,juce::jmax(1,box.getWidth()-26),box.getHeight()-2);
        label.setFont(getComboBoxFont(box));label.setJustificationType(juce::Justification::centredLeft);
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,
                          float start,float end,juce::Slider& slider) override {
        if(flagship_){flagship_->drawRotary(g,x,y,w,h,pos,start,end,slider);return;}
        const float cx=x+w*.5f,cy=y+h*.5f;
        const float dial=juce::jmin(float(w),float(h));
        const float size=dial*75.f/70.f,scale=size/100.f;
        const float left=cx-size*.5f,top=cy-size*.5f;
        g.setOpacity(slider.isEnabled()?1.f:.42f);
        g.drawImage(dialBase_,{left,top,size,size},juce::RectanglePlacement::stretchToFit);
        // Exact WebView SVG line coordinates and bipolar head-yaw semantics.
        const int idx=juce::jlimit(0,20,juce::roundToInt(pos*20.f));
        const bool bipolar=slider.getName()=="HEAD YAW";
        const int low=bipolar?juce::jmin(10,idx):0,high=bipolar?juce::jmax(10,idx):idx;
        if(bipolar||pos>0.f)for(int i=low;i<=high;++i){
            const auto& t=tickGeometry_[i];
            g.setColour(sonkuColour(0x459dc9).withAlpha(.30f));
            g.drawLine(left+t[0]*scale,top+t[1]*scale,left+t[2]*scale,top+t[3]*scale,4.6f*scale);
            g.setColour(sonkuColour(0x9ddcec));
            g.drawLine(left+t[0]*scale,top+t[1]*scale,left+t[2]*scale,top+t[3]*scale,2.8f*scale);
        }
        // CSS pointer: 2px x 10% of dial, at 18%, rotating independently.
        const auto angle=start+pos*(end-start);
        const float si=std::sin(angle),co=std::cos(angle);
        g.setColour(sonkuColour(0xf2d8a7));
        g.drawLine(cx+si*dial*.22f,cy-co*dial*.22f+.6f,cx+si*dial*.32f,cy-co*dial*.32f+.6f,2.f*dial/70.f);
        g.setColour(sonkuColour(0x30251a));
        g.drawLine(cx+si*dial*.22f,cy-co*dial*.22f,cx+si*dial*.32f,cy-co*dial*.32f,2.f*dial/70.f);
        g.setOpacity(1.f);
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,
                          float,float,juce::Slider::SliderStyle,juce::Slider& slider) override {
        if(slider.getProperties().contains("sonkuVisualPosition"))
            pos=static_cast<float>(static_cast<double>(slider.getProperties()["sonkuVisualPosition"]));
        if(flagship_){flagship_->drawFader(g,x,y,w,h,pos,slider);return;}
        const auto cy=y+h*.5f;
        g.setColour(sonkuColour(0x0e1511));g.fillRoundedRectangle(static_cast<float>(x),cy-3,static_cast<float>(w),6,2);
        if(thumb_.isValid())g.drawImage(thumb_,{pos-9,cy-20,18,40},juce::RectanglePlacement::stretchToFit);
    }
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        if(flagship_&&slider.getSliderStyle()==juce::Slider::LinearHorizontal){
            juce::Slider::SliderLayout layout;
            layout.sliderBounds=slider.getLocalBounds().reduced(SonKuFlagshipV2Geometry::thumbRadius,0);
            return layout;
        }
        return juce::LookAndFeel_V4::getSliderLayout(slider);
    }
    int getSliderThumbRadius(juce::Slider& slider) override {
        return flagship_&&slider.getSliderStyle()==juce::Slider::LinearHorizontal?SonKuFlagshipV2Geometry::thumbRadius:juce::LookAndFeel_V4::getSliderThumbRadius(slider);
    }
private:
    std::unique_ptr<SonKuFlagshipV2Skin> flagship_;
    static int metalKeyRow(const juce::Button& b) noexcept {
        if(b.getWidth()==151&&b.getHeight()==35)return 0;
        if(b.getWidth()==69&&b.getHeight()==29)return 1;
        if(b.getWidth()==48&&b.getHeight()==24)return 2;
        if(b.getWidth()==46&&b.getHeight()==24)return 3;
        return -1;
    }
    // Copied from mixer-native-sonku.js V12 SVG, not an invented radial scale.
    static constexpr float tickGeometry_[21][4]={
            {21.291f,82.103f,17.897f,78.709f},
            {14.59f,74.514f,12.082f,70.421f},
            {9.846f,65.57f,8.363f,61.005f},
            {7.321f,55.766f,6.944f,50.981f},
            {7.154f,45.644f,7.905f,40.903f},
            {9.355f,35.762f,11.192f,31.327f},
            {13.802f,26.667f,16.623f,22.784f},
            {20.249f,18.861f,23.899f,15.744f},
            {28.34f,12.776f,32.617f,10.597f},
            {37.628f,8.748f,42.296f,7.628f},
            {47.6f,7.0f,52.4f,7.0f},
            {57.704f,7.628f,62.372f,8.748f},
            {67.383f,10.597f,71.66f,12.776f},
            {76.101f,15.744f,79.751f,18.861f},
            {83.377f,22.784f,86.198f,26.667f},
            {88.808f,31.327f,90.645f,35.762f},
            {92.095f,40.903f,92.846f,45.644f},
            {93.056f,50.981f,92.679f,55.766f},
            {91.637f,61.005f,90.154f,65.57f},
            {87.918f,70.421f,85.41f,74.514f},
            {82.103f,78.709f,78.709f,82.103f}
    };
    std::array<std::array<juce::Image,5>,4> keys_;
    juce::Image cap_,thumb_,dialBase_;
};

// JUCE ComboBox does not repaint on hover by default. Keep the glow event-driven.
class SonKuNativePresetCombo final : public juce::ComboBox {
public:
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::ComboBox::mouseEnter(e);if(sonkuFlagshipV2Enabled())repaint();
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::ComboBox::mouseExit(e);if(sonkuFlagshipV2Enabled())repaint();
    }
};
class SonKuNativeFaceplate final : public juce::Component, private juce::Timer {
public:
    using Read=std::function<SonKuNativeViewState()>;
    using Submit=std::function<bool(const juce::String&,const juce::var&,const juce::var&,bool)>;
    using Power=std::function<void(bool)>;
    static constexpr int designWidth=898,designHeight=535;
    static int logicalWidth(){return sonkuFlagshipV2Enabled()?SonKuFlagshipV2Geometry::width:designWidth;}
    static int logicalHeight(){return sonkuFlagshipV2Enabled()?SonKuFlagshipV2Geometry::height:designHeight;}
    SonKuNativeFaceplate(Read read,Submit submit,Power power,std::function<void()> close,
                        std::function<void(bool)> sizeMode)
        : read_(std::move(read)),submit_(std::move(submit)),power_(std::move(power)) {
        setOpaque(true);setLookAndFeel(&look_);
        setSize(logicalWidth(),logicalHeight());
        addAndMakeVisible(stage_);
        stage_.onAzimuth=[this](double a){edit("startAzimuthDegrees",a,true);};
        auto button=[&](juce::TextButton& b,const char* title,std::function<void()> action) {
            b.setButtonText(title);b.setTitle(title);b.onClick=std::move(action);addAndMakeVisible(b);
        };
        button(motion_,"ORBIT",[this]{edit("moving",!bool(state_.settings.getProperty("moving",false)),false,true);});
        button(direction_,"CLOCKWISE",[this]{edit("clockwise",!bool(state_.settings.getProperty("clockwise",true)));});
        button(powerButton_,"ON",[this]{requestPower();});
        closeButton_.onClick=std::move(close);addAndMakeVisible(closeButton_);
        powerButton_.setComponentID("sonku.power");closeButton_.setComponentID("sonku.close");
        powerButton_.setTitle("Effect power");
        button(small_,"SMALL",[sizeMode]{if(sizeMode)sizeMode(true);});
        button(large_,"LARGE",[sizeMode]{if(sizeMode)sizeMode(false);});
        motion_.setComponentID("sonku.motion");direction_.setComponentID("sonku.direction");
        small_.setComponentID("sonku.size");large_.setComponentID("sonku.size");
        setSmallMode(false);
        constexpr const char* roomNames[]={"OFF","SQUARE","CHAMBER","LARGE"};
        for(int i=0;i<4;++i){button(rooms_[i],roomNames[i],[this,i]{edit("spacePreset",i);});rooms_[i].setComponentID("sonku.room");}
        preset_.addItem("CUSTOM - MANUAL",1);
        const char* presets[]={"ORBIT STAGE - DEFAULT","SIGNATURE - IMMERSIVE","LARGE STUDIO - LIVE",
                               "CINEMA - GRAND STAGE","VENUE - MEGA SPACE","LIVE ORBIT - SOUND SYSTEM"};
        for(int i=0;i<6;++i)preset_.addItem(presets[i],i+2);
        preset_.addSeparator();
        preset_.addItem("USE CURRENT SPATIAL SOUND",8);
        preset_.setItemEnabled(8,false);
        preset_.setSelectedId(1,juce::dontSendNotification);
        preset_.onChange=[this]{
            const int id=preset_.getSelectedId();
            if(pending_.isNotEmpty()||!queued_.empty()||state_.busy){
                preset_.setSelectedId(presetPendingId_?presetPendingId_:matchPreset(state_.settings),juce::dontSendNotification);
                return;
            }
            applyPreset(id);
            if(pending_.isNotEmpty())presetPendingId_=id;
            else preset_.setSelectedId(matchPreset(state_.settings),juce::dontSendNotification);
        };
        addAndMakeVisible(preset_);
        for(std::size_t i=0;i<sliders_.size();++i){
            auto& s=sliders_[i];
            s.setName(names_[i]);s.setTitle(names_[i]);
            if(sonkuFlagshipV2Enabled())s.setLookAndFeel(&look_);
            s.setSliderStyle(i<4?juce::Slider::RotaryVerticalDrag:juce::Slider::LinearHorizontal);
            s.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            s.setRange(min_[i],max_[i],step_[i]);
            if(i<4)s.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,
                                       juce::MathConstants<float>::pi*2.75f,true);
            s.setDoubleClickReturnValue(true,defaults_[i]);
            s.onDragStart=[this,i]{drag_=static_cast<int>(i);visualActive_[i]=false;sliders_[i].getProperties().remove("sonkuVisualPosition");
                if(getTimerInterval()!=1000/60)startTimerHz(60);};
            s.onDragEnd=[this]{drag_=-1;forceProjection_=true;flush();};
            s.onValueChange=[this,i]{sliderEdit(i);};
            addAndMakeVisible(s);
            label(labels_[i],names_[i],i<4?juce::Justification::centred:juce::Justification::centredLeft,10,false);
            label(values_[i],"--",juce::Justification::centred,12,true);
        }
        label(channel_,"",juce::Justification::centredRight,10,false);
        label(status_,"READING DSP",juce::Justification::centredLeft,10,true);
        label(az_,"AZ --",juce::Justification::centredRight,10,true);
        label(screenState_,"UNAVAILABLE",juce::Justification::centredLeft,9,false);
        label(space_,"SPACE",juce::Justification::centredLeft,12,false);
        label(roomSize_,"--",juce::Justification::centred,12,true);
        if(sonkuFlagshipV2Enabled()){
            for(std::size_t i=0;i<values_.size();++i){
                labels_[i].setFont(SonKuFlagshipV2Skin::semiBoldFont(10.f));
                values_[i].setComponentID("sonku.lcd");
                values_[i].setFont(SonKuFlagshipV2Skin::semiBoldFont(i<4?13.f:12.f));
            }
            roomSize_.setComponentID("sonku.lcd");
            roomSize_.setFont(SonKuFlagshipV2Skin::semiBoldFont(12.f));
            space_.setFont(SonKuFlagshipV2Skin::semiBoldFont(12.f));
            az_.setFont(SonKuFlagshipV2Skin::semiBoldFont(11.f));
            screenState_.setFont(SonKuFlagshipV2Skin::headerFont(10.f));
            channel_.setFont(SonKuFlagshipV2Skin::headerFont(10.f));status_.setFont(SonKuFlagshipV2Skin::headerFont(10.f));
            channel_.setColour(juce::Label::textColourId,sonkuColour(0xa6b8c2));
        }
        buildChassis();resized();
    }
    ~SonKuNativeFaceplate() override {stopTimer();for(auto& slider:sliders_)slider.setLookAndFeel(nullptr);setLookAndFeel(nullptr);}
    bool ready() const {return look_.ready()&&stage_.ready()&&chassis_.isValid()&&(sonkuFlagshipV2Enabled()?chassisArtworkReady_:chassisArtworkReady_&&fastenerReady_);}
    // The visual title strip is draggable wherever it is not an actual
    // control. Reserve live control bounds even when a control is disabled,
    // so power, close, size, and preset never become drag handles.
    bool isWindowDragPoint(juce::Point<float> point) const {
        const auto title=getLocalBounds().toFloat().withHeight(sonkuFlagshipV2Enabled()?43.f:37.f);
        return title.contains(point)&&
            !preset_.getBounds().toFloat().contains(point)&&
            !small_.getBounds().toFloat().contains(point)&&
            !large_.getBounds().toFloat().contains(point)&&
            !powerButton_.getBounds().toFloat().contains(point)&&
            !closeButton_.getBounds().toFloat().contains(point);
    }
    void setSmallMode(bool compactMode){
        small_.setToggleState(compactMode,juce::dontSendNotification);
        large_.setToggleState(!compactMode,juce::dontSendNotification);
    }
    void activate(){
        if(isTimerRunning())return;
        lastRead_=0;lastTick_=0;observedAt_=0;running_=false;
        state_={};resetPresentation();startTimerHz(4);refresh();updateStage(state_.valid&&!state_.busy,0.);
    }
    void deactivate(){
        stopTimer();queued_.clear();pending_.clear();drag_=-1;stage_.cancelGesture();
        const auto previousBypass=bypassVisual();
        running_=false;lastTick_=0;lastRead_=0;observedAt_=0;state_={};resetPresentation();repaintBypassChange(previousBypass);
    }
    BuiltInFxBypass bypassVisual()const noexcept {
        // SonKu's accepted rackOff combines channel rack and global gates.
        // Do not claim which gate won; both use the same prominent BYPASSED label.
        return builtInFxBypass(state_.valid,state_.bypassed||state_.rackOff,false,false);
    }
    void resized() override {
        if(sonkuFlagshipV2Enabled()){layoutFlagship();return;}
        stage_.setBounds(20,77,534,301);
        preset_.setBounds(172,7,193,24);status_.setBounds(375,7,230,24);
        channel_.setBounds(608,7,113,24);
        small_.setBounds(732,7,48,24);large_.setBounds(783,7,46,24);
        powerButton_.setBounds(839,7,24,24);closeButton_.setBounds(868,7,24,24);
        az_.setBounds(367,46,69,22);screenState_.setBounds(451,46,103,22);
        motion_.setBounds(572,76,151,35);direction_.setBounds(731,76,151,35);
        space_.setBounds(584,128,100,30);roomSize_.setBounds(772,130,99,27);
        for(int i=0;i<4;++i)rooms_[i].setBounds(587+71*i,170,69,29);
        for(int i=0;i<4;++i){
            const int cx=84+135*i;
            labels_[i].setBounds(cx-65,393,130,21);
            sliders_[i].setBounds(cx-34,416,68,70);values_[i].setBounds(cx-39,493,78,25);
        }
        for(int i=0;i<5;++i){
            const int y=235+i*58;
            labels_[i+4].setBounds(583,y-14,175,18);values_[i+4].setBounds(814,y-17,57,21);
            sliders_[i+4].setBounds(583,y+4,288,40);
        }
    }
    void paint(juce::Graphics& g) override {
        g.drawImageAt(chassis_,0,0);
        g.setColour(state_.valid&&state_.powered?sonkuColour(0x8ad9d3):sonkuColour(0x61686b));
        if(sonkuFlagshipV2Enabled())g.fillEllipse(444.f,56.f,6.f,6.f);
        else g.fillEllipse(440.f,54.f,6.f,6.f);
    }
    void paintOverChildren(juce::Graphics& g)override{
        paintBuiltInFxBypass(g,getLocalBounds(),captionHeight(),bypassVisual());
    }
private:
    int captionHeight()const noexcept{return sonkuFlagshipV2Enabled()?43:37;}
    void repaintBypassChange(BuiltInFxBypass previous){
        if(previous!=bypassVisual())repaint(getLocalBounds().withTrimmedTop(captionHeight()));
    }
    void label(juce::Label& l,const juce::String& text,juce::Justification align,float size,bool gold) {
        l.setText(text,juce::dontSendNotification);l.setJustificationType(align);l.setFont(juce::FontOptions(size));
        l.setColour(juce::Label::textColourId,sonkuColour(gold?0xe4c298:0xc8cfca));
        l.setInterceptsMouseClicks(false,false);addAndMakeVisible(l);
    }
    void layoutFlagship(){
        const auto key=[](juce::Button& b,int x,int y,int w,int h){b.setBounds(x,y,w,h+SonKuFlagshipV2Geometry::shadowPadding(h));};
        stage_.setBounds(20,76,540,304);
        preset_.setBounds(242,8,228,26);status_.setBounds(474,8,132,26);channel_.setBounds(608,8,94,26);
        small_.setBounds(704,6,54,30);large_.setBounds(760,6,54,30);
        constexpr int iconSize=SonKuFlagshipV2Geometry::headerIconButtonSize;
        powerButton_.setBounds(823,8,iconSize,iconSize);closeButton_.setBounds(856+(iconSize-FloatingCloseButton::extent)/2,
            8+(iconSize-FloatingCloseButton::extent)/2,FloatingCloseButton::extent,FloatingCloseButton::extent);
        az_.setBounds(367,48,69,22);screenState_.setBounds(455,48,105,22);
        key(motion_,577,74,151,SonKuFlagshipV2Geometry::transportFaceHeight);key(direction_,731,74,151,SonKuFlagshipV2Geometry::transportFaceHeight);
        space_.setBounds(590,128,120,26);roomSize_.setBounds(766,130,104,24);
        for(int i=0;i<4;++i)key(rooms_[i],587+72*i,159,70,SonKuFlagshipV2Geometry::roomFaceHeight);
        for(int i=0;i<4;++i){const int cx=SonKuFlagshipV2Geometry::rotaryX(i);
            labels_[i].setBounds(cx-65,389,130,18);sliders_[i].setBounds(cx-42,407,84,84);values_[i].setBounds(cx-41,493,82,24);}
        int row=0;
        for(int i=4;i<9;++i){
            const bool visible=!state_.valid||(i!=5&&i!=6)||(has(state_.settings,keys_[i])&&(i!=6||sonkuNumber(state_.settings,"renderMode")>=7));
            labels_[i].setVisible(visible);values_[i].setVisible(visible);sliders_[i].setVisible(visible);
            if(!visible){if(drag_==i)drag_=-1;visualActive_[i]=false;sliders_[i].getProperties().remove("sonkuVisualPosition");continue;}
            const int y=SonKuFlagshipV2Geometry::faderY(row++);
            labels_[i].setBounds(590,y,208,20);values_[i].setBounds(800,y,70,20);
            sliders_[i].setBounds(SonKuFlagshipV2Geometry::faderBounds(y));
        }
    }
    void buildFlagshipChassis(){
        chassis_=juce::Image(juce::Image::RGB,900,537,true);juce::Graphics g(chassis_);
        g.fillAll(sonkuColour(0x25292a));
        const auto metal=sonkuArtwork("graphite_png");chassisArtworkReady_=metal.isValid();
        if(metal.isValid())g.drawImage(metal,{0.f,0.f,900.f,537.f},juce::RectanglePlacement::stretchToFit);
        // Figma 24:18 / 25:12: warm graphite, shared static gradient.
        juce::ColourGradient finish(juce::Colour(0x3d282725),0,1,juce::Colour(0x9e141616),0,536,false);
        finish.addColour(.55,juce::Colour(0x29282725));
        g.setGradientFill(finish);g.fillRect(1,1,898,535);
        // Owner-selected neutral metal header, matching Figma 24:19 / 25:13.
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x41413f),0,1,sonkuColour(0x181b1c),0,42,false));
        g.fillRoundedRectangle(1.f,1.f,898.f,41.f,7.f);
        g.setColour(sonkuColour(0x101413));g.fillRect(1,41,898,1);
        g.setColour(sonkuColour(0x7a7a6e).withAlpha(.4f));g.fillRect(1,42,898,1);
        g.setColour(sonkuColour(0x535b5c));g.drawRect(0,0,900,537,1);
        g.setColour(sonkuColour(0xcbd8df));g.setFont(SonKuFlagshipV2Skin::italicFont(13.f));
        g.drawText("ArSonMix",14,7,76,27,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0x50616b));g.fillRect(93,12,1,18);
        g.setColour(sonkuColour(0xe7eef0));g.setFont(SonKuFlagshipV2Skin::headerFont(18.f));
        g.drawText("8D-SonKu",105,5,106,29,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0x8de3ec));g.setFont(SonKuFlagshipV2Skin::headerFont(10.f));
        g.drawText("V2",211,11,25,20,juce::Justification::centredLeft);
        g.setFont(SonKuFlagshipV2Skin::semiBoldFont(11.f));g.setColour(sonkuColour(0xb3e5ed));
        g.drawText("BINAURAL SPATIAL FIELD",20,48,280,22,juce::Justification::centredLeft);
        g.setFont(SonKuFlagshipV2Skin::semiBoldFont(10.f));g.setColour(sonkuColour(0xc8d2d5));g.drawText("MOTION CONTROL",577,48,200,22,juce::Justification::centredLeft);
        constexpr auto radius=SonKuFlagshipV2Geometry::panelCornerRadius;
        g.setColour(sonkuColour(0x101719));g.fillRoundedRectangle(17.f,73.f,546.f,310.f,radius);
        g.setColour(sonkuColour(0x535b5c));g.drawRoundedRectangle(17.f,73.f,546.f,310.f,radius,1.f);
        // Existing GEQ31 photo, warm graphite tint and black inside outline,
        // composited once in the chassis cache. No per-frame texture work.
        const auto brushed=sonkuArtwork("geq31_brushed_metal_jpg");
        chassisArtworkReady_=chassisArtworkReady_&&brushed.isValid();
        if(brushed.isValid()){
            const juce::Graphics::ScopedSaveState restore(g);
            juce::Path panel;panel.addRoundedRectangle(578.f,123.f,304.f,400.f,radius);
            g.reduceClipRegion(panel);
            g.drawImage(brushed,{578.f,123.f,304.f,400.f},juce::RectanglePlacement::fillDestination);
            g.setColour(juce::Colour(0xd1181c18));g.fillRect(578,123,304,400);
        }
        g.setColour(sonkuColour(0x101412));
        g.drawRoundedRectangle(578.5f,123.5f,303.f,399.f,radius-.5f,1.f);
    }
    void buildChassis(){
        if(sonkuFlagshipV2Enabled()){buildFlagshipChassis();return;}
        chassis_=juce::Image(juce::Image::RGB,898,535,true);juce::Graphics g(chassis_);
        g.fillAll(sonkuColour(0x313431));
        auto metal=sonkuArtwork("sonku_v12_brushed_graphite_jpg");
        chassisArtworkReady_=metal.isValid();
        if(metal.isValid())g.drawImage(metal,{2.f,38.f,894.f,495.f},juce::RectanglePlacement::stretchToFit);
        juce::ColourGradient face(juce::Colour(0x22d4cbb6),0,38,juce::Colour(0x48101315),0,533,false);
        face.addColour(.17,juce::Colour(0x3525272a));face.addColour(.66,juce::Colour(0x3541403d));
        g.setGradientFill(face);g.fillRect(2,38,894,495);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x41413f),0,0,sonkuColour(0x181b1c),0,37,false));
        g.fillRect(0,0,898,37);
        g.setColour(sonkuColour(0x75807c));g.drawRect(0,0,898,535,1);
        g.setColour(sonkuColour(0xe5e8e5));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        g.drawText("ArSonMix",16,7,80,24,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(13.f,juce::Font::bold));g.drawText("8D-SonKu",99,7,72,24,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0xc7cdc8));g.setFont(juce::FontOptions(10.f));
        g.drawText("BINAURAL SPATIAL FIELD",20,45,240,23,juce::Justification::centredLeft);
        g.drawText("MOTION CONTROL",573,45,200,23,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0x101719));g.fillRoundedRectangle(18,75,538,305,7);
        g.setColour(sonkuColour(0x707874));g.drawRoundedRectangle(18,75,538,305,7,1);
        g.setColour(sonkuColour(0x282d29));g.fillRoundedRectangle(572,119,310,399,6);
        g.setColour(sonkuColour(0x141917));g.drawRoundedRectangle(572,119,310,399,6,1);
        g.setColour(sonkuColour(0x111613));g.fillRoundedRectangle(583,166,288,37,4);
        g.fillRect(583,213,288,1);
        auto display=[&](int x,int y,int w,int h){g.setColour(sonkuColour(0x111613));g.fillRoundedRectangle(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h),4);
            g.setColour(sonkuColour(0x545950));g.drawRoundedRectangle(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h),4,1);};
        display(772,130,99,27);
        for(int i=0;i<4;++i)display(84+135*i-39,493,78,25);
        for(int i=0;i<5;++i)display(814,218+i*58,57,21);
        int size=0;
        const auto* bytes=BinaryData::getNamedResource("sonku_v12_fastener_svg",size);
        if(bytes&&size>0)if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(bytes,size)))
            if(auto screw=juce::Drawable::createFromSVG(*xml)){
                fastenerReady_=true;
                for(auto x:{5,882})for(auto y:{42,519})
                    screw->drawWithin(g,{float(x),float(y),11.f,11.f},juce::RectanglePlacement::centred,1.f);
            }
    }
    static juce::var copySettings(const juce::var& v){
        auto* obj=v.getDynamicObject();auto out=std::make_unique<juce::DynamicObject>();
        if(obj)for(const auto& p:obj->getProperties())out->setProperty(p.name,p.value);
        return juce::var(out.release());
    }
    static bool has(const juce::var& s,const char* k){return !s.getProperty(k,{}).isVoid();}
    static double roomMax(int room){constexpr double m[]={10,3.1,6.7,10};return m[juce::jlimit(0,3,room)];}
    static std::pair<double,double> elevationLimits(const juce::var& s) {
        constexpr double heights[]={3.2,3.2,4.8,7.2};
        const auto room=juce::jlimit(0,3,static_cast<int>(sonkuNumber(s,"spacePreset")));
        const auto d=juce::jmax(1.6,sonkuNumber(s,"sourceDistanceMeters",1.6));
        const auto trim=sonkuNumber(s,"hrtfElevationTrimDegrees");
        const auto deg=[](double a){return std::asin(juce::jlimit(-1.,1.,a))*180./juce::MathConstants<double>::pi;};
        const auto horizontal=std::acos(juce::jlimit(0.,1.,.7/d))*180./juce::MathConstants<double>::pi;
        return {std::ceil((juce::jmax(-horizontal,-40.-trim,deg((.5-1.45)/d))+.001)*10)/10,
                std::floor((juce::jmin(horizontal,60.-trim,deg((heights[room]-.5-1.45)/d))-.001)*10)/10};
    }
    static void fit(juce::var& s) {
        auto* o=s.getDynamicObject();if(!o)return;
        const auto room=static_cast<int>(sonkuNumber(s,"spacePreset"));
        if(room!=0)o->setProperty("sourceDistanceMeters",juce::jlimit(1.6,roomMax(room),sonkuNumber(s,"sourceDistanceMeters",1.6)));
        if(has(s,"directElevationDegrees")){
            const auto limits=elevationLimits(s);
            if(limits.first<=limits.second)o->setProperty("directElevationDegrees",
                juce::jlimit(limits.first,limits.second,sonkuNumber(s,"directElevationDegrees")));
        }
    }
    struct Edit {juce::String key;juce::var value;bool stopMotion=false,hold=false;};
    void sliderEdit(std::size_t i) {
        if(projecting_)return;
        auto v=sliders_[i].getValue();sliders_[i].getProperties().remove("sonkuVisualPosition");
        visualActive_[i]=false;updateValue(i,v);
        if(i==3)v=std::pow(10.,v/20.);
        if(i>=7)v/=100.;
        edit(keys_[i],v);
    }
    void edit(const juce::String& key,juce::var value,bool stopMotion=false,bool hold=false){
        if(!state_.valid||!has(state_.settings,key.toRawUTF8())||
           (state_.busy&&pending_.isEmpty())){
            forceProjection_=true;lastRead_=0;return;
        }
        // Coalesce only the same parameter; a later touch on another control
        // must not overwrite a different waiting edit. At most one entry
        // per supported control key; chronological order follows latest intent.
        std::erase_if(queued_,[&](const Edit& e){return e.key==key;});
        queued_.push_back(Edit{key,std::move(value),stopMotion,hold});flush();
    }
    void flush(){
        if(queued_.empty()||pending_.isNotEmpty()||!state_.valid||state_.busy)return;
        auto e=std::move(queued_.front());queued_.pop_front();
        // Revalidate the key against the newest acknowledged mode before
        // replay; never synthesize unsupported DSP properties.
        if(!has(state_.settings,e.key.toRawUTF8())){
            queued_.clear();forceProjection_=true;lastRead_=0;
            status_.setText("CONTROL UNAVAILABLE - READBACK",juce::dontSendNotification);
            return;
        }
        auto next=copySettings(state_.settings);
        auto* o=next.getDynamicObject();
        o->setProperty(juce::Identifier(e.key),e.value);
        if(e.stopMotion)o->setProperty("moving",false);
        if(e.key=="spacePreset"||e.key=="sourceDistanceMeters"||e.key=="directElevationDegrees"||e.key=="hrtfElevationTrimDegrees")fit(next);
        send(next,e.hold);
    }
    void send(const juce::var& next,bool hold){
        if(!state_.valid||state_.busy||pending_.isNotEmpty())return;
        const auto ticks=static_cast<juce::int64>(juce::Time::getHighResolutionTicks());
        const auto n=juce::jmax(lastSequence_+1,ticks>0?ticks:1);
        lastSequence_=n;const auto req="sonku-"+juce::String(n);
        if(submit_&&submit_(req,next,state_.settings,hold)){
            pending_=req;state_.busy=true;status_.setText("AWAITING DSP",juce::dontSendNotification);
        }else{queued_.clear();forceProjection_=true;status_.setText("REJECTED - READBACK",juce::dontSendNotification);}
        lastRead_=juce::Time::getMillisecondCounterHiRes();
        updateTimerCadence();
    }
    struct Preset {bool moving;double speed,spread,trim,distance,room,ambience;int voicing;};
    static constexpr Preset factory_[]={{true,12,127,1.8,2.7,1,.77,1},{true,6.5,82,1.9,3.1,1,.62,1},
        {false,12,76,1.65,4.8,.94,.72,2},{false,12,98,1.7,7.5,1,.84,3},
        {false,12,106,1.8,10,1,1,0},{true,8.5,82,1.75,6.5,1,.83,0}};
    static int matchPreset(const juce::var& s){
        if(!has(s,"sceneVoicing")||sonkuNumber(s,"renderMode")!=9||
           !bool(s.getProperty("clockwise",false))||std::abs(sonkuNumber(s,"startAzimuthDegrees"))>.00002||
           std::abs(sonkuNumber(s,"spatialMix")-1)>.00002||sonkuNumber(s,"spacePreset")!=3)return 1;
        for(int i=0;i<6;++i){const auto& q=factory_[i];
            auto same=[&](const char* k,double v){return std::abs(sonkuNumber(s,k)-v)<.00002;};
            if(bool(s.getProperty("moving",false))==q.moving&&same("revolutionSeconds",q.speed)&&
               same("stereoSpreadDegrees",q.spread)&&same("outputTrim",q.trim)&&same("sourceDistanceMeters",q.distance)&&
               same("roomAmount",q.room)&&same("ambience",q.ambience)&&same("sceneVoicing",q.voicing))return i+2;
        }return 1;
    }
    void applyPreset(int id){
        if(id==8){upgradeLegacy();return;}
        if(id<2||id>7||state_.busy||pending_.isNotEmpty()||!has(state_.settings,"sceneVoicing")||
           sonkuNumber(state_.settings,"renderMode")!=9)return;
        const auto q=factory_[id-2];
        auto next=copySettings(state_.settings);auto* o=next.getDynamicObject();
        o->setProperty("moving",q.moving);o->setProperty("clockwise",true);o->setProperty("startAzimuthDegrees",0.0);
        o->setProperty("revolutionSeconds",q.speed);o->setProperty("stereoSpreadDegrees",q.spread);
        o->setProperty("spatialMix",1.0);o->setProperty("outputTrim",q.trim);o->setProperty("spacePreset",3);
        o->setProperty("sourceDistanceMeters",q.distance);o->setProperty("roomAmount",q.room);
        o->setProperty("ambience",q.ambience);o->setProperty("sceneVoicing",q.voicing);
        o->setProperty("musicCompatibleLowFrequency",false);fit(next);send(next,false);
    }
    // Restored audio is never upgraded on open. Explicit operator action
    // follows the established WebView migration transaction and native ACK.
    static bool canUpgradeLegacy(const juce::var& s){
        return has(s,"renderMode")&&has(s,"sceneVoicing")&&
               has(s,"musicCompatibleLowFrequency")&&sonkuNumber(s,"renderMode")!=9;
    }
    void upgradeLegacy(){
        if(!state_.valid||state_.busy||pending_.isNotEmpty()||!canUpgradeLegacy(state_.settings))return;
        const auto& s=state_.settings;
        auto next=copySettings(s);auto* o=next.getDynamicObject();
        const auto same=[&](const char* key,double v){return std::abs(sonkuNumber(s,key)-v)<.001;};
        const bool factoryLegacy=sonkuNumber(s,"renderMode")==0&&sonkuNumber(s,"spacePreset")==0&&
            same("startAzimuthDegrees",0)&&bool(s.getProperty("moving",false))&&
            same("stereoSpreadDegrees",60)&&same("outputTrim",.75)&&same("roomAmount",.55)&&
            same("ambience",.30)&&same("sourceDistanceMeters",1.6);
        o->setProperty("renderMode",9);o->setProperty("musicCompatibleLowFrequency",false);
        if(factoryLegacy){
            o->setProperty("moving",false);o->setProperty("stereoSpreadDegrees",82.0);
            o->setProperty("outputTrim",1.0);o->setProperty("spacePreset",3);
            o->setProperty("sourceDistanceMeters",1.6);o->setProperty("roomAmount",.78);
            o->setProperty("ambience",.33);
        }
        send(next,false);
    }
    void updateValue(std::size_t i,double v){
        juce::String t(v,i==0||i==3||i==4||i==5||i==6?1:0);
        if(i==0)t+=" s";else if(i==3)t=(v>0?"+":"")+t+" dB";else if(i==4)t+=" m";
        else if(i>=7)t+="%";else t+=juce::String::fromUTF8("\xc2\xb0");
        values_[i].setText(t,juce::dontSendNotification);
    }
    void requestPower(){
        if(!state_.valid||state_.busy||state_.rackOff||!power_)return;
        // Callback argument is INSERT BYPASS, not power. Keep the accepted
        // state visible until a fresh read observes the requested value.
        powerExpectedBypass_=!state_.bypassed;
        power_(powerExpectedBypass_);
        // Bounded readback acceleration, not a lock or speculative toggle.
        // Passive snapshots and graph publication can lag the command.
        powerPollUntil_=juce::Time::getMillisecondCounterHiRes()+750.;
        lastRead_=0;
        updateTimerCadence();
    }
    void refresh(){
        const auto previousBypass=bypassVisual();
        auto next=read_?read_():SonKuNativeViewState{};
        const auto now=juce::Time::getMillisecondCounterHiRes();
        if(!next.valid){
            const bool changed=state_.valid||forceProjection_||status_.getText()!="TARGET UNAVAILABLE";
            state_=std::move(next);repaintBypassChange(previousBypass);queued_.clear();pending_.clear();running_=false;drag_=-1;
            if(changed){
                resetPresentation();stage_.cancelGesture();
                status_.setText("TARGET UNAVAILABLE",juce::dontSendNotification);updateControls();
            }
            lastRead_=now;if(getTimerInterval()!=250)startTimerHz(4);return;
        }
        const bool had=state_.valid;
        const bool moved=had&&std::abs(sonkuDelta(next.azimuth,state_.azimuth))>.0001;
        const bool wantsMotion=next.powered&&bool(next.settings.getProperty("moving",false));
        const bool wasMotion=had&&state_.powered&&bool(state_.settings.getProperty("moving",false));
        if(moved)lastMotionAt_=now;
        if(!had||!wantsMotion||!wasMotion)phase_=next.azimuth;
        // Repeated observations during a parameter transaction are not a stop.
        running_=wantsMotion&&(moved||(running_&&now-lastMotionAt_<1000.0));
        const bool controlChanged=forceProjection_||!had||next.busy!=state_.busy||next.powered!=state_.powered||
            next.rackOff!=state_.rackOff||next.bypassed!=state_.bypassed||next.channel!=state_.channel||
            next.applied!=state_.applied||next.inFlight!=state_.inFlight||
            !sonkuSettingsEqual(next.settings,state_.settings);
        observedAt_=now;state_=std::move(next);repaintBypassChange(previousBypass);
        if(powerPollUntil_>0&&(now>=powerPollUntil_||state_.bypassed==powerExpectedBypass_||state_.rackOff))
            powerPollUntil_=0;
        const bool finished=pending_.isNotEmpty()&&state_.inFlight!=pending_;
        if(finished){
            const bool applied=state_.applied==pending_;
            pending_.clear();presetPendingId_=0;
            if(!applied)queued_.clear();
            status_.setText(applied?"DSP APPLIED":"REJECTED - READBACK",juce::dontSendNotification);
        }else if(pending_.isEmpty())status_.setText(state_.busy?"DSP BUSY":state_.powered?"LIVE":"BYPASSED",juce::dontSendNotification);
        forceProjection_=false;
        if(controlChanged||finished||(!preset_.isPopupActive()&&presetWasOpen_))updateControls();
        presetWasOpen_=preset_.isPopupActive();
        flush();
        lastRead_=now;
        updateTimerCadence();
    }
    int desiredTimerHz() const noexcept {
        // Rendering is independent of transaction polling: ACK alone does not
        // require 60Hz frames. Drag/orbit/interpolation still run at full rate.
        return running_||drag_>=0||visualMoving_?60:(pending_.isNotEmpty()||powerPollUntil_>0)?12:4;
    }
    void updateTimerCadence(){
        const int desiredHz=desiredTimerHz();
        if(getTimerInterval()!=1000/desiredHz)startTimerHz(desiredHz);
    }
    void updateControls(){
        const auto s=state_.settings;const bool editable=state_.valid;
        const juce::ScopedValueSetter<bool> projecting(projecting_,true);
        const auto room=juce::jlimit(0,3,static_cast<int>(sonkuNumber(s,"spacePreset")));
        const auto mode=static_cast<int>(sonkuNumber(s,"renderMode"));
        const char* size[]={"DIRECT ONLY","7.2 x 7.2 m","14.4 x 14.4 m","28.8 x 28.8 m"};
        roomSize_.setText(size[room],juce::dontSendNotification);
        channel_.setText(state_.channel,juce::dontSendNotification);
        motion_.setButtonText(bool(s.getProperty("moving",false))?"ORBIT":"STATIC");
        direction_.setButtonText(bool(s.getProperty("clockwise",true))?"CLOCKWISE":"COUNTER-CW");
        motion_.setToggleState(state_.valid&&bool(s.getProperty("moving",false)),juce::dontSendNotification);
        direction_.setToggleState(state_.valid&&bool(s.getProperty("clockwise",true)),juce::dontSendNotification);
        powerButton_.setToggleState(state_.powered,juce::dontSendNotification);
        if(sonkuFlagshipV2Enabled()){
            using PowerState=SonKuFlagshipV2Skin::PowerVisualState;
            const auto visual=!state_.valid?PowerState::unknown:state_.rackOff?PowerState::rackOff:
                state_.powered?PowerState::on:PowerState::off;
            const int value=static_cast<int>(visual);
            if(static_cast<int>(powerButton_.getProperties().getWithDefault("sonkuPowerVisualState",-1))!=value){
                powerButton_.getProperties().set("sonkuPowerVisualState",value);powerButton_.repaint();
            }
        }
        const juce::String screenText=!state_.valid?"UNAVAILABLE":!state_.powered?"BYPASSED":
            bool(state_.settings.getProperty("moving",false))?"ORBIT ACTIVE":"STATIC";
        if(screenState_.getText()!=screenText){screenState_.setText(screenText,juce::dontSendNotification);repaint(sonkuFlagshipV2Enabled()?442:438,52,12,12);}
        powerButton_.setEnabled(editable&&!state_.rackOff);
        motion_.setEnabled(editable);direction_.setEnabled(editable);
        const bool factoryAvailable=has(s,"sceneVoicing")&&mode==9;
        const bool upgradeAvailable=canUpgradeLegacy(s);
        const int capability=factoryAvailable?1:upgradeAvailable?2:0;
        if(presetCapability_!=capability){
            for(int id=2;id<=7;++id)preset_.setItemEnabled(id,factoryAvailable);
            preset_.setItemEnabled(8,upgradeAvailable);presetCapability_=capability;
        }
        preset_.setEnabled(editable&&(factoryAvailable||upgradeAvailable));
        labels_[1].setText(mode==0?"SPREAD":"SPEAKER ANGLE",juce::dontSendNotification);
        if(pending_.isEmpty()&&!preset_.isPopupActive()&&preset_.getSelectedId()!=matchPreset(s))preset_.setSelectedId(matchPreset(s),juce::dontSendNotification);
        for(int i=0;i<4;++i){rooms_[i].setEnabled(editable);rooms_[i].setToggleState(i==room,juce::dontSendNotification);}
        if(sonkuFlagshipV2Enabled())layoutFlagship();
        for(std::size_t i=0;i<sliders_.size();++i){
            auto& slider=sliders_[i];
            const bool supported=has(s,keys_[i])&&(i!=2||mode!=0)&&
                ((i!=4&&i!=7&&i!=8)||room!=0)&&(i!=6||mode>=7);
            slider.setEnabled(editable&&supported);
            if(!state_.valid||static_cast<int>(i)==drag_||!pending_.isEmpty()||std::any_of(queued_.begin(),queued_.end(),[&](const Edit& e){return e.key==keys_[i];}))continue;
            if(!has(s,keys_[i])){values_[i].setText("--",juce::dontSendNotification);continue;}
            auto v=sonkuNumber(s,keys_[i],defaults_[i]);
            if(i==3)v=juce::jmax(-24.,20.*std::log10(juce::jmax(.00001,v)));
            if(i>=7)v*=100;
            // Capture the painted pixel before changing a capability range.
            const double oldPixel=i>=4?(slider.getProperties().contains("sonkuVisualPosition")?
                static_cast<double>(slider.getProperties()["sonkuVisualPosition"]):slider.getPositionOfValue(slider.getValue())):0.;
            if(i==4&&slider.getMaximum()!=roomMax(room))slider.setRange(1.6,roomMax(room),.1);
            if(i==1&&(slider.getMinimum()!=(mode==2?20:0)||slider.getMaximum()!=(mode==2?120:180)))
                slider.setRange(mode==2?20:0,mode==2?120:180,1);
            const auto rangeIfChanged=[&](double lo,double hi){
                if(lo<hi&&(std::abs(slider.getMinimum()-lo)>1e-8||std::abs(slider.getMaximum()-hi)>1e-8))
                    slider.setRange(lo,hi,.1);
            };
            if(i==5&&supported){const auto l=elevationLimits(s);rangeIfChanged(l.first,l.second);}
            if(i==6&&supported){const auto elev=sonkuNumber(s,"directElevationDegrees");rangeIfChanged(juce::jmax(-30.,-40.-elev),juce::jmin(20.,60.-elev));}
            slider.setValue(v,juce::dontSendNotification);updateValue(i,v);
            if(i>=4&&visualInitialized_&&std::abs(slider.getPositionOfValue(slider.getValue())-oldPixel)>.15){
                slider.getProperties().set("sonkuVisualPosition",oldPixel);
                visualActive_[i]=true;visualMoving_=true;
            }
        }
        visualInitialized_=state_.valid;
    }
    void animateReadback(double dt){
        visualMoving_=false;
        for(std::size_t i=4;i<sliders_.size();++i){
            auto& slider=sliders_[i];
            if(!visualActive_[i]||static_cast<int>(i)==drag_||!slider.getProperties().contains("sonkuVisualPosition"))continue;
            const auto target=static_cast<double>(slider.getPositionOfValue(slider.getValue()));
            const auto old=static_cast<double>(slider.getProperties()["sonkuVisualPosition"]);
            const auto next=old+(target-old)*(1-std::exp(-dt/.045));
            if(std::abs(target-next)<.25){
                visualActive_[i]=false;slider.getProperties().remove("sonkuVisualPosition");
            }else{slider.getProperties().set("sonkuVisualPosition",next);visualMoving_=true;}
            slider.repaint();
        }
    }
    void updateStage(bool enabled,double dt){
        if(!state_.valid){stage_.pose(phase_,geometry_[0],geometry_[1],false);geometryInitialized_=false;return;}
        const auto& s=state_.settings;
        const std::array<double,2> target={sonkuNumber(s,"stereoSpreadDegrees",60),sonkuNumber(s,"headYawDegrees")};
        if(!geometryInitialized_){geometry_=target;geometryInitialized_=true;}
        else for(std::size_t i=0;i<geometry_.size();++i){
            auto& v=geometry_[i];if(std::abs(v-target[i])<.002)v=target[i];
            else{v+=(target[i]-v)*(1-std::exp(-dt/.045));visualMoving_=true;}
        }
        stage_.pose(phase_,geometry_[0],geometry_[1],enabled);
    }
    void timerCallback() override {
        if(auto* window=findParentComponentOfClass<juce::DocumentWindow>();
           window&&(window->isMinimised()||!window->isShowing())){
            lastTick_=0;lastRead_=0;running_=false;drag_=-1;forceProjection_=true;stage_.cancelGesture();
            if(getTimerInterval()!=250)startTimerHz(4);return;
        }
        if(!isShowing()){deactivate();return;}
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const bool awaiting=pending_.isNotEmpty()||drag_>=0||powerPollUntil_>0;
        // At the slower dedicated poll cadence, do not miss an entire tick
        // because the platform timer fired just below the nominal interval.
        if(lastRead_==0||(awaiting&&getTimerInterval()>=83)||
           (!awaiting&&getTimerInterval()>=250)||now-lastRead_>=(awaiting?83.:250.))refresh();
        const auto frameDt=lastTick_>0?juce::jlimit(0.,.1,(now-lastTick_)*.001):0.;
        if(running_&&state_.valid&&state_.powered){
            const auto speed=(bool(state_.settings.getProperty("clockwise",true))?1.:-1.)*360./
                juce::jmax(.5,sonkuNumber(state_.settings,"revolutionSeconds",12));
            const auto dt=frameDt;
            phase_=sonkuAngle(phase_+speed*dt);
            const auto expected=sonkuAngle(state_.azimuth+speed*juce::jlimit(0.,.25,(now-observedAt_)*.001));
            const auto correction=sonkuDelta(expected,phase_)*(1-std::exp(-dt/.32));
            const auto limit=std::abs(speed)*.2*dt;
            phase_=sonkuAngle(phase_+juce::jlimit(-limit,limit,correction));
        }
        animateReadback(frameDt);
        updateStage(state_.valid&&(!state_.busy||pending_.isNotEmpty()),frameDt);
        // Settle immediately to the idle cadence once the final interpolation
        // frame is painted; never keep the high-rate timer for a static GUI.
        updateTimerCadence();
        const int azimuthDegrees=juce::roundToInt(sonkuAngle(phase_-geometry_[1]))%360;
        if(azimuthDegrees!=lastDisplayedAzimuth_){
            lastDisplayedAzimuth_=azimuthDegrees;
            az_.setText("AZ "+juce::String(azimuthDegrees).paddedLeft('0',3)+juce::String::fromUTF8("\xc2\xb0"),juce::dontSendNotification);
        }
        lastTick_=now;
    }
    static constexpr std::array<const char*,9> keys_={"revolutionSeconds","stereoSpreadDegrees","headYawDegrees","outputTrim",
        "sourceDistanceMeters","directElevationDegrees","hrtfElevationTrimDegrees","roomAmount","ambience"};
    static constexpr std::array<const char*,9> names_={"REVOLUTION","SPEAKER ANGLE","HEAD YAW","OUTPUT GAIN",
        "DISTANCE","ELEVATION","EAR ALIGN","REFLECTIONS","REVERB"};
    static constexpr std::array<double,9> min_={.5,0,-180,-24,1.6,-40,-30,0,0};
    static constexpr std::array<double,9> max_={30,180,180,12,10,60,20,100,100};
    static constexpr std::array<double,9> step_={.1,1,1,.5,.1,.1,.1,1,1};
    static constexpr std::array<double,9> defaults_={12,60,0,0,1.6,0,0,55,30};
    SonKuNativeLook look_; SonKuNativeStage stage_;
    std::array<juce::Slider,9> sliders_;std::array<juce::Label,9> labels_,values_;
    std::array<juce::TextButton,4> rooms_;
    juce::TextButton motion_,direction_,powerButton_,small_,large_;
    FloatingCloseButton closeButton_{"Close 8D-SonKu"};
    SonKuNativePresetCombo preset_;juce::Label channel_,status_,az_,space_,roomSize_,screenState_;
    juce::Image chassis_;
    bool chassisArtworkReady_=false,fastenerReady_=false;
    Read read_;Submit submit_;Power power_;SonKuNativeViewState state_;
    std::deque<Edit> queued_;juce::String pending_;
    int drag_=-1,lastDisplayedAzimuth_=-1;bool running_=false;double phase_=0,lastRead_=0,lastTick_=0,observedAt_=0;
    juce::int64 lastSequence_=0;
    bool projecting_=false,forceProjection_=false,visualInitialized_=false,geometryInitialized_=false,visualMoving_=false;
    int presetCapability_=-1,presetPendingId_=0;
    bool presetWasOpen_=false;
    double lastMotionAt_=0,powerPollUntil_=0;
    bool powerExpectedBypass_=false;
    std::array<bool,9> visualActive_{};
    std::array<double,2> geometry_{};
    void resetPresentation(){
        visualInitialized_=geometryInitialized_=visualMoving_=forceProjection_=false;
        powerPollUntil_=0;powerExpectedBypass_=false;
        presetPendingId_=0;presetWasOpen_=false;lastMotionAt_=0;lastDisplayedAzimuth_=-1;visualActive_.fill(false);
        for(auto& slider:sliders_)slider.getProperties().remove("sonkuVisualPosition");
    }
};

class SonKuNativeWindow final : public juce::DocumentWindow {
public:
    SonKuNativeWindow(juce::Component& mixer,SonKuNativeFaceplate::Read read,
                      SonKuNativeFaceplate::Submit submit,SonKuNativeFaceplate::Power power)
        : juce::DocumentWindow(sonkuFlagshipV2Enabled()?"8D-SonKu - Flagship V2 JUCE":"8D-SonKu - JUCE SVG/PNG",sonkuColour(0x292d2a),0),mixer_(mixer) {
        setUsingNativeTitleBar(false);setTitleBarHeight(0);setResizable(false,false);
        auto content=std::make_unique<ScaledContent>(std::move(read),std::move(submit),std::move(power),
            [this]{closeButtonPressed();},[this](bool compactMode){setSizeMode(compactMode);});
        editor_=&content->editor;
        setContentOwned(content.release(),true);
        centreWithSize(SonKuNativeFaceplate::logicalWidth(),SonKuNativeFaceplate::logicalHeight());
        addMouseListener(this,true);
    }
    ~SonKuNativeWindow() override {removeMouseListener(this);if(editor_)editor_->deactivate();clearContentComponent();editor_=nullptr;}
    bool ready()const{return editor_&&editor_->ready();}
    bool present(){
        fitSizeToDisplay();
        placeFloatingEditor(*this,mixer_,!everPresented_);everPresented_=true;
        setVisible(true);(void)attachOwnedFloatingWindow(*this,mixer_);
        toFront(true);
        if(!verifyOwnedFloatingPresentation(*this,mixer_)){closeButtonPressed();return false;}
        editor_->activate();return true;
    }
    void closeButtonPressed() override {dragWindow_=false;if(editor_)editor_->deactivate();setVisible(false);}
    bool keyPressed(const juce::KeyPress& k) override {
        if(k==juce::KeyPress::escapeKey){closeButtonPressed();return true;}
        return juce::DocumentWindow::keyPressed(k);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        dragWindow_=false;
        if(!editor_||!e.mods.isLeftButtonDown())return;
        const auto p=e.getEventRelativeTo(editor_).position;
        dragWindow_=editor_->isWindowDragPoint(p);
        if(dragWindow_)dragger_.startDraggingComponent(this,e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(dragWindow_&&e.mods.isLeftButtonDown())dragger_.dragComponent(this,e,nullptr);
    }
    void mouseUp(const juce::MouseEvent&) override {dragWindow_=false;}
private:
    // One logical faceplate: scale the presentation, not the control model,
    // source artwork coordinates, DSP, or per-monitor native peer DPI.
    class ScaledContent final : public juce::Component {
    public:
        ScaledContent(SonKuNativeFaceplate::Read read,SonKuNativeFaceplate::Submit submit,
                      SonKuNativeFaceplate::Power power,std::function<void()> close,
                      std::function<void(bool)> sizeMode)
            : editor(std::move(read),std::move(submit),std::move(power),std::move(close),std::move(sizeMode)) {
            setOpaque(true);addAndMakeVisible(editor);
            setSize(SonKuNativeFaceplate::logicalWidth(),SonKuNativeFaceplate::logicalHeight());
        }
        void paint(juce::Graphics& g) override {g.fillAll(sonkuColour(0x292d2a));}
        void resized() override {
            const auto scale=juce::jmin(getWidth()/static_cast<float>(SonKuNativeFaceplate::logicalWidth()),
                getHeight()/static_cast<float>(SonKuNativeFaceplate::logicalHeight()));
            if(scale>0.f)editor.setTransform(juce::AffineTransform::scale(scale));
        }
        SonKuNativeFaceplate editor;
    };
    void setSizeMode(bool compactMode){
        smallMode_=compactMode;editor_->setSmallMode(compactMode);fitSizeToDisplay();
    }
    void fitSizeToDisplay(){
        const auto& displays=juce::Desktop::getInstance().getDisplays();
        const auto* display=displays.getDisplayForRect(everPresented_?getScreenBounds():mixer_.getScreenBounds());
        if(!display)display=displays.getPrimaryDisplay();
        const auto scale=smallMode_?.8f:1.f;
        auto fit=scale;
        if(display){const auto area=display->userArea;
            fit=juce::jmin(fit,juce::jmin(area.getWidth()/static_cast<float>(SonKuNativeFaceplate::logicalWidth()),
                area.getHeight()/static_cast<float>(SonKuNativeFaceplate::logicalHeight())));}
        if(fit<=0.f)return;
        const int w=juce::jmax(1,static_cast<int>(std::floor(SonKuNativeFaceplate::logicalWidth()*fit)));
        const int h=juce::jmax(1,(sonkuFlagshipV2Enabled()?juce::roundToInt(SonKuNativeFaceplate::logicalHeight()*fit):static_cast<int>(std::floor(SonKuNativeFaceplate::logicalHeight()*fit))));
        if(getContentComponent()->getWidth()!=w||getContentComponent()->getHeight()!=h)
            setContentComponentSize(w,h);
        if(display&&everPresented_){const auto area=display->userArea;
            setTopLeftPosition(juce::jlimit(area.getX(),juce::jmax(area.getX(),area.getRight()-getWidth()),getX()),
                juce::jlimit(area.getY(),juce::jmax(area.getY(),area.getBottom()-getHeight()),getY()));}
    }
    juce::Component& mixer_;SonKuNativeFaceplate* editor_=nullptr;
    juce::ComponentDragger dragger_;bool dragWindow_=false,everPresented_=false,smallMode_=false;
};
} // namespace armix::ui
