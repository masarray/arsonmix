// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_graphics/juce_graphics.h>

namespace armix::ui::fx_illumination {
// Small local emitter: stable sRGB hue in the outer strokes, an opaque
// readable core, no whole-panel blur, surface allocation or animation.
inline void stroke(juce::Graphics& g,const juce::Path& path,juce::Colour pigment,float coreWidth){
    if(path.isEmpty()||coreWidth<=0.f)return;
    using Pen=juce::PathStrokeType;
    const auto draw=[&](juce::Colour ink,float width){
        g.setColour(ink);
        g.strokePath(path,Pen(width,Pen::curved,Pen::rounded));
    };
    draw(pigment.withAlpha(.16f),coreWidth+3.8f);
    draw(pigment.withAlpha(.46f),coreWidth+1.65f);
    draw(pigment.interpolatedWith(juce::Colours::white,.29f),coreWidth);
}
} // namespace armix::ui::fx_illumination
