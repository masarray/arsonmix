// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeSvgMenu.h"
#include "../NativeRibbonGlass.h"
#include "../EmbeddedInterLookAndFeel.h"

namespace armix::native_mixer {
// Compact panel chrome. Original hardware-key and fader PNGs remain
// owned by HardwareArtwork; this look only styles ordinary utility controls.
// All values are logical pixels. Dense in-grid actions are not form controls.
struct UtilityMetrics { static constexpr int action=32,field=34,dense=28,close=24; };
enum class UtilityHue { blue, green, orange, magenta, yellow, cyan };
class NativePanelLook:public NativeSvgMenuLook {
public:
    NativePanelLook(){
        setColour(juce::TextButton::buttonColourId,juce::Colour(0xff303c41));
        setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff254750));
        setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        setColour(juce::TextButton::textColourOnId,juce::Colour(0xffb7f5f8));
        setColour(juce::TableHeaderComponent::backgroundColourId,juce::Colour(0xff28363c));
        setColour(juce::TableHeaderComponent::textColourId,juce::Colour(0xffc3d4da));
        setColour(juce::TableHeaderComponent::outlineColourId,juce::Colour(0xff405058));
    }
    int getCallOutBoxBorderSize(const juce::CallOutBox&)override{return 5;}
    void drawCallOutBoxBackground(juce::CallOutBox&,juce::Graphics& g,const juce::Path& frame,juce::Image&)override{
        {
            juce::Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(frame);
            HardwareArtwork::drawPopupChassis(g,frame.getBounds().getSmallestIntegerContainer());
        }
        g.setColour(juce::Colour(0xff3b4f5c));g.strokePath(frame,juce::PathStrokeType(1.f));
    }
    // BTN-180 semantic roles: raised steel action pads versus recessed
    // LCD assignments. Latching changes colour, not geometry or depth.
    static bool ribbonFace(juce::Button& b){return bool(b.getProperties().getWithDefault("armixRibbonGlass",false));}
    struct UtilityPalette { juce::uint32 top,bottom,rim,lamp; };
    static UtilityPalette utilityPalette(UtilityHue hue) noexcept {
        switch(hue){
            case UtilityHue::green:   return {0xff317a54,0xff21563d,0xff7bf3a6,0xff23ed78};
            case UtilityHue::orange:  return {0xff925132,0xff6a3924,0xffffc089,0xffff7538};
            case UtilityHue::magenta: return {0xff884785,0xff623062,0xfff5a5ff,0xffe963f5};
            case UtilityHue::yellow:  return {0xff80652d,0xff5c491f,0xfffff09e,0xffffdc56};
            case UtilityHue::cyan:    return {0xff2a7280,0xff215363,0xff89efff,0xff27dcf4};
            case UtilityHue::blue:    break;
        }
        return {0xff315f96,0xff254675,0xff6db6ff,0xff247fff};
    }
    static bool utilityFace(const juce::Button& b){return bool(b.getProperties().getWithDefault("armixUtilityAction",false));}
    // Flat satin keys for secondary utility surfaces; do not restyle the
    // accepted mixer ribbon, SoundPad or the full MIDI manager's pad bank.
    static void paintUtilityPlate(juce::Graphics& g,juce::Rectangle<int> b){
        if(b.isEmpty())return;
        const auto r=b.toFloat();
        const auto top=static_cast<float>(b.getY()),bottom=static_cast<float>(b.getBottom());
        juce::ColourGradient fill(juce::Colour(0xff414c54),0,top,juce::Colour(0xff242d34),0,bottom,false);
        fill.addColour(.32,juce::Colour(0xff333e45));
        g.setGradientFill(fill);g.fillRect(b);
        g.setColour(juce::Colour(0x39b9cbd2));g.drawHorizontalLine(b.getY(),r.getX(),r.getRight());
        g.setColour(juce::Colour(0xca151c20));g.drawHorizontalLine(b.getBottom()-1,r.getX(),r.getRight());
    }
    static bool siliconeFace(const juce::Button& b){return bool(b.getProperties().getWithDefault("armixSilicone",false));}
    struct SiliconePaint {juce::uint32 top,mid,bottom,wall,ink;float travel,skirt;};
    static SiliconePaint siliconePaint(bool enabled,bool selected,bool hover,bool down){
        if(!enabled)return {0xffbac2c4,0xffa7b0b3,0xff9da6a9,0xff8d979c,0xff3a474d,1.f,2.f};
        if(down)return {0xffeffff9,0xffacf6e2,0xff65dabe,0xff46b29a,0xff092d26,2.f,1.f};
        if(selected)return {0xffe3fff6,0xffbaf4e4,0xff89dcc7,0xff64b6a7,0xff092d26,1.f,2.f};
        if(hover)return {0xffffffff,0xfff2f5f4,0xffe2e9e8,0xffc3cfd0,0xff192229,1.f,2.f};
        return {0xfff9faf9,0xffe8ebeb,0xffd5dadc,0xffb4bcc0,0xff192229,1.f,2.f};
    }
    static void paintSilicone(juce::Graphics& g,juce::Rectangle<float> socket,SiliconePaint p,bool focus){
        if(socket.getWidth()<9.f||socket.getHeight()<9.f)return;
        g.setColour(juce::Colour(0xff142025));g.fillRoundedRectangle(socket,5.5f);
        auto cap=socket.reduced(1.f,0.f).withTrimmedTop(p.travel).withTrimmedBottom(1.f);
        g.setColour(juce::Colour(p.wall));g.fillRoundedRectangle(cap,4.5f);
        const auto face=cap.withTrimmedBottom(p.skirt);
        juce::ColourGradient fill(juce::Colour(p.top),0,face.getY(),juce::Colour(p.bottom),0,face.getBottom(),false);
        fill.addColour(.30,juce::Colour(p.mid));fill.addColour(.92,juce::Colour(p.bottom));
        g.setGradientFill(fill);g.fillRoundedRectangle(face,4.5f);
        const auto shoulder=face.reduced(2.f,0.f).withTrimmedTop(1.f).withHeight(4.f);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(.40f),0,shoulder.getY(),
            juce::Colours::transparentWhite,0,shoulder.getBottom(),false));
        g.fillRoundedRectangle(shoulder,2.f);
        if(focus){
            const auto c=face.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0x3d008caa),c.x,c.y,
                juce::Colour(0x00008caa),face.getRight(),c.y,true));
            g.fillRoundedRectangle(face,4.5f);
        }
    }
    // Soft optical focus preserves the machined edge and accessible focus.
    static void paintFocusGlow(juce::Graphics& g,juce::Rectangle<float> face){
        if(face.isEmpty())return;
        const auto c=face.getCentre();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x399ceaff),c,
            juce::Colours::transparentBlack,c.translated(face.getWidth()*.5f,0),true));
        g.fillRoundedRectangle(face.reduced(.5f),3.f);
    }
    static bool cellFace(juce::Button& b){return bool(b.getProperties().getWithDefault("armixLcd",false));}
    static bool accent(juce::Button& b){return b.getToggleState()||bool(b.getProperties().getWithDefault("armixAccent",false));}
    static bool danger(juce::Button& b){return bool(b.getProperties().getWithDefault("armixDanger",false));}
    static void lcd(juce::Graphics& g,juce::Rectangle<float> a,juce::Colour low,juce::Colour high,juce::Colour edge){
        if(a.isEmpty())return;
        g.setGradientFill(juce::ColourGradient(low,0,a.getY(),high,0,a.getBottom(),false));g.fillRoundedRectangle(a,4.f);
        g.setColour(juce::Colour(0x99040709));g.drawHorizontalLine(int(a.getY())+1,a.getX()+4,a.getRight()-4);
        g.setColour(edge);g.drawRoundedRectangle(a,4.f,1.f);
        g.setColour(juce::Colour(0x25ffffff));g.drawHorizontalLine(int(a.getBottom()),a.getX()+4,a.getRight()-4);
    }
    static armix::ribbon_glass::DesktopKey desktopKind(const juce::Button& b){
        using Key=armix::ribbon_glass::DesktopKey;
        const auto& p=b.getProperties();
        if(bool(p.getWithDefault("armixIconOnly",false)))return Key::bank;
        if(bool(p.getWithDefault("armixOwnedDisclosureSvg",false)))
            return bool(p.getWithDefault("armixRibbonFigmaDropdown",false))?Key::figmaDropdown:Key::dropdown;
        if(bool(p.getWithDefault("armixRibbonSegment",false)))return Key::segment;
        if(bool(p.getWithDefault("armixV6Green",false)))return Key::power;
        if(bool(p.getWithDefault("armixRibbonAdd",false)))return Key::add;
        return Key::command;
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour& base,bool hover,bool down)override{
        auto area=b.getLocalBounds().toFloat().reduced(2.f);
        if(area.isEmpty())return;
        const bool enabled=b.isEnabled();
        if(utilityFace(b)){
            const bool active=enabled&&b.getToggleState(),pressed=enabled&&down,bright=enabled&&hover;
            const bool focus=enabled&&!bright&&!pressed&&b.hasKeyboardFocus(false);
            const auto hue=static_cast<UtilityHue>(int(b.getProperties().getWithDefault("armixUtilityHue",0)));
            const auto palette=utilityPalette(hue);
            const auto top=enabled?juce::Colour(palette.top).interpolatedWith(
                juce::Colour(palette.lamp),pressed?.48f:active?.30f:bright?.14f:0.f):juce::Colour(0xff32393e);
            const auto bottom=enabled?juce::Colour(palette.bottom):juce::Colour(0xff262e33);
            const auto lamp=juce::Colour(palette.lamp);
            const auto rim=enabled?juce::Colour(palette.rim).withAlpha((active||pressed)?.98f:bright?.83f:.46f):
                juce::Colour(0xff414d55);
            const auto r=b.getLocalBounds().toFloat();
            const auto face=r.withSizeKeepingCentre(r.getWidth()*(32.f/34.f),r.getHeight()*(32.f/34.f));
            if(face.getWidth()<12.f||face.getHeight()<9.f)return;
            const float radius=bool(b.getProperties().getWithDefault("armixUtilityRound",false))
                ? std::min(face.getWidth(),face.getHeight())*.5f : 6.f;
            if(active||pressed){
                // Deliberately bounded and paint-only; no recurring animation or blur.
                g.setColour(lamp.withAlpha(pressed?.36f:.24f));
                g.drawRoundedRectangle(face.expanded(.75f),radius+.75f,2.f);
            }
            juce::ColourGradient fill(top,0.f,face.getY(),bottom,0.f,face.getBottom(),false);
            if(active||pressed)fill.addColour(.38,bottom.interpolatedWith(top,.29f));
            g.setGradientFill(fill);g.fillRoundedRectangle(face,radius);
            g.setColour(rim);g.drawRoundedRectangle(face.reduced(.5f),radius-.5f,1.f);
            if(enabled){
                auto bevel=face.reduced(5.f,0.f).withTrimmedTop(2.f).withHeight(bright?3.f:2.f);
                g.setGradientFill(juce::ColourGradient(juce::Colour(palette.rim).withAlpha(bright?.26f:.12f),0.f,bevel.getY(),
                    lamp.withAlpha(0.f),0.f,bevel.getBottom(),false));
                g.fillRoundedRectangle(bevel,1.5f);
            }
            if(focus)paintFocusGlow(g,face);
            return;
        }
        if(ribbonFace(b)){
            const bool pill=bool(b.getProperties().getWithDefault("armixGlassPill",false));
            if(pill&&bool(b.getProperties().getWithDefault("armixDesktopV6",false))){
                armix::ribbon_glass::drawDesktopPill(g,b.getLocalBounds().toFloat(),desktopKind(b),
                    accent(b),enabled,hover,down,b.hasKeyboardFocus(false));
                return;
            }
            armix::ribbon_glass::drawKey(g,pill?b.getLocalBounds().toFloat().reduced(.5f):area,
                enabled,accent(b),hover,down,b.hasKeyboardFocus(false),
                juce::Colour(danger(b)?0xfff06978:0xff55d9f3),pill);
            return;
        }
        if(cellFace(b)){
            auto low=base.darker(.34f),high=base.darker(.07f);
            if(!enabled){low=low.withMultipliedSaturation(.35f);high=high.withMultipliedSaturation(.35f);}
            else if(hover){low=low.brighter(.12f);high=high.brighter(.12f);}
            lcd(g,area,low,high,juce::Colour(0xff536168));
            if(enabled&&b.hasKeyboardFocus(false))paintFocusGlow(g,area);
            return;
        }
        if(siliconeFace(b)){
            // Primary call-to-action tint is not latching evidence.
            paintSilicone(g,b.getLocalBounds().toFloat(),siliconePaint(enabled,b.getToggleState(),hover,down),
                enabled&&b.hasKeyboardFocus(false));
            return;
        }
        auto top=juce::Colour(danger(b)?0xffe8a6a6:accent(b)?0xffb7f6fa:0xffe5e8e8);
        auto mid=juce::Colour(danger(b)?0xffcc7377:accent(b)?0xff94e8ed:0xffc4cbcd);
        auto bottom=juce::Colour(danger(b)?0xffa6464e:accent(b)?0xff4da9b7:0xff939da0);
        auto edge=juce::Colour(danger(b)?0xffb75c63:accent(b)?0xff3b9caa:0xff768184);
        if(!enabled){top=juce::Colour(0xff62686b);mid=juce::Colour(0xff565d60);bottom=juce::Colour(0xff464d50);edge=juce::Colour(0xff494f53);}
        else if(hover&&!down){top=top.brighter(.035f);mid=mid.brighter(.035f);}
        if(down&&enabled)area.translate(0,1);
        g.setColour(juce::Colour(0x99000000));g.fillRoundedRectangle(area.translated(0,1),4.f);
        juce::ColourGradient face(top,0,area.getY(),bottom,0,area.getBottom(),false);face.addColour(.19,mid);
        if(down&&enabled){face=juce::ColourGradient(mid.darker(.12f),0,area.getY(),bottom,0,area.getBottom(),false);}
        g.setGradientFill(face);g.fillRoundedRectangle(area,4.f);
        g.setColour(edge);g.drawRoundedRectangle(area,4.f,1.f);
        g.setColour(juce::Colour(0x55ffffff));g.drawHorizontalLine(int(area.getY())+1,area.getX()+4,area.getRight()-4);
        g.setColour(juce::Colour(0x55000000));g.drawHorizontalLine(int(area.getBottom())-1,area.getX()+4,area.getRight()-4);
        if(enabled&&b.hasKeyboardFocus(false))paintFocusGlow(g,area);
    }
    juce::Font getTextButtonFont(juce::TextButton& b,int height)override{
        if(ribbonFace(b))return armix::ui::EmbeddedInterLookAndFeel::mixerHeaderCaption();
        return juce::Font(juce::FontOptions(juce::jlimit(10.f,12.f,float(height)*.42f),cellFace(b)?juce::Font::plain:juce::Font::bold));
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool down)override{
        if(bool(b.getProperties().getWithDefault("armixIconOnly",false)) ||
           bool(b.getProperties().getWithDefault("armixOwnsButtonCaption",false)))return;
        if(utilityFace(b)){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
            g.setColour(juce::Colour(b.isEnabled()?0xfff2f8ff:0xff9baab1));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(5,1).translated(0,b.isEnabled()&&down?1:0),
                juce::Justification::centred,1,.82f);
            return;
        }
        const bool pill=bool(b.getProperties().getWithDefault("armixGlassPill",false));
        g.setFont(getTextButtonFont(b,b.getHeight()));
        if(siliconeFace(b)&&!cellFace(b)&&!ribbonFace(b)){
            const auto p=siliconePaint(b.isEnabled(),b.getToggleState(),false,down);
            g.setColour(juce::Colour(p.ink));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(5,0).withTrimmedBottom(1).translated(0,int(p.travel)-1),
                juce::Justification::centred,1,.75f);
            return;
        }
        const auto ink=ribbonFace(b)?juce::Colour(!b.isEnabled()?0xff788893:danger(b)?0xfff3b1b7:accent(b)?0xffb5edfa:0xffe0edf1):
            cellFace(b)?b.findColour(juce::TextButton::textColourOffId):juce::Colour(!b.isEnabled()?0xffa2aaae:danger(b)?0xff32151e:accent(b)?0xff09252a:0xff172229);
        g.setColour(cellFace(b)&&!b.isEnabled()?ink.withMultipliedAlpha(.65f):ink);
        auto a=b.getLocalBounds().reduced(ribbonFace(b)?9:5,2);if(down&&b.isEnabled()&&!cellFace(b)&&!ribbonFace(b))a.translate(0,1);
        if(bool(b.getProperties().getWithDefault("armixOwnedDisclosureSvg",false))){
            // RibbonCommand owns the only chevron, anchored at a fixed right inset.
            a=b.getLocalBounds().withTrimmedLeft(8).withTrimmedRight(26);
        }else if(bool(b.getProperties().getWithDefault("armixRibbonIconLeading",false))){
            a=b.getLocalBounds().withTrimmedLeft(26).withTrimmedRight(5);
        }else if(bool(b.getProperties().getWithDefault("armixMidiIndicator",false))){
            a=b.getLocalBounds().withTrimmedLeft(15).withTrimmedRight(5);
        }else if(bool(b.getProperties().getWithDefault("armixRibbonIconTrailing",false))){
            a=b.getLocalBounds().withTrimmedLeft(5).withTrimmedRight(21);
        }else if(bool(b.getProperties().getWithDefault("armixDropdown",false))){
            if(pill){
                a=a.reduced(12,0); // equal insets keep the caption optically centred
            }else{
                auto arrow=a.removeFromRight(13).toFloat();chevron(g,arrow.getCentre(),ink);
            }
        }
        if(bool(b.getProperties().getWithDefault("armixDesktopV6",false)))
            a.translate(0,armix::ribbon_glass::desktopKeyTravel(desktopKind(b),b.isEnabled(),down));
        g.drawFittedText(b.getButtonText(),a,juce::Justification::centred,1,.75f);
    }
    static void chevron(juce::Graphics& g,juce::Point<float> c,juce::Colour ink){
        juce::Path p;p.startNewSubPath(c.x-3,c.y-1.5f);p.lineTo(c.x,c.y+1.5f);p.lineTo(c.x+3,c.y-1.5f);
        g.setColour(ink);g.strokePath(p,juce::PathStrokeType(1.2f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& b)override{
        auto a=juce::Rectangle<float>(0,0,float(w),float(h)).reduced(1.f);
        const bool open=b.isPopupActive(),focus=b.hasKeyboardFocus(true);
        lcd(g,a,juce::Colour(0xff111c23),juce::Colour(0xff1d2d36),
            juce::Colour(b.isEnabled()&&(open||focus)?0xff73b5c5:0xff596f7a));
        if(b.isEnabled()&&(open||focus))paintFocusGlow(g,a);
        chevron(g,{float(w)-12,float(h)/2},juce::Colour(b.isEnabled()?0xffa9bdc5:0xff65757b));
    }
    juce::Font getComboBoxFont(juce::ComboBox&)override{return armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f);}
    void positionComboBoxText(juce::ComboBox& b,juce::Label& l)override{
        l.setBounds(8,1,juce::jmax(0,b.getWidth()-30),juce::jmax(0,b.getHeight()-2));l.setFont(getComboBoxFont(b));l.setJustificationType(juce::Justification::centredLeft);
    }
    void fillTextEditorBackground(juce::Graphics& g,int w,int h,juce::TextEditor&)override{
        lcd(g,juce::Rectangle<float>(0,0,float(w),float(h)).reduced(1.f),juce::Colour(0xff11191e),juce::Colour(0xff1b2429),juce::Colour(0xff536168));
    }
    void drawTextEditorOutline(juce::Graphics& g,int w,int h,juce::TextEditor& b)override{
        if(b.isEnabled()&&b.hasKeyboardFocus(true))paintFocusGlow(g,juce::Rectangle<float>(0,0,float(w),float(h)).reduced(1.f));
    }
    // Only the FX rack uses this compact thumb; other lists keep their
    // native scrollbar appearance and dimensions.
    int getMinimumScrollbarThumbSize(juce::ScrollBar& bar)override{
        return bool(bar.getProperties().getWithDefault("armixRackScroll",false))?18:juce::LookAndFeel_V4::getMinimumScrollbarThumbSize(bar);
    }
    void drawScrollbar(juce::Graphics& g,juce::ScrollBar& bar,int x,int y,int width,int height,
                       bool vertical,int start,int size,bool over,bool down)override{
        if(!vertical||!bool(bar.getProperties().getWithDefault("armixRackScroll",false))){
            juce::LookAndFeel_V4::drawScrollbar(g,bar,x,y,width,height,vertical,start,size,over,down);return;
        }
        const bool active=over||down||bar.hasKeyboardFocus(false);
        const auto track=juce::Rectangle<float>(float(x),float(y),float(width),float(height));
        const auto rail=track.withSizeKeepingCentre(active?6.f:3.f,track.getHeight());
        g.setColour(juce::Colour(active?0xff080e11:0xff202a2e));g.fillRoundedRectangle(rail,rail.getWidth()*.5f);
        if(size<=0)return;
        auto thumb=juce::Rectangle<float>(track.getCentreX()-(active?3.f:2.f),float(start),active?6.f:4.f,float(size)).getIntersection(track);
        if(thumb.isEmpty())return;
        juce::ColourGradient sheen(juce::Colour(down?0xffb4eef1:active?0xffc0d4da:0xff82979e),thumb.getX(),0,
                                   juce::Colour(down?0xff539ea9:active?0xff718a92:0xff566a72),thumb.getRight(),0,false);
        g.setGradientFill(sheen);g.fillRoundedRectangle(thumb,thumb.getWidth()*.5f);
        if(active){g.setColour(juce::Colour(0x55ffffff));g.drawRoundedRectangle(thumb.reduced(.5f),thumb.getWidth()*.5f,1.f);}
    }
    void drawTableHeaderBackground(juce::Graphics& g,juce::TableHeaderComponent& header)override{
        auto a=header.getLocalBounds();g.setGradientFill(juce::ColourGradient(juce::Colour(0xff53595d),0,0,juce::Colour(0xff373e42),0,float(a.getHeight()),false));g.fillRect(a);
        g.setColour(juce::Colour(0xff242a2e));g.drawHorizontalLine(a.getBottom()-1,0,float(a.getWidth()));
    }
};
inline void panelUtilityAction(juce::Button& b,bool enabled=true){b.getProperties().set("armixUtilityAction",enabled);}
// Shared hit-box/paint policy for small popup buttons. Lucide geometry is
// kept in logical 24 units; cache the star path rather than parsing per row.
enum class PopupGlyph { previous, next, star, ban };
inline void paintPopupGlyph(juce::Graphics& g,PopupGlyph glyph,juce::Rectangle<float> area,juce::Colour ink,bool filled=false,float maxSize=16.f){
    const float size=std::min({area.getWidth(),area.getHeight(),maxSize});
    if(size<=0.f)return;
    area=area.withSizeKeepingCentre(size,size);
    const auto map=juce::AffineTransform::scale(size/24.f).translated(area.getX(),area.getY());
    static const auto star=juce::Drawable::parseSVGPath(
        "M11.525 2.295a.53.53 0 0 1 .95 0l2.31 4.679a2.123 2.123 0 0 0 1.595 1.16l5.166.756a.53.53 0 0 1 .294.904l-3.736 3.638a2.123 2.123 0 0 0-.611 1.878l.882 5.14a.53.53 0 0 1-.771.56l-4.618-2.428a2.122 2.122 0 0 0-1.973 0L6.396 21.01a.53.53 0 0 1-.77-.56l.881-5.139a2.122 2.122 0 0 0-.611-1.879L2.16 9.795a.53.53 0 0 1 .294-.906l5.165-.755a2.122 2.122 0 0 0 1.597-1.16z");
    g.setColour(ink);
    const juce::PathStrokeType stroke(2.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded);
    if(glyph==PopupGlyph::star){
        if(filled)g.fillPath(star,map);
        g.strokePath(star,stroke,map);return;
    }
    juce::Path path;
    if(glyph==PopupGlyph::ban){path.addEllipse(2.f,2.f,20.f,20.f);path.startNewSubPath(4.929f,4.929f);path.lineTo(19.071f,19.071f);}
    else{
        const bool previous=glyph==PopupGlyph::previous;
        path.startNewSubPath(previous?15.f:9.f,6.f);
        path.lineTo(previous?9.f:15.f,12.f);path.lineTo(previous?15.f:9.f,18.f);
    }
    g.strokePath(path,stroke,map);
}
class PopupGlyphButton final:public juce::TextButton{
public:
    PopupGlyphButton(PopupGlyph kind,const juce::String& title):juce::TextButton(title),glyph(kind){
        panelUtilityAction(*this);getProperties().set("armixUtilityRound",true);
    }
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        getLookAndFeel().drawButtonBackground(g,*this,findColour(buttonColourId),hover,down);
        const auto accent=getToggleState()?glyph==PopupGlyph::star?0xffffdd75:0xffffa79c:0xffd9f0fa;
        paintPopupGlyph(g,glyph,getLocalBounds().toFloat(),juce::Colour(isEnabled()?accent:0xff78919e),getToggleState());
    }
