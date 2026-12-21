// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <utility>

namespace armix::native_mixer {
// Presentation only: all state comes from the BrowserRuntime receipt and
// every toggle goes through the existing acknowledged runtime command.
class BrowserShieldsPanel final : public juce::Component, private juce::Timer {
public:
    struct State {
        juce::String host, status, count, detail, button;
        bool canToggle=false, active=false, canInspect=false;
    };
    BrowserShieldsPanel(std::function<State()> read, std::function<bool()> toggle,
                        std::function<void()> inspect={})
        :read_(std::move(read)),toggle_(std::move(toggle)),inspect_(std::move(inspect)){
        setTitle("Perlindungan Browser");
        style(host_,16.f,0xffe7f1f4);style(state_,12.f,0xffa8b9c1);
        style(count_,17.f,0xfff0f6f8);style(scope_,11.f,0xffa8b9c1);
        style(section_,12.f,0xff86e5cb);style(detail_,12.f,0xffbfcdd3);
        scope_.setText("Hitungan jaringan sepanjang sesi BrowserRuntime",juce::dontSendNotification);
        section_.setText("Detail perlindungan",juce::dontSendNotification);
        for(auto* label:{&host_,&state_,&count_,&scope_,&section_,&detail_})addAndMakeVisible(*label);
        toggleButton_.setTitle("Ubah filter iklan untuk semua situs");
        toggleButton_.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff34474f));
        toggleButton_.setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff19544a));
        toggleButton_.setColour(juce::TextButton::textColourOffId,juce::Colour(0xffe9f4f3));
        toggleButton_.setColour(juce::TextButton::textColourOnId,juce::Colour(0xffe5fff4));
        toggleButton_.onClick=[this]{
            if(!read_||!read_().canToggle)return;
            if(toggle_&&toggle_())holdUntil_=juce::Time::getMillisecondCounter()+500u;
            timerCallback();
        };
        addAndMakeVisible(toggleButton_);
        inspectButton_.setTitle("Periksa filter pada halaman aktif");
        inspectButton_.onClick=[this]{if(inspect_&&read_&&read_().canInspect)inspect_();};
        addChildComponent(inspectButton_);
        setSize(320,198);timerCallback();startTimerHz(4);
    }
    ~BrowserShieldsPanel() override {stopTimer();}
    void paint(juce::Graphics& g)override{
        const auto box=getLocalBounds().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff252e32),0.f,0.f,
            juce::Colour(0xff1b2327),0.f,box.getBottom(),false));
        g.fillRoundedRectangle(box,10.f);
        g.setColour(juce::Colour(0xff151d21));
        g.fillRoundedRectangle(12.f,65.f,box.getWidth()-24.f,54.f,7.f);
    }
    void resized()override{
        host_.setBounds(12,10,206,26);state_.setBounds(12,35,296,23);
        toggleButton_.setBounds(227,11,81,24);
        count_.setBounds(22,67,276,29);scope_.setBounds(22,94,276,19);
        section_.setBounds(12,123,182,22);detail_.setBounds(12,149,296,43);
        inspectButton_.setBounds(194,122,114,24);
    }
private:
    static void style(juce::Label& l,float size,juce::uint32 ink){
        l.setFont(juce::FontOptions(size));l.setColour(juce::Label::textColourId,juce::Colour(ink));
        l.setJustificationType(juce::Justification::centredLeft);
        l.setBorderSize(juce::BorderSize<int>(0));l.setInterceptsMouseClicks(false,false);
    }
    static void update(juce::Label& l,const juce::String& s){
        if(l.getText()!=s)l.setText(s,juce::dontSendNotification);
    }
    void timerCallback()override{
        const auto s=read_?read_():State{};
        update(host_,s.host);update(state_,s.status);update(count_,s.count);update(detail_,s.detail);
        if(toggleButton_.getButtonText()!=s.button)toggleButton_.setButtonText(s.button);
        toggleButton_.setToggleState(s.active,juce::dontSendNotification);
        const bool waiting=holdUntil_!=0&&static_cast<juce::int32>(holdUntil_-juce::Time::getMillisecondCounter())>0;
        if(!waiting)holdUntil_=0;
        toggleButton_.setEnabled(s.canToggle&&!waiting);
        inspectButton_.setVisible(s.canInspect&&bool(inspect_));
    }
    std::function<State()> read_;std::function<bool()> toggle_;std::function<void()> inspect_;
    juce::Label host_,state_,count_,scope_,section_,detail_;
    juce::TextButton toggleButton_,inspectButton_{"Periksa halaman"};
    juce::uint32 holdUntil_=0;
};
}
