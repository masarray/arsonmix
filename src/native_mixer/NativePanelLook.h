// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::native_mixer {
// Compact panel chrome. Original hardware-key and fader PNGs remain
// owned by HardwareArtwork; this look only styles ordinary utility controls.
class NativePanelLook final:public juce::LookAndFeel_V4 {
public:
    NativePanelLook(){
        setColour(juce::TextButton::buttonColourId,juce::Colour(0xff303c41));
        setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff254750));
        setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        setColour(juce::TextButton::textColourOnId,juce::Colour(0xffb7f5f8));
        setColour(juce::TableHeaderComponent::backgroundColourId,juce::Colour(0xff28363c));
        setColour(juce::TableHeaderComponent::textColourId,juce::Colour(0xffc3d4da));
        setColour(juce::TableHeaderComponent::outlineColourId,juce::Colour(0xff405058));
        setColour(juce::PopupMenu::backgroundColourId,juce::Colour(0xff192328));
        setColour(juce::PopupMenu::textColourId,juce::Colour(0xffdce7eb));
        setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(0xff254750));
        setColour(juce::PopupMenu::highlightedTextColourId,juce::Colour(0xffb7f5f8));
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour& base,bool hover,bool down)override{
        auto area=b.getLocalBounds().toFloat().reduced(1.f);
        if(area.isEmpty())return;
        auto c=base;
        if(!b.isEnabled())c=c.withMultipliedSaturation(.25f).darker(.18f);
        else if(down)c=c.darker(.16f);
        else if(hover)c=c.brighter(.12f);
        // Dark crosspoints are recessed, larger action controls are shallow
        // bevels. No shadows/blur surfaces are allocated in paint().
        const bool recessed=c.getBrightness()<.18f;
        g.setGradientFill(juce::ColourGradient(recessed?c.darker(.09f):c.brighter(.23f),0,area.getY(),
            recessed?c.brighter(.06f):c.darker(.23f),0,area.getBottom(),false));
        g.fillRoundedRectangle(area,2.f);
        auto edge=b.getToggleState()?juce::Colour(0xff70c6d1):
            recessed?juce::Colour(0xff34454c):juce::Colour(0xff56636a);
        if(b.hasKeyboardFocus(false))edge=juce::Colour(0xff9de1e8);
        g.setColour(edge.withMultipliedAlpha(b.isEnabled()?1.f:.65f));g.drawRoundedRectangle(area,2.f,1.f);
    }
    juce::Font getTextButtonFont(juce::TextButton&,int height)override{
        return juce::Font(juce::FontOptions(juce::jlimit(10.f,12.f,float(height)*.42f)));
    }
};
inline void panelTab(juce::TextButton& b,bool selected){
    b.setToggleState(selected,juce::dontSendNotification);
}
inline void fitTableColumns(juce::TableListBox& table,int count,int firstWidth,int minimum){
    if(count<1)return;
    auto& header=table.getHeader();
    const int usable=juce::jmax(0,table.getWidth()-18); // reserve scrollbar
    const int first=juce::jmin(firstWidth,juce::jmax(100,usable/4));
    header.setColumnWidth(1,first);
    const int remaining=juce::jmax(0,usable-first);
    for(int i=0;i<count;++i)header.setColumnWidth(i+2,juce::jmax(minimum,remaining/count+(i<remaining%count?1:0)));
}
}
