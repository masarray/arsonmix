// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/FxCaptionPowerControl.h"
#include "../../src/FxParameterGesture.h"
#include "../../src/NativeFxIllumination.h"
#include "NativeMixerArtworkBinary.h"
#include <functional>

namespace armix::builtin_fx {

// Approved Auto Ducker faceplate, Figma 148:5143. The host owns the
// retained-insert mailbox, structural source transaction and rack power.
class AutoDuckerNativeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    struct Source { std::uint64_t id=0; juce::String name; };
    struct Power { bool valid=false,slot=false,rack=false,global=false; };
    using Settings=AutoDuckerProcessor::Settings;
    explicit AutoDuckerNativeEditor(AutoDuckerProcessor& fx)
        : AudioProcessorEditor(fx), fx_(fx),
          metal_(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::autoduckerbrushedv6_png,
                                                NativeMixerArtworkBinary::autoduckerbrushedv6_pngSize)),
          knobLook_(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::gain_png,NativeMixerArtworkBinary::gain_pngSize)) {
        setLookAndFeel(&knobLook_);
        for(auto* child:std::array<juce::Component*,5>{&preset_,&power_,&close_,&editSources_,&advanced_})addAndMakeVisible(child);
        for(std::size_t i=0;i<knobs_.size();++i) {
            auto& knob=knobs_[i];
            const auto& field=fields_[i];
            knob.setTitle(juce::String::fromUTF8(field.name));
            // Approved Figma: threshold amber, remaining value arcs seafoam.
            knob.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(i==0?0xffffc76b:0xff69e0ca));
            knob.setRange(field.minimum,field.maximum,field.step);
            knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
            knob.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            knob.setDoubleClickReturnValue(true,AutoDuckerSettings{}.*field.member);
            knob.onDragStart=[this,i]{edits_.begin(i);};
            knob.onDragEnd=[this,i]{edits_.end(i);refresh();};
            knob.onValueChange=[this,i]{
                if(!access_||!access_())return;
                edits_.queue(i,static_cast<float>(knobs_[i].getValue()));
                repaint(knobReadout(i));flushEdits();
            };
            addAndMakeVisible(knob);
        }
        preset_.addItemList({"Custom","Radio","Gentle","Announcement"},1);
        preset_.setItemEnabled(1,false);
        preset_.onChange=[this]{
            const auto choice=preset_.getSelectedId();
            if(choice<2||choice>4)return;
            auto next=fx_.acceptedSettings();
            next.dynamics=factory(choice);
            submit(next);
        };
        power_.onClick=[this]{
            const auto power=readPower_?readPower_():Power{};
            if(power.valid&&!power.rack&&!power.global&&setPower_)setPower_(!power.slot);
            refresh();
        };
        close_.onClick=[this]{
            if(auto* parent=findParentComponentOfClass<juce::DocumentWindow>())parent->closeButtonPressed();
        };
        editSources_.onClick=[this]{
            if(!access_||!access_()||!sources_||!setSources_)return;
            auto list=sources_();
            const auto state=fx_.acceptedSettings();
            showSources(std::move(list),{state.sources.begin(),state.sources.begin()+state.count});
        };
        advanced_.onClick=[this]{
            advancedOpen_=!advancedOpen_;
            advanced_.setToggleState(advancedOpen_,juce::dontSendNotification);
            setSize(720,advancedOpen_?490:377);
        };
        setSize(720,377);
        refresh();
    }
    ~AutoDuckerNativeEditor() override {stopTimer();setLookAndFeel(nullptr);}
    void bind(std::function<bool()> access,std::function<bool(Settings)> queue,
              std::function<Power()> readPower,std::function<void(bool)> setPower,
              std::function<std::vector<Source>()> sources,
              std::function<juce::String(Settings)> setSources,juce::String name) {
        access_=std::move(access);queue_=std::move(queue);
        readPower_=std::move(readPower);setPower_=std::move(setPower);
        sources_=std::move(sources);setSources_=std::move(setSources);name_=std::move(name);
        if(sources_)sourceLabels_=sources_();
        refresh();
    }
    void setHostVisible(bool visible) {
        if(visible){refresh();startTimerHz(20);}
        else stopTimer();
    }
    void paintOverChildren(juce::Graphics& g) override {
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),39,bypass_);
    }
    void resized() override {
        preset_.setBounds(519,7,128,25);
        power_.setBounds(657,7,24,24);close_.setBounds(685,7,24,24);
        editSources_.setBounds(290,61,76,25);
        advanced_.setBounds(11,335,698,30);
        for(std::size_t i=0;i<knobs_.size();++i) {
            const int x=i<5?51+static_cast<int>(i)*138:51+static_cast<int>(i-5)*138;
            knobs_[i].setBounds(x,i<5?224:396,64,64);
            knobs_[i].setVisible(i<5||advancedOpen_);
        }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff405461));
        g.drawImageWithin(metal_,0,0,getWidth(),getHeight(),juce::RectanglePlacement::fillDestination);
        box(g,{0,0,720,39},0xff26343d);
        box(g,{11,49,366,134},0xff0d1a21);
        box(g,{385,49,324,134},0xff0d1a21);
        box(g,{11,193,698,133},0x525e7480);
        if(advancedOpen_)box(g,{11,370,698,109},0x525e7480);
        g.setColour(juce::Colour(0xff778a94));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),6,1);
        label(g,"ARSONMIX",{11,0,68,39},10);
        label(g,"Auto Ducker",{81,0,98,39},15);
        label(g,name_,{183,0,315,39},12);
        label(g,juce::String::fromUTF8("TRIGGERS · ")+juce::String(static_cast<int>(state_.count)),{21,60,250,26},10);
        for(std::size_t i=0;i<std::min<std::size_t>(state_.count,3);++i) {
            const int y=94+static_cast<int>(i)*16;
            const auto id=state_.sources[i];
            const auto found=std::find_if(sourceLabels_.begin(),sourceLabels_.end(),[id](const auto& source){return source.id==id;});
            label(g,found==sourceLabels_.end()?"Channel "+juce::String(std::to_string(id)):found->name,{33,y,78,17},10);
            float power=0.f;
            for(std::size_t j=0;j<meter_.ids.size();++j)
                if(meter_.ids[j]==id&&meter_.available[j])power=juce::Decibels::gainToDecibels(std::sqrt(meter_.power[j]),-72.f)+72.f;
            rail(g,{113,y+5,168,8},power/72.f,0xff6acdba);
        }
        label(g,status_.isEmpty()?"Any selected source above threshold triggers one reduction.":status_,{21,143,347,30},10);
        label(g,"GAIN REDUCTION",{396,57,140,21},10);
        const float gr=-juce::Decibels::gainToDecibels(meter_.gain,-36.f);
        label(g,meter_.serial?juce::String(std::max(0.f,gr),1)+" dB":juce::String::fromUTF8("— dB"),{400,80,135,37},24);
        rail(g,{397,124,300,11},gr/36.f,0xffd3b370);
        label(g,juce::String::fromUTF8("STEREO LINK · POST FADER"),{397,153,300,21},10);
        for(std::size_t i=0;i<(advancedOpen_?fields_.size():5u);++i) {
            const int x=11+static_cast<int>(i<5?i:i-5)*138;
            label(g,juce::String::fromUTF8(fields_[i].name).toUpperCase(),{x,i<5?199:371,138,23},10,juce::Justification::centred);
            box(g,{static_cast<float>(x+38),i<5?292.f:459.f,72,22},0xff101d23);
            label(g,juce::String(knobs_[i].getValue(),fields_[i].step<1?1:0),
                  {x+38,i<5?292:459,72,22},11,juce::Justification::centred);
        }
    }
