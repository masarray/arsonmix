// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"

namespace armix::native_mixer {
// FX captures only keys delivered to this focused card. SoundPad keeps its
// existing explicit selector. Both save through the same registry.
class NativeFxShortcutPanel final : public juce::Component {
public:
    using Commit = std::function<juce::String(int,int,bool)>;
    using Capture = std::function<bool(bool)>;
    using MapKey = std::function<std::pair<int,int>(const juce::KeyPress&)>;
    enum class Target { fx, soundPad, mixer };
    NativeFxShortcutPanel(juce::String title,int currentKey,int currentModifiers,Commit commit,Target target=Target::fx,
        Capture capture={},MapKey mapKey={})
        : apply(std::move(commit)),capture_(std::move(capture)),mapKey_(std::move(mapKey)),
          currentVk_(currentKey),currentMods_(currentModifiers) {
        setLookAndFeel(&look);
        for(auto* b:{&save,&remove,&cancel})panelUtilityAction(*b);
        const bool pad=target==Target::soundPad;
        heading.setText((pad?juce::String("SoundPad shortcut | "):juce::String::fromUTF8("FX shortcut \xc2\xb7 "))+title,juce::dontSendNotification);
        feedback.setText(pad?"Choose one shortcut for this pad. Saving does not play a sample.":
            target==Target::mixer?"Choose a keyboard shortcut for this mixer control.":
            "Reuse a shortcut on compatible FX to control them together.",juce::dontSendNotification);
        if(capture_){
            configureCaptureCard(title);
            return;
        }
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
        setSize(434,179);
    }
    ~NativeFxShortcutPanel()override{if(capturing_)capture_(false);setLookAndFeel(nullptr);}
    void startCapture(){
        if(capture_&&isShowing()){grabKeyboardFocus();if(!capturing_&&hasKeyboardFocus(true))capturing_=capture_(true);}
    }
    void focusGained(FocusChangeType)override{if(capture_&&!capturing_)capturing_=capture_(true);}
    void focusLost(FocusChangeType)override{if(capturing_){capturing_=false;capture_(false);}}
    bool keyPressed(const juce::KeyPress& pressed)override{
        if(!capture_)return false;
        if(!capturing_)return true;
        if(!mapKey_)return true;
        const auto [vk,mods]=mapKey_(pressed);
        if(vk<=0)return true;
        currentVk_=vk;currentMods_=mods;
        chord.setText(chordLabel(currentVk_,currentMods_),juce::dontSendNotification);
        feedback.setText("Ready to save",juce::dontSendNotification);
        save.setEnabled(true);
        return true;
    }
    void resized()override{
        auto area=getLocalBounds().reduced(12,8);
        auto header=area.removeFromTop(25);
        constexpr int size=armix::ui::FloatingCloseButton::extent;
        close.setBounds(header.removeFromRight(size).withSizeKeepingCentre(size,size));
        heading.setBounds(header.withTrimmedRight(6));
        if(capture_){
            targetLabel.setBounds(area.removeFromTop(22));
            chord.setBounds(area.removeFromTop(UtilityMetrics::field));
            feedback.setBounds(area.removeFromTop(26));
            area=area.removeFromBottom(UtilityMetrics::action);
            cancel.setBounds(area.removeFromRight(67));area.removeFromRight(4);
            save.setBounds(area.removeFromRight(60));area.removeFromRight(4);
            remove.setBounds(area.removeFromRight(72));
            return;
        }
        key.setBounds(area.removeFromTop(UtilityMetrics::field));
        auto row=area.removeFromTop(UtilityMetrics::action);
        for(auto* button:modifiers)button->setBounds(row.removeFromLeft(79));
        feedback.setBounds(area.removeFromTop(29));
        area=area.removeFromBottom(UtilityMetrics::action);
        cancel.setBounds(area.removeFromRight(83));save.setBounds(area.removeFromRight(83));
        remove.setBounds(area.removeFromRight(98));
    }
private:
    static juce::String chordLabel(int vk,int mods){
        juce::String out;
        for(const auto& [bit,name]:std::initializer_list<std::pair<int,const char*>>{{2,"Ctrl + "},{1,"Alt + "},{4,"Shift + "},{8,"Win + "}})
            if(mods&bit)out+=name;
        if((vk>='A'&&vk<='Z')||(vk>='0'&&vk<='9'))return out+juce::String::charToString(vk);
        if(vk>=0x70&&vk<=0x87)return out+"F"+juce::String(vk-0x6f);
        if(vk>=0x60&&vk<=0x69)return out+"Numpad "+juce::String(vk-0x60);
        for(const auto& [keyCode,name]:std::initializer_list<std::pair<int,const char*>>{
            {8,"Backspace"},{9,"Tab"},{13,"Enter"},{27,"Esc"},{32,"Space"},{33,"Page Up"},{34,"Page Down"},
            {35,"End"},{36,"Home"},{37,"Left"},{38,"Up"},{39,"Right"},{40,"Down"},
            {45,"Insert"},{46,"Delete"},{106,"Numpad *"},{107,"Numpad +"},{109,"Numpad -"},{110,"Numpad ."},{111,"Numpad /"}})
            if(vk==keyCode)return out+name;
        return out+"Key 0x"+juce::String::toHexString(vk).toUpperCase();
    }
    void configureCaptureCard(const juce::String& title){
        setWantsKeyboardFocus(true);
        heading.setText(currentVk_?"Change Hotkey":"Assign Hotkey",juce::dontSendNotification);
        targetLabel.setText(title,juce::dontSendNotification);
        chord.setText(currentVk_?chordLabel(currentVk_,currentMods_):
                      juce::String("Press any key or combination"),juce::dontSendNotification);
        chord.setColour(juce::Label::backgroundColourId,juce::Colour(0xff162a33));
        feedback.setText("Compatible FX can share a hotkey",juce::dontSendNotification);
        for(auto* c:std::initializer_list<juce::Component*>{&heading,&targetLabel,&chord,&feedback,&save,&remove,&cancel,&close})
            addAndMakeVisible(*c);
        for(auto* c:std::initializer_list<juce::Component*>{&save,&remove,&cancel,&close})
            c->setMouseClickGrabsKeyboardFocus(false);
        save.setEnabled(currentVk_!=0);remove.setVisible(currentVk_!=0);
        close.setComponentID("fx.shortcut.close");
        save.onClick=[this]{submit(false);};remove.onClick=[this]{submit(true);};
        cancel.onClick=close.onClick=[this]{dismiss();};
        setSize(300,166);
    }
    void dismiss(){
        if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();
    }
    void submit(bool clear){
        const auto vk=capture_?currentVk_:key.getSelectedId();
        if(!clear&&vk==0)return;
        int flags=capture_?currentMods_:0;
        if(!capture_)for(std::size_t i=0;i<modifiers.size();++i)
            if(modifiers[i]->getToggleState())flags|=1<<i;
        const auto error=apply(vk,flags,clear);
        if(error.isEmpty())dismiss();
        else feedback.setText(error,juce::dontSendNotification);
    }
    NativePanelLook look;
    juce::Label heading,targetLabel,chord,feedback;
    juce::ComboBox key;
    juce::ToggleButton alt{"Alt"},ctrl{"Ctrl"},shift{"Shift"},win{"Win"};
    std::array<juce::ToggleButton*,4> modifiers{};
    juce::TextButton save{"Save"},remove{"Remove"},cancel{"Cancel"};
    armix::ui::FloatingCloseButton close{"Close FX shortcut"};
    Commit apply;
    Capture capture_;
    MapKey mapKey_;
    int currentVk_{},currentMods_{};
    bool capturing_=false;
};
}
