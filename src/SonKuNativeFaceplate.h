// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Presentation-only pilot. No processor ownership, PCM, mailbox consumer or
// WebView in this file. The host supplies an identity-verified read/submit API.
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <deque>
#include "NativeOwnedFloatingWindow.h"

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
struct SonKuNativeViewState {
    juce::var settings, context;
    juce::String channel, applied, inFlight;
    double azimuth=0;
    bool valid=false, powered=false, bypassed=false, rackOff=false, busy=true;
};

// Source geometry and cabinet artwork follow the current WebView V12 SVG.
class SonKuNativeStage final : public juce::Component {
public:
    SonKuNativeStage() {
        setOpaque(true);setWantsKeyboardFocus(true);setTitle("Binaural speaker field");
        background_=raster("sonku_v12_stage_back_svg",800,660);
        glass_=raster("sonku_v12_stage_glass_svg",800,660);
        speaker_=raster("sonku_v12_cabinet_svg",120,160);
        const auto listener=sonkuArtwork("sonku_listener_top_png");
        const auto rail=raster("sonku_v12_stage_front_svg",800,660);
        if(background_.isValid()){
            juce::Graphics g(background_);g.addTransform(juce::AffineTransform::scale(2.f));
            g.setColour(sonkuColour(0xa1dce4));g.setFont(juce::FontOptions(10.f));
            g.drawText("FRONT",150,43,100,15,juce::Justification::centred);
            g.setColour(sonkuColour(0x9ebcc6));g.setFont(juce::FontOptions(9.f));
            g.drawText("REAR",150,305,100,15,juce::Justification::centred);
            g.drawText("LEFT",11,137,45,15,juce::Justification::centredLeft);
            g.drawText("RIGHT",352,137,45,15,juce::Justification::centredLeft);
        }
        // Use the original PNG alpha, not a heuristic colour-key mask or a
        // screenshot crop. The original PNG is already in the approved bundle.
        if(listener.isValid()&&rail.isValid()){
            foreground_=juce::Image(juce::Image::ARGB,800,660,true);
            juce::Graphics g(foreground_);
            g.drawImage(listener,{206.f,180.f,388.f,404.f},juce::RectanglePlacement::centred);
            g.drawImageAt(rail,0,0);
        }
    }
    bool ready() const {return background_.isValid()&&speaker_.isValid()&&foreground_.isValid()&&glass_.isValid();}
    std::function<void(double)> onAzimuth;
    void pose(double az,double spread,bool enabled) {
        enabled_=enabled;
        if(!enabled_)cancelGesture();
        if(drag_>=0)return;
        setPose(az,spread);
    }
    void resized() override {displayed_=points();repaint();}
    void cancelGesture() noexcept {drag_=-1;dragPhase_.reset();}
    void paint(juce::Graphics& g) override {
        g.fillAll(sonkuColour(0x08151e));if(!ready())return;
        const auto area=viewport();
        g.drawImage(background_,area,juce::RectanglePlacement::stretchToFit);
        const auto& p=displayed_;
        const auto draw=[&](int index){
            const auto& q=p[index];
            if(!g.clipRegionIntersects(dirtyBounds(q).getSmallestIntegerContainer()))return;
            const auto factor=q.factor;
            if(q.anchor.getDistanceFrom(q.centre)>4.f*viewScale()){
                g.setColour(sonkuColour(0x91dcef).withAlpha(.65f));
                const float dash[]={2.f*viewScale(),2.f*viewScale()};
                g.drawDashedLine(juce::Line<float>(q.centre,q.anchor),dash,2,.9f*viewScale());
            }
            g.drawImage(speaker_,q.rect,juce::RectanglePlacement::stretchToFit);
            g.setColour(sonkuColour(0x03090e).withAlpha(static_cast<float>(.12+.10*q.depth)));
            g.fillRoundedRectangle(q.rect.reduced(2.f*factor,3.f*factor),3.3f*factor);
            g.setFont(juce::FontOptions(11.f*factor));
            const auto label=juce::Rectangle<float>(q.centre.x-12.f*factor,q.centre.y-34.f*factor,24.f*factor,14.f*factor);
            g.setColour(sonkuColour(0x08141d));
            g.drawText(index==0?"L":"R",label.translated(0.f,1.f).getSmallestIntegerContainer(),juce::Justification::centred);
            g.setColour(sonkuColour(0xd0e1e6));
            g.drawText(index==0?"L":"R",label.getSmallestIntegerContainer(),juce::Justification::centred);
        };
        const int backIndex=p[0].depth>=p[1].depth?0:1, frontIndex=1-backIndex;
        if(p[backIndex].depth>=0)draw(backIndex);
        if(p[frontIndex].depth>=0)draw(frontIndex);
        // Original alpha silhouette occludes the rear cabinet. Front rail
        // remains above the listener, and foreground cabinets remain on top.
        g.drawImage(foreground_,area,juce::RectanglePlacement::stretchToFit);
        if(p[backIndex].depth<0)draw(backIndex);
        if(p[frontIndex].depth<0)draw(frontIndex);
        g.drawImage(glass_,area,juce::RectanglePlacement::stretchToFit);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if(!enabled_||!e.mods.isLeftButtonDown())return;
        const auto& p=displayed_;
        const int n=p[0].depth<p[1].depth?0:1;
        const auto pt=e.position;
        drag_=p[n].rect.contains(pt)?n:p[1-n].rect.contains(pt)?1-n:-1;
        if(drag_>=0)grabKeyboardFocus();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(drag_<0)return;
        const auto q=ellipse();
        const auto a=std::atan2((e.position.x-q.getCentreX())/(q.getWidth()*.5f),
            (q.getCentreY()-e.position.y)/(q.getHeight()*.5f))*180.0/juce::MathConstants<double>::pi;
        dragPhase_=sonkuAngle(a-(drag_==0?-spread_*.5:spread_*.5));
        setPose(*dragPhase_,spread_);
    }
    void mouseUp(const juce::MouseEvent&) override {
        const auto a=dragPhase_;dragPhase_.reset();drag_=-1;
        if(a&&enabled_&&onAzimuth)onAzimuth(*a);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if(!enabled_||!onAzimuth)return false;
        if(key==juce::KeyPress::leftKey||key==juce::KeyPress::rightKey) {
            onAzimuth(sonkuAngle(azimuth_+(key==juce::KeyPress::leftKey?-2:2)));return true;
        }
        return false;
    }
private:
    static juce::Image raster(const char* name,int w,int h){
        int size=0;const auto* bytes=BinaryData::getNamedResource(name,size);
        if(!bytes||size<=0)return {};
        auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(bytes,size));
        auto vector=xml?juce::Drawable::createFromSVG(*xml):nullptr;
        if(!vector)return {};
        juce::Image image(juce::Image::ARGB,w,h,true);juce::Graphics g(image);
        vector->drawWithin(g,{0.f,0.f,float(w),float(h)},juce::RectanglePlacement::stretchToFit,1.f);
        return image;
    }
    struct Point {juce::Rectangle<float> rect;juce::Point<float> anchor,centre;double depth=0;float factor=0;};
    float viewScale() const {return juce::jmin(getWidth()/400.f,getHeight()/330.f);}
    juce::Rectangle<float> viewport() const {
        const auto s=viewScale();return getLocalBounds().toFloat().withSizeKeepingCentre(400.f*s,330.f*s);
    }
    juce::Rectangle<float> ellipse() const {
        const auto v=viewport();const auto s=viewScale();
        return {v.getX()+52.f*s,v.getY()+91.f*s,296.f*s,166.f*s};
    }
    static juce::Rectangle<float> dirtyBounds(const Point& p){
        const auto r=p.rect.expanded(4.f*p.factor,16.f*p.factor);
        return r.getUnion(juce::Rectangle<float>(p.anchor.x-2.f,p.anchor.y-2.f,4.f,4.f));
    }
    void setPose(double az,double spread) {
        az=sonkuAngle(az);
        if(az==azimuth_&&spread==spread_)return;
        const auto old=displayed_;azimuth_=az;spread_=spread;displayed_=points();
        for(std::size_t i=0;i<displayed_.size();++i){
            const auto dirty=dirtyBounds(old[i]).getUnion(dirtyBounds(displayed_[i]))
                .getSmallestIntegerContainer().expanded(2).getIntersection(getLocalBounds());
            if(!dirty.isEmpty())repaint(dirty);
        }
    }
    std::array<Point,2> displayed_{};
    std::array<Point,2> points() const {
        const auto q=ellipse();const auto s=viewScale();
        std::array<Point,2> p;
        for(int i=0;i<2;++i){
            const auto a=(azimuth_+(i==0?-spread_*.5:spread_*.5))*juce::MathConstants<double>::pi/180.0;
            const auto d=std::cos(a);
            const auto x=q.getCentreX()+q.getWidth()*.5f*static_cast<float>(std::sin(a));
            const auto y=q.getCentreY()-q.getHeight()*.5f*static_cast<float>(d);
            p[i].anchor=p[i].centre={x,y};p[i].depth=d;p[i].factor=s*static_cast<float>(.96-.20*d);
        }
        // V12: separate coincident display targets tangentially; DSP angles
        // are unmodified. Tethers show each actual acoustic anchor.
        const auto gap=p[1].anchor.getDistanceFrom(p[0].anchor);
        const auto mid=azimuth_*juce::MathConstants<double>::pi/180.0;
        const auto tangent=juce::Point<float>(148.f*static_cast<float>(std::cos(mid)),83.f*static_cast<float>(std::sin(mid)));
        const auto norm=tangent.getDistanceFromOrigin();
        const auto offset=juce::jmax(0.f,(46.f*s-gap)*.5f);
        for(int i=0;i<2;++i){
            if(norm>0.f)p[i].centre+=tangent*((i==0?-1.f:1.f)*offset/norm);
            const auto f=p[i].factor;
            p[i].rect={p[i].centre.x-15.f*f,p[i].centre.y-20.f*f,30.f*f,40.f*f};
        }
        return p;
    }
    juce::Image background_,speaker_,foreground_,glass_;
    double azimuth_=0,spread_=60;
    bool enabled_=false;int drag_=-1;std::optional<double> dragPhase_;
};

