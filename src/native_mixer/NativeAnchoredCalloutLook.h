// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"

namespace armix::native_mixer {
// One continuous JUCE path and one cached shadow across mixer callouts.
class NativeAnchoredCalloutLook final:public NativePanelLook{
public:
    using SurfacePainter=void(*)(juce::Graphics&,juce::Rectangle<int>);
    explicit NativeAnchoredCalloutLook(bool brighterRim=false,SurfacePainter material=nullptr)
        :strongRim(brighterRim),paintSurface(material){}
    int getCallOutBoxBorderSize(const juce::CallOutBox&)override{return 15;}
    float getCallOutBoxCornerSize(const juce::CallOutBox&)override{return 6.f;}
    void drawCallOutBoxBackground(juce::CallOutBox& box,juce::Graphics& g,const juce::Path& outline,juce::Image& cachedShadow)override{
        if(outline.isEmpty()||box.getWidth()<=0||box.getHeight()<=0)return;
        // JUCE owns this cache per CallOutBox and clears it when the outline changes.
        // Blur only when the path is rebuilt, not when the editor repaints on hover.
        if(cachedShadow.isNull()){
            cachedShadow=juce::Image(juce::Image::ARGB,box.getWidth(),box.getHeight(),true,juce::SoftwareImageType{});
            juce::Graphics underlay(cachedShadow);
            juce::DropShadow(juce::Colour(0xa6000000),9,{0,5}).drawForPath(underlay,outline);
        }
        g.drawImageAt(cachedShadow,0,0);
        const auto r=outline.getBounds();
        // All layers use the same path: the top rim and anchor have no joint line.
        // A thin static stroke gives a restrained glow without a second blur.
        g.setColour(juce::Colour(strongRim?0x4965ceedu:0x3465ceedu));
        g.strokePath(outline,juce::PathStrokeType(strongRim?5.f:4.f));
        if(paintSurface){
            juce::Graphics::ScopedSaveState clip(g);
            g.reduceClipRegion(outline);
            paintSurface(g,r.getSmallestIntegerContainer());
        }else{
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff282e32),0.f,r.getY(),
                juce::Colour(0xff1d2327),0.f,r.getBottom(),false));
            g.fillPath(outline);
        }
        juce::ColourGradient rim(juce::Colour(strongRim?0xff9ae8fbu:0xf284cbe0u),0.f,r.getY(),juce::Colour(0xe6517a8c),0.f,r.getBottom(),false);
        rim.addColour(.48,juce::Colour(0xd45b91a4));
        g.setGradientFill(rim);g.strokePath(outline,juce::PathStrokeType(1.25f));
    }
private:
    const bool strongRim;
    const SurfacePainter paintSurface;
};
}
