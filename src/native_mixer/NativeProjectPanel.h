// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "NativeProjectIntent.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
class NativeProjectPanel final:public juce::Component {
public:
    explicit NativeProjectPanel(const HardwareArtwork& art):artwork(art){
        setOpaque(true);
        for(auto* b:{&cancel,&accept}){
            panelSilicone(*b);b->setLookAndFeel(&look);addAndMakeVisible(*b);
        }
        addAndMakeVisible(close);
        close.setComponentID("project.cancel.close");
        cancel.setComponentID("project.cancel");
        accept.setComponentID("project.confirm");
        cancel.onClick=close.onClick=[this]{finish(false);};
        accept.onClick=[this]{finish(true);};
    }
    ~NativeProjectPanel()override{cancel.setLookAndFeel(nullptr);accept.setLookAndFeel(nullptr);}
    void open(ProjectIntent next){
        pending=std::move(next);
        const auto action=pending->action;
        title=action==ProjectAction::resetIo?"Reset I/O":action==ProjectAction::archive?"Open session archive":"New Project";
        message=pending->live?
            (action==ProjectAction::defaults?
                "Start fresh with your saved I/O port definitions? Your current project is archived. The verified audio device stays ready.":
                "Start a new mixer? Your current project stays active while it is archived. The verified audio device stays ready."):
            action==ProjectAction::resetIo?
            "Replace only logical I/O port definitions? Mixer, FX and shortcuts are retained; a backup is archived.":
            action==ProjectAction::archive?
            "The current saved mixer is archived first. Opening the archive will not arm audio output.":
            "Create a new offline mixer? The current saved session is archived. No audio output will be armed.";
        accept.setButtonText(action==ProjectAction::archive?"Open archive":title);
        setVisible(true);toFront(false);repaint();
        if(isShowing())cancel.grabKeyboardFocus();
    }
    void dismiss(){pending.reset();setVisible(false);}
    std::function<void(std::optional<ProjectIntent>)> onChoice;
    bool keyPressed(const juce::KeyPress& k)override{
        if(k.getKeyCode()==juce::KeyPress::escapeKey){finish(false);return true;}
        return false;
    }
    void resized()override{
        auto body=getLocalBounds().reduced(14);
        auto header=body.removeFromTop(30);
        const int size=armix::ui::FloatingCloseButton::extent;
        close.setBounds(header.removeFromRight(size).withSizeKeepingCentre(size,size));
        auto actions=body.removeFromBottom(UtilityMetrics::action);
        accept.setBounds(actions.removeFromRight(120));
        actions.removeFromRight(8);
        cancel.setBounds(actions.removeFromRight(76));
    }
    void paint(juce::Graphics& g)override{
        artwork.drawUtilityMetal(g,getLocalBounds());
        auto area=getLocalBounds().reduced(14);
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(15.f,juce::Font::bold));
        g.drawFittedText(title,area.removeFromTop(30).withTrimmedRight(30),juce::Justification::centredLeft,1);
        area.removeFromTop(6);area.removeFromBottom(UtilityMetrics::action+8);
        artwork.drawUtilityMetal(g,area,true);
        g.setColour(juce::Colour(0xffe3edf0));g.setFont(juce::FontOptions(13.f));
        g.drawFittedText(message,area.reduced(9,5),juce::Justification::centredLeft,4);
    }
private:
    void finish(bool confirm){
        if(!pending)return;
        auto choice=confirm?pending:std::nullopt;
        dismiss();
        if(auto cb=onChoice)cb(std::move(choice));
    }
    const HardwareArtwork& artwork;
    NativePanelLook look;
    armix::ui::FloatingCloseButton close{"Close project confirmation"};
    juce::TextButton cancel{"Cancel"},accept{"New Project"};
    std::optional<ProjectIntent> pending;
    juce::String title,message;
};
}
