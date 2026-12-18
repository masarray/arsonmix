// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "NativeFxWin32Owner.h"

namespace armix::ui {
// DocumentWindow sizes its direct content using untransformed bounds.
// Scale the owned editor *inside* an untransformed holder; never reflow
// the faceplate or replace its existing controls, processor or peer.
class FixedFxFace final:public juce::Component {
public:
    static constexpr std::array<int,3> percentages{50,75,100};
    explicit FixedFxFace(juce::Component& content):editor(content),authored(content.getLocalBounds()){
        addAndMakeVisible(editor);
        setSize(authored.getWidth(),authored.getHeight());
    }
    ~FixedFxFace()override{removeChildComponent(&editor);editor.setTransform({});}
    void setAuthoredHeight(int height){
        if(height<=0||authored.getHeight()==height)return;
        authored.setHeight(height);applied=0;
    }
    static bool valid(int value)noexcept{
        return value==50||value==75||value==100;
    }
    juce::Point<int> extentFor(int value)const noexcept{
        return {(authored.getWidth()*value+99)/100,(authored.getHeight()*value+99)/100};
    }
    int fit(int requested,juce::Point<int> available)const noexcept{
        if(!valid(requested))requested=100;
        for(auto i=percentages.rbegin();i!=percentages.rend();++i){
            const auto extent=extentFor(*i);
            if(*i<=requested&&extent.x<=available.x&&extent.y<=available.y)return *i;
        }
        return 50;
    }
    bool apply(int value){
        if(!valid(value))return false;
        if(applied==value)return true;
        applied=value;
        editor.setBounds(authored);
        editor.setTransform(juce::AffineTransform::scale(static_cast<float>(value)*.01f));
        const auto extent=extentFor(value);
        setSize(extent.x,extent.y);
        return true;
    }
    bool applyHostCorner(juce::Component& window,int authoredRadius) const noexcept {
#if defined(_WIN32)
        if(auto* peer=window.getPeer())
            return win32::clipHardwareWindow(peer->getNativeHandle(),authored.getWidth(),authoredRadius);
#else
        juce::ignoreUnused(window,authoredRadius);
#endif
        return false;
    }
    static juce::Point<int> clampOrigin(juce::Point<int> origin,juce::Point<int> size,
                                      juce::Rectangle<int> workArea)noexcept{
        return {juce::jlimit(workArea.getX(),juce::jmax(workArea.getX(),workArea.getRight()-size.x),origin.x),
                juce::jlimit(workArea.getY(),juce::jmax(workArea.getY(),workArea.getBottom()-size.y),origin.y)};
    }
private:
    juce::Component& editor;
    juce::Rectangle<int> authored;
    int applied=100;
};
}
