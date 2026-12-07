// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "FxCaptionPower.h"

namespace armix::ui {
class FxCaptionPowerControl final : public juce::TextButton {
public:
    explicit FxCaptionPowerControl(const juce::String& name):juce::TextButton(name) {
        setTitle(name);
        setWantsKeyboardFocus(true);
    }
    void present(FxCaptionPower state,bool allowed) {
        if(state_!=state){state_=state;repaint();}
        setEnabled(allowed);
        setToggleState(state_==FxCaptionPower::active,juce::dontSendNotification);
    }
private:
    void paintButton(juce::Graphics& g,bool hover,bool down) override {
        paintFxCaptionPower(g,getLocalBounds().toFloat(),state_,hover&&isEnabled(),
            down&&isEnabled(),hasKeyboardFocus(false));
    }
    FxCaptionPower state_=FxCaptionPower::unavailable;
};
}
