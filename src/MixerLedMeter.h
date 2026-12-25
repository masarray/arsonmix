// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerLedMeterPolicy.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::ui::meter {
// Static 2x caches: continuous absolute ramp and transparent foreground
// LED frame. One clipped blit for live extent and one for held cell.
// No per-LED colour calculation, allocation or timer in paint/audio.
class PortraitLedPainter {
public:
    void prepare(int rows, bool software = false, bool blackSeparator = false){
        rows_=std::max(1,rows);
        blackSeparator_=blackSeparator;
        const int h=rows_*pitch;
        if(software){
            ramp_=juce::Image(juce::Image::RGB,cellWidth*2,h*2,true,juce::SoftwareImageType{});
            frame_=juce::Image(juce::Image::ARGB,cellWidth*2,h*2,true,juce::SoftwareImageType{});
        }else{
            ramp_=juce::Image(juce::Image::RGB,cellWidth*2,h*2,true);
            frame_=juce::Image(juce::Image::ARGB,cellWidth*2,h*2,true);
        }
        {
            juce::Graphics g(ramp_);g.addTransform(juce::AffineTransform::scale(2.f));
            juce::ColourGradient ramp(juce::Colour(rampColour.front()),0,float(h),juce::Colour(rampColour.back()),0,0,false);
            for(std::size_t i=1;i+1<rampColour.size();++i)ramp.addColour(rampPosition[i],juce::Colour(rampColour[i]));
            g.setGradientFill(ramp);g.fillRect(0,0,cellWidth,h);
        }
        {
            juce::Graphics g(frame_);g.addTransform(juce::AffineTransform::scale(2.f));
            if(!blackSeparator){
                juce::ColourGradient shade(juce::Colour(0x16ffffff),0,0,juce::Colour(0x88000000),float(cellWidth),0,false);
                shade.addColour(.44,juce::Colour(0x00ffffff));
                g.setGradientFill(shade);g.fillRect(0,0,cellWidth,h);
            }
            g.setColour(juce::Colour(blackSeparator?0xff000000:0xff02070b));
            for(int i=0;i<rows_;++i)g.fillRect(0,i*pitch,cellWidth,pitch-cellHeight);
            if(blackSeparator){
                // The aperture frame is exclusively opaque black, not a
                // bevel/highlight. Never put white or grey ink over the LCD.
                g.fillRect(0.f,0.f,.5f,float(h));
                g.fillRect(float(cellWidth)-.5f,0.f,.5f,float(h));
            }
        }
    }
    void paint(juce::Graphics& g,float x,float y,const LaneState& state) const {
        if(ramp_.isNull()||frame_.isNull())return;
        const int h=rows_*pitch;
        const juce::Rectangle<float> area(x+inset,y,float(cellWidth),float(h));
        if(blackSeparator_){
            g.setColour(juce::Colour(0xff0a1015));
            g.fillRect(area);
            g.setOpacity(1.f);
        }
        // Crop the ORIGINAL 2x ramp by integer texels. Source and destination
        // cover the same logical height; no clip backend or scaled ramp.
        auto blit=[&](int top,int height){
            if(height<=0)return;
            g.drawImage(ramp_,juce::roundToInt(area.getX()),juce::roundToInt(y)+top,
                        cellWidth,height,0,top*2,cellWidth*2,height*2);
        };
        const int extent=std::clamp(state.lit,0,rows_)*pitch;
        if(extent>0)blit(h-extent,extent);
        // Held LED is the complete physical aperture, not a peak line.
        const int row=state.markerRow(rows_);
        if(row>=0)blit(h-row*pitch-cellHeight,cellHeight);
        g.drawImage(frame_,area,juce::RectanglePlacement::stretchToFit);
    }
private:
    int rows_=0;
    bool blackSeparator_=false;
    juce::Image ramp_,frame_;
};
}
