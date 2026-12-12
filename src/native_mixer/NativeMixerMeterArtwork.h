// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <utility>

namespace armix::native_mixer::meter_art {
// Shared V51 recessed hardware meter, independent of signal semantics.
inline constexpr int meterPitch=14,meterCell=12,meterWidth=6,laneWidth=10;
enum class Trim { mixer,matteBlack };
inline void box(juce::Graphics& g, juce::Rectangle<float> lens, int wellWidth,Trim trim=Trim::mixer){
    g.setColour(juce::Colour(0xff0a1013));g.fillRoundedRectangle(lens,5);
    g.setColour(juce::Colour(trim==Trim::matteBlack?0xff05090c:0xff314b57));g.drawRoundedRectangle(lens.reduced(.5f),4.5f,1);
    auto well=lens.withWidth(float(wellWidth)).reduced(1,1);
    g.setColour(juce::Colour(0xff06121a));g.fillRoundedRectangle(well,4);
    g.setColour(juce::Colour(trim==Trim::matteBlack?0xff030609:0xff16252e));g.drawRoundedRectangle(well.reduced(.5f),3.5f,1.f);
    g.setColour(juce::Colour(0xff020609));
    g.fillRect(lens.getX()+wellWidth,lens.getY()+3.f,1.f,lens.getHeight()-6.f);
}
inline void lane(juce::Graphics& g, int x, int top, int height, Trim trim=Trim::mixer){
    g.setColour(juce::Colour(0xff030b11));g.fillRect(x,top,laneWidth,height);
    g.setColour(juce::Colour(trim==Trim::matteBlack?0xff030609:0xff20303a));g.fillRect(x,top,1,height);
    g.setColour(juce::Colours::black);g.fillRect(x+laneWidth-1,top,1,height);
    g.setColour(juce::Colour(0xff26343b));g.fillRect(x+2,top,meterWidth,height);
}
inline std::pair<juce::Image,juce::Image> layers(int height,bool reduction=false){
    auto meterRamp=juce::Image(juce::Image::RGB,meterWidth,height,true);
    juce::Graphics ramp(meterRamp);
    juce::ColourGradient spectrum(juce::Colour(0xff139b3d),0,float(height),
        juce::Colour(0xffe83e2e),0,0,false);
    spectrum.addColour(.24,juce::Colour(0xff37d443));spectrum.addColour(.43,juce::Colour(0xff68ed35));
    spectrum.addColour(.62,juce::Colour(0xffcce732));spectrum.addColour(.74,juce::Colour(0xfff1d82d));
    spectrum.addColour(.85,juce::Colour(0xffffab22));spectrum.addColour(.94,juce::Colour(0xfff87824));
    if(reduction){
        spectrum=juce::ColourGradient(juce::Colour(0xffffd16a),0,0,juce::Colour(0xffd37a22),0,float(height),false);
    }
    ramp.setGradientFill(spectrum);ramp.fillAll();
    auto meterGrille=juce::Image(juce::Image::ARGB,meterWidth,height,true);
    juce::Graphics grille(meterGrille);
    juce::ColourGradient edge(juce::Colour(0x16ffffff),0,0,juce::Colour(0x88000000),float(meterWidth),0,false);
    edge.addColour(.44,juce::Colours::transparentBlack);
    grille.setGradientFill(edge);grille.fillAll();
    grille.setColour(juce::Colour(0xff02070b));
    for(int y=height-meterPitch;y+meterPitch-meterCell>0;y-=meterPitch)
        grille.fillRect(0,reduction?height-y-(meterPitch-meterCell):y,meterWidth,meterPitch-meterCell);
    return {std::move(meterRamp),std::move(meterGrille)};
}
// Cache a one-pixel halo on each edge of the lit LED strip. Padding
// is transparent in the etched gaps; inactive LEDs use the unchanged deck.
inline juce::Image opticalLedRamp(const juce::Image& raw,bool topDown){
    const int w=raw.getWidth(),h=raw.getHeight();
    juce::Image lit(juce::Image::ARGB,w+2,h,true);
    for(int y=0;y<h;++y){
        for(int x=0;x<w;++x)lit.setPixelAt(x+1,y,raw.getPixelAt(x,y));
        const int phase=(topDown?y:h-1-y)%meterPitch;
        if(phase>=meterCell)continue;
        const auto glow=raw.getPixelAt(w/2,y).withAlpha(.24f);
        lit.setPixelAt(0,y,glow);lit.setPixelAt(w+1,y,glow);
    }
    return lit;
}

}
