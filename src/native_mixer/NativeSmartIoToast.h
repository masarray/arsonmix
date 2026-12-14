// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include "NativeMixerArtworkBinary.h"
#include "SmartIoRobotMotion.h"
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
        if(!isVisible())motionStarted=started;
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
        const auto now=juce::Time::getMillisecondCounter();
        const auto motionAge=now-motionStarted;
        paintArtwork(g,art,phase,motionAge,smartIoRobotPose(motionAge,motionStarted));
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
    static constexpr juce::uint32 settleEnds=440u;
    static void paintArtwork(juce::Graphics& g,juce::Rectangle<int> art,Stage stage,
                             juce::uint32 motionAge,const SmartIoRobotPose& pose){
        static const auto pet=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_robo_pet_png,NativeMixerArtworkBinary::smart_io_robo_pet_pngSize);
        static const auto product=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_audio_interface_png,NativeMixerArtworkBinary::smart_io_audio_interface_pngSize);
        const auto scene=art.toFloat();
        if(pet.isValid()){
            const float k=float(juce::jmin(motionAge,settleEnds))/float(settleEnds);
            const float bounce=std::sin(k*juce::MathConstants<float>::pi)*1.5f;
            const auto lane=scene.withLeft(scene.getX()+scene.getWidth()*.615f).translated(0.f,-bounce);
            const auto petBox=juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(
                pet.getBounds().toFloat(),lane);
            const float tilt=.074f*pose.head;
            if(std::abs(tilt)<.001f){
                g.drawImage(pet,petBox);
                paintFace(g,petBox,stage,pose);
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
                    const float pivotX=petBox.getX()+petBox.getWidth()*.48f;
                    const float squeeze=1.f-.051f*std::abs(pose.head);
                    const auto rotation=juce::AffineTransform::translation(-pivotX,0.f)
                        .scaled(squeeze,1.f).translated(pivotX,0.f)
                        .followedBy(juce::AffineTransform::rotation(tilt,pivotX,neckY))
                        .translated(pose.head*1.15f,0.f);
                    g.addTransform(rotation);
                    g.reduceClipRegion(headMask.toNearestInt());
                    g.drawImage(pet,petBox);
                    paintFace(g,petBox,stage,pose); // visor follows head pivot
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
    static void paintFace(juce::Graphics& g,juce::Rectangle<float> box,Stage stage,
                          const SmartIoRobotPose& pose){
        if(box.isEmpty())return;
        juce::Graphics::ScopedSaveState visorState(g);
        g.addTransform(juce::AffineTransform::scale(box.getWidth(),box.getHeight())
            .translated(box.getX(),box.getY()));
        // Repaint only the inner glass. Keep the actual PNG helmet, bevel,
        // ears and shell. The original still serves as a complete asset preview.
        static const auto glass=[] {
            juce::Path p;p.startNewSubPath(.092f,.365f);
            p.cubicTo(.105f,.241f,.167f,.196f,.251f,.199f);
            p.cubicTo(.370f,.198f,.617f,.218f,.681f,.287f);
            p.cubicTo(.763f,.348f,.737f,.478f,.694f,.516f);
            p.cubicTo(.647f,.583f,.503f,.573f,.400f,.568f);
            p.cubicTo(.267f,.565f,.159f,.529f,.122f,.473f);
            p.cubicTo(.091f,.434f,.078f,.401f,.092f,.365f);
            p.closeSubPath();return p;
        }();
        g.reduceClipRegion(glass);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff23374c),.11f,.213f,
                                               juce::Colour(0xff091326),.55f,.556f,false));
        g.fillPath(glass);
        // In-glass reflection stays put. LED shapes move underneath.
        juce::Path reflection;
        reflection.startNewSubPath(.155f,.291f);reflection.quadraticTo(.226f,.211f,.370f,.231f);
        reflection.lineTo(.31f,.278f);reflection.quadraticTo(.223f,.251f,.155f,.311f);reflection.closeSubPath();
        g.setColour(juce::Colour(0x293fc9ef));g.fillPath(reflection);

        const bool ready=stage==Stage::routeReady;
        const bool thinking=stage==Stage::preparing;
        const auto glow=juce::Colour(ready?0xff59f4ff:0xff3bdeff);
        for(const auto eye:{juce::Point<float>{.247f,.359f},juce::Point<float>{.545f,.391f}}){
            const float w=(eye.x<.4f?.145f:.164f)*(thinking?.95f:1.f);
            const float h=juce::jmax(.013f,(thinking?.17f:.197f)*pose.eyelid);
            const float x=eye.x+pose.gaze*.046f;
            const float y=eye.y-std::abs(pose.gaze)*.016f;
            const juce::Rectangle<float> pupil(x-w*.5f,y-h*.5f,w,h);
            g.setColour(glow.withAlpha(.15f));g.fillEllipse(pupil.expanded(.020f,.010f));
            g.setColour(glow);g.fillEllipse(pupil);
            if(pose.eyelid>.72f){
                g.setColour(juce::Colour(0xffd1fdff));
                g.fillEllipse(x+w*.14f,y-h*.29f,.020f,.016f);
            }
        }
        const float mouthY=.486f-(thinking?.014f:0.f);
        const float mx=.381f+pose.gaze*.018f;
        juce::Path smile;smile.startNewSubPath(mx-.045f,mouthY);
        smile.quadraticTo(mx,mouthY+(ready?.051f:thinking?.021f:.038f),mx+.047f,mouthY+.004f);
        g.setColour(glow.withAlpha(.92f));
        g.strokePath(smile,juce::PathStrokeType(.011f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    void scheduleNextFrame(juce::uint32 elapsed){
        const auto age=juce::Time::getMillisecondCounter()-motionStarted;
        const auto pose=smartIoRobotPose(age,motionStarted);
        const auto remaining=life-elapsed;
        const auto fade=remaining<140u?16u:remaining-140u+1u;
        const auto interval=(animateIn&&elapsed<180u)||age<settleEnds?16u:pose.nextFrame;
        startTimer(int(juce::jmax(1u,juce::jmin(fade,interval))));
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
    juce::uint32 started=0,motionStarted=0,life=3'600;
    float visibility=0.f;
    bool animateIn=false;
};
} // namespace armix::native_mixer
