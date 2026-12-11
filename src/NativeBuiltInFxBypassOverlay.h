// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::ui {
// Common SVG/JUCE equivalent of the approved WebView built-in FX overlay
// (mixer-fx-rack.css and approved-native-bridge.js). This is a paint layer,
// never an input interceptor, a DSP command, or a second source of truth.
enum class BuiltInFxBypass { none, insert, rack, global };
inline constexpr juce::uint32 builtInFxBypassAmber=0xffffa53cu;

constexpr BuiltInFxBypass builtInFxBypass(bool valid,bool insertOff,bool rackOff,bool globalOff) noexcept {
    if(!valid)return BuiltInFxBypass::none;
    if(globalOff)return BuiltInFxBypass::global;
    if(rackOff)return BuiltInFxBypass::rack;
    return insertOff?BuiltInFxBypass::insert:BuiltInFxBypass::none;
}
inline const char* builtInFxBypassLabel(BuiltInFxBypass state) noexcept {
    switch(state){
        case BuiltInFxBypass::insert:return "BYPASSED";
        case BuiltInFxBypass::rack:
        case BuiltInFxBypass::global:return "BYPASSED";
        case BuiltInFxBypass::none:return "";
    }
    return "";
}
inline void paintBuiltInFxBypass(juce::Graphics& g,juce::Rectangle<int> face,int headerHeight,BuiltInFxBypass state){
    if(state==BuiltInFxBypass::none)return;
    const auto body=face.withTrimmedTop(juce::jlimit(0,face.getHeight(),headerHeight));
    if(body.isEmpty())return;
    juce::Graphics::ScopedSaveState clip(g);g.reduceClipRegion(body);
    g.setColour(juce::Colour(0xb803060a));g.fillRect(body); // WebView rgba(3,6,10,.72)
    auto band=body.reduced(juce::jmin(16,body.getWidth()/8),0);
    const auto label=juce::String(builtInFxBypassLabel(state));
    const auto font=juce::Font(juce::FontOptions("Inter","Bold",juce::jlimit(12.f,51.f,
        juce::jmin(float(band.getWidth())*.11f,float(band.getHeight())*.65f))));
    g.setFont(font.withExtraKerningFactor(2.f/51.f));
    g.setColour(juce::Colour(0xb8000307));
    g.drawFittedText(label,band.translated(0,3),juce::Justification::centred,1,.4f);
    g.setColour(juce::Colour(builtInFxBypassAmber));g.drawFittedText(label,band,juce::Justification::centred,1,.4f);
}
}
