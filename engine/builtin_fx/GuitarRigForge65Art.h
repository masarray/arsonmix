// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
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
    juce::Image goldcap,ampcap,rest,pressed,ledon,ledoff,rockeron,rockeroff;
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
            FORGE_LOAD(rockeron);FORGE_LOAD(rockeroff);
#undef FORGE_LOAD
#endif
            return result;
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
struct StompLook final : juce::LookAndFeel_V4 {
    const Art* art=nullptr;
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool,bool down) override {
        if(!art)return;
        // Button's actual hitbox is the plunger area, LED is painted separately.
        centreState(g,art->rest,art->pressed,b.getLocalBounds().toFloat(),down,.68f);
    }
};
struct RockerLook final : juce::LookAndFeel_V4 {
    const Art* art=nullptr;
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool,bool) override {
        if(art)image(g,b.getToggleState()?art->rockeron:art->rockeroff,b.getLocalBounds().toFloat());
    }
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