class SonKuNativeLook final : public juce::LookAndFeel_V4 {
public:
    SonKuNativeLook() {
        // The original SonKu WebView V12 artwork is the visual authority.
        // No Guitar FX substitution, screenshot crop or generated gold cap.
        cap_=sonkuArtwork("sonku_v12_knob_png").createCopy();
        thumb_=sonkuArtwork("sonku_thumb_png");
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
        setColour(juce::TextButton::textColourOffId,sonkuColour(0xc6cdca));
        setColour(juce::TextButton::textColourOnId,sonkuColour(0xe7c49a));
        setColour(juce::ComboBox::backgroundColourId,sonkuColour(0x151b19));
        setColour(juce::ComboBox::textColourId,sonkuColour(0xe3e8e4));
        setColour(juce::ComboBox::outlineColourId,sonkuColour(0x626760));
        setColour(juce::PopupMenu::backgroundColourId,sonkuColour(0x222724));
        setColour(juce::PopupMenu::textColourId,sonkuColour(0xe3e8e4));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,sonkuColour(0x354349));
        setColour(juce::PopupMenu::highlightedTextColourId,sonkuColour(0xe7d1ae));
    }
    bool ready()const noexcept{return cap_.isValid()&&thumb_.isValid()&&dialBase_.isValid()&&keys_[0][0].isValid()&&keys_[3][3].isValid();}
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,
                              bool hover,bool down) override {
        if(b.getComponentID()=="sonku.power"||b.getComponentID()=="sonku.close"){
            const bool power=b.getComponentID()=="sonku.power";
            const auto bounds=b.getLocalBounds().toFloat().reduced(.5f);
            const auto ink=sonkuColour(!b.isEnabled()?0x6b7981:power&&b.getToggleState()?0x73d9d0:0xa6b6bd);
            g.setColour(sonkuColour(down?0x263941:hover?0x21323a:0x1c262d));
            g.fillRoundedRectangle(bounds,5.f);
            g.setColour(sonkuColour(hover?0x4c6870:0x34464e));g.drawRoundedRectangle(bounds,5.f,1.f);
            const auto cx=bounds.getCentreX(),cy=bounds.getCentreY();
            g.setColour(ink);
            if(power){juce::Path ring;ring.addCentredArc(cx,cy+.5f,5.5f,5.5f,0.f,.63f,juce::MathConstants<float>::twoPi-.63f,true);
                g.strokePath(ring,juce::PathStrokeType(1.8f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                g.drawLine(cx,cy-7.5f,cx,cy-1.f,1.8f);
            }else{g.drawLine(cx-4.5f,cy-4.5f,cx+4.5f,cy+4.5f,1.7f);
                g.drawLine(cx+4.5f,cy-4.5f,cx-4.5f,cy+4.5f,1.7f);}
            return;
        }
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
        const int row=metalKeyRow(b);
        if(b.getComponentID()=="sonku.power"||b.getComponentID()=="sonku.close")return;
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
    void drawComboBox(juce::Graphics& g,int w,int h,bool pressed,int,int,int,int,juce::ComboBox& box) override {
        const auto bounds=juce::Rectangle<float>(.5f,.5f,float(w)-1.f,float(h)-1.f);
        g.setColour(sonkuColour(0x111719));g.fillRoundedRectangle(bounds,4.f);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x30383b),0,1,sonkuColour(0x1e2528),0,float(h),false));
        g.fillRoundedRectangle(bounds.reduced(1.f),3.f);
        g.setColour(sonkuColour(pressed?0x82918e:0x515a5c));g.drawRoundedRectangle(bounds,4.f,1.f);
        const float cx=float(w)-13.f,cy=float(h)*.5f;
        juce::Path arrow;arrow.startNewSubPath(cx-4,cy-2);arrow.lineTo(cx,cy+2);arrow.lineTo(cx+4,cy-2);
        g.setColour(sonkuColour(box.isEnabled()?0xb9d3cc:0x687778));g.strokePath(arrow,juce::PathStrokeType(1.4f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    juce::Font getComboBoxFont(juce::ComboBox&) override {return juce::Font(juce::FontOptions(11.f));}
    void positionComboBoxText(juce::ComboBox& box,juce::Label& label) override {
        label.setBounds(7,1,juce::jmax(1,box.getWidth()-26),box.getHeight()-2);
        label.setFont(getComboBoxFont(box));label.setJustificationType(juce::Justification::centredLeft);
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,
                          float start,float end,juce::Slider& slider) override {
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
        const auto cy=y+h*.5f;
        g.setColour(sonkuColour(0x0e1511));g.fillRoundedRectangle(static_cast<float>(x),cy-3,static_cast<float>(w),6,2);
        if(thumb_.isValid())g.drawImage(thumb_,{pos-9,cy-16,18,32},juce::RectanglePlacement::stretchToFit);
    }
private:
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

class SonKuNativeFaceplate final : public juce::Component, private juce::Timer {
public:
    using Read=std::function<SonKuNativeViewState()>;
    using Submit=std::function<bool(const juce::String&,const juce::var&,const juce::var&,bool)>;
    using Power=std::function<void(bool)>;
    static constexpr int designWidth=898,designHeight=535;
    SonKuNativeFaceplate(Read read,Submit submit,Power power,std::function<void()> close,
                        std::function<void(bool)> sizeMode)
        : read_(std::move(read)),submit_(std::move(submit)),power_(std::move(power)) {
        setOpaque(true);setLookAndFeel(&look_);
        setSize(designWidth,designHeight);
        addAndMakeVisible(stage_);
        stage_.onAzimuth=[this](double a){edit("startAzimuthDegrees",a,true);};
        auto button=[&](juce::TextButton& b,const char* title,std::function<void()> action) {
            b.setButtonText(title);b.setTitle(title);b.onClick=std::move(action);addAndMakeVisible(b);
        };
        button(motion_,"ORBIT",[this]{edit("moving",!bool(state_.settings.getProperty("moving",false)),false,true);});
        button(direction_,"CLOCKWISE",[this]{edit("clockwise",!bool(state_.settings.getProperty("clockwise",true)));});
        button(powerButton_,"ON",[this]{if(state_.valid&&!state_.busy&&!state_.rackOff&&power_)power_(!state_.bypassed);});
        button(closeButton_,"Close",std::move(close));
        powerButton_.setComponentID("sonku.power");closeButton_.setComponentID("sonku.close");
        powerButton_.setTitle("Effect power");closeButton_.setTitle("Close editor");
        button(small_,"SMALL",[sizeMode]{if(sizeMode)sizeMode(true);});
        button(large_,"LARGE",[sizeMode]{if(sizeMode)sizeMode(false);});
        setSmallMode(false);
        constexpr const char* roomNames[]={"OFF","SQUARE","CHAMBER","LARGE"};
        for(int i=0;i<4;++i)button(rooms_[i],roomNames[i],[this,i]{edit("spacePreset",i);});
        preset_.addItem("CUSTOM - MANUAL",1);
        const char* presets[]={"ORBIT STAGE - DEFAULT","SIGNATURE - IMMERSIVE","LARGE STUDIO - LIVE",
                               "WIDE - STATIC","DEEP - STATIC","ORBIT"};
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
        label(space_,"SPACE",juce::Justification::centredLeft,12,false);
        label(roomSize_,"--",juce::Justification::centred,12,true);
        buildChassis();resized();
    }
    ~SonKuNativeFaceplate() override {stopTimer();setLookAndFeel(nullptr);}
    bool ready() const {return look_.ready()&&stage_.ready()&&chassis_.isValid();}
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
        running_=false;lastTick_=0;lastRead_=0;observedAt_=0;state_={};resetPresentation();
    }
    void resized() override {
        stage_.setBounds(20,77,534,440);
        preset_.setBounds(172,7,193,24);status_.setBounds(375,7,230,24);
        channel_.setBounds(608,7,113,24);
        small_.setBounds(732,7,48,24);large_.setBounds(783,7,46,24);
        powerButton_.setBounds(839,7,24,24);closeButton_.setBounds(868,7,24,24);
        az_.setBounds(407,46,144,22);
        motion_.setBounds(572,76,151,35);direction_.setBounds(731,76,151,35);
        space_.setBounds(584,241,100,24);roomSize_.setBounds(772,241,99,24);
        for(int i=0;i<4;++i)rooms_[i].setBounds(587+71*i,270,69,29);
        for(int i=0;i<4;++i){
            const int cx=610+78*i;
            labels_[i].setBounds(cx-38,118,76,20);
            sliders_[i].setBounds(cx-34,139,68,70);values_[i].setBounds(cx-34,211,68,21);
        }
        for(int i=0;i<5;++i){
            const int y=306+i*42;
            labels_[i+4].setBounds(583,y,175,19);values_[i+4].setBounds(814,y,57,19);
            sliders_[i+4].setBounds(583,y+19,288,24);
        }
    }
    void paint(juce::Graphics& g) override {g.drawImageAt(chassis_,0,0);}
private:
    void label(juce::Label& l,const juce::String& text,juce::Justification align,float size,bool gold) {
        l.setText(text,juce::dontSendNotification);l.setJustificationType(align);l.setFont(juce::FontOptions(size));
        l.setColour(juce::Label::textColourId,sonkuColour(gold?0xe4c298:0xc8cfca));
        l.setInterceptsMouseClicks(false,false);addAndMakeVisible(l);
    }
    void buildChassis(){
        chassis_=juce::Image(juce::Image::RGB,898,535,true);juce::Graphics g(chassis_);
        g.fillAll(sonkuColour(0x313431));
        auto metal=sonkuArtwork("geq31_brushed_metal_jpg");
        if(metal.isValid())g.drawImage(metal,{2.f,38.f,894.f,495.f},juce::RectanglePlacement::stretchToFit);
        g.setColour(juce::Colour(0xb5141917));g.fillRect(2,38,894,495);
        g.setGradientFill(juce::ColourGradient(sonkuColour(0x343b3c),0,0,sonkuColour(0x141b1d),0,37,false));
        g.fillRect(0,0,898,37);
        g.setColour(sonkuColour(0x75807c));g.drawRect(0,0,898,535,1);
        g.setColour(sonkuColour(0xe5e8e5));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        g.drawText("ArSonMix",16,7,80,24,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(13.f,juce::Font::bold));g.drawText("8D-SonKu",99,7,72,24,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0xc7cdc8));g.setFont(juce::FontOptions(10.f));
        g.drawText("BINAURAL SPATIAL FIELD",20,45,240,23,juce::Justification::centredLeft);
        g.drawText("MOTION CONTROL",573,45,200,23,juce::Justification::centredLeft);
        g.setColour(sonkuColour(0x101719));g.fillRoundedRectangle(18,75,538,444,7);
        g.setColour(sonkuColour(0x707874));g.drawRoundedRectangle(18,75,538,444,7,1);
        g.setColour(sonkuColour(0x282d29));g.fillRoundedRectangle(572,238,310,280,6);
        g.setColour(sonkuColour(0x141917));g.drawRoundedRectangle(572,238,310,280,6,1);
        g.setColour(sonkuColour(0x111613));g.fillRoundedRectangle(583,267,288,35,4);
        g.fillRect(583,304,288,1);
        auto display=[&](int x,int y,int w,int h){g.setColour(sonkuColour(0x111613));g.fillRoundedRectangle(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h),4);
            g.setColour(sonkuColour(0x545950));g.drawRoundedRectangle(static_cast<float>(x),static_cast<float>(y),static_cast<float>(w),static_cast<float>(h),4,1);};
        display(772,241,99,24);
        for(int i=0;i<4;++i)display(610+78*i-34,211,68,21);
        for(int i=0;i<5;++i)display(814,306+i*42,57,19);
        for(auto x:{11,888})for(auto y:{47,524}){
            g.setColour(sonkuColour(0x454944));g.fillEllipse(static_cast<float>(x-4),static_cast<float>(y-4),8,8);
            g.setColour(sonkuColour(0xa2a59c));g.drawLine(static_cast<float>(x-2),static_cast<float>(y+2),static_cast<float>(x+2),static_cast<float>(y-2),1);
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
        if(getTimerInterval()!=1000/60)startTimerHz(60);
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
    void refresh(){
        auto next=read_?read_():SonKuNativeViewState{};
        const auto now=juce::Time::getMillisecondCounterHiRes();
        if(!next.valid){
            state_=std::move(next);queued_.clear();pending_.clear();running_=false;drag_=-1;resetPresentation();
            status_.setText("TARGET UNAVAILABLE",juce::dontSendNotification);updateControls();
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
        observedAt_=now;state_=std::move(next);
        const bool finished=pending_.isNotEmpty()&&state_.inFlight!=pending_;
        if(finished){
            const bool applied=state_.applied==pending_;
            pending_.clear();presetPendingId_=0;
            if(!applied)queued_.clear();
            status_.setText(applied?"DSP APPLIED":"REJECTED - READBACK",juce::dontSendNotification);
        }else if(pending_.isEmpty())status_.setText(state_.busy?"DSP BUSY":state_.powered?"LIVE":"BYPASSED",juce::dontSendNotification);
        if(controlChanged||finished||(!preset_.isPopupActive()&&presetWasOpen_))updateControls();
        presetWasOpen_=preset_.isPopupActive();
        forceProjection_=false;
        flush();
        lastRead_=now;
        const int hz=running_||pending_.isNotEmpty()||drag_>=0||visualMoving_?60:4;
        if(getTimerInterval()!=1000/hz)startTimerHz(hz);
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
        if(!state_.valid){stage_.pose(phase_,displaySpread_,false);geometryInitialized_=false;return;}
        // The V12 stage is a fixed orbit rail. Distance/elevation remain DSP
        // controls; only phase and speaker angle move the stage artwork.
        const auto target=sonkuNumber(state_.settings,"stereoSpreadDegrees",60);
        if(!geometryInitialized_){displaySpread_=target;geometryInitialized_=true;}
        else if(std::abs(displaySpread_-target)<.002)displaySpread_=target;
        else{displaySpread_+=(target-displaySpread_)*(1-std::exp(-dt/.045));visualMoving_=true;}
        stage_.pose(phase_,displaySpread_,enabled);
    }
    void timerCallback() override {
        if(auto* window=findParentComponentOfClass<juce::DocumentWindow>();
           window&&(window->isMinimised()||!window->isShowing())){
            lastTick_=0;lastRead_=0;running_=false;drag_=-1;forceProjection_=true;stage_.cancelGesture();
            if(getTimerInterval()!=250)startTimerHz(4);return;
        }
        if(!isShowing()){deactivate();return;}
        const auto now=juce::Time::getMillisecondCounterHiRes();
        if(lastRead_==0||now-lastRead_>=(pending_.isNotEmpty()||drag_>=0?83.:250.))refresh();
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
        const int desiredHz=running_||pending_.isNotEmpty()||drag_>=0||visualMoving_?60:4;
        if(getTimerInterval()!=1000/desiredHz)startTimerHz(desiredHz);
        const auto txt="AZ "+juce::String(static_cast<int>(sonkuAngle(phase_)))+juce::String::fromUTF8("\xc2\xb0");
        if(az_.getText()!=txt)az_.setText(txt,juce::dontSendNotification);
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
    juce::TextButton motion_,direction_,powerButton_,closeButton_,small_,large_;
    juce::ComboBox preset_;juce::Label channel_,status_,az_,space_,roomSize_;
    juce::Image chassis_;
    Read read_;Submit submit_;Power power_;SonKuNativeViewState state_;
    std::deque<Edit> queued_;juce::String pending_;
    int drag_=-1;bool running_=false;double phase_=0,lastRead_=0,lastTick_=0,observedAt_=0;
    juce::int64 lastSequence_=0;
    bool projecting_=false,forceProjection_=false,visualInitialized_=false,geometryInitialized_=false,visualMoving_=false;
    int presetCapability_=-1,presetPendingId_=0;
    bool presetWasOpen_=false;
    double lastMotionAt_=0;
    std::array<bool,9> visualActive_{};
    double displaySpread_=60.;
    void resetPresentation(){
        visualInitialized_=geometryInitialized_=visualMoving_=forceProjection_=false;
        presetPendingId_=0;presetWasOpen_=false;lastMotionAt_=0;visualActive_.fill(false);
        for(auto& slider:sliders_)slider.getProperties().remove("sonkuVisualPosition");
    }
};

class SonKuNativeWindow final : public juce::DocumentWindow {
public:
    SonKuNativeWindow(juce::Component& mixer,SonKuNativeFaceplate::Read read,
                      SonKuNativeFaceplate::Submit submit,SonKuNativeFaceplate::Power power)
        : juce::DocumentWindow("8D-SonKu - JUCE SVG/PNG",sonkuColour(0x292d2a),0),mixer_(mixer) {
        setUsingNativeTitleBar(false);setTitleBarHeight(0);setResizable(false,false);
        auto content=std::make_unique<ScaledContent>(std::move(read),std::move(submit),std::move(power),
            [this]{closeButtonPressed();},[this](bool compactMode){setSizeMode(compactMode);});
        editor_=&content->editor;
        setContentOwned(content.release(),true);
        centreWithSize(SonKuNativeFaceplate::designWidth,SonKuNativeFaceplate::designHeight);
        addMouseListener(this,true);
    }
    ~SonKuNativeWindow() override {removeMouseListener(this);if(editor_)editor_->deactivate();clearContentComponent();editor_=nullptr;}
    bool ready()const{return editor_&&editor_->ready();}
    bool present(){
        fitSizeToDisplay();
        placeFloatingEditor(*this,mixer_,!everPresented_);everPresented_=true;
        setVisible(true);(void)attachOwnedFloatingWindow(*this,mixer_);
        toFront(true);
        if(!verifyOwnedFloatingPresentation(*this,mixer_))return false;
        editor_->activate();return true;
    }
    void closeButtonPressed() override {if(editor_)editor_->deactivate();setVisible(false);}
    bool keyPressed(const juce::KeyPress& k) override {
        if(k==juce::KeyPress::escapeKey){closeButtonPressed();return true;}
        return juce::DocumentWindow::keyPressed(k);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        const auto p=e.getEventRelativeTo(editor_).position;
        dragWindow_=p.y>=0&&p.y<37&&p.x>=0&&p.x<172&&e.mods.isLeftButtonDown();
        if(dragWindow_)dragger_.startDraggingComponent(this,e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(dragWindow_)dragger_.dragComponent(this,e,nullptr);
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
            setSize(SonKuNativeFaceplate::designWidth,SonKuNativeFaceplate::designHeight);
        }
        void paint(juce::Graphics& g) override {g.fillAll(sonkuColour(0x292d2a));}
        void resized() override {
            const auto scale=juce::jmin(getWidth()/static_cast<float>(SonKuNativeFaceplate::designWidth),
                getHeight()/static_cast<float>(SonKuNativeFaceplate::designHeight));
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
            fit=juce::jmin(fit,juce::jmin(area.getWidth()/static_cast<float>(SonKuNativeFaceplate::designWidth),
                area.getHeight()/static_cast<float>(SonKuNativeFaceplate::designHeight)));}
        if(fit<=0.f)return;
        const int w=juce::jmax(1,static_cast<int>(std::floor(SonKuNativeFaceplate::designWidth*fit)));
        const int h=juce::jmax(1,static_cast<int>(std::floor(SonKuNativeFaceplate::designHeight*fit)));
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
