// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include "NativeMixerArtworkBinary.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

namespace armix::native_mixer {
// Presentation only. The caller supplies the lifecycle receipt; the timer
// never advances Preparing to Ready and never touches the audio engine.
class NativeSmartIoToast final : public juce::Component, private juce::Timer {
public:
    static constexpr int preferredWidth=318,preferredHeight=76;
    enum class Stage { detected, preparing, deviceReady, routeReady };
    NativeSmartIoToast() {
        setInterceptsMouseClicks(false,false);
        setWantsKeyboardFocus(false);
    }
    void present(Stage stage,const juce::String& endpoint,const juce::String& detail,bool verifiedPs22=false) {
        if(endpoint.isEmpty()){dismiss();return;}
        phase=stage;
        showPs22=verifiedPs22;
        device=endpoint.substring(0,96);
        hint=detail.substring(0,96);
        setTitle(caption());
        setDescription(device + " - " + hint);
        started=juce::Time::getMillisecondCounter();
        life=stage==Stage::preparing?30'000u:stage==Stage::detected?5'000u:3'600u;
        animateIn=!isVisible();
        visibility=animateIn?0.f:1.f;
        setVisible(true);
        scheduleNextFrame(0u);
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
        const bool fading=visibility<1.f;
        if(fading)g.beginTransparencyLayer(visibility);
        const auto body=juce::Rectangle<float>(4.f,3.f+dy,w-8.f,h-11.f);
        g.setColour(juce::Colour(0x69000000));
        g.fillRoundedRectangle(body.translated(0.f,3.f).expanded(1.f),13.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff273139),
            body.getX(),body.getY(),juce::Colour(0xff161c22),body.getX(),body.getBottom(),false));
        g.fillRoundedRectangle(body,13.f);
        const auto accent=(phase==Stage::preparing||phase==Stage::detected)?juce::Colour(0xff65dde9):juce::Colour(0xff79e1ae);
        g.setColour(accent.withAlpha(.50f));
        g.drawRoundedRectangle(body,13.f,1.f);
        const auto art=body.withWidth(84.f).reduced(4.f,4.f).toNearestInt();
        static const auto sprite=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_toast_png,NativeMixerArtworkBinary::smart_io_toast_pngSize);
        const auto elapsed=juce::Time::getMillisecondCounter()-started;
        if(sprite.isValid()){
            if(!showPs22||!paintPs22(g,art,sprite,phase,elapsed)){
                const auto transform=juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(
                    sprite.getBounds().toFloat(),art.toFloat());
                g.drawImageTransformed(sprite,transform);
                juce::Graphics::ScopedSaveState eyeState(g);
                g.addTransform(transform);
                paintEyes(g,phase,elapsed);
            }
        }
        auto text=body.toNearestInt().withTrimmedLeft(87).withTrimmedRight(10).reduced(0,5);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
        g.setColour(accent);
        g.drawFittedText(caption(),text.removeFromTop(16),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        g.setColour(juce::Colour(0xfff4fafc));
        g.drawFittedText(device,text.removeFromTop(20),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
        g.setColour(juce::Colour(0xff96adb7));
        g.drawFittedText(hint,text,juce::Justification::centredLeft,1);
        if(fading)g.endTransparencyLayer();
    }
private:
    static constexpr juce::uint32 blinkAt=840u,blinkEnds=1000u,lookEnds=1740u;
    static bool paintPs22(juce::Graphics& g,juce::Rectangle<int> art,const juce::Image& pet,
                          Stage stage,juce::uint32 elapsed){
        static const auto product=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_maono_ps22_png,NativeMixerArtworkBinary::smart_io_maono_ps22_pngSize);
        if(!product.isValid())return false;
        const auto base=art.withTrimmedTop(12);
        g.drawImageWithin(product,base.getX(),base.getY(),base.getWidth(),base.getHeight(),juce::RectanglePlacement::centred);
        juce::Graphics::ScopedSaveState petState(g);
        constexpr float scale=.50f;
        g.addTransform(juce::AffineTransform::scale(scale).translated(
            float(art.getRight())-32.f-131.f*scale,float(art.getY())-24.f*scale));
        // Crop the character away from the generic interface artwork without moving its eyes.
        static const auto mask=[]{
            juce::Path bounds;bounds.startNewSubPath(130.f,39.f);
            bounds.lineTo(144.f,28.f);bounds.lineTo(152.f,24.f);bounds.lineTo(174.f,23.f);
            bounds.lineTo(188.f,31.f);bounds.lineTo(190.f,54.f);bounds.lineTo(185.f,63.f);
            bounds.lineTo(179.f,74.f);bounds.lineTo(166.f,74.f);bounds.lineTo(166.f,62.f);
            bounds.lineTo(143.f,58.5f);bounds.lineTo(131.f,54.f);bounds.closeSubPath();
            return bounds;
        }();
        g.reduceClipRegion(mask);
        g.drawImageAt(pet,0,0);
        paintEyes(g,stage,elapsed);
        return true;
    }
    static void paintEyes(juce::Graphics& g,Stage stage,juce::uint32 elapsed){
        const bool blink=elapsed>=blinkAt&&elapsed<blinkEnds;
        const bool thinking=stage==Stage::preparing;
        const bool happy=stage==Stage::routeReady;
        if(!blink&&!thinking&&!happy)return; // idle eyes are part of the cached PNG
        // Editable Figma artwork uses a flat visor. Overpaint only the original eye pixels.
        g.setColour(juce::Colour(0xff20343f));
        g.fillRect(151.5f,41.5f,6.5f,11.f);
        g.fillRect(167.f,41.5f,7.f,11.f);
        const float aperture=blink?std::abs(float(elapsed-blinkAt)-80.f)/80.f:1.f;
        const float glance=thinking&&elapsed<lookEnds&&elapsed>=blinkEnds?2.1f:0.f;
        g.setColour(juce::Colour(happy?0xff94f2be:0xff7ce2eb));
        for(const float centre:{154.5f,170.1f}){
            const float x=centre+glance;
            if(happy&&!blink){
                juce::Path smile;
                smile.startNewSubPath(x-3.25f,49.2f);
                smile.quadraticTo(x,41.3f,x+3.25f,49.2f);
                g.strokePath(smile,juce::PathStrokeType(2.25f,juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
            }else{
                const float height=juce::jmax(1.55f,(thinking?6.2f:8.6f)*aperture);
                g.fillRoundedRectangle(x-2.35f,47.1f-height*.5f,4.7f,height,2.f);
            }
        }
    }
    void scheduleNextFrame(juce::uint32 elapsed){
        // During the hold, wake only for scheduled expression changes and fade-out.
        juce::uint32 next=life-140u;
        if(elapsed>=next||(animateIn&&elapsed<180u)||(elapsed>=blinkAt&&elapsed<blinkEnds))
            next=elapsed+16u;
        else if(elapsed<blinkAt)next=juce::jmin(next,blinkAt);
        else if(phase==Stage::preparing&&elapsed<lookEnds)next=juce::jmin(next,lookEnds);
        startTimer(int(juce::jmax(1u,next-elapsed)));
    }
    void timerCallback() override {
        const auto elapsed=juce::Time::getMillisecondCounter()-started;
        if(elapsed>=life){dismiss();return;}
        if(animateIn&&elapsed<180u)visibility=float(elapsed)/180.f;
        else if(life-elapsed<=140u)visibility=float(life-elapsed)/140.f;
        else visibility=1.f;
        scheduleNextFrame(elapsed);
        repaint();
    }
    Stage phase=Stage::preparing;
    juce::String device,hint;
    juce::uint32 started=0,life=3'600;
    float visibility=0.f;
    bool animateIn=false,showPs22=false;
};
} // namespace armix::native_mixer
