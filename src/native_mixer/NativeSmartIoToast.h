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
        paintArtwork(g,art,phase,juce::Time::getMillisecondCounter()-started,showPs22);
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
    static void paintArtwork(juce::Graphics& g,juce::Rectangle<int> art,Stage stage,
                             juce::uint32 elapsed,bool verifiedPs22){
        static const auto pet=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_robo_pet_png,NativeMixerArtworkBinary::smart_io_robo_pet_pngSize);
        static const auto neutral=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_toast_png,NativeMixerArtworkBinary::smart_io_toast_pngSize);
        const auto petBox=juce::Rectangle<float>(float(art.getRight())-35.f,float(art.getY()),34.f,28.f);
        if(pet.isValid()){
            g.drawImage(pet,petBox,juce::RectanglePlacement::centred);
            paintEyes(g,petBox,stage,elapsed);
        }
        if(verifiedPs22){
            static const auto product=juce::ImageFileFormat::loadFrom(
                NativeMixerArtworkBinary::smart_io_maono_ps22_png,NativeMixerArtworkBinary::smart_io_maono_ps22_pngSize);
            if(product.isValid()){
                // Hardware is foreground; the lower shoulders are naturally occluded.
                const auto base=art.withTrimmedTop(15);
                g.drawImageWithin(product,base.getX(),base.getY(),base.getWidth(),base.getHeight(),juce::RectanglePlacement::centred);
                return;
            }
        }
        if(!neutral.isValid())return;
        // Keep the existing neutral device when the model is unknown. Clip out
        // the former helper from its original combined artwork, not the device.
        const auto transform=juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(
            neutral.getBounds().toFloat(),art.toFloat());
        static const auto neutralDevice=[] {
            juce::Path path;path.startNewSubPath(0.f,48.f);
            path.lineTo(51.f,47.5f);path.lineTo(130.f,59.f);path.lineTo(160.f,66.f);
            path.lineTo(188.f,63.5f);path.lineTo(208.f,63.5f);path.lineTo(208.f,156.f);
            path.lineTo(0.f,156.f);path.closeSubPath();return path;
        }();
        juce::Graphics::ScopedSaveState deviceState(g);
        g.addTransform(transform);
        if(pet.isValid())g.reduceClipRegion(neutralDevice);
        g.drawImageAt(neutral,0,0);
    }
    static void paintEyes(juce::Graphics& g,juce::Rectangle<float> visor,Stage stage,juce::uint32 elapsed){
        const bool blink=elapsed>=blinkAt&&elapsed<blinkEnds;
        const bool thinking=stage==Stage::preparing;
        const bool happy=stage==Stage::routeReady;
        const float opening=blink?std::abs(float(elapsed-blinkAt)-80.f)/80.f:1.f;
        const float glance=thinking&&elapsed>=blinkEnds&&elapsed<lookEnds?1.15f:0.f;
        const float y=visor.getY()+visor.getHeight()*.39f;
        g.setColour(juce::Colour(happy?0xffa9ffdb:0xff8de8ff));
        for(const float position:{.374f,.626f}){
            const float x=visor.getX()+visor.getWidth()*position+glance;
            if(happy&&!blink){
                juce::Path smile;
                smile.startNewSubPath(x-1.8f,y+1.f);
                smile.quadraticTo(x,y-2.3f,x+1.8f,y+1.f);
                g.strokePath(smile,juce::PathStrokeType(1.1f,juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
            }else{
                const float height=juce::jmax(.8f,(thinking?3.35f:4.05f)*opening);
                g.fillRoundedRectangle(x-1.18f,y-height*.5f,2.36f,height,1.15f);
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
