// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

namespace armix::native_mixer {
inline const juce::Image& browserConsoleGrain(){
    static const auto image=[]{
        // Exact approved satin grain from scripts/compose_operator_ux.py.
        // SHA256 f9513d386547cd662c01e4f6041f95423bef7c41bbfc91929ae1a85ca8a210d2.
        juce::MemoryOutputStream bytes;
        const auto encoded=
            "iVBORw0KGgoAAAANSUhEUgAAAQAAAACACAYAAADktbcKAABaJElEQVR42qWd63LkSJacPQJAsmYvs7syyWR6/3fUNBOICP1oRJbj"
            "g4MzO6JZW1dXk8lMIHAu7n78lDHGS9ImaZc0JLVSSh9jVEmjlDLGGIukcv7Tzu9vkhZJVX9+DUnr+ferpPf5/UPSS9Jxft8hqZ8/"
            "18//P/+RJJVSiqR1jHGcv7+er1XP7+v2XlZ7vcNet9if58v287O08P/G+TM6X1Pn98zvmz/3eZv2e9v538f5fYd99jHGqOfvnj+7"
            "2OeYf/a/+1zTUko73/Owe9DP93jY9wr/f9g1USlF9vvr+br681J/7pvsvfh77fbfl3t3vuY4X7/a98/XnK83r4vf78V+Z7F/Bs5G"
            "sfM27LN9Pud5TmT3b94Lf71u52Wx8yi79/N31fNMVDvDxc7VfO3Nrstm1/Gwvz/sv9sYo+M8rPbv1T7fYr/H70nFdZE9Px3Xs57P"
            "4mLnZZ7PVsYYv3CYu93EYX/2w97tYe325mcQ8Dfrb3TevP08PH4xm6RfeHj85y+vcx7gl920Q9KXvW9/T34QD3sNf+iHpDpPEQLf"
            "hgeq4hpVCyq7fc7PtbTftdn7qXbNut3o1R7s+f4abqIers+BB6SfP9v050X3QFbttT2Q+nXx37cgQfRSSrXr/Qm+5yEv/j7twBe8"
            "piyxDNz743wZXpvFgsxi9/ttP9/sATgsIPsDVnFehTPRkQiEBNLsvw+7HtX+KTiXwrVtZ8JrCLr8vcWCYEUC8a8N963jjM3XO8oY"
            "41/tAVzxoPlNaTgY/n0FGULh+wYivOxArzhEOw6iZ40vCxLp9zZccM/aK7JGOx/6eVjnz73O9+AXTZL6+b0zm1Z7qPnw7KE6GpaZ"
            "/AYPyyBvvF5B9aXw545Mxmvmr7NJ+gMHx//d/bkdY6yorNZQAXnW6TMbn9e02vXb7PdsuHcDwWCxalF4gKpdRwbCap9txXmseOiE"
            "5NTPqnM5M3XxzzL+/IuKh9uvX7F7y6AyUKkyALPKFbJ/w/WreJib/dxun8sDX8G1qeXMCPzlLM82BAj/IMPexPAseF4sj2oNEWz+"
            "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";
        if(!juce::Base64::convertFromBase64(bytes,encoded))return juce::Image{};
        return juce::ImageFileFormat::loadFrom(bytes.getData(),bytes.getDataSize());
    }();
    return image;
}
inline void drawBrowserChassis(juce::Graphics& g,juce::Rectangle<int> b){
    if(b.isEmpty())return;
    juce::Graphics::ScopedSaveState state(g);
    g.setColour(juce::Colour(0xff282b2e));g.fillRect(b);
    if(const auto& grain=browserConsoleGrain();grain.isValid()){g.setTiledImageFill(grain,b.getX(),b.getY(),1.f);g.fillRect(b);}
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
