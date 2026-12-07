// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GuitarRigOpticalMeterPolicy.h"
#include <juce_gui_basics/juce_gui_basics.h>
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
#include "BinaryData.h"
#endif

namespace armix::builtin_fx::forge82 {
class OpticalMeter {
public:
    static const OpticalMeter& shared(){
        static const OpticalMeter painter;
        return painter;
    }
    void paint(juce::Graphics& g,juce::Rectangle<float> b,const MeterLane& lane) const {
        if(!frame_.isValid()||!g.clipRegionIntersects(b.getSmallestIntegerContainer()))return;
        const juce::Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::scale(b.getWidth()/float(width),b.getHeight()/float(height))
                       .translated(b.getX(),b.getY()));
        // Opaque dark recess behind transparent lenses. No per-cell drawing.
        g.setColour(juce::Colour(0xff090e10));
        g.fillRoundedRectangle(0.f,7.f,float(width),15.f,3.f);
        g.setGradientFill(ramp_);
        const int extent=std::clamp(lane.state.lit,0,cells)*pitch;
        if(extent>0)g.fillRect(firstX,apertureY,float(extent),apertureHeight);
        const int held=lane.markerCell();
        if(held>=0)g.fillRect(firstX+float(held*pitch),apertureY,apertureWidth,apertureHeight);
        // Fixed coordinate gradient, one immutable RGBA overlay, whole-cell extent.
        g.drawImage(frame_,juce::Rectangle<float>{0,0,float(width),float(height)},juce::RectanglePlacement::stretchToFit);
    }
private:
    OpticalMeter():ramp_(juce::Colour(armix::ui::meter::rampColour.front()),firstX,0.f,
                         juce::Colour(armix::ui::meter::rampColour.back()),firstX+float(cells*pitch),0.f,false){
        for(std::size_t i=1;i+1<armix::ui::meter::rampColour.size();++i)
            ramp_.addColour(armix::ui::meter::rampPosition[i],juce::Colour(armix::ui::meter::rampColour[i]));
#if defined(ARMIX_GFX_EMBED_PNG_SKINS)
        frame_=juce::ImageFileFormat::loadFrom(BinaryData::gfxv82opticalmeter_png,
                 static_cast<std::size_t>(BinaryData::gfxv82opticalmeter_pngSize));
        if(frame_.getWidth()!=width*4||frame_.getHeight()!=height*4||!frame_.hasAlphaChannel())frame_={};
#endif
    }
    juce::ColourGradient ramp_;
    juce::Image frame_;
};
}