private: PopupGlyph glyph;
};
inline void panelCenteredSearch(juce::TextEditor& editor){
    editor.setMultiLine(false,false);
    editor.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f));
    editor.setIndents(6,0);
    editor.setJustification(juce::Justification::centredLeft);
}
inline void panelUtilityHue(juce::Button& b,UtilityHue hue){b.getProperties().set("armixUtilityHue",static_cast<int>(hue));}
inline void panelSilicone(juce::Button& b){b.getProperties().set("armixSilicone",true);}
inline void panelRibbonGlass(juce::Button& b){b.getProperties().set("armixRibbonGlass",true);}
inline void panelPrimary(juce::Button& b){b.getProperties().set("armixAccent",true);}
inline void panelDanger(juce::Button& b){b.getProperties().set("armixDanger",true);}
inline void panelLcd(juce::Button& b,bool dropdown=false){b.getProperties().set("armixLcd",true);b.getProperties().set("armixDropdown",dropdown);}
inline void panelTab(juce::TextButton& b,bool selected){
    b.setToggleState(selected,juce::dontSendNotification);
}
inline void fitTableColumns(juce::TableListBox& table,int count,int firstWidth,int minimum){
    if(count<1)return;
    auto& header=table.getHeader();
    const int usable=juce::jmax(0,table.getWidth()-18); // reserve scrollbar
    const int first=juce::jmin(firstWidth,juce::jmax(100,usable/4));
    header.setColumnWidth(1,first);
    const int remaining=juce::jmax(0,usable-first);
    for(int i=0;i<count;++i)header.setColumnWidth(i+2,juce::jmax(minimum,remaining/count+(i<remaining%count?1:0)));
}
}
