// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"

namespace armix::native_mixer {
// App-owned overlay skin: Figma 118:1261 / 125:1269. At every width keep
// the authored corner radii and row insets; never stretch a screenshot.
// JUCE still supplies popup placement, keyboard, focus, and accessibility.
class NativeSvgMenuLook : public juce::LookAndFeel_V4 {
public:
    static constexpr juce::uint32 body=0xff161b1f,row=0xff1a2024,lit=0xff294757;
    enum class Face { utility, routing, application, applicationFlyout, contextSingle, contextRack };
    explicit NativeSvgMenuLook(Face face=Face::utility)
        :routingMetal(face==Face::routing),application(face==Face::application||face==Face::applicationFlyout),
         flyout(face==Face::applicationFlyout),contextWidth(face==Face::contextSingle?148:face==Face::contextRack?184:0),
         transparentContext(contextWidth!=0&&juce::Desktop::canUseSemiTransparentWindows()){
        // JUCE MenuWindow uses backgroundColourId to choose the peer opacity.
        // An opaque ID makes JUCE fill the peer white BEFORE our rounded paint.
        setColour(juce::PopupMenu::backgroundColourId,
            transparentContext?juce::Colours::transparentBlack:juce::Colour(body));
        setColour(juce::PopupMenu::textColourId,juce::Colour(0xffd1e3ed));
        setColour(juce::PopupMenu::headerTextColourId,juce::Colour(0xffd1e8f2));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(lit));
        setColour(juce::PopupMenu::highlightedTextColourId,juce::Colour(0xffe7f6fa));
    }
    int getPopupMenuBorderSize() override{return contextWidth?4:routingMetal?7:5;}
    std::unique_ptr<juce::DropShadower> createDropShadowerForComponent(juce::Component& component) override{
        if(contextWidth){
            // Let the peer own one drop shadow; no extra painted shadow,
            // oversized hit area, clipping, or desktop placement override.
            return std::make_unique<juce::DropShadower>(
                juce::DropShadow(juce::Colours::black.withAlpha(.36f),7,{0,5}));
        }
        return juce::LookAndFeel_V4::createDropShadowerForComponent(component);
    }
    void preparePopupMenuWindow(juce::Component& popup) override{
        juce::LookAndFeel_V4::preparePopupMenuWindow(popup);
        if(contextWidth){
            static ContextPressFeedback feedback;
            popup.addMouseListener(&feedback,true);
        }
    }
    // CSS 12px is an em size; FontOptions(12) instead specifies JUCE's full
    // ascent + descent, shrinking the visible glyphs. Use the embedded Inter em.
    juce::Font getPopupMenuFont() override{
        if(contextWidth) return armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f);
        return armix::ui::EmbeddedInterLookAndFeel::cssSize(application?12.f:14.f);
    }
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int standard,int& w,int& h) override{
        if(contextWidth){
            // Figma 950:13825: 148×37 one-row face; long captions widen menus.
            h=separator?6:29;
            w=separator?0:juce::jmax(contextWidth-2*getPopupMenuBorderSize(),
                juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),text))+52);
            return;
        }
        if(application){
            h=separator?7:juce::jmax(29,standard);
            const auto floor=(flyout?244:224)-2*getPopupMenuBorderSize();
            w=separator?0:juce::jmax(floor,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),text))+52);
            return;
        }
        h=separator?7:juce::jmax(routingMetal?36:34,standard);
        w=separator?0:juce::jmax(routingMetal?220:138,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),text))+(routingMetal?38:66));
    }
    void drawPopupMenuBackground(juce::Graphics& g,int w,int h) override{
        const juce::Rectangle<float> shell(.5f,.5f,float(w)-1.f,float(h)-1.f);
        if(contextWidth){
            // A non-composited fallback still paints every corner dark.
            if(!transparentContext)g.fillAll(juce::Colour(0xff171f24));
            g.setColour(juce::Colour(0xff171f24));
            g.fillRoundedRectangle(shell,6.f);
            return;
        }
        g.fillAll(juce::Colour(0xff101519));
        {
            juce::Graphics::ScopedSaveState clip(g);
            juce::Path edge;edge.addRoundedRectangle(shell,4.f);g.reduceClipRegion(edge);
            if(application){
                // Assembled WebView #moreTools uses the shared brushed chassis.
                g.setColour(juce::Colour(0xff303336));g.fillRect(0,0,w,h);
                const auto& grain=HardwareArtwork::sharedConsoleGrain();
                if(grain.isValid()){g.setTiledImageFill(grain,0,0,.40f);g.fillRect(0,0,w,h);}
                juce::ColourGradient metal(juce::Colour(0xc735383b),0,0,juce::Colour(0xd9282b2e),0,float(h),false);
                metal.addColour(.4,juce::Colour(0xcf2e3134));
                g.setGradientFill(metal);g.fillRect(0,0,w,h);
            }else if(routingMetal){
                juce::ColourGradient metal(juce::Colour(0xff45494d),0,0,juce::Colour(0xff292e32),0,float(h),false);
                g.setGradientFill(metal);g.fillRect(0,0,w,h);
                const auto& grain=HardwareArtwork::sharedConsoleGrain();
                if(grain.isValid()){g.setTiledImageFill(grain,0,0,.42f);g.fillRect(0,0,w,h);}
            }else HardwareArtwork::drawPopupChassis(g,{0,0,w,h});
        }
        g.setColour(juce::Colour(application?(flyout?0xff53575a:0xff526977):routingMetal?0xff797f83:0xff3b4f5c));
        g.drawRoundedRectangle(shell,(application||routingMetal)?5.f:4.f,1.f);
    }
    void drawPopupMenuSectionHeader(juce::Graphics& g,const juce::Rectangle<int>& a,const juce::String& section) override{
        g.setColour(juce::Colour(application?0xff9fb5c1:0xffd1e8f2));
        g.setFont(application?armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f):getPopupMenuFont());
        g.drawFittedText(section,a.reduced(8,0),juce::Justification::centredLeft,1,application?1.f:.9f);
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& a,bool separator,
        bool active,bool hover,bool ticked,bool submenu,const juce::String& text,
        const juce::String& shortcut,const juce::Drawable* icon,const juce::Colour* custom) override{
        if(separator){
            g.setColour(juce::Colour(0xff303f46));
            g.drawHorizontalLine(a.getCentreY(),float(a.getX()+4),float(a.getRight()-4));
            return;
        }
        const bool contextDown=contextWidth&&active&&hover&&juce::ModifierKeys::currentModifiers.isLeftButtonDown();
        if(contextWidth){
            if(active&&(hover||ticked)){
                g.setColour(juce::Colour(contextDown?0xff203943:0xff27434f));
                g.fillRoundedRectangle(a.toFloat(),3.f);
            }
        }else if(application){
            if(active&&(hover||ticked)){
                const auto face=a.toFloat().reduced(0,.5f);
                g.setColour(juce::Colour(0xff2a4858));g.fillRoundedRectangle(face,3.f);
                g.setColour(juce::Colour(0xff3b687b));g.drawRoundedRectangle(face.reduced(.5f),2.5f,1.f);
            }
        }else{
            g.setColour(juce::Colour(routingMetal?(active&&hover?0xff384b51:0xff253035):(active&&(hover||ticked)?lit:row)));
            g.fillRoundedRectangle(a.toFloat().reduced(0,.5f),routingMetal?3.f:2.f);
        }
        if(routingMetal&&active&&ticked){
            g.setColour(juce::Colour(0xff8ec5d0));g.fillRoundedRectangle(a.toFloat().withWidth(2.f).reduced(0,5.f),1.f);
        }
        auto label=a.reduced(contextWidth?10:8,0);
        const auto ink=contextWidth&&!custom?juce::Colour(!active?0xff8a9ba4:
            contextDown?0xffc9e7f1:hover?0xffedf7fc:0xffd9e5eb):
            (custom?*custom:juce::Colour(application?(active&&hover?0xffeffaff:0xffdce9ef):0xffd1e3ed))
                .withMultipliedAlpha(active?1.f:(application?.45f:.52f));
        if(icon){
            icon->drawWithin(g,label.removeFromLeft(18).toFloat().reduced(2),juce::RectanglePlacement::centred,active?1.f:.52f);
            label.removeFromLeft(3);
        }
        if(submenu)chevron(g,label.removeFromRight(14).toFloat().getCentre(),ink,-juce::MathConstants<float>::halfPi);
        if(ticked){
            const auto at=label.removeFromRight(15).toFloat().getCentre();
            // Lucide check, 24-unit viewBox.
            static const auto mark=juce::Drawable::parseSVGPath("M20 6 L9 17 L4 12");
            stroke(g,mark,juce::AffineTransform::translation(-12,-12).scaled(.48f).translated(at.x,at.y),ink);
        }
        g.setColour(ink);g.setFont(getPopupMenuFont());
        if(shortcut.isNotEmpty()){
            const auto width=juce::jmin(label.getWidth()/2,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),shortcut))+8);
            g.drawFittedText(shortcut,label.removeFromRight(width),juce::Justification::centredRight,1,.76f);
            label.removeFromRight(4);
        }
        g.drawFittedText(text,label,juce::Justification::centredLeft,1,application?1.f:.9f);
    }
    void drawPopupMenuUpDownArrow(juce::Graphics& g,int w,int h,bool up) override{
        g.setColour(juce::Colour(body));g.fillRect(1,0,w-2,h);
        chevron(g,{float(w)*.5f,float(h)*.5f},juce::Colour(0xffa9c6d1),up?juce::MathConstants<float>::pi:0.f);
    }
