// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <NativeLegacyHarmonyArtwork.h>
#include <cmath>
#include <initializer_list>

namespace armix::builtin_fx::keydeck {
namespace art = NativeLegacyHarmonyArtworkBinary;
using Rect=juce::Rectangle<float>;
using Ink=juce::uint32;
struct Stop {float at; Ink color;};
constexpr int width=1056,height=360,header=41;
inline const std::array<juce::Rectangle<int>,12> keys{{
    {394,98,54,80},{434,98,30,49},{450,98,54,80},{490,98,30,49},
    {506,98,54,80},{562,98,54,80},{602,98,30,49},{618,98,54,80},
    {658,98,30,49},{674,98,54,80},{714,98,30,49},{730,98,54,80}
}};
inline constexpr std::array<int,5> sharps{{1,3,6,8,10}};
inline constexpr std::array<int,4> dialX{{252,444,636,828}};
inline juce::Colour ink(Ink c){return juce::Colour(c);}
inline juce::Path shell(Rect r,float radius){juce::Path p;p.addRoundedRectangle(r,radius);return p;}
inline void fill(juce::Graphics& g,Rect r,float radius,std::initializer_list<Stop> stops,bool horizontal=false){
    auto c=stops.begin();
    juce::ColourGradient q(ink(c->color),r.getX(),r.getY(),ink((stops.end()-1)->color),
                           horizontal?r.getRight():r.getX(),horizontal?r.getY():r.getBottom(),false);
    for(++c;c+1<stops.end();++c)q.addColour(c->at,ink(c->color));
    g.setGradientFill(q);g.fillRoundedRectangle(r,radius);
}
inline void solid(juce::Graphics& g,Rect r,float radius,Ink c){g.setColour(ink(c));g.fillRoundedRectangle(r,radius);}
inline juce::Font font(float size,bool semibold){
    static auto regular=juce::Typeface::createSystemTypefaceFor(art::InterRegular_ttf,art::InterRegular_ttfSize);
    static auto strong=juce::Typeface::createSystemTypefaceFor(art::InterSemiBold_otf,art::InterSemiBold_otfSize);
    return juce::Font(juce::FontOptions(semibold?strong:regular).withHeight(size));
}
inline void text(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> r,float size,Ink color,
                 bool strong=false,juce::Justification align=juce::Justification::centredLeft){
    g.setColour(ink(color));g.setFont(font(size,strong));g.drawFittedText(value,r,align,1,.8f);
}
inline std::unique_ptr<juce::Drawable> svg(const void* bytes,int size){
    return juce::Drawable::createFromImageData(bytes,std::size_t(size));
}
inline void authored(juce::Graphics& g,const juce::Drawable* d,Rect r){
    // All local destinations are the exact SVG viewport size, not its ink bounds.
    // drawWithin would stretch a partial value arc and shift its rotation centre.
    if(d)d->drawAt(g,r.getX(),r.getY(),1.f);
}
inline juce::Image tile(Ink base,float amount){
    static const auto source=juce::ImageFileFormat::loadFrom(art::keydeck_grain_png,art::keydeck_grain_pngSize)
        .rescaled(143,72,juce::Graphics::highResamplingQuality);
    juce::Image result(juce::Image::RGB,143,72,true);
    if(!source.isValid()){juce::Graphics g(result);g.fillAll(ink(base));return result;}
    const auto soft=[](float d,float s){
        const float curve=d<=.25f?((16.f*d-12.f)*d+4.f)*d:std::sqrt(d);
        return s<=.5f?d-(1-2*s)*d*(1-d):d+(2*s-1)*(curve-d);
    };
    const auto dest=ink(base);
    for(int y=0;y<result.getHeight();++y)for(int x=0;x<result.getWidth();++x){
        const auto from=source.getPixelAt(x,y);const float mix=amount*from.getFloatAlpha();
        const auto map=[&](float d,float s){return juce::jmap(mix,d,soft(d,s));};
        result.setPixelAt(x,y,juce::Colour::fromFloatRGBA(map(dest.getFloatRed(),from.getFloatRed()),
                    map(dest.getFloatGreen(),from.getFloatGreen()),map(dest.getFloatBlue(),from.getFloatBlue()),1.f));
    }
    return result;
}
inline void metal(juce::Graphics& g,Rect r,float radius,const juce::Image& texture,
                  std::initializer_list<Stop> shades,Ink inset=0,Ink shadow=0,int shadowY=2){
    const auto mask=shell(r,radius);
    if(shadow)juce::DropShadow(ink(shadow),4,{0,shadowY}).drawForPath(g,mask);
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(mask);
    g.setTiledImageFill(texture,int(r.getX()),int(r.getY()),1.f);g.fillRect(r);
    fill(g,r,radius,shades);
    if(inset){g.setColour(ink(inset));g.drawRoundedRectangle(r.reduced(.75f),radius,1.f);}
}
inline const juce::Image& plate(){
    // Cache the static vector chassis + original texture, never a reference screenshot.
    static const auto cached=[]{
        juce::Image img(juce::Image::ARGB,width,height,true);
        juce::Graphics g(img);
        g.reduceClipRegion(shell({0,0,float(width),float(height)},9));
        fill(g,{0,0,1056,41},0,{{0,0xff323b40},{.085f,0xff253035},{.55f,0xff191f23},{1,0xff111719}});
        metal(g,{0,41,1056,319},0,tile(0xff222628,.45f),{{0,0x36090d10},{.42f,0x292c3231},{1,0x7a060a0c}});
        metal(g,{12,47,1032,299},8,tile(0xff777b77,.51f),
            {{0,0x59f3e9cf},{.1f,0x38bdbbaf},{.62f,0x26555d57},{1,0x4d353f3e}},0x4df9ead5,0xc4090d0a,6);
        fill(g,{25,47,1006,1},0,{{0,0x30c1c0af},{.28f,0xbfebe3cd},{.8f,0x94f2ebd2},{1,0x1abeb5a4}},true);
        metal(g,{20,57,203,279},7,tile(0xff202526,.49f),
            {{0,0x2e1b2325},{.62f,0x36171d20},{1,0x690b1011}},0x6653564e);
        metal(g,{235,217,795,119},7,tile(0xff4b504e,.64f),
            {{0,0x876f746b},{.35f,0x4259605c},{1,0x4d1d2928}},0x4ad9cab0,0x87141714);
        metal(g,{820,58,210,150},7,tile(0xff76776d,.43f),
            {{0,0x78b0ad9c},{1,0x4f434942}},0x40606154);
        juce::DropShadow(ink(0xad1c211d),4,{0,3}).drawForPath(g,shell({235,58,574,151},9));
        fill(g,{235,58,574,151},9,{{0,0xff252b28},{.10f,0xff596057},{.82f,0xff5c6256},{1,0xffd8cbb1}});
        fill(g,{240,63,564,141},7,{{0,0xff0c1918},{.53f,0xff172926},{.55f,0xff0f1d1c},{1,0xff1e3330}});
        fill(g,{256,65,532,1},0,{{0,0x009bbaac},{.34f,0x5fa7c6b6},{1,0x009bbaac}},true);
        solid(g,{372,83,1,101},0,0x21abc8b7);
        fill(g,{388,92,399,94},6,{{0,0xe4081311},{1,0xff081311}});
        fill(g,{28,70,38,2},1,{{0,0xffad8355},{.55f,0xfff2c785},{1,0xff836649}},true);
        return img;
    }();
    return cached;
}
struct Dials {
    std::unique_ptr<juce::Drawable> rail=svg(art::keydeck_rail_svg,art::keydeck_rail_svgSize);
    std::unique_ptr<juce::Drawable> spindle=svg(art::keydeck_spindle_svg,art::keydeck_spindle_svgSize);
    std::array<std::unique_ptr<juce::Drawable>,4> markers{{
        svg(art::keydeck_color50_svg,art::keydeck_color50_svgSize),svg(art::keydeck_space_svg,art::keydeck_space_svgSize),
        svg(art::keydeck_wet_svg,art::keydeck_wet_svgSize),svg(art::keydeck_gain_svg,art::keydeck_gain_svgSize)
    }};
    juce::Image cap=juce::ImageFileFormat::loadFrom(art::keydeck_cap_png,art::keydeck_cap_pngSize);
    void draw(juce::Graphics& g,int id,Rect r,float v)const{
        const float cx=r.getCentreX(),cy=r.getCentreY();
        authored(g,spindle.get(),{cx-39,cy-39,78,78});
        g.drawImage(cap,{cx-36.5f,cy-36.5f,73,73},juce::RectanglePlacement::stretchToFit);
        authored(g,rail.get(),r);
        constexpr std::array<float,4> defaults{{.5f,.6f,.45f,2.f/3.f}};
        if(std::abs(v-defaults[unsigned(id)])<.0001f&&markers[unsigned(id)]){
            authored(g,markers[unsigned(id)].get(),r);return;
        }
        constexpr float start=-juce::MathConstants<float>::pi*.75f;
        const float angle=start*(1-2*v);
        const bool amber=id==2;
        if(v>0.f){
            juce::Path p;p.addCentredArc(cx,cy,43,43,0,start,angle,true);
            g.setColour(ink(amber?0x38e7ac63:0x387ee7b5));
            g.strokePath(p,juce::PathStrokeType(7.15f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            g.setColour(ink(amber?0xfff4cc8e:0xffa9e9cd));
            g.strokePath(p,juce::PathStrokeType(3.25f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
        const Rect dot(cx+27.f*std::sin(angle)-2.65f,cy-27.f*std::cos(angle)-2.65f,5.3f,5.3f);
        g.setColour(ink(amber?0xffffe3b7:0xffe0ffea));g.fillEllipse(dot);
        g.setColour(ink(0xff35574d));g.drawEllipse(dot,.65f);
    }
};
}
