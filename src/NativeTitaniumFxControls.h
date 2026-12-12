// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ArSonFloatingCloseButton.h"
#include "FxCaptionPowerControl.h"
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
// One painter for the approved compressor cap (baked contact shadow),
// engraved outer track, illuminated arc and fixed-body moving pointer.
inline void paintKnob(juce::Graphics& g,int x,int y,int w,int h,float f,float from,float to,
                      juce::Colour ink,const juce::Image& cap){
    const auto b=juce::Rectangle<float>{float(x),float(y),float(w),float(h)}.withSizeKeepingCentre(56.f,56.f);
    const auto c=b.getCentre();const float r=25.f;
    g.setColour(juce::Colour(0xff5a6c75));juce::Path path;path.addCentredArc(c.x,c.y,r,r,0,from,to,true);g.strokePath(path,juce::PathStrokeType(1.2f));
    if(f>0){
        juce::Path arc;arc.addCentredArc(c.x,c.y,r,r,0,from,from+f*(to-from),true);
        g.setColour(ink.withAlpha(.11f));g.strokePath(arc,juce::PathStrokeType(5.5f));
        g.setColour(ink.withAlpha(.20f));g.strokePath(arc,juce::PathStrokeType(3.8f));
        g.setColour(ink);g.strokePath(arc,juce::PathStrokeType(1.5f));
    }
    if(cap.isValid())g.drawImage(cap,b.withSizeKeepingCentre(54.f,54.f).translated(0.f,2.f));
    const auto a=from+f*(to-from);auto off=[&](float r2){return c+juce::Point<float>{std::sin(a)*r2,-std::cos(a)*r2};};
    const juce::Line<float> pointer{off(9),off(17)};
    g.setColour(ink.withAlpha(.21f));g.drawLine(pointer,3.6f);
    g.setColour(ink);g.drawLine(pointer,1.6f);
}
} // namespace armix::ui::titanium_fx
