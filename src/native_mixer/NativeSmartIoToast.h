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
    static constexpr int preferredWidth=334,preferredHeight=84;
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
        // Keep imagery and text in separate centred columns (also when the
        // browser dock leaves only a narrow mixer pane).
        const float artWidth=juce::jmin(128.f,body.getWidth()*.405f);
        const auto art=juce::Rectangle<float>(body.getX()+5.f,body.getCentreY()-30.f,artWidth,60.f).toNearestInt();
        paintArtwork(g,art,phase,juce::Time::getMillisecondCounter()-started);
        const int textHeight=hint.isEmpty()?39:55;
        auto text=juce::Rectangle<int>(art.getRight()+12,juce::roundToInt(body.getCentreY())-textHeight/2,
            juce::jmax(0,juce::roundToInt(body.getRight())-art.getRight()-24),textHeight);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,true));
        g.setColour(juce::Colour(0xfff4fafc));
        g.drawFittedText(device,text.removeFromTop(20),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
        g.setColour(accent);
        g.drawFittedText(caption(),text.removeFromTop(17),juce::Justification::centredLeft,1);
        if(hint.isNotEmpty()){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(10.5f));
            g.setColour(juce::Colour(0xffa4b6bf));
            g.drawFittedText(hint,text,juce::Justification::centredLeft,1);
        }
        if(fading)g.endTransparencyLayer();
    }
