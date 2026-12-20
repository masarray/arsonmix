// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ArSonFloatingCloseButton.h"
#include "FxCaptionPowerControl.h"
#include "NativeFxIllumination.h"
#include <cmath>

namespace armix::ui::titanium_fx {
inline constexpr int captionHeight=37;
inline void layoutCaption(int width,FxCaptionPowerControl& power,FloatingCloseButton& close){
    constexpr int right=10,gap=4,y=7;
    constexpr int closeExtent=FloatingCloseButton::extent;
    constexpr int powerExtent=FxCaptionPowerControl::extent;
    close.setBounds(width-right-closeExtent,y,closeExtent,closeExtent);
    power.setBounds(close.getX()-gap-powerExtent,y,powerExtent,powerExtent);
}
inline void paintCaption(juce::Graphics& g,int width){
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff333f49),0.f,0.f,
        juce::Colour(0xff0c151d),0.f,float(captionHeight-1),false));
    g.fillRect(0,0,width,captionHeight-1);
}
// Satin glass control with a short press travel and a small, clipped lamp.
// An idle colour hint is visible without spill; glow costs two local strokes.
inline juce::Colour paintKey(juce::Graphics& g,juce::Rectangle<float> bounds,juce::Colour colour,
                              bool selected,bool enabled,bool hover,bool down,bool focused){
    hover&=enabled;down&=enabled;focused&=enabled;
    const bool lit=selected||down;
    const auto resting=bounds.reduced(1.5f).withTrimmedBottom(2.f);
    const auto face=resting.translated(0.f,down?1.f:0.f);
    constexpr float radius=4.f;
    const auto pigment=colour.withMultipliedSaturation(enabled?1.f:.55f);
    // Keep the socket fixed while the cap travels. Two inexpensive local
    // shapes give the cap a soft foot and a darker line of contact.
    const auto socket=resting.expanded(.65f,0.f).translated(0.f,1.75f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0x30050a0e),0.f,socket.getY(),
        juce::Colour(0xd703070a),0.f,socket.getBottom(),false));
    g.fillRoundedRectangle(socket,radius+.65f);
    g.setColour(juce::Colour(0xbf05090c));
    g.fillRoundedRectangle(resting.reduced(.15f,0.f).translated(0.f,down?1.2f:2.f),radius);
    if(lit){
        g.setColour(pigment.withAlpha(.15f));g.drawRoundedRectangle(face.expanded(.7f),radius+.7f,2.f);
    }
    auto top=juce::Colour(0xff363d42).interpolatedWith(pigment,lit?.27f:hover?.18f:.06f);
    auto bottom=juce::Colour(0xff14191d).interpolatedWith(pigment,lit?.12f:.04f);
    if(down){top=top.darker(.18f);bottom=bottom.darker(.1f);}
    auto depth=juce::ColourGradient(top,face.getTopLeft(),bottom,face.getBottomLeft(),false);
    depth.addColour(.28,top.interpolatedWith(bottom,.58f));
    g.setGradientFill(depth);g.fillRoundedRectangle(face,radius);
    g.setColour(juce::Colour(0xff475056).interpolatedWith(pigment,lit?.80f:hover||focused?.60f:enabled?.20f:.05f));
    g.drawRoundedRectangle(face.reduced(.5f),radius-.5f,1.f);
    g.setColour(pigment.withAlpha(lit?.47f:hover?.28f:.12f));
    g.drawHorizontalLine(juce::roundToInt(face.getY()+2.f),face.getX()+5.f,face.getRight()-5.f);
    if(lit)return pigment.interpolatedWith(juce::Colours::white,.47f);
    return enabled?juce::Colour(0xffdce8eb).interpolatedWith(pigment,hover?.35f:.09f):juce::Colour(0xff849098);
}
// One painter for the approved compressor cap (baked contact shadow),
// engraved outer track, illuminated arc and fixed-body moving pointer.
enum class KnobLamp { titanium, bright, inactive, titaniumForward };
inline void paintKnob(juce::Graphics& g,int x,int y,int w,int h,float f,float from,float to,
                      juce::Colour ink,const juce::Image& cap,KnobLamp lamp=KnobLamp::titanium,float diameter=56.f,
                      float capScale=1.f,float pointerHalo=1.f,bool capUnderArc=false,float capOffset=2.f){
    const auto b=juce::Rectangle<float>{float(x),float(y),float(w),float(h)}.withSizeKeepingCentre(diameter,diameter);
    const auto c=b.getCentre();
    const float scale=diameter/56.f,r=25.f*scale;
    const auto drawCap=[&]{
        if(!cap.isValid())return;
        const auto target=b.withSizeKeepingCentre(54.f*scale*capScale,54.f*scale*capScale)
            .translated(0.f,capOffset*scale);
        juce::Graphics::ScopedSaveState clip(g);
        if(capUnderArc){
            // Keep the original photographed face; trim the raster's very
            // outer black skirt without scaling the track or pointer.
            juce::Path trim;
            trim.addEllipse(target.withSizeKeepingCentre(diameter*.84f,diameter*.84f));
            g.reduceClipRegion(trim);
        }
        g.drawImage(cap,target);
    };
    // Compressor keeps the photographed contact shadow, but the lamp sits above it.
    const bool forward=lamp==KnobLamp::titaniumForward;
    if(capUnderArc||forward)drawCap();
    g.setColour(juce::Colour(0xff5a6c75));juce::Path path;path.addCentredArc(c.x,c.y,r,r,0,from,to,true);g.strokePath(path,juce::PathStrokeType(1.2f));
    const bool bright=lamp==KnobLamp::bright;
    const bool wideHalo=bright||forward;
    const bool on=lamp!=KnobLamp::inactive;
    if(f>0&&on){
        juce::Path arc;arc.addCentredArc(c.x,c.y,r,r,0,from,from+f*(to-from),true);
        if(forward)fx_illumination::stroke(g,arc,ink,2.25f);
        else{
            g.setColour(ink.withAlpha(wideHalo?.18f:.11f));g.strokePath(arc,juce::PathStrokeType(wideHalo?6.5f:5.5f));
            g.setColour(ink.withAlpha(wideHalo?.35f:.20f));g.strokePath(arc,juce::PathStrokeType(wideHalo?4.3f:3.8f));
            g.setColour(bright?ink.interpolatedWith(juce::Colours::white,.32f):ink);g.strokePath(arc,juce::PathStrokeType(wideHalo?1.8f:1.5f));
        }
    }
    if(!capUnderArc&&!forward)drawCap();
    const auto a=from+f*(to-from);auto off=[&](float r2){return c+juce::Point<float>{std::sin(a)*r2,-std::cos(a)*r2};};
    const juce::Line<float> pointer{off(9.f*scale),off(17.f*scale)};
    if(forward&&pointerHalo>0.f){
        juce::Path ray;ray.startNewSubPath(pointer.getStart());ray.lineTo(pointer.getEnd());
        fx_illumination::stroke(g,ray,ink,1.65f);
        return;
    }
    if(on&&pointerHalo>0.f){
        g.setColour(ink.withAlpha((bright?.36f:.21f)*pointerHalo));
        g.drawLine(pointer,(bright?5.2f:3.6f)*(.6f+.4f*pointerHalo));
    }
    g.setColour(bright?ink.interpolatedWith(juce::Colours::white,.58f):ink);
    g.drawLine(pointer,bright?1.9f:1.6f);
}
} // namespace armix::ui::titanium_fx
