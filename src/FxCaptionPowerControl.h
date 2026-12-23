// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "FxCaptionPower.h"

namespace armix::ui {
class FxCaptionPowerControl final : public juce::TextButton {
public:
    static constexpr int extent=24;
    using FacePainter=void (*)(juce::Graphics&,juce::Rectangle<float>,FxCaptionPower,bool,bool,bool,bool);
    explicit FxCaptionPowerControl(const juce::String& name,FxCaptionPowerFace face=FxCaptionPowerFace::graphite,FacePainter painter=nullptr)
        :juce::TextButton(name),face_(face),painter_(painter) {
        setTitle(name);
        setWantsKeyboardFocus(true);
        setToggleable(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void present(FxCaptionPower state,bool allowed) {
        if(state_!=state){state_=state;repaint();}
        setEnabled(allowed);
        setToggleState(state_==FxCaptionPower::active,juce::dontSendNotification);
    }
private:
    void paintButton(juce::Graphics& g,bool hover,bool down) override {
        if(painter_)painter_(g,getLocalBounds().toFloat(),state_,isEnabled(),hover,down,hasKeyboardFocus(false));
        else paintSonKuCaptionPower(g,getLocalBounds().toFloat(),state_,isEnabled(),hover,down,hasKeyboardFocus(false),face_);
    }
    const FxCaptionPowerFace face_;
    const FacePainter painter_;
    FxCaptionPower state_=FxCaptionPower::unavailable;
};
}
