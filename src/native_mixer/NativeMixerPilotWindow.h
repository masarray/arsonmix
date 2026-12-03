// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
namespace armix::native_mixer {
// Explicit development-only qualification surface. The approved console
// remains available for STOP/PANIC, setup and unmigrated workflows.
// No second audio engine, workspace, driver, or renderer cutover.
class NativeMixerPilotWindow final:public juce::DocumentWindow {
public:
    explicit NativeMixerPilotWindow(std::function<void(juce::var)> dispatch, juce::File preferences = {}):
        juce::DocumentWindow("ArSonMix - native mixer qualification",juce::Colour(0xff20282d),closeButton,true), layoutPreferences(std::move(preferences)){
        bank.onIntent=std::move(dispatch);
        setUsingNativeTitleBar(true);setResizable(true,false);
        viewport.setScrollBarsShown(true, false);
        viewport.setViewedComponent(&bank, false);
        setContentNonOwned(&viewport, false);
        setResizeLimits(680,680,3840,2160);
        centreWithSize(1440,900);
        if (layoutPreferences.getFullPathName().isNotEmpty()) {
            const auto saved = juce::JSON::parse(layoutPreferences);
            const auto route = saved.getProperty("route", {});
            const auto effects = saved.getProperty("effects", {});
            const auto wire = saved.getProperty("wire", {});
            const auto view = saved.getProperty("view", {}).toString();
            if (route.isBool() && effects.isBool() && wire.isBool() && (view == "fx" || view == "gain"))
                bank.setFold({bool(route), bool(effects), bool(wire),
                              view == "gain" ? ProcessingView::gain : ProcessingView::effects}, false);
        }
        bank.onFoldChanged = [this](FoldState fold) {
            layoutViewport();
            if (layoutPreferences.getFullPathName().isEmpty()) return;
            auto saved = std::make_unique<juce::DynamicObject>();
            saved->setProperty("route", fold.route);
            saved->setProperty("effects", fold.effects);
            saved->setProperty("wire", fold.wire);
            saved->setProperty("view", fold.view == ProcessingView::gain ? "gain" : "fx");
            layoutPreferences.replaceWithText(juce::JSON::toString(juce::var(saved.release()), true));
        };
        layoutViewport();
    }
    ~NativeMixerPilotWindow()override{
        clearContentComponent();
        viewport.setViewedComponent(nullptr);
    }
    void resized() override {
        juce::DocumentWindow::resized();
        if (getContentComponent() == &viewport) layoutViewport();
    }
    void closeButtonPressed()override{setVisible(false);}
    void snapshot(const juce::var& s){if(isVisible())bank.acceptSnapshot(s);}
    bool ack(const juce::var& a){return bank.acceptAck(a);}
    void setFxCatalogReader(std::function<juce::var()> reader){bank.readFxCatalog=std::move(reader);}
private:
    void layoutViewport() {
        bank.setViewportSize(viewport.getWidth(), viewport.getHeight(), viewport.getScrollBarThickness());
    }
    NativeMixerBank bank;
    juce::Viewport viewport;
    const juce::File layoutPreferences;
};
}
