// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <algorithm>

namespace armix::native_mixer {
inline juce::Rectangle<int> matrixPlacement(juce::Rectangle<int> room, juce::Point<int> offset = {}) {
    if(room.isEmpty())return {};
    const auto centred=room.withSizeKeepingCentre(std::min(1180,room.getWidth()),std::min(640,room.getHeight()));
    return centred.withPosition(
        std::clamp(centred.getX()+offset.x,room.getX(),room.getRight()-centred.getWidth()),
        std::clamp(centred.getY()+offset.y,room.getY(),room.getBottom()-centred.getHeight()));
}
}