private:
    armix::ui::BuiltInFxBypass bypass_=armix::ui::BuiltInFxBypass::none;
    struct Field { const char* name;float AutoDuckerSettings::* member;double minimum,maximum,step; };
    static constexpr std::array<Field,8> fields_{{
        {"Threshold · dBFS",&AutoDuckerSettings::thresholdDb,-72,0,.5},
        {"Depth · dB",&AutoDuckerSettings::depthDb,0,36,.5},
        {"Attack · ms",&AutoDuckerSettings::attackMs,2,250,1},
        {"Hold · ms",&AutoDuckerSettings::holdMs,0,2000,10},
        {"Release · ms",&AutoDuckerSettings::releaseMs,20,3000,10},
        {"Hysteresis · dB",&AutoDuckerSettings::hysteresisDb,1,18,.5},
        {"High pass · Hz",&AutoDuckerSettings::highPassHz,30,400,10},
        {"Low pass · Hz",&AutoDuckerSettings::lowPassHz,1000,12000,100}
    }};
    struct KnobLook final : juce::LookAndFeel_V4 {
        const juce::Image cap;
        explicit KnobLook(juce::Image image):cap(std::move(image)) {}
        bool lamps=true;
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float progress,float,float,juce::Slider& knob) override {
            const auto area=juce::Rectangle<float>(float(x),float(y),float(w),float(h)).reduced(3);
            g.setColour(juce::Colour(0xff152530));g.fillEllipse(area);
            g.drawImage(cap,area,juce::RectanglePlacement::centred);
            const auto centre=area.getCentre();
            const float start=juce::degreesToRadians(-135.f), end=juce::degreesToRadians(135.f);
            const float angle=start+progress*(end-start);
            const float radius=area.getWidth()*.5f-1.f;
            juce::Path track;
            track.addCentredArc(centre.x,centre.y,radius,radius,0.f,start,end,true);
            g.setColour(juce::Colour(0xff253740));
            g.strokePath(track,juce::PathStrokeType(1.2f));
            if(lamps&&knob.isEnabled()&&progress>0.f){
                juce::Path acceptedArc;
                acceptedArc.addCentredArc(centre.x,centre.y,radius,radius,0.f,start,angle,true);
                armix::ui::fx_illumination::stroke(g,acceptedArc,
                    knob.findColour(juce::Slider::rotarySliderFillColourId),1.55f);
            }
            g.setColour(juce::Colour(lamps?0xfff4e7cd:0xffa0a6a6));
            g.drawLine({centre.getPointOnCircumference(22,angle),centre.getPointOnCircumference(14,angle)},1.6f);
        }
    };
    static AutoDuckerSettings factory(int selection) {
        AutoDuckerSettings s;
        if(selection==3){s.depthDb=6;s.attackMs=45;s.holdMs=300;s.releaseMs=750;}
        if(selection==4){s.depthDb=20;s.attackMs=8;s.holdMs=350;s.releaseMs=650;}
        return s;
    }
    static juce::Rectangle<int> knobReadout(std::size_t i){return {49+int(i<5?i:i-5)*138,i<5?292:459,72,22};}
    void setStatus(juce::String next){
        if(status_!=next){status_=std::move(next);repaint(21,143,347,30);}
    }
    void flushEdits(){
        if(pending_||!access_||!access_()||!queue_||!fx_.stateSnapshotQuiescent())return;
        const auto edit=edits_.take();
        if(!edit)return;
        auto next=fx_.acceptedSettings();
        next.dynamics.*fields_[edit->index].member=edit->value;
        if(queue_(next)){pending_=next.dynamics;return;}
        edits_.complete();setStatus("Edit rejected");
    }
    void submit(Settings next) {
        const bool ok=access_&&access_()&&queue_&&fx_.stateSnapshotQuiescent()&&queue_(next);
        setStatus(ok?"Waiting for audio":"Edit rejected");
        if(ok)pending_=next.dynamics;
        refresh();
    }
    void timerCallback() override {refresh();}
    void refresh() {
        const bool live=access_&&access_();
        if(live){
            const auto state=fx_.acceptedSettings();
            if(state.sources!=state_.sources||state.count!=state_.count)repaint(11,49,366,134);
            state_=state;
            const auto serial=meter_.serial;
            (void)fx_.readMeter(meter_);
            if(serial!=meter_.serial)repaint(11,49,698,134);
            if(fx_.stateSnapshotQuiescent()&&pending_) {
                setStatus(matches(state_.dynamics,*pending_)?"":"Edit rejected");
                pending_.reset();edits_.complete();
            }
            flushEdits();
        }
        const bool ready=live&&(fx_.stateSnapshotQuiescent()||edits_.active());
        for(std::size_t i=0;i<knobs_.size();++i){
            auto& knob=knobs_[i];
            if(!edits_.owns(i)&&!knob.isMouseButtonDown()){
                const auto previous=knob.getValue();
                knob.setValue(state_.dynamics.*fields_[i].member,juce::dontSendNotification);
                if(knob.getValue()!=previous)repaint(knobReadout(i));
            }
            knob.setEnabled(live);
        }
        int choice=1;
        for(int i=2;i<=4;++i)if(matches(state_.dynamics,factory(i)))choice=i;
        if(!edits_.active())preset_.setSelectedId(choice,juce::dontSendNotification);
        preset_.setEnabled(ready);
        editSources_.setEnabled(ready&&bool(sources_)&&bool(setSources_));
        const auto p=readPower_?readPower_():Power{};
        const auto previousGate=bypass_;
        bypass_=armix::ui::builtInFxBypass(p.valid,p.slot,p.rack,p.global);
        power_.present(armix::ui::captionPowerFromReadback(p.valid,bypass_),p.valid&&!p.rack&&!p.global);
        if(previousGate!=bypass_){
            knobLook_.lamps=bypass_==armix::ui::BuiltInFxBypass::none;
            for(auto& knob:knobs_)knob.repaint();
            repaint(0,39,getWidth(),getHeight()-39);
        }
    }
    static bool matches(const AutoDuckerSettings& lhs,const AutoDuckerSettings& rhs) {
        return std::all_of(fields_.begin(),fields_.end(),[&](const auto& field){
            return std::abs(lhs.*field.member-rhs.*field.member)<.001f;
        });
    }
    void showSources(std::vector<Source> list,std::vector<std::uint64_t> selection) {
        juce::PopupMenu menu;
        menu.addItem(1,"Apply sources");
        menu.addSeparator();
        for(std::size_t i=0;i<list.size();++i) {
            const bool selected=std::find(selection.begin(),selection.end(),list[i].id)!=selection.end();
            menu.addItem(static_cast<int>(i)+2,list[i].name,selected||selection.size()<state_.sources.size(),selected);
        }
        juce::Component::SafePointer<AutoDuckerNativeEditor> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(editSources_),
            [safe,list=std::move(list),selection=std::move(selection)](int result) mutable {
                if(!safe||!safe->isShowing()||!safe->access_||!safe->access_()||!result)return;
                if(result==1) {
                    auto next=safe->fx_.acceptedSettings();
                    std::sort(selection.begin(),selection.end());
                    next.sources={};next.count=static_cast<std::uint32_t>(selection.size());
                    std::copy(selection.begin(),selection.end(),next.sources.begin());
                    safe->setStatus(safe->setSources_(next));
                    safe->sourceLabels_=std::move(list);
                    safe->repaint(11,49,366,134);
                    safe->refresh();
                    return;
                }
                const auto id=list[static_cast<std::size_t>(result-2)].id;
                const auto it=std::find(selection.begin(),selection.end(),id);
                if(it!=selection.end())selection.erase(it);else selection.push_back(id);
                safe->showSources(std::move(list),std::move(selection));
            });
    }
    static void box(juce::Graphics& g,juce::Rectangle<float> area,juce::uint32 color){
        g.setColour(juce::Colour(color));g.fillRoundedRectangle(area,4);
        g.setColour(juce::Colour(0xff586d76));g.drawRoundedRectangle(area,4,1);
    }
    static void label(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> area,float height,
                      juce::Justification align=juce::Justification::centredLeft) {
        g.setColour(juce::Colour(0xffd1e0e4));g.setFont(juce::FontOptions(height));g.drawFittedText(value,area,align,1);
    }
    static void rail(juce::Graphics& g,juce::Rectangle<int> area,float value,juce::uint32 color) {
        const auto width=juce::jlimit(0.f,1.f,value)*static_cast<float>(area.getWidth());
        for(int offset=0;offset<area.getWidth()-3;offset+=8) {
            g.setColour(juce::Colour(static_cast<float>(offset)<width?color:0xff263a44));
            g.fillRect(area.getX()+offset,area.getY(),6,area.getHeight());
        }
    }
    AutoDuckerProcessor& fx_;
    juce::Image metal_;
    KnobLook knobLook_;
    std::array<juce::Slider,8> knobs_;
    juce::ComboBox preset_;
    armix::ui::FxCaptionPowerControl power_{"Auto Ducker rack power"};
    juce::TextButton editSources_{"Edit sources"}, advanced_{"Advanced detector"};
    armix::ui::FloatingCloseButton close_{"Close Auto Ducker"};
    std::function<bool()> access_;
    std::function<bool(Settings)> queue_;
    std::function<Power()> readPower_;
    std::function<void(bool)> setPower_;
    std::function<std::vector<Source>()> sources_;
    std::function<juce::String(Settings)> setSources_;
    std::vector<Source> sourceLabels_;
    Settings state_{};
    AutoDuckerProcessor::Meter meter_{};
    std::optional<AutoDuckerSettings> pending_;
    armix::ui::FxParameterGesture<fields_.size()> edits_;
    juce::String name_,status_;
    bool advancedOpen_=false;
};

inline juce::AudioProcessorEditor* AutoDuckerProcessor::createEditor() {
    return new AutoDuckerNativeEditor(*this);
}

} // namespace armix::builtin_fx
