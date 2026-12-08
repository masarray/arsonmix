// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include "GuitarRigForge66Motion.h"
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
#include "BinaryData.h"
#endif

namespace armix::builtin_fx::forge65 {
using Rect=juce::Rectangle<float>;
// Figma V6.5 canvas 1320 x 880. Every moving part uses the same
// gear-local coordinates for drawing and hit testing.
inline constexpr float pi=3.14159265358979323846f;
inline Rect map(Rect gear,float width,float height,Rect local) noexcept {
    return {gear.getX()+local.getX()*gear.getWidth()/width,
            gear.getY()+local.getY()*gear.getHeight()/height,
            local.getWidth()*gear.getWidth()/width,local.getHeight()*gear.getHeight()/height};
}
inline Rect hero(unsigned module) noexcept {
    switch(module){
        case 0:return {149.75f,184.f,268.5f,358.f};
        case 1:return {531.75f,198.2f,268.5f,358.f};
        case 2:return {61.f,188.67f,831.f,355.668f};
        default:return {66.45f,193.f,820.093f,351.f};
    }
}
inline Rect knob(unsigned module,unsigned index,Rect gear) noexcept {
    if(module==0){
        const std::array<Rect,3> r{{{45.321f,61.648f,31.239f,31.456f},
            {103.440f,61.648f,31.239f,31.456f},{74.381f,108.880f,31.239f,31.456f}}};
        return map(gear,180,240,r[juce::jmin(2u,index)]);
    }
    if(module==1)return map(gear,180,240,{63.473f,64.755f,53.054f,53.423f});
    return map(gear,500,214,{171.f+100.f*index,139.01f,28.f,28.f});
}
inline Rect stomp(unsigned module,Rect gear) noexcept {
    return map(gear,180,240,module==0?Rect{72.928f,155.720f,34.145f,50.585f}:
        Rect{72.684f,149.644f,34.633f,51.308f});
}
inline Rect rocker(Rect gear) noexcept {return map(gear,500,214,{55,140.01f,20,26});}
inline Rect stompFace(Rect b) noexcept {return map(b,54,80,{4,28,46,46});}
inline Rect led(Rect b) noexcept {return map(b,54,80,{20,10,14,14});}
inline Rect pointer(Rect b,float normalized,bool pedal) noexcept {
    const float a=(-135.f+270.f*juce::jlimit(0.f,1.f,normalized))*pi/180.f;
    const float d=b.getWidth(),r=d*(pedal?.30f:.27f),m=d*(pedal?.065f:.085f);
    return {b.getCentreX()+r*std::sin(a)-m*.5f,
            b.getCentreY()-(pedal?b.getHeight()*.045f:0.f)-r*(pedal?.98f:1.f)*std::cos(a)-m*.5f,m,m};
}
inline void image(juce::Graphics& g,const juce::Image& i,Rect b){
    if(i.isValid()&&g.clipRegionIntersects(b.getSmallestIntegerContainer()))
        g.drawImage(i,b,juce::RectanglePlacement::stretchToFit);
}
struct Art {
    juce::Image gate,drive,amp,cab,chassis,stage,deck,patch,input,output;
    juce::Image goldcap,ampcap,rest,pressed,ledon,ledoff,rockeron,rockeroff,navthumb;
    bool ready() const noexcept {
        return gate.isValid()&&drive.isValid()&&amp.isValid()&&cab.isValid()&&
            chassis.isValid()&&stage.isValid()&&deck.isValid()&&patch.isValid()&&input.isValid()&&output.isValid()&&
            goldcap.isValid()&&ampcap.isValid()&&rest.isValid()&&pressed.isValid()&&
            ledon.isValid()&&ledoff.isValid()&&rockeron.isValid()&&rockeroff.isValid();
    }
    const juce::Image& body(unsigned module) const noexcept {
        return module==0?gate:module==1?drive:module==2?amp:cab;
    }
    static const Art& shared(){
        static const Art a=[]{
            Art result;
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
#define FORGE_LOAD(name) result.name=juce::ImageFileFormat::loadFrom(BinaryData::gfxv65##name##_png,static_cast<std::size_t>(BinaryData::gfxv65##name##_pngSize))
            FORGE_LOAD(gate);FORGE_LOAD(drive);FORGE_LOAD(amp);FORGE_LOAD(cab);
            FORGE_LOAD(chassis);FORGE_LOAD(stage);FORGE_LOAD(deck);FORGE_LOAD(patch);
            FORGE_LOAD(input);FORGE_LOAD(output);FORGE_LOAD(goldcap);FORGE_LOAD(ampcap);
            FORGE_LOAD(rest);FORGE_LOAD(pressed);FORGE_LOAD(ledon);FORGE_LOAD(ledoff);
            FORGE_LOAD(rockeron);FORGE_LOAD(rockeroff);FORGE_LOAD(navthumb);
#undef FORGE_LOAD
#endif
            return result;
        }();
        return a;
    }
};
// V7: Bender-derived registered @2x control atlas and continuous titanium faceplate. Slices share one immutable
// decoded image; no per-editor decode, generated raster or UI/audio coupling.
struct ShellArt {
    juce::Image atlas,header,preset,keyOff,keyOn,rigOff,rigOn,captionBezel,scale,menu,row,moduleOff,moduleOn,logo;
    bool ready() const noexcept { return atlas.isValid()&&header.isValid()&&preset.isValid()&&keyOff.isValid()&&keyOn.isValid()&&rigOff.isValid()&&rigOn.isValid()&&captionBezel.isValid()&&scale.isValid()&&menu.isValid()&&row.isValid()&&logo.isValid()&&moduleOff.isValid()&&moduleOn.isValid(); }
    static const ShellArt& shared(){
        static const ShellArt a=[]{
            ShellArt o;
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
            o.atlas=juce::ImageFileFormat::loadFrom(BinaryData::gfxv7shell_png,static_cast<std::size_t>(BinaryData::gfxv7shell_pngSize));
            o.header=juce::ImageFileFormat::loadFrom(BinaryData::gfxv7header_png,static_cast<std::size_t>(BinaryData::gfxv7header_pngSize));
            if(o.atlas.getWidth()!=680||o.atlas.getHeight()!=860||o.header.getWidth()!=2592||o.header.getHeight()!=136){o.atlas={};o.header={};return o;}
            auto cut=[&](int x,int y,int w,int h){return o.atlas.getClippedImage({2*x,2*y,2*w,2*h});};
            o.preset=cut(0,0,330,43);o.keyOff=cut(0,50,32,32);o.keyOn=cut(36,50,32,32);
            o.rigOff=cut(0,86,100,34);o.rigOn=cut(104,86,100,34);
            o.captionBezel=cut(208,86,32,34);o.scale=cut(244,86,32,34);
            o.menu=cut(0,124,330,190);o.row=cut(0,320,310,32);
            o.moduleOff=cut(0,360,38,18);o.moduleOn=cut(42,360,38,18);o.logo=cut(0,384,175,40);
#endif
            return o;
        }();
        return a;
    }
};
inline void rotary(juce::Graphics& g,const juce::Image& cap,Rect b,float v,bool pedal){
    image(g,cap,b);g.setColour(juce::Colour(0xff292923));g.fillEllipse(pointer(b,v,pedal));
}
// Keep the same mounting pixels outside the moving centre even when
// independently photographed variants have minute edge differences.
inline void centreState(juce::Graphics& g,const juce::Image& base,const juce::Image& changed,Rect b,bool state,float fraction){
    image(g,base,b);
    if(!state)return;
    const juce::Graphics::ScopedSaveState saved(g);
    juce::Path centre;
    const auto w=b.getWidth()*fraction,h=b.getHeight()*fraction;
    centre.addEllipse({b.getCentreX()-w*.5f,b.getCentreY()-h*.5f,w,h});
    g.reduceClipRegion(centre);
    image(g,changed,b);
}
// Preserve the same mounting well; a depressed cap has a visibly recessed
// face and darker contact rim even when the original sprites are very similar.
inline void pedalSwitchFace(juce::Graphics& g,const juce::Image& rest,const juce::Image& pressed,Rect b,bool down){
    if(!down){image(g,rest,b);return;}
    image(g,rest,b);
    g.setColour(juce::Colour(0xff383734));g.fillEllipse(b.reduced(b.getWidth()*.07f));
    const auto recessed=b.reduced(b.getWidth()*.105f).translated(0.f,b.getHeight()*.025f);
    image(g,pressed,recessed);
    g.setColour(juce::Colour(0xff131514).withAlpha(.45f));g.drawEllipse(recessed.reduced(.5f),juce::jmax(.65f,b.getWidth()*.035f));
}
inline void pedalLamp(juce::Graphics& g,Rect b,bool enabled,bool pending){
    const auto c=juce::Colour(pending?0xffffb54f:enabled?0xff76ed78:0xff222a27);
    if(enabled||pending){
        juce::ColourGradient glow(c.withAlpha(.55f),b.getCentre(),c.withAlpha(0.f),{b.getRight()+b.getWidth()*.4f,b.getCentreY()},true);
        g.setGradientFill(glow);g.fillEllipse(b.expanded(b.getWidth()*.45f));
    }
    g.setColour(juce::Colour(0xff101714));g.fillEllipse(b);
    g.setColour(c);g.fillEllipse(b.reduced(b.getWidth()*.15f));
    if(enabled||pending){g.setColour(c.brighter(.5f));g.fillEllipse(b.reduced(b.getWidth()*.32f));}
}
struct StompLook final : juce::LookAndFeel_V4 {
    const Art* art=nullptr;
    bool precision=false;
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool,bool pressed) override {
        if(!art)return;
        // Latched mechanical position follows accepted PCM state. The
        // transient mouse press is only immediate physical touch feedback.
        const bool down=pressed||b.getToggleState();
        if(precision)pedalSwitchFace(g,art->rest,art->pressed,b.getLocalBounds().toFloat(),down);
        else centreState(g,art->rest,art->pressed,b.getLocalBounds().toFloat(),down,.68f);
    }
};
struct RockerLook final : juce::LookAndFeel_V4 {
    const Art* art=nullptr;
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool,bool) override {
        if(art)image(g,b.getToggleState()?art->rockeron:art->rockeroff,b.getLocalBounds().toFloat());
    }
};
// Figma V6.5 optical signal-path highlight: no rectangular amber overlay.
// All gradients are bounded to the affected tile and drawn behind its artwork.
inline void opticalWell(juce::Graphics& g,Rect b,float strength,bool rail){
    if(strength<=0.f||!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
    const juce::Graphics::ScopedSaveState saved(g);
    g.addTransform(juce::AffineTransform::scale(b.getWidth(),b.getHeight()).translated(b.getX(),b.getY()));
    const auto tint=[strength](juce::uint32 c,float alpha){return juce::Colour(c).withAlpha(alpha*strength);};
    juce::ColourGradient light(tint(rail?0xffdfad6a:0xffc99a58,rail?.25f:.24f),.5f,.5f,
                               tint(rail?0xffc99a58:0xff795733,0.f),1.f,.5f,true);
    if(rail)light.addColour(.45,tint(0xffc99a58,.10f));
    else{light.addColour(.43,tint(0xffa17942,.14f));light.addColour(.76,tint(0xff795733,.045f));}
    g.setGradientFill(light);g.fillRect(Rect{0,0,1,1});
}
inline void chainSelection(juce::Graphics& g,Rect tile,float intensity){
    if(intensity<=0.f||!g.clipRegionIntersects(tile.getSmallestIntegerContainer()))return;
    const float x=tile.getX(),y=tile.getY();
    opticalWell(g,{x+20,y+138,144,10},intensity,true);
    const auto gold=juce::Colour(0xffc99a58),shine=juce::Colour(0xffffe4b0);
    juce::ColourGradient rail(gold.withAlpha(0.f),x+20,y+143,gold.withAlpha(0.f),x+164,y+143,false);
    rail.addColour(.23,gold.withAlpha(.65f*intensity));rail.addColour(.5,shine.withAlpha(intensity));
    rail.addColour(.77,gold.withAlpha(.65f*intensity));
    g.setGradientFill(rail);g.fillRoundedRectangle({x+20,y+143,144,1.5f},.75f);
}
// Endpoint illumination is a real input/output peak readback, not a claim
// about intermediate module activity or cable routing.
inline void signalEndpoint(juce::Graphics& g,Rect b,int segments,bool input){
    if(segments<=0||!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
    const float level=float(segments)/16.f;
    const auto c=juce::Colour(0xfff0d09a);
    const float start=input?b.getX():b.getRight(),end=input?b.getRight():b.getX();
    juce::ColourGradient grad(c.withAlpha(.25f+.55f*level),start,b.getCentreY(),
                              c.withAlpha(0.f),end,b.getCentreY(),false);
    g.setGradientFill(grad);g.fillRoundedRectangle(b,1.f);
}
inline void rotaryInteraction(juce::Graphics& g,Rect b,bool hover,bool down,bool focused){
    if(!hover&&!down&&!focused)return;
    g.setColour(juce::Colour(0xffffe4b0).withAlpha(down?.65f:hover?.30f:.38f));
    g.drawEllipse(b.reduced(1.f),down?1.2f:.85f);
}
struct ChainHitLook final : juce::LookAndFeel_V4 {
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool,bool) override {
        // Hover and press are painted behind the hardware by the parent.
        // Keyboard focus remains a discrete, non-colour-only affordance.
        if(b.hasKeyboardFocus(true)){
            g.setColour(juce::Colour(0xffe6cfaa).withAlpha(.45f));
            const auto r=b.getLocalBounds().toFloat();
            g.fillRoundedRectangle({r.getCentreX()-8.f,r.getY()+1.f,16.f,1.f},.5f);
        }
    }
    void drawButtonText(juce::Graphics&,juce::TextButton&,bool,bool) override {}
};
struct HitLook final : juce::LookAndFeel_V4 {
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool hover,bool down) override {
        if(hover||down||b.hasKeyboardFocus(true)){
            g.setColour(juce::Colour(0xffd8bc8c).withAlpha(down?.16f:.08f));
            g.fillRoundedRectangle(b.getLocalBounds().toFloat(),3.f);
        }
    }
    void drawButtonText(juce::Graphics&,juce::TextButton&,bool,bool) override {}
};
} // namespace armix::builtin_fx::forge65
