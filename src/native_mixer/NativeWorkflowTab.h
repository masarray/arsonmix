// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>


namespace armix::native_mixer {
class NativeWorkflowTab final : public juce::Button {
public:
    enum class Workflow : std::size_t { mixer, audioIo, fx, routing, scenes, player, browser, dlms, record, remote };
    static constexpr int svgWidth=126,svgHeight=32,overlap=22,designAdvance=svgWidth-overlap;
    NativeWorkflowTab(const char* title,Workflow workflow)
        :juce::Button(title),kind(workflow){setTitle(title);setWantsKeyboardFocus(true);setToggleable(true);}
    Workflow workflow()const noexcept{return kind;}
    void setActivityIndicator(bool active){
        if(activityIndicator==active)return;
        activityIndicator=active;repaint();
    }

    std::function<bool()> requestWindowMove;

    // A click remains a normal JUCE Button activation. Only a left mouse
    // drag crosses into window chrome; touch/keyboard retain tab semantics.
    void mouseDown(const juce::MouseEvent& e) override{
        moveArmed=e.source.isMouse()&&e.mods.isLeftButtonDown();
        moveConsumed=false;
        juce::Button::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override{
        if(moveConsumed)return;
        if(moveArmed&&e.mods.isLeftButtonDown()&&e.getDistanceFromDragStart()>=5){
            moveArmed=false;
            // The OS can take mouse capture inside this callback. Mark the
            // release consumed before making the request.
            moveConsumed=true;
            setState(buttonNormal);
            if(requestWindowMove&&requestWindowMove())return;
            moveConsumed=false;
        }
        juce::Button::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override{
        moveArmed=false;
        if(moveConsumed)setState(buttonNormal);
        moveConsumed=false;
        juce::Button::mouseUp(e);
    }

    // Same 24px right shoulder and straight baseline as clean-ribbon-v6.js.
    // The host paints the visible overlap, never an overlapping hit target.
    juce::Rectangle<int> faceBounds()const{return getBounds().withWidth(getWidth()+overlap);}
    static void paintWebFace(juce::Graphics& g,juce::Rectangle<float> b,juce::Colour top,
                             juce::Colour mid,juce::Colour bottom,juce::Colour stroke){
        if(b.getWidth()<24.f||b.isEmpty())return;
        const auto end=b.getRight()-24.f, y=b.getY(), h=b.getHeight();
        juce::Path shape;shape.startNewSubPath(b.getX(),y);shape.lineTo(end,y);
        shape.quadraticTo(end+7,y,end+13,y+h*.375f);
        shape.lineTo(b.getRight(),b.getBottom());shape.lineTo(b.getX(),b.getBottom());shape.closeSubPath();
        juce::ColourGradient fill(top,0,y,bottom,0,b.getBottom(),false);
        fill.addColour(.45,mid);g.setGradientFill(fill);g.fillPath(shape);
        g.setColour(stroke);g.strokePath(shape,juce::PathStrokeType(.5f));
    }
    void paintFace(juce::Graphics& g)const{
        const bool active=getToggleState(),hover=isMouseOver();
        paintWebFace(g,faceBounds().toFloat(),
            juce::Colour(active?0xff36b8da: hover?0xff3b4044:0xff303438),
            juce::Colour(active?0xff20a1c3: hover?0xff292e31:0xff1e2225),
            juce::Colour(active?0xff2fa9c8: hover?0xff191d20:0xff121517),
            juce::Colour(0xff53595d));
    }
private:
    const Workflow kind;
    bool moveArmed=false,moveConsumed=false,activityIndicator=false;
    void buttonStateChanged() override {
        if(auto* parent=getParentComponent())parent->repaint(faceBounds());
    }
    void paintButton(juce::Graphics& g,bool hover,bool down)override{
        const bool selected=getToggleState();
        const auto bounds=getLocalBounds();
        if(hasKeyboardFocus(false)){
            const auto centre=bounds.toFloat().getCentre();
            const auto light=juce::Colour(0x326ee6fc);
            g.setGradientFill(juce::ColourGradient(light,centre,light.withAlpha(0.f),
                centre.translated(27.f,0.f),true));
            g.fillEllipse(bounds.toFloat().reduced(5.f,3.f));
        }
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::mixerHeaderCaption());
        g.setColour(juce::Colour(selected?0xff071b24:hover||down?0xffeefaff:0xffe0edf3));
        // Center on the face's visible mass, not the left-biased flat cap.
        const int opticalInset=juce::jmin(6,bounds.getWidth()/10);
        g.drawFittedText(getButtonText(),bounds.reduced(4,0).withTrimmedLeft(2*opticalInset).withTrimmedRight(activityIndicator?10:0),
                         juce::Justification::centred,1,.83f);
        if(activityIndicator){
            g.setColour(juce::Colour(selected?0xff0f755c:0xff81edd3));
            g.fillEllipse(float(bounds.getRight()-9),float(bounds.getCentreY()-3),6.f,6.f);
        }
    }
};
}
