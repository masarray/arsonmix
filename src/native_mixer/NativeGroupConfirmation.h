// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
#include <optional>

namespace armix::native_mixer {
struct GroupSelectionIntent {
    std::uint64_t epoch{},workspace{},revision{},roster{};
    juce::String workspaceToken;
    std::vector<std::uint64_t> ids;
    juce::StringArray labels;
    bool operator==(const GroupSelectionIntent&)const=default;
};

// Only confirmation UI. The current bank remains the single selection,
// accepted snapshot and mutation authority.
class NativeGroupConfirmation final:public juce::Component {
public:
    explicit NativeGroupConfirmation(const HardwareArtwork& art):artwork(art){
        setOpaque(true);setLookAndFeel(&look);
        addAndMakeVisible(close);addAndMakeVisible(members);
        for(auto* b:{&cancel,&confirm}){panelSilicone(*b);addAndMakeVisible(*b);}
        close.setComponentID("group.close");cancel.setComponentID("group.cancel");confirm.setComponentID("group.confirm");
        members.setComponentID("group.members");members.setTitle("Exact channels selected for the new Group BUS");
        members.setMultiLine(true);members.setReadOnly(true);members.setScrollbarsShown(true);
        members.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff111e26));
        members.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdceaf1));
        cancel.onClick=close.onClick=[this]{finish(false);};
        confirm.onClick=[this]{finish(true);};
    }
    ~NativeGroupConfirmation()override{setLookAndFeel(nullptr);}
    std::function<void(std::optional<GroupSelectionIntent>)> onChoice;
    void open(GroupSelectionIntent request){
        pending=std::move(request);
        members.setText(juce::String(pending->ids.size())+" selected channels\n"+pending->labels.joinIntoString("\n"),false);
        members.setCaretPosition(0);
        setVisible(true);toFront(false);
        if(isShowing())cancel.grabKeyboardFocus();
    }
    void dismiss(){pending.reset();setVisible(false);}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){finish(false);return true;}
        return false;
    }
    void resized()override{
        auto body=getLocalBounds().reduced(14);
        close.setBounds(body.removeFromTop(28).removeFromRight(24).withSizeKeepingCentre(24,24));
        body.removeFromTop(51);auto keys=body.removeFromBottom(28);
        confirm.setBounds(keys.removeFromRight(132));keys.removeFromRight(10);cancel.setBounds(keys.removeFromRight(90));
        body.removeFromBottom(10);members.setBounds(body);
    }
    void paint(juce::Graphics& g)override{
        artwork.drawUtilityMetal(g,getLocalBounds());
        auto area=getLocalBounds().reduced(14);
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(15.f,juce::Font::bold));
        g.drawText("Create Group BUS",area.removeFromTop(28),juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(12.f));
        g.drawFittedText("Route these channels through a new Group BUS → MAIN. Existing parallel sends stay in place.",
            area.removeFromTop(46),juce::Justification::centredLeft,2);
    }
private:
    NativePanelLook look;
    const HardwareArtwork& artwork;
    armix::ui::FloatingCloseButton close{"Close Group BUS confirmation"};
    juce::TextEditor members;
    juce::TextButton cancel{"Cancel"},confirm{"Create group"};
    std::optional<GroupSelectionIntent> pending;
    void finish(bool confirmChoice){
        if(!pending)return;
        auto result=confirmChoice?std::move(pending):std::nullopt;
        dismiss();
        if(auto cb=onChoice)cb(std::move(result));
    }
};
}
