// SPDX-License-Identifier: AGPL-3.0-only
#include "DynamicEqEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdio>
using namespace armix::builtin_fx::dynamic_eq;
// Isolated native compile and offscreen-render fixture; does not open devices.
int main(){
    juce::ScopedJuceInitialiser_GUI gui;
    Session s;if(!s.prepare(48000.))return 1;
    Editor editor(s);
    if(!editor.artworkReady()||editor.getWidth()!=960||editor.getHeight()!=560)return 2;
    const auto image=editor.createComponentSnapshot(editor.getLocalBounds());
    if(image.isNull()||image.getWidth()!=960||image.getHeight()!=560)return 3;
    std::puts("Dynamic EQ M3 native artwork decode and 960x560 render PASS");
    return 0;
}
