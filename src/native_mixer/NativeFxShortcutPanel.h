// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
// A selector (not a global key capture) cannot accidentally invoke an
// existing mixer/PANIC shortcut while the operator is editing its binding.
class NativeFxShortcutPanel final : public juce::Component {
public:
    using Commit = std::function<juce::String(int,int,bool)>;
    enum class Target { fx, soundPad };
    NativeFxShortcutPanel(juce::String title,int currentKey,int currentModifiers,Commit commit,Target target=Target::fx)
        : apply(std::move(commit)) {
        setLookAndFeel(&look);
        const bool pad=target==Target::soundPad;
        heading.setText((pad?juce::String("SoundPad shortcut | "):juce::String::fromUTF8("FX shortcut \xc2\xb7 "))+title,juce::dontSendNotification);
        feedback.setText(pad?"Choose one shortcut for this pad. Saving does not play a sample.":
            "Reuse a shortcut on compatible FX to control them together.",juce::dontSendNotification);
        if(pad){close.setTitle("Close SoundPad shortcut");close.setTooltip("Close SoundPad shortcut");}
        key.setName("Shortcut key");
        key.setTextWhenNothingSelected("Select key");
        for(int k='A';k<='Z';++k)key.addItem(juce::String::charToString(k),k);
        for(int k='0';k<='9';++k)key.addItem(juce::String::charToString(k),k);
        for(int k=0;k<24;++k)key.addItem("F"+juce::String(k+1),0x70+k);
        for(int k=0;k<10;++k)key.addItem("Numpad "+juce::String(k),0x60+k);
        for(const auto& named:std::initializer_list<std::pair<int,const char*>>{
            {0x08,"Backspace"},{0x09,"Tab"},{0x0c,"Clear"},{0x0d,"Enter"},{0x13,"Pause"},
            {0x14,"Caps Lock"},{0x1b,"Esc"},{0x20,"Space"},{0x21,"Page Up"},{0x22,"Page Down"},
            {0x23,"End"},{0x24,"Home"},{0x25,"Left"},{0x26,"Up"},{0x27,"Right"},{0x28,"Down"},
            {0x2c,"Print Screen"},{0x2d,"Insert"},{0x2e,"Delete"},
            {0x6a,"Numpad *"},{0x6b,"Numpad +"},{0x6c,"Numpad separator"},
            {0x6d,"Numpad -"},{0x6e,"Numpad decimal"},{0x6f,"Numpad /"},
            {0x90,"Num Lock"},{0x91,"Scroll Lock"},
            {0xba,"; (OEM 1)"},{0xbb,"= (OEM Plus)"},{0xbc,", (OEM Comma)"},
            {0xbd,"- (OEM Minus)"},{0xbe,". (OEM Period)"},{0xbf,"/ (OEM 2)"},{0xc0,"` (OEM 3)"},
            {0xdb,"[ (OEM 4)"},{0xdc,"Backslash (OEM 5)"},{0xdd,"] (OEM 6)"},
            {0xde,"Apostrophe (OEM 7)"},{0xdf,"OEM 8"},{0xe2,"OEM 102"}})
            key.addItem(named.second,named.first);
        key.setSelectedId(currentKey,juce::dontSendNotification);
        modifiers={&alt,&ctrl,&shift,&win};
        for(std::size_t i=0;i<modifiers.size();++i)
            modifiers[i]->setToggleState((currentModifiers&(1<<i))!=0,juce::dontSendNotification);
        for(auto* c:std::initializer_list<juce::Component*>{&heading,&key,&alt,&ctrl,&shift,&win,&feedback,&save,&remove,&cancel,&close})
            addAndMakeVisible(*c);
        save.setEnabled(key.getSelectedId()!=0);remove.setVisible(currentKey!=0);
        key.onChange=[this]{save.setEnabled(key.getSelectedId()!=0);};
        save.onClick=[this]{submit(false);};
        remove.onClick=[this]{submit(true);};
        cancel.onClick=close.onClick=[this]{dismiss();};
        close.setComponentID(pad?"soundpad.shortcut.close":"fx.shortcut.close");
        setSize(434,164);
    }
    ~NativeFxShortcutPanel()override{setLookAndFeel(nullptr);}
    void resized()override{
        auto area=getLocalBounds().reduced(12,8);
        auto header=area.removeFromTop(25);
        constexpr int size=armix::ui::FloatingCloseButton::extent;
        close.setBounds(header.removeFromRight(size).withSizeKeepingCentre(size,size));
        heading.setBounds(header.withTrimmedRight(6));key.setBounds(area.removeFromTop(26));
        auto row=area.removeFromTop(28);
        for(auto* button:modifiers)button->setBounds(row.removeFromLeft(79));
        feedback.setBounds(area.removeFromTop(29));
        cancel.setBounds(area.removeFromRight(83));save.setBounds(area.removeFromRight(83));
        remove.setBounds(area.removeFromRight(98));
    }
private:
    void dismiss(){
        if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();
    }
    void submit(bool clear){
        const auto vk=key.getSelectedId();
        if(!clear&&vk==0)return;
        int flags=0;
        for(std::size_t i=0;i<modifiers.size();++i)
            if(modifiers[i]->getToggleState())flags|=1<<i;
        const auto error=apply(vk,flags,clear);
        if(error.isEmpty())dismiss();
        else feedback.setText(error,juce::dontSendNotification);
    }
    NativePanelLook look;
    juce::Label heading,feedback;
    juce::ComboBox key;
    juce::ToggleButton alt{"Alt"},ctrl{"Ctrl"},shift{"Shift"},win{"Win"};
    std::array<juce::ToggleButton*,4> modifiers{};
    juce::TextButton save{"Save"},remove{"Remove"},cancel{"Cancel"};
    armix::ui::FloatingCloseButton close{"Close FX shortcut"};
    Commit apply;
};
}
