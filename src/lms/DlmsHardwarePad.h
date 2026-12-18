// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::lms::ui {
inline juce::Image darkenDlmsPadPhoto(juce::Image photo) {
    if(!photo.isValid())return {};
    auto image=photo.createCopy();
    juce::Graphics g(image);
    g.fillAll(juce::Colours::black.withAlpha(.48f));
    // Bake the chrome sheen into the texture once, never in button paint.
    const auto depth=std::max(1,image.getHeight()/2);
    for(int y=0;y<depth;++y){
        g.setColour(juce::Colour(0xffdee8ef).withAlpha(.16f*(1.f-float(y)/float(depth))));
        g.fillRect(0,y,image.getWidth(),1);
    }
    return image;
}
// Flat photographic cap on a raised pedestal. A few bounded, composited
// layers approximate a soft contact shadow / light leak without a blur
// kernel, bitmap creation or animation timer in paint.
inline juce::Rectangle<int> dlmsKeyCap(juce::Rectangle<int> r){return r.reduced(3,0).withTrimmedTop(1).withHeight(std::max(0,r.getHeight()-5));}
inline void paintDlmsPadFace(juce::Graphics& g,juce::Rectangle<int> r,const juce::Image& buttonMetal_,bool down,bool on,bool enabled,juce::Colour tint,bool dark=false,bool selected=false){
    if(r.isEmpty()||!g.clipRegionIntersects(r))return;
    const bool lit=enabled&&(down||on||selected);
    juce::Graphics::ScopedSaveState bounds(g);g.reduceClipRegion(r);
    const auto socket=r.toFloat();
    g.setColour(juce::Colour(0xff14191b));g.fillRoundedRectangle(socket,2.5f);
    const auto face=dlmsKeyCap(r).toFloat();
    if(face.isEmpty())return;
    const auto contact=face.translated(0.f,2.f);
    // Same physical silhouette in every state. Light is a separate recess,
    // never a replacement shadow that makes the active cap appear taller.
    for(int radius=2;radius>=1;--radius){
        g.setColour(juce::Colours::black.withAlpha(radius==1?.48f:.22f));
        g.fillRoundedRectangle(contact.expanded(float(radius)),2.f+float(radius));
    }
    if(lit){
        const juce::Rectangle<float> light(face.getX()+1.f,face.getBottom()+1.f,std::max(0.f,face.getWidth()-2.f),1.5f);
        for(int spread=3;spread>0;--spread){g.setColour(tint.withAlpha(.092f/float(spread)));g.fillRoundedRectangle(light.expanded(float(spread)),2.f+float(spread));}
        g.setColour(tint.withAlpha(down?.95f:.72f));g.fillRoundedRectangle(light,1.f);
    }
    {juce::Graphics::ScopedSaveState clip(g);juce::Path path;path.addRoundedRectangle(face,2.f);g.reduceClipRegion(path);
     g.setColour(juce::Colour(dark?0xff303234:0xff3c3e40));g.fillRect(face);
     if(buttonMetal_.isValid()){g.setOpacity(1.f);g.drawImage(buttonMetal_,face,juce::RectanglePlacement::fillDestination);}
     if(!enabled){g.setColour(juce::Colours::black.withAlpha(.35f));g.fillRect(face);}}
    if(on&&enabled){g.setColour(tint);g.fillRoundedRectangle(face.getX()+2.f,face.getY()+3.f,3.f,3.f,1.f);}
}
}
