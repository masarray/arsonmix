// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../remote/RemoteInviteQr.h"

namespace armix::native_mixer {
// UI thread only; callers cache by invitation and clear when unavailable.
// Render at an integer multiple of module size, preserving the quiet zone.
inline juce::Image makeRemoteInviteQr(const juce::String& privateLink) {
    const auto matrix = armix::remote::makeRemoteInviteQrMatrix(privateLink.toStdString());
    if (!matrix) return {};
    juce::Image image(juce::Image::RGB, matrix->dimension, matrix->dimension, true);
    juce::Image::BitmapData data(image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < matrix->dimension; ++y)
        for (int x = 0; x < matrix->dimension; ++x)
            data.setPixelColour(x, y, matrix->dark(x,y) ? juce::Colours::black : juce::Colours::white);
    return image;
}
} // namespace armix::native_mixer
