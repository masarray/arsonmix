// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
// The bank owns proposal identity, freshness and dispatch. This view never edits a route.
class NativeWireBusChoice final : public juce::Component {
public:
    explicit NativeWireBusChoice(const HardwareArtwork& a):art(a){
        setComponentID("wire.bus.choice");setAlwaysOnTop(true);setLookAndFeel(&look);
        for(auto* key:{&via,&parallel}){panelSilicone(*key);addAndMakeVisible(*key);}
        addAndMakeVisible(close);
        close.setComponentID("wire.bus.cancel");via.setComponentID("wire.bus.via");parallel.setComponentID("wire.bus.parallel");
        close.onClick=[this]{if(onChoice)onChoice(std::nullopt);};
        via.onClick=[this]{if(onChoice)onChoice(true);};
        parallel.onClick=[this]{if(onChoice)onChoice(false);};
    }
    ~NativeWireBusChoice()override{setLookAndFeel(nullptr);}
    std::function<void(std::optional<bool>)> onChoice;
    void present(juce::String title,juce::Rectangle<int> anchor,juce::Rectangle<int> limit){
        label=std::move(title);setTitle(label);
        const int width=std::min(294,limit.getWidth()),height=150;
        if(width<220||limit.getHeight()<height)return;
        const auto bounds=juce::Rectangle<int>(anchor.getCentreX()-width/2,anchor.getY()-height-8,width,height)
            .constrainedWithin(limit);
        setBounds(bounds);setVisible(true);toFront(false);repaint();
        if(getPeer())close.grabKeyboardFocus();
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::escapeKey){if(onChoice)onChoice(std::nullopt);return true;}
        return false;
    }
    void resized()override{
        auto area=getLocalBounds().reduced(12);
        close.setBounds(area.removeFromTop(24).removeFromRight(24));
        auto row=area.removeFromBottom(32);
        via.setBounds(row.removeFromLeft((row.getWidth()-8)/2));row.removeFromLeft(8);
        parallel.setBounds(row);
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        g.setColour(juce::Colour(0xff4d5a60));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),5.f,1.f);
        auto area=getLocalBounds().reduced(12);
        g.setColour(juce::Colour(0xffecf3f5));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        g.drawFittedText(label,area.removeFromTop(24).withTrimmedRight(28),juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xffc6d2d8));g.setFont(juce::FontOptions(12.f));
        g.drawFittedText("Route through this BUS only, or keep the current OUT and add a parallel send.",
                         area.removeFromTop(62),juce::Justification::centredLeft,3);
    }
private:
    const HardwareArtwork& art;
    NativePanelLook look;
    armix::ui::FloatingCloseButton close{"Close BUS routing choice"};
    juce::TextButton via{"Via Bus Only"},parallel{"Parallel Send"};
    juce::String label;
};
}
