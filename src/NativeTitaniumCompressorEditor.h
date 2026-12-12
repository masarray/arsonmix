// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/builtin_fx/ChannelCompressorProcessor.h"
#include "ArSonFloatingCloseButton.h"
#include "FxCaptionPowerControl.h"
#include "NativeBuiltInFxBypassOverlay.h"
#include "native_mixer/NativePanelLook.h"
#include <array>
#include <functional>
#include <optional>

namespace armix::builtin_fx {
// Views only. The app supplies exact, retained instance operations; this
// editor owns no DSP renderer, persistence, device, or control FIFO.
class NativeTitaniumCompressorEditor final : public juce::AudioProcessorEditor,private juce::Timer {
public:
    struct State {
        CompressorSettings accepted;
        armix::ui::BuiltInFxBypass bypass=armix::ui::BuiltInFxBypass::none;
        bool canPower=false,slotBypassed=false,pending=false,canEdit=false;
        float inputDb=-96.f,outputDb=-96.f,reduction=0.f;
        std::uint64_t meterSerial=0;
    };
    struct Preset{juce::String id,name;};
    struct Host {
        std::function<std::optional<State>()> read;
        std::function<bool(const CompressorSettings&)> edit;
        std::function<bool(bool)> power;
        std::function<std::vector<Preset>()> list;
        std::function<bool(const juce::String&)> save;
        std::function<std::optional<CompressorSettings>(const juce::String&)> load;
    };
    explicit NativeTitaniumCompressorEditor(ChannelCompressorProcessor&);
    ~NativeTitaniumCompressorEditor() override;
    void bindHost(Host value){host=std::move(value);sync(true);}
    void paint(juce::Graphics&)override;
    void paintOverChildren(juce::Graphics&)override;
    void resized()override;
    void mouseDown(const juce::MouseEvent&)override;
    void mouseDrag(const juce::MouseEvent&)override;
    void mouseUp(const juce::MouseEvent&)override;
    void mouseMove(const juce::MouseEvent&)override;
    void mouseExit(const juce::MouseEvent&)override;
private:
    using Settings=CompressorSettings;
    using Rect=juce::Rectangle<int>;
    struct Control {const char* label;float Settings::* member;float low,high,step;int centreX,captionY;bool log;};
    static constexpr std::array<Control,7> controls{{
        {"RATIO",&Settings::ratio,1,20,.1f,66,54,true},
        {"THRESHOLD",&Settings::thresholdDb,-60,0,.1f,66,156,false},
        {"KNEE",&Settings::kneeDb,0,24,.1f,66,258,false},
        {"GAIN",&Settings::makeupDb,-12,24,.1f,615,72,false},
        {"MIX",&Settings::mix,0,1,.01f,729,72,false},
        {"ATTACK",&Settings::attackMs,.1f,100,.1f,615,174,true},
        {"RELEASE",&Settings::releaseMs,10,2000,1,729,174,true}
    }};
    struct KnobLook final:armix::native_mixer::NativePanelLook{
        juce::Image cap;
        juce::Font getTextButtonFont(juce::TextButton&,int)override{
            return armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true);
        }
        void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&)override;
    };
    static inline const Rect plot{176,107,230,222};
    void timerCallback()override;
    void sync(bool initial);
    void markEdit(std::size_t,float);
    void choosePreset();
    void askSave();
    void finishSave(bool);
    void addDraft(Settings);
    void paintGraph(juce::Graphics&);
    void paintMeters(juce::Graphics&);
    void paintScale(juce::Graphics&);
    static Rect readoutBounds(const Control& c){return {c.centreX-39,c.captionY+76,78,20};}
    const Settings* presentedSettings()const noexcept;
    enum class GraphControl { none,threshold,ratio };
    GraphControl graphHandleAt(juce::Point<float>)const noexcept;
    static juce::Point<float> transferPoint(float,const Settings&)noexcept;
    void presentGraphPointer(GraphControl);
    static float transfer(float,const Settings&)noexcept;
    static juce::String valueText(std::size_t,float);
    KnobLook look;
    std::array<juce::Slider,7> knobs;
    juce::TextButton preset{"Presets..."},save{"+ Save As"};
    juce::TextEditor presetName;
    armix::ui::FxCaptionPowerControl power{"Compressor power"};
    armix::ui::FloatingCloseButton close{"Close Compressor"};
    juce::Image metal,meterDeck,levelRamp,reductionRamp,levelGrille,reductionGrille;
    Host host;
    std::optional<State> state;
    std::optional<Settings> draft,submitted;
    std::optional<std::pair<juce::String,Settings>> chosenPreset;
    double lastMeterMs=0.;
    std::uint64_t lastMeterSerial=0;
    bool draggingTitle=false;
    GraphControl graphDrag=GraphControl::none,graphHover=GraphControl::none;
    juce::Point<float> graphAnchor;
    float graphStart=0.f;
    juce::ComponentDragger dragger;
};
}