private:
    const bool routingMetal,application,flyout;
    const int contextWidth;
    const bool transparentContext;
    struct ContextPressFeedback final:juce::MouseListener {
        // Stock JUCE repaints on highlight changes, not down/up within one
        // highlighted row. Invalidate the event target only and never fire
        // or consume the click; JUCE still owns release/keyboard selection.
        void mouseDown(const juce::MouseEvent& event) override {refresh(event);}
        void mouseUp(const juce::MouseEvent& event) override {refresh(event);}
    private:
        static void refresh(const juce::MouseEvent& event){
            if(event.eventComponent!=nullptr)event.eventComponent->repaint();
        }
    };
protected:
    static void stroke(juce::Graphics& g,const juce::Path& p,juce::AffineTransform t,juce::Colour ink){
        g.setColour(ink);g.strokePath(p,juce::PathStrokeType(1.1f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded),t);
    }
    static void chevron(juce::Graphics& g,juce::Point<float> at,juce::Colour ink,float rotation){
        // Exact path from Figma ribbon disclosure SVG, shared direction conventions.
        static const auto mark=juce::Drawable::parseSVGPath("M1 1.5 L4 4.3 L7 1.5");
        stroke(g,mark,juce::AffineTransform::translation(-4,-3).rotated(rotation).translated(at.x,at.y),ink);
    }
};
// Device picker: reuse the mixer context-menu glass and embedded Inter.
// JUCE retains native placement, scrolling, keyboard selection and menu IDs.
class StripRouteSvgMenuLook final : public NativeSvgMenuLook {
public:
    static constexpr int gutter=6,rowHeight=26;
    static constexpr juce::uint32 plateTop=0xff1d272d,plateBottom=0xff171f24,
        edge=0xff425761,sectionInk=0xffa4bbc5,accent=0xff8fdbdf,hoverFace=0xff27434f,
        selectedFace=0xff20353d;
    StripRouteSvgMenuLook(){
        if(roundedPeer)setColour(juce::PopupMenu::backgroundColourId,juce::Colours::transparentBlack);
    }
    int getPopupMenuBorderSize()override{return gutter;}
    juce::Font getPopupMenuFont()override{return armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f);}
    std::unique_ptr<juce::DropShadower> createDropShadowerForComponent(juce::Component&)override{
        return std::make_unique<juce::DropShadower>(
            juce::DropShadow(juce::Colours::black.withAlpha(.36f),7,{0,5}));
    }
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int,int& w,int& h)override{
        h=separator?7:rowHeight;
        w=separator?0:juce::jlimit(216,408,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),text))+52);
    }
    void getIdealPopupMenuSectionHeaderSizeWithOptions(const juce::String& text,int,int& w,int& h,
                                                        const juce::PopupMenu::Options&)override{
        const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true);
        w=juce::jlimit(216,408,juce::roundToInt(juce::TextLayout::getStringWidth(font,text))+30);
        h=23;
    }
    void drawPopupMenuBackground(juce::Graphics& g,int w,int h)override{
        if(w<4||h<4)return;
        if(!roundedPeer)g.fillAll(juce::Colour(plateBottom));
        const auto shell=juce::Rectangle<float>(0.f,0.f,float(w),float(h)).reduced(1.f);
        const auto radius=juce::jmin(8.f,shell.getHeight()*.5f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(plateTop),0,shell.getY(),
            juce::Colour(plateBottom),0,shell.getBottom(),false));
        g.fillRoundedRectangle(shell,radius);
        g.setColour(juce::Colour(edge));g.drawRoundedRectangle(shell.reduced(.5f),radius-.5f,1.f);
    }
    void drawPopupMenuSectionHeader(juce::Graphics& g,const juce::Rectangle<int>& a,
                                    const juce::String& text)override{
        // JUCE already insets custom header children by the popup gutter.
        const auto b=a.reduced(4,0);
        g.setColour(juce::Colour(sectionInk));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
        g.drawFittedText(text,b.withTrimmedBottom(2),juce::Justification::centredLeft,1,1.f);
        g.setColour(juce::Colour(0xff2d414a));
        g.drawHorizontalLine(b.getBottom()-1,float(b.getX()),float(b.getRight()));
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& a,bool separator,
        bool active,bool hover,bool ticked,bool submenu,const juce::String& text,
        const juce::String& shortcut,const juce::Drawable* icon,const juce::Colour* custom)override{
        if(separator){
            g.setColour(juce::Colour(0xff2d414a));
            g.drawHorizontalLine(a.getCentreY(),float(a.getX()+10),float(a.getRight()-10));return;
        }
        const auto shape=a.toFloat().reduced(2.f,1.f);
        if((active&&hover)||ticked){
            g.setColour(juce::Colour(active&&hover?hoverFace:selectedFace));
            g.fillRoundedRectangle(shape,4.f);
        }
        auto label=a.reduced(10,0);
        auto actions=label.removeFromRight(submenu&&ticked?34:18);
        const auto ink=custom?custom->withMultipliedAlpha(active?1.f:.56f):
            juce::Colour(active?0xffedf5f7:ticked?0xffc4d8dc:0xff8a9da6);
        if(submenu)chevron(g,actions.removeFromRight(16).toFloat().getCentre(),ink,-juce::MathConstants<float>::halfPi);
        if(ticked){
            const auto at=actions.toFloat().getCentre();
            static const auto mark=juce::Drawable::parseSVGPath("M20 6 L9 17 L4 12");
            stroke(g,mark,juce::AffineTransform::translation(-12,-12).scaled(.48f).translated(at.x,at.y),
                   juce::Colour(accent));
        }
        if(icon){
            icon->drawWithin(g,label.removeFromLeft(18).toFloat().reduced(2.f),
                juce::RectanglePlacement::centred,active?1.f:.55f);
            label.removeFromLeft(3);
        }
        g.setFont(getPopupMenuFont());g.setColour(ink);
        if(shortcut.isNotEmpty()){
            const int width=juce::jmin(label.getWidth()/2,
                juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),shortcut))+6);
            g.drawFittedText(shortcut,label.removeFromRight(width),juce::Justification::centredRight,1,1.f);
        }
        g.drawFittedText(text,label,juce::Justification::centredLeft,1,1.f);
    }
    void drawPopupMenuUpDownArrow(juce::Graphics& g,int w,int h,bool up)override{
        // JUCE paints this after the rows. Never cover the chassis border.
        if(w<=2*gutter||h<=6)return;
        const auto zone=juce::Rectangle<float>(float(gutter),3.f,float(w-2*gutter),float(h)-6.f);
        g.setColour(juce::Colour(up?plateTop:plateBottom));g.fillRoundedRectangle(zone,4.f);
        chevron(g,zone.getCentre(),juce::Colour(accent),up?juce::MathConstants<float>::pi:0.f);
    }
