// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include "NativeMixerArtworkBinary.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::native_mixer {
// Presentation only. The caller supplies the lifecycle receipt; the timer
// never advances Preparing to Ready and never touches the audio engine.
class NativeSmartIoToast final : public juce::Component, private juce::Timer {
public:
    enum class Stage { detected, preparing, deviceReady, routeReady };
    NativeSmartIoToast() {
        setInterceptsMouseClicks(false,false);
        setWantsKeyboardFocus(false);
    }
    void present(Stage stage,const juce::String& endpoint,const juce::String& detail) {
        if(endpoint.isEmpty()){dismiss();return;}
        phase=stage;
        device=endpoint.substring(0,96);
        hint=detail.substring(0,96);
        setTitle(caption());
        setDescription(device + " - " + hint);
        started=juce::Time::getMillisecondCounter();
        life=stage==Stage::preparing?30'000u:stage==Stage::detected?5'000u:3'600u;
        animateIn=!isVisible();
        visibility=animateIn?0.f:1.f;
        setVisible(true);
        startTimer(animateIn?33:int(life-139u));
        repaint();
    }
    void dismiss(){stopTimer();setVisible(false);}
    juce::String caption() const {
        switch(phase){
            case Stage::detected:return "Interface detected";
            case Stage::preparing:return "Setting up audio";
            case Stage::routeReady:return "Audio is ready";
            case Stage::deviceReady:return "Audio interface connected";
        }
        return {};
    }
    void paint(juce::Graphics& g) override {
        if(visibility<=0.f)return;
        const auto h=float(getHeight()),w=float(getWidth());
        const auto dy=(1.f-visibility)*8.f;
        g.beginTransparencyLayer(visibility);
        const auto body=juce::Rectangle<float>(4.f,3.f+dy,w-8.f,h-11.f);
        g.setColour(juce::Colour(0x69000000));
        g.fillRoundedRectangle(body.translated(0.f,3.f).expanded(1.f),13.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff273139),
            body.getX(),body.getY(),juce::Colour(0xff161c22),body.getX(),body.getBottom(),false));
        g.fillRoundedRectangle(body,13.f);
        const auto accent=(phase==Stage::preparing||phase==Stage::detected)?juce::Colour(0xff65dde9):juce::Colour(0xff79e1ae);
        g.setColour(accent.withAlpha(.50f));
        g.drawRoundedRectangle(body,13.f,1.f);
        const auto art=body.withWidth(94.f).reduced(4.f,5.f).toNearestInt();
        static const auto sprite=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_toast_png,NativeMixerArtworkBinary::smart_io_toast_pngSize);
        if(sprite.isValid())g.drawImageWithin(sprite,art.getX(),art.getY(),art.getWidth(),art.getHeight(),juce::RectanglePlacement::centred);
        auto text=body.toNearestInt().withTrimmedLeft(100).withTrimmedRight(11).reduced(0,7);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
        g.setColour(accent);
        g.drawFittedText(caption(),text.removeFromTop(18),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        g.setColour(juce::Colour(0xfff4fafc));
        g.drawFittedText(device,text.removeFromTop(23),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
        g.setColour(juce::Colour(0xff96adb7));
        g.drawFittedText(hint,text,juce::Justification::centredLeft,1);
        g.endTransparencyLayer();
    }
private:
    void timerCallback() override {
        const auto elapsed=juce::Time::getMillisecondCounter()-started;
        if(elapsed>=life){dismiss();return;}
        if(animateIn&&elapsed<180u)visibility=float(elapsed)/180.f;
        else if(life-elapsed<140u)visibility=float(life-elapsed)/140.f;
        else {
            visibility=1.f;
            // One wake on fade-out while holding; no polling/repainting in steady state.
            startTimer(int(life-elapsed-140u)+1);
        }
        if(life-elapsed<140u)startTimer(33);
        repaint();
    }
    Stage phase=Stage::preparing;
    juce::String device,hint;
    juce::uint32 started=0,life=3'600;
    float visibility=0.f;
    bool animateIn=false;
};
} // namespace armix::native_mixer
