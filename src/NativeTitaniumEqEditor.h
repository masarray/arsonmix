// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/builtin_fx/ChannelEqProcessor.h"
#include "ArSonFloatingCloseButton.h"
#include "FxCaptionPowerControl.h"
#include "NativeBuiltInFxBypassOverlay.h"
#include "native_mixer/NativePanelLook.h"
#include <array>
#include <optional>
#include <functional>

namespace armix::builtin_fx {
// View + bounded draft. The host, not the editor, owns graph lease,
// preset transactions and DSP acknowledgement.
class NativeTitaniumEqEditor final:public juce::AudioProcessorEditor,private juce::Timer {
public:
    using Bands=std::array<Band,ChannelEq::bandCount>;
    struct State{
        Bands bands;
        double rate=48000;
        bool canEdit=false,pending=false,canPower=false,slotBypassed=false;
        armix::ui::BuiltInFxBypass bypass=armix::ui::BuiltInFxBypass::none;
    };
    struct Preset{juce::String id,name;};
    struct Host{
        std::function<std::optional<State>()> read;
        std::function<bool(size_t,const Band&)> edit;
        std::function<bool(bool)> power;
        std::function<std::vector<Preset>()> list;
        std::function<bool(const juce::String&)> save;
        // Host expands multi-band preset adoption through the existing
        // canonical apply worker. The visual editor never loops DSP edits.
        std::function<bool(const juce::String&)> recall;
    };
    explicit NativeTitaniumEqEditor(ChannelEqProcessor&);
    ~NativeTitaniumEqEditor()override;
    void bindHost(Host);
    void paint(juce::Graphics&)override;
    void paintOverChildren(juce::Graphics&)override;
    void resized()override;
    void mouseDown(const juce::MouseEvent&)override;
    void mouseDrag(const juce::MouseEvent&)override;
    void mouseUp(const juce::MouseEvent&)override{movingBand=false;movingTitle=false;}
private:
    static inline const juce::Rectangle<int> plot{33,56,585,262};
    static constexpr std::array<const char*,8> bandNames{"HPF","LS","P1","P2","P3","P4","HS","LPF"};
    static constexpr std::array<juce::uint32,8> bandInk{0xffa58bfa,0xfff180b1,0xffe8b35d,0xff86c58e,0xff71dadd,0xff77b5fc,0xffc18afe,0xffed83b2};
    struct KnobLook final:armix::native_mixer::NativePanelLook{
        juce::Image cap;
        void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&)override;
    };
    struct Draft{size_t index;Band value;};
    static double minHz(){return 20.;}
    double maxHz()const;
    static bool cut(size_t i){return i==0||i==7;}
    static bool same(const Band&,const Band&);
    static float toX(double);
    static float toY(double);
    static double fromX(float);
    void select(size_t);
    void toggleBand(size_t);
    void editKnob(size_t,float);
    void setDraft(size_t,Band);
    void sync(bool);
    void timerCallback()override{sync(false);}
    void refreshCurve();
    void showPresets();
    void beginSave();
    void completeSave(bool);
    void paintGraph(juce::Graphics&);
    void paintReadout(juce::Graphics&);
    KnobLook look;
    std::array<juce::Slider,3> knobs;
    std::array<juce::TextButton,8> selects,powers;
    juce::TextButton preset{"My Presets..."},save{"+ Save As"},slope{"12 dB/oct"};
    juce::TextEditor presetName;
    armix::ui::FloatingCloseButton close{"Close Parametric EQ"};
    juce::Image metal;
    armix::ui::FxCaptionPowerControl power{"Parametric EQ power"};
    Host host;
    std::optional<State> state;
    std::array<std::optional<Band>,ChannelEq::bandCount> drafts{};
    std::optional<Draft> submitted;
    size_t nextDraft=0;
    Band editableBand(size_t) const;
    bool anyDraft()const;
    std::optional<Bands> plotted;
    double plottedRate=0;
    juce::Path curve;
    size_t selected=2;
    bool movingBand=false,movingTitle=false;
    juce::ComponentDragger dragger;
};
}
