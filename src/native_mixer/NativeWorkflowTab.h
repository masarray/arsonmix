// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace armix::native_mixer {
class NativeWorkflowTab final : public juce::Button {
public:
    NativeWorkflowTab(const char* title,juce::uint32 colour):juce::Button(title),tone(colour){setTitle(title);setWantsKeyboardFocus(true);}
private:
    const juce::Colour tone;
    void paintButton(juce::Graphics& g,bool hover,bool down) override {
        const auto w=float(getWidth()),h=float(getHeight());
        if(w<20.f||h<10.f)return;
        const bool selected=getToggleState();
        juce::Path face;face.startNewSubPath(1.f,h-1.f);face.lineTo(1.f,6.f);
        face.quadraticTo(1.f,2.f,6.f,2.f);face.lineTo(w-15.f,2.f);
        face.quadraticTo(w-10.f,2.f,w-7.f,9.f);face.lineTo(w-1.f,h-1.f);face.closeSubPath();
        const auto low=juce::Colour(0xff101a20).interpolatedWith(tone,selected?.17f:.12f);
        const auto hi=juce::Colour(0xff27313b).interpolatedWith(tone,down?.63f:selected?.42f:hover?.37f:.25f);
        juce::ColourGradient fill(hi,0,2,low.darker(.35f),0,h,false);
        fill.addColour(.54,low);
        g.setGradientFill(fill);g.fillPath(face);
        g.setColour(juce::Colour(0xff080d10));g.strokePath(face,juce::PathStrokeType(1.f));
        g.setColour(hi.brighter(.25f).withAlpha(.55f));g.drawHorizontalLine(3,7.f,w-16.f);
        if(selected||hasKeyboardFocus(false)){
            const auto center=w*.47f;
            const auto ink=selected?tone.brighter(.35f):juce::Colour(0xffd3ecf5);
            g.setGradientFill(juce::ColourGradient(ink,center,h-3.f,ink.withAlpha(0.f),center+28.f,h-3.f,true));
            g.fillRoundedRectangle(center-27.f,h-4.f,54.f,2.f,1.f);
        }
        g.setFont(juce::FontOptions(11.f,selected?juce::Font::bold:juce::Font::plain));
        g.setColour(juce::Colour(selected?0xffeefaff:0xffd2e1e8));
        g.drawFittedText(getButtonText(),getLocalBounds().withTrimmedRight(7).withTrimmedTop(1),juce::Justification::centred,1,.85f);
    }
};
}
