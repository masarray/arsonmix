// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
namespace armix::native_mixer {
// Explicit development-only qualification surface. The approved console
// remains available for STOP/PANIC, setup and unmigrated workflows.
// No second audio engine, workspace, driver, or renderer cutover.
class NativeMixerPilotWindow final:public juce::DocumentWindow {
public:
    explicit NativeMixerPilotWindow(std::function<void(juce::var)> dispatch):
        juce::DocumentWindow("ArSonMix - native mixer qualification",juce::Colour(0xff20282d),closeButton,true){
        bank.onIntent=std::move(dispatch);
        setUsingNativeTitleBar(true);setResizable(true,false);
        setContentNonOwned(&bank,false);setResizeLimits(680,680,3840,2160);
        centreWithSize(1440,900);
    }
    ~NativeMixerPilotWindow()override{clearContentComponent();}
    void closeButtonPressed()override{setVisible(false);}
    void snapshot(const juce::var& s){if(isVisible())bank.acceptSnapshot(s);}
    bool ack(const juce::var& a){return bank.acceptAck(a);}
private:
    NativeMixerBank bank;
};
}
