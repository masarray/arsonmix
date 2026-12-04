// SPDX-License-Identifier: AGPL-3.0-only
#include "OpticalEditor.h"
#include "ApvtsParameterPort.h"
#include <iostream>
int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    rappson::PreviewPort model;
    for(int i=0;i<100;++i){
        rappson::Editor editor(model);
        auto* knob=dynamic_cast<juce::Slider*>(editor.findChildWithID(juce::String(static_cast<int>(rappson::index(rappson::Param::humanize)))));
        if(!knob)return 1;
        knob->onDragStart();
        knob->setValue(100,juce::sendNotificationSync);
        if(model.read(rappson::Param::humanize)!=100)return 2;
        // Close during an active gesture; new editor must read the actual core.
        knob->setValue(24,juce::sendNotificationSync);
        if(model.read(rappson::Param::humanize)!=24)return 3;
        auto image=editor.createComponentSnapshot(editor.getLocalBounds());
        if(!image.isValid()||image.getWidth()!=860||image.getHeight()!=510)return 4;
    }
    std::cout<<"RappSon native editor smoke PASS\n";
    return 0;
}