private:
    const bool roundedPeer=juce::Desktop::canUseSemiTransparentWindows();
};
inline juce::PopupMenu makeStripRouteSvgMenu(){
    static StripRouteSvgMenuLook look;
    juce::PopupMenu menu;menu.setLookAndFeel(&look);return menu;
}
inline juce::PopupMenu makeMixerSvgMenu(){
    // The menu may outlive its view during asynchronous dismissal.
    static NativeSvgMenuLook look;
    juce::PopupMenu menu;menu.setLookAndFeel(&look);return menu;
}
inline juce::PopupMenu makeContextSvgMenu(bool rack=false){
    static NativeSvgMenuLook single(NativeSvgMenuLook::Face::contextSingle),
                             multi(NativeSvgMenuLook::Face::contextRack);
    juce::PopupMenu menu;menu.setLookAndFeel(rack?&multi:&single);return menu;
}
inline juce::PopupMenu makeRoutingSvgMenu(){
    static NativeSvgMenuLook look(NativeSvgMenuLook::Face::routing);
    juce::PopupMenu menu;menu.setLookAndFeel(&look);return menu;
}
inline juce::PopupMenu makeApplicationSvgMenu(bool subMenu=false){
    static NativeSvgMenuLook root(NativeSvgMenuLook::Face::application),
                             flyout(NativeSvgMenuLook::Face::applicationFlyout);
    juce::PopupMenu menu;menu.setLookAndFeel(subMenu?&flyout:&root);return menu;
}

}