private:
    static constexpr juce::uint32 blinkAt=980u, blinkClose=55u, blinkEnds=1130u,
                                  settleEnds=440u, lookEnds=1750u, glanceRamp=140u, idlePeriod=3650u;
    static juce::uint32 expressionCue(Stage stage,juce::uint32 elapsed) noexcept {
        // Repeated natural blinks only during the long setup state.
        return stage==Stage::preparing?elapsed%idlePeriod:elapsed;
    }
    static void paintArtwork(juce::Graphics& g,juce::Rectangle<int> art,Stage stage,
                             juce::uint32 elapsed){
        static const auto pet=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_robo_pet_png,NativeMixerArtworkBinary::smart_io_robo_pet_pngSize);
        static const auto product=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_audio_interface_png,NativeMixerArtworkBinary::smart_io_audio_interface_pngSize);
        const auto scene=art.toFloat();
        if(pet.isValid()){
            const float k=float(juce::jmin(elapsed,settleEnds))/float(settleEnds);
            const float bounce=std::sin(k*juce::MathConstants<float>::pi)*1.5f;
            const auto lane=scene.withLeft(scene.getX()+scene.getWidth()*.615f).translated(0.f,-bounce);
            const auto petBox=juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(
                pet.getBounds().toFloat(),lane);
            const float entranceTilt=-.034f*std::sin(k*juce::MathConstants<float>::pi);
            const float tilt=entranceTilt+.064f*glanceAmount(stage,elapsed);
            if(std::abs(tilt)<.001f){
                g.drawImage(pet,petBox);
                paintEyes(g,petBox,stage,elapsed);
            }else{
                // Two clipped regions of ONE cached PNG, not separate sprites.
                // A tiny overlap at the neck keeps the body and head joined.
                constexpr float cut=.628f;
                constexpr float overlap=.85f;
                const float neckY=petBox.getY()+petBox.getHeight()*cut;
                {
                    juce::Graphics::ScopedSaveState body(g);
                    g.reduceClipRegion(petBox.withTop(neckY-overlap).toNearestInt());
                    g.drawImage(pet,petBox);
                }
                {
                    juce::Graphics::ScopedSaveState head(g);
                    const auto headMask=petBox.withBottom(neckY+overlap);
                    g.addTransform(juce::AffineTransform::rotation(tilt,petBox.getX()+petBox.getWidth()*.48f,neckY));
                    g.reduceClipRegion(headMask.toNearestInt());
                    g.drawImage(pet,petBox);
                    paintEyes(g,petBox,stage,elapsed); // visor follows head pivot
                }
            }
        }
        if(product.isValid()){
            // A wider foreground interface with LEDs facing the viewer. The
            // overlap is at the left of the robot; both of its feet remain visible.
            auto base=scene.withWidth(scene.getWidth()*.735f).removeFromBottom(scene.getHeight()*.50f);
            base.translate(0.f,-1.5f);
            g.drawImage(product,base,juce::RectanglePlacement(juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid));
        }
    }
    static float glanceAmount(Stage stage,juce::uint32 elapsed) noexcept {
        if(stage!=Stage::preparing)return 0.f;
        const auto cue=expressionCue(stage,elapsed);
        if(cue<blinkEnds||cue>=lookEnds)return 0.f;
        const auto edge=juce::jmin(cue-blinkEnds,lookEnds-cue);
        const auto t=float(juce::jmin(edge,glanceRamp))/float(glanceRamp);
        return t*t*(3.f-2.f*t);
    }
    static void paintEyes(juce::Graphics& g,juce::Rectangle<float> box,Stage stage,juce::uint32 elapsed){
        const auto cue=expressionCue(stage,elapsed);
        const bool blink=cue>=blinkAt&&cue<blinkEnds;
        const bool thinking=stage==Stage::preparing;
        if(!blink&&!thinking)return; // Show the approved expression directly from the PNG.
        const auto t=blink?cue-blinkAt:0u;
        const float opening=!blink?1.f:t<=blinkClose?1.f-float(t)/float(blinkClose):
            float(t-blinkClose)/float(blinkEnds-blinkAt-blinkClose);
        const float shift=.035f*glanceAmount(stage,elapsed);
        const auto patch=[&](float x,float y,float w,float h){
            const auto a=juce::Rectangle<float>(box.getX()+(x-w*.5f)*box.getWidth(),
                box.getY()+(y-h*.5f)*box.getHeight(),w*box.getWidth(),h*box.getHeight());
            juce::ColourGradient tint(juce::Colour(0xff111d36),a.getX(),a.getY(),
                                      juce::Colour(0xff0b1629),a.getRight(),a.getBottom(),false);
            g.setGradientFill(tint);g.fillEllipse(a);
        };
        // Only the glowing eye areas are overlaid; original visor and shell stay intact.
        patch(.228f,.353f,.235f,.24f);
        patch(.558f,.389f,.258f,.247f);
        g.setColour(juce::Colour(0xff44e7ff));
        for(const auto eye:{juce::Point<float>{.228f,.353f},juce::Point<float>{.558f,.389f}}){
            const float w=box.getWidth()*(thinking?.13f:.164f);
            const float h=juce::jmax(.8f,box.getHeight()*(thinking?.152f:.20f)*opening);
            const float x=box.getX()+(eye.x+shift)*box.getWidth();
            const float y=box.getY()+eye.y*box.getHeight();
            g.fillEllipse(x-w*.5f,y-h*.5f,w,h);
        }
    }
    void scheduleNextFrame(juce::uint32 elapsed){
        // Full work only during the short settle, blink and fade.
        const auto cue=expressionCue(phase,elapsed);
        const auto base=elapsed-cue;
        juce::uint32 next=life-140u;
        const bool glanceMoving=phase==Stage::preparing&&
            ((cue>=blinkEnds&&cue<blinkEnds+glanceRamp)||(cue>=lookEnds-glanceRamp&&cue<lookEnds));
        if(elapsed>=next||elapsed<settleEnds||glanceMoving||(cue>=blinkAt&&cue<blinkEnds))
            next=elapsed+16u;
        else if(cue<blinkAt)next=juce::jmin(next,base+blinkAt);
        else if(phase==Stage::preparing){
            const auto change=cue<lookEnds-glanceRamp?base+lookEnds-glanceRamp:base+idlePeriod;
            next=juce::jmin(next,change);
        }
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
    bool animateIn=false;
};
} // namespace armix::native_mixer
