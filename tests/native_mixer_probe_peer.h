// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Test-only peer for WIRE gestures and focus on a cloud host without X11.
// Production components keep their real isShowing() and parent lifetime checks.
class MixerProbePeer final : public juce::ComponentPeer {
public:
    MixerProbePeer(juce::Component& root,int style):ComponentPeer(root,style){}
    void* getNativeHandle() const override{return nullptr;}
    void setVisible(bool v) override{visible=v;}
    void setTitle(const juce::String&) override{}
    void setBounds(const juce::Rectangle<int>& b,bool f) override{bounds=b;fullscreen=f;}
    juce::Rectangle<int> getBounds() const override{return bounds;}
    juce::Point<float> localToGlobal(juce::Point<float> p) override{return p+bounds.getPosition().toFloat();}
    juce::Point<float> globalToLocal(juce::Point<float> p) override{return p-bounds.getPosition().toFloat();}
    void setMinimised(bool m) override{minimised=m;}
    bool isMinimised() const override{return minimised;}
    bool isShowing() const override{return visible&&!minimised;}
    void setFullScreen(bool f) override{fullscreen=f;}
    bool isFullScreen() const override{return fullscreen;}
    void setIcon(const juce::Image&) override{}
    bool contains(juce::Point<int> p,bool) const override{return bounds.withZeroOrigin().contains(p);}
    OptionalBorderSize getFrameSizeIfPresent() const override{return {};}
    juce::BorderSize<int> getFrameSize() const override{return {};}
    bool setAlwaysOnTop(bool) override{return true;}
    void toFront(bool focus) override{if(focus)grabFocus();}
    void toBehind(juce::ComponentPeer*) override{}
    bool isFocused() const override{return focused;}
    void grabFocus() override{focused=true;}
    void repaint(const juce::Rectangle<int>&) override{}
    void performAnyPendingRepaintsNow() override{}
    void setAlpha(float) override{}
    juce::StringArray getAvailableRenderingEngines() override{return {};}
    void textInputRequired(juce::Point<int>,juce::TextInputTarget&) override{}
private:
    juce::Rectangle<int> bounds;
    bool visible=false,minimised=false,fullscreen=false,focused=false;
};
class MixerProbeWindow final : public juce::Component {
protected:
    juce::ComponentPeer* createNewPeer(int style,void*) override{return new MixerProbePeer(*this,style);}
};
