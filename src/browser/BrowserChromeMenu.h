// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

namespace armix::native_mixer {
inline const juce::Image& browserConsoleGrain(){
    static const auto image=[]{
        juce::Image tile(juce::Image::RGB,256,128,false);
        juce::Image::BitmapData pixels(tile,juce::Image::BitmapData::writeOnly);
        std::uint32_t seed=0x197bcd81u;
        for(int y=0;y<128;++y){
            seed=seed*1664525u+1013904223u;
            const int row=37+int((seed>>24)&15);
            for(int x=0;x<256;++x){
                seed=seed*1664525u+1013904223u;
                const auto v=juce::uint8(row+int((seed>>28)&3));
                pixels.setPixelColour(x,y,juce::Colour(v,v,v));
            }
        }
        return tile;
    }();
    return image;
}
inline void drawBrowserChassis(juce::Graphics& g,juce::Rectangle<int> b){
    if(b.isEmpty())return;
    juce::Graphics::ScopedSaveState state(g);
    g.setColour(juce::Colour(0xff282b2e));g.fillRect(b);
    g.setTiledImageFill(browserConsoleGrain(),b.getX(),b.getY(),1.f);g.fillRect(b);
    juce::ColourGradient tint(juce::Colour(0xe0232629),0,float(b.getY()),juce::Colour(0xdd26292c),0,float(b.getBottom()),false);
    tint.addColour(.14,juce::Colour(0xd9292c2f));tint.addColour(.90,juce::Colour(0xd9292c2f));
    g.setGradientFill(tint);g.fillRect(b);
}

// App-owned overlay skin: Figma 118:1261 / 125:1269. At every width keep
// the authored corner radii and row insets; never stretch a screenshot.
// JUCE still supplies popup placement, keyboard, focus, and accessibility.
class BrowserChromeMenu : public juce::LookAndFeel_V4 {
public:
    static constexpr juce::uint32 body=0xff161b1f,row=0xff1a2024,lit=0xff294757;
    explicit BrowserChromeMenu(bool routing=false):routingMetal(routing){
        setColour(juce::PopupMenu::backgroundColourId,juce::Colour(body));
        setColour(juce::PopupMenu::textColourId,juce::Colour(0xffd1e3ed));
        setColour(juce::PopupMenu::headerTextColourId,juce::Colour(0xffd1e8f2));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(lit));
        setColour(juce::PopupMenu::highlightedTextColourId,juce::Colour(0xffe7f6fa));
    }
    int getPopupMenuBorderSize() override{return routingMetal?7:5;}
    juce::Font getPopupMenuFont() override{return juce::Font(juce::FontOptions(11.f));}
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int standard,int& w,int& h) override{
        h=separator?7:juce::jmax(routingMetal?29:27,standard);
        w=separator?0:juce::jmax(routingMetal?220:138,juce::roundToInt(juce::TextLayout::getStringWidth(getPopupMenuFont(),text))+(routingMetal?38:66));
    }
    void drawPopupMenuBackground(juce::Graphics& g,int w,int h) override{
        const juce::Rectangle<float> shell(.5f,.5f,float(w)-1.f,float(h)-1.f);
        g.fillAll(juce::Colour(0xff101519));
        {
            juce::Graphics::ScopedSaveState clip(g);
            juce::Path edge;edge.addRoundedRectangle(shell,4.f);g.reduceClipRegion(edge);
            if(routingMetal){
                juce::ColourGradient metal(juce::Colour(0xff45494d),0,0,juce::Colour(0xff292e32),0,float(h),false);
                g.setGradientFill(metal);g.fillRect(0,0,w,h);
                const auto& grain=browserConsoleGrain();
                if(grain.isValid()){g.setTiledImageFill(grain,0,0,.42f);g.fillRect(0,0,w,h);}
            }else drawBrowserChassis(g,{0,0,w,h});
        }
        g.setColour(juce::Colour(routingMetal?0xff797f83:0xff3b4f5c));g.drawRoundedRectangle(shell,routingMetal?5.f:4.f,1.f);
    }
    void drawPopupMenuSectionHeader(juce::Graphics& g,const juce::Rectangle<int>& a,const juce::String& section) override{
        g.setColour(juce::Colour(0xffd1e8f2));g.setFont(getPopupMenuFont());
        g.drawFittedText(section,a.reduced(8,0),juce::Justification::centredLeft,1,.76f);
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& a,bool separator,
        bool active,bool hover,bool ticked,bool submenu,const juce::String& text,
        const juce::String& shortcut,const juce::Drawable* icon,const juce::Colour* custom) override{
        if(separator){
            g.setColour(juce::Colour(0xff303f46));
            g.drawHorizontalLine(a.getCentreY(),float(a.getX()+4),float(a.getRight()-4));
            return;
        }
        g.setColour(juce::Colour(routingMetal?(active&&hover?0xff384b51:0xff253035):(active&&(hover||ticked)?lit:row)));
        g.fillRoundedRectangle(a.toFloat().reduced(0,.5f),routingMetal?3.f:2.f);
        if(routingMetal&&active&&ticked){
            g.setColour(juce::Colour(0xff8ec5d0));g.fillRoundedRectangle(a.toFloat().withWidth(2.f).reduced(0,5.f),1.f);
        }
        auto label=a.reduced(8,0);
        const auto ink=(custom?*custom:juce::Colour(0xffd1e3ed)).withMultipliedAlpha(active?1.f:.52f);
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
        g.drawFittedText(text,label,juce::Justification::centredLeft,1,.76f);
    }
    void drawPopupMenuUpDownArrow(juce::Graphics& g,int w,int h,bool up) override{
        g.setColour(juce::Colour(body));g.fillRect(1,0,w-2,h);
        chevron(g,{float(w)*.5f,float(h)*.5f},juce::Colour(0xffa9c6d1),up?juce::MathConstants<float>::pi:0.f);
    }
private:
    bool routingMetal=false;
    static void stroke(juce::Graphics& g,const juce::Path& p,juce::AffineTransform t,juce::Colour ink){
        g.setColour(ink);g.strokePath(p,juce::PathStrokeType(1.1f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded),t);
    }
    static void chevron(juce::Graphics& g,juce::Point<float> at,juce::Colour ink,float rotation){
        // Exact path from Figma ribbon disclosure SVG, shared direction conventions.
        static const auto mark=juce::Drawable::parseSVGPath("M1 1.5 L4 4.3 L7 1.5");
        stroke(g,mark,juce::AffineTransform::translation(-4,-3).rotated(rotation).translated(at.x,at.y),ink);
    }
};

} // namespace armix::native_mixer
