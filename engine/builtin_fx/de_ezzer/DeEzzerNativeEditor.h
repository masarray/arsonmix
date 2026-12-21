// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../src/ArSonFloatingCloseButton.h"
#include "../../../src/FxCaptionPowerControl.h"
#include "../../../src/FxParameterGesture.h"
#include "../../../src/NativeFxIllumination.h"
#include "../../../src/MixerLedMeterPolicy.h"
#include "NativeMixerArtworkBinary.h"
#include <functional>

namespace armix::builtin_fx::de_ezzer {

// Display-only adapter: map the positive 0–18 dB reduction scale onto
// the mixer's shared 60 dB LED lane; keep its exact hold/release timing.
struct ReductionDisplay {
    static constexpr int cells=18;
    armix::ui::meter::LaneState lane{};
    bool update(bool enabled,bool fresh,float reduction,double now) noexcept {
        if(!enabled){
            const bool changed=lane.lit!=0||lane.peak!=0;
            lane={};
            return changed;
        }
        const float value=std::isfinite(reduction)?std::clamp(reduction,0.f,float(cells)):0.f;
        return lane.observe(fresh,60.f*(value/float(cells)-1.f),now,cells);
    }
    int tenths() const noexcept {
        return lane.peak>0?5*int(std::lround(.6f*(lane.peakDb+60.f))):0;
    }
};

// Native control surface for Figma 148:5558. The retained host owns command
// submission and ACK polling even if the window is hidden or destroyed.
class NativeEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    struct Power { bool valid=false, slot=false, rack=false, global=false; };
    struct UserPreset { juce::String id,name; };
    struct Cue { bool available=false; CueMode applied=CueMode::Mix; };
    using Submit=std::function<std::uint64_t(Settings)>;
    explicit NativeEditor(DeEzzerProcessor& processor)
        : AudioProcessorEditor(processor), processor_(processor),
          metal_(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::geq31brushedmetal_jpg,
                                               NativeMixerArtworkBinary::geq31brushedmetal_jpgSize)),
          cap_(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::gain_png,
                                             NativeMixerArtworkBinary::gain_pngSize)) {
        setLookAndFeel(&knobLook_);
        for(auto* component:std::array<juce::Component*,8>{&preset_,&power_,&close_,&auto_,&voice_,&shelf_,&focused_,&mix_})
            addAndMakeVisible(component);
        for(auto* component:{&ess_,&sidechain_,&delta_}) {
            addAndMakeVisible(*component);
            component->setEnabled(false);
        }
        preset_.setTitle("de-Ezzer preset");
        power_.onClick=[this]{
            if(writePower_){
                const auto state=readPower_?readPower_():Power{};
                if(state.valid&&!state.rack&&!state.global)(void)writePower_(!state.slot);
                return;
            }
            auto settings=snapshot_.settings;
            settings.enabled=!settings.enabled;
            change(settings);
        };
        close_.onClick=[this] {
            if(auto* window=findParentComponentOfClass<juce::DocumentWindow>())
                window->closeButtonPressed();
        };
        for(std::size_t i=0;i<names_.size();++i) {
            auto& slider=knobs_[i];
            slider.setTitle(names_[i]);
            slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
            slider.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            slider.setRange(0,i==2?18:1,i==2?.1:.01);
            slider.setDoubleClickReturnValue(true,i==2?8.:.5);
            slider.onDragStart=[this,i]{edits_.begin(i);};
            slider.onDragEnd=[this,i]{edits_.end(i);refresh();};
            slider.onValueChange=[this,i]{
                if(!access_||!access_())return;
                edits_.queue(i,static_cast<float>(knobs_[i].getValue()));
                repaint(knobReadout(i));
                flushEdits();
            };
            addAndMakeVisible(slider);
        }
        auto_.onClick=[this]{auto s=snapshot_.settings;s.mode=Mode::Auto;change(s);};
        voice_.onClick=[this]{auto s=snapshot_.settings;s.mode=Mode::Voice;change(s);};
        shelf_.onClick=[this]{auto s=snapshot_.settings;s.shape=Shape::Shelf;change(s);};
        focused_.onClick=[this]{auto s=snapshot_.settings;s.shape=Shape::Focused;change(s);};
        preset_.addItemList({"Default","Gentle","Focused","Voice Focused","Custom"},1);
        preset_.setItemEnabled(5,false);
        preset_.onChange=[this]{
            const int choice=preset_.getSelectedId();
            if(choice==savePresetItem) {
                promptSavePreset();
                refresh();
                return;
            }
            std::optional<Settings> settings;
            if(choice>=1&&choice<=4)settings=factory(choice);
            else if(choice>=firstUserPreset&&recallPreset_&&
                    static_cast<std::size_t>(choice-firstUserPreset)<userPresets_.size())
                settings=recallPreset_(userPresets_[static_cast<std::size_t>(choice-firstUserPreset)].id);
            if(!settings){refresh();return;}
            settings->enabled=snapshot_.settings.enabled;
            change(*settings);
        };
        const std::array<juce::TextButton*,4> cueButtons{&mix_,&ess_,&sidechain_,&delta_};
        for(std::size_t i=0;i<cueButtons.size();++i) {
            cueButtons[i]->onClick=[this,i] {
                if(setCue_)setCue_(static_cast<CueMode>(i));
                refresh();
            };
        }
        history_.fill(-72.f);
        setSize(640,530);
        refresh();
    }
    ~NativeEditor() override {
        stopTimer();
        setLookAndFeel(nullptr);
    }
    void bind(std::function<bool()> access,Submit submit,std::function<Power()> readPower) {
        access_=std::move(access);
        submit_=std::move(submit);
        readPower_=std::move(readPower);
        refresh();
    }
    void bindHostPower(std::function<bool(bool)> write,std::function<Power()> read){
        writePower_=std::move(write);readPower_=std::move(read);refresh();
    }
    void bindPresets(std::function<std::vector<UserPreset>()> list,
                     std::function<bool(juce::String,Settings)> save,
                     std::function<std::optional<Settings>(juce::String)> recall) {
        listPresets_=std::move(list);
        savePreset_=std::move(save);
        recallPreset_=std::move(recall);
        refreshPresetMenu();
    }
    void bindCue(std::function<Cue()> read,std::function<void(CueMode)> set) {
        readCue_=std::move(read);
        setCue_=std::move(set);
        refresh();
    }
    void setHostVisible(bool visible) {
        if(visible){refresh();startTimerHz(20);}
        else {
            stopTimer();
            if(setCue_)setCue_(CueMode::Mix);
        }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff343a3c));
        g.drawImageWithin(metal_,0,0,getWidth(),getHeight(),juce::RectanglePlacement::fillDestination);
        g.fillAll(juce::Colour(0x791a2024));
        panel(g,{0,0,640,38},0xff454e52,0xff22292d);
        panel(g,{12,85,616,142},0x55394144,0x77151c1e);
        panel(g,{11,262,618,176},0xff060809,0xff414a4b);
        panel(g,{13,264,614,172},0xff05090b,0xff080f12);
        panel(g,{12,443,616,57},0xff273237,0xff1b2428);
        panel(g,{0,507,640,23},0xff293236,0xff20282c);
        g.setColour(juce::Colour(0xff828b8c));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),6,1);
        text(g,"de-Ezzer",{13,0,84,38},19,0xffedf0ed);
        text(g,"VOCAL DE-ESSER",{96,0,150,38},9);
        text(g,"PRESET",{13,45,45,26},9);
        const std::array<double,3> raw{knobs_[0].getValue()*100,knobs_[1].getValue()*100,knobs_[2].getValue()};
        for(int i=0;i<3;++i) {
            const int x=12+i*205;
            text(g,juce::String(names_[i]).toUpperCase(),{x,87,205,22},10,0xffedf0ed,juce::Justification::centred);
            panel(g,{static_cast<float>(x+62),189,82,24},0xff04080a,0xff111b1e);
            text(g,juce::String(raw[i],i==2?1:0)+(i==2?" dB":"%"),{x+63,189,80,23},
                 14,0xffffdc91,juce::Justification::centred);
        }
        text(g,"DETECTOR",{12,230,55,28},9);
        text(g,"SHAPE",{324,230,55,28},9);
        if(g.clipRegionIntersects(analysisArea))drawAnalysis(g);
        text(g,"FX LISTEN",{22,447,167,20},9,0xffe5cb9c);
        text(g,cue_.available?"Audition in this channel":"Enable this insert to audition",{342,447,277,20},10,0xffc3d0cb,juce::Justification::centredRight);
        text(g,juce::String::fromUTF8("Zero added sample delay  ·  Stereo linked"),{13,507,330,22},9);
        text(g,status_,{355,507,272,22},9,0xffead1a5,juce::Justification::centredRight);
    }
    void paintOverChildren(juce::Graphics& g) override {
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),38,bypass_);
    }
    void resized() override {
        preset_.setBounds(60,45,568,26);
        power_.setBounds(576,7,armix::ui::FxCaptionPowerControl::extent,armix::ui::FxCaptionPowerControl::extent);
        close_.setBounds(604,7,24,24);
        for(int i=0;i<3;++i)knobs_[i].setBounds(74+i*205,109,80,80);
        auto_.setBounds(67,232,123,25);voice_.setBounds(193,232,123,25);
        shelf_.setBounds(378,232,123,25);focused_.setBounds(504,232,123,25);
        mix_.setBounds(22,469,146,24);ess_.setBounds(172,469,146,24);
        sidechain_.setBounds(322,469,146,24);delta_.setBounds(472,469,146,24);
    }
private:
    armix::ui::BuiltInFxBypass bypass_=armix::ui::BuiltInFxBypass::none;
    struct KnobLook final : juce::LookAndFeel_V4 {
        const juce::Image& cap;
        explicit KnobLook(const juce::Image& face):cap(face){}
        void drawButtonBackground(juce::Graphics& g,juce::Button& button,
                                  const juce::Colour&,bool highlight,bool down) override {
            auto box=button.getLocalBounds().toFloat().reduced(.5f);
            const bool active=button.getToggleState();
            auto top=juce::Colour(active?0xff564b39:0xff465256);
            const auto bottom=juce::Colour(active?0xff302a22:0xff232c30);
            if(highlight&&button.isEnabled())top=top.brighter(.15f);
            if(!button.isEnabled())top=top.darker(.35f);
            g.setGradientFill(juce::ColourGradient(down?bottom:top,0,box.getY(),bottom,0,box.getBottom(),false));
            g.fillRoundedRectangle(box,3);
            g.setColour(juce::Colour(active?0xff8a734d:0xff11181c));
            g.drawRoundedRectangle(box,3,1);
            if(button.hasKeyboardFocus(false)) {
                g.setColour(juce::Colour(0xfff0ca90));
                g.drawRoundedRectangle(box.reduced(1),2,1);
            }
        }
        bool lamps=true;
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,juce::Slider& knob) override {
            const auto box=juce::Rectangle<float>(float(x),float(y),float(w),float(h)).reduced(7);
            // Static contact shadow first, then the fixed brushed cap and moving needle.
            const auto shadow=box.expanded(6.f).translated(0.f,2.f);
            const auto centre=shadow.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xf4000000),centre.x,centre.y,
                juce::Colour(0x00000000),centre.x+shadow.getWidth()*.5f,centre.y,true));
            g.fillEllipse(shadow);
            g.setColour(juce::Colour(0xff090e11));g.fillEllipse(box.expanded(2.f).translated(0.f,2.f));
            g.drawImage(cap,box.expanded(4.f),juce::RectanglePlacement::centred);
            const auto angle=juce::degreesToRadians(-135.f+270.f*pos);
            const auto origin=box.getCentre();
            const auto edge=origin.getPointOnCircumference(box.getWidth()*.42f,angle);
            const auto end=origin.getPointOnCircumference(box.getWidth()*.24f,angle);
            // The approved face has a narrow warm needle, never an outer ring.
            juce::Path needle;
            needle.startNewSubPath(edge);needle.lineTo(end);
            if(lamps&&knob.isEnabled())
                armix::ui::fx_illumination::stroke(g,needle,juce::Colour(0xffffcf83),1.65f);
            else{
                g.setColour(juce::Colour(0xff968b76));
                g.drawLine({edge,end},1.65f);
            }
        }
    };
    static Settings factory(int choice) {
        Settings settings;
        if(choice==2){settings.amount=.32f;settings.rangeDb=5;}
        if(choice>=3)settings.shape=Shape::Focused;
        if(choice==4)settings.mode=Mode::Voice;
        return settings;
    }
    static constexpr int savePresetItem=6,firstUserPreset=10;
    void refreshPresetMenu() {
        if(!listPresets_)return;
        userPresets_=listPresets_();
        preset_.clear(juce::dontSendNotification);
        preset_.addItemList({"Default","Gentle","Focused","Voice Focused","Custom"},1);
        preset_.setItemEnabled(5,false);
        preset_.addSeparator();
        for(std::size_t i=0;i<userPresets_.size();++i)
            preset_.addItem(userPresets_[i].name,firstUserPreset+static_cast<int>(i));
        preset_.addItem(juce::String::fromUTF8("Save as…"),savePresetItem);
        refresh();
    }
    void promptSavePreset() {
        if(!access_||!access_()||!savePreset_||!processor_.stateSnapshotQuiescent())return;
        auto* dialog=new juce::AlertWindow("Save de-Ezzer preset","Preset name",
                                           juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("name",{},"Name");
        dialog->addButton("Save",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<NativeEditor> weak(this);
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([weak,dialog](int result){
            if(result!=1||!weak||!weak->isShowing()||!weak->access_()||
               !weak->processor_.stateSnapshotQuiescent())return;
            if(weak->savePreset_(dialog->getTextEditorContents("name").trim(),weak->processor_.readback().settings))
                weak->refreshPresetMenu();
        }),true);
    }
    static inline const juce::Rectangle<int> analysisArea{12,263,616,174};
    static juce::Rectangle<int> knobReadout(std::size_t i){return {75+int(i)*205,189,80,23};}
    void flushEdits() {
        if(pending_||!access_||!access_()||!submit_||!processor_.stateSnapshotQuiescent())return;
        const auto next=edits_.take();
        if(!next)return;
        auto settings=processor_.readback().settings;
        if(next->index==0)settings.amount=next->value;
        else if(next->index==1)settings.sensitivity=next->value;
        else settings.rangeDb=next->value;
        pending_=submit_(settings);
        if(!pending_){edits_.complete();rejected_=true;}
    }
    void change(Settings settings) {
        if(access_&&access_()&&submit_&&pending_==0)
            pending_=submit_(settings);
        if(!pending_)rejected_=true;
        refresh();
    }
    void timerCallback() override {refresh();}
    void refresh() {
        const bool live=access_&&access_();
        const auto previousGate=bypass_;
        const auto previousCue=cue_.available;
        const auto previousFrames=snapshot_.frames;
        const auto previousObservation=snapshot_.observation.valid;
        const auto previousHeld=heldReductionTenth_;
        if(live) {
            if(isShowing())processor_.requestAnalysis();
            snapshot_=processor_.readback();
            if(snapshot_.observation.valid&&snapshot_.frames!=lastHistoryFrame_) {
                history_[nextHistory_]=snapshot_.observation.essDb;
                nextHistory_=(nextHistory_+1)%history_.size();
                lastHistoryFrame_=snapshot_.frames;
            }
            if(pending_&&processor_.stateSnapshotQuiescent()) {
                rejected_=snapshot_.appliedSequence!=pending_;
                pending_=0;edits_.complete();
            }
            flushEdits();
        }
        const auto p=readPower_?readPower_():Power{};
        const bool available=p.valid&&(bool(writePower_)||live);
        bypass_=armix::ui::builtInFxBypass(available,p.slot||(!writePower_&&!snapshot_.settings.enabled),p.rack,p.global);
        const bool reductionChanged=reductionMeter_.update(
            live&&bypass_==armix::ui::BuiltInFxBypass::none&&snapshot_.settings.enabled,
            snapshot_.frames!=previousFrames,snapshot_.gainReductionDb,
            juce::Time::getMillisecondCounterHiRes());
        heldReductionTenth_=reductionMeter_.tenths();
        const bool editable=live&&(!pending_||edits_.active());
        power_.present(armix::ui::captionPowerFromReadback(available,bypass_),available&&!p.rack&&!p.global);
        cue_=readCue_&&isShowing()?readCue_():Cue{};
        const std::array<juce::TextButton*,4> cueButtons{&mix_,&ess_,&sidechain_,&delta_};
        for(std::size_t i=0;i<cueButtons.size();++i) {
            cueButtons[i]->setEnabled(cue_.available);
            cueButtons[i]->setToggleState(i==static_cast<std::size_t>(cue_.applied),juce::dontSendNotification);
        }
        const auto s=snapshot_.settings;
        const std::array<float,3> raw{s.amount,s.sensitivity,s.rangeDb};
        for(std::size_t i=0;i<knobs_.size();++i) {
            auto& knob=knobs_[i];
            if(!edits_.owns(i)&&!knob.isMouseButtonDown()){
                const auto previous=knob.getValue();
                knob.setValue(raw[i],juce::dontSendNotification);
                if(knob.getValue()!=previous)repaint(knobReadout(i));
            }
            knob.setEnabled(live);
        }
        for(auto* button:{&auto_,&voice_,&shelf_,&focused_})button->setEnabled(editable);
        auto_.setToggleState(s.mode==Mode::Auto,juce::dontSendNotification);
        voice_.setToggleState(s.mode==Mode::Voice,juce::dontSendNotification);
        shelf_.setToggleState(s.shape==Shape::Shelf,juce::dontSendNotification);
        focused_.setToggleState(s.shape==Shape::Focused,juce::dontSendNotification);
        int choice=5;
        for(int i=1;i<=4;++i) {
            const auto f=factory(i);
            if(s.amount==f.amount&&s.sensitivity==f.sensitivity&&s.rangeDb==f.rangeDb&&s.mode==f.mode&&s.shape==f.shape)
                choice=i;
        }
        if(!edits_.active())preset_.setSelectedId(choice,juce::dontSendNotification);
        preset_.setEnabled(editable);
        const juce::String status=!live?"Disconnected":pending_&&!edits_.active()?"Waiting for audio":
            rejected_&&!edits_.active()?"Edit rejected":p.rack||p.global?"Rack bypassed":p.slot?"Bypassed":
            !s.enabled?"DSP bypassed":"Live";
        if(status!=status_){status_=status;repaint(355,507,272,22);}
        if(previousCue!=cue_.available)repaint(342,447,277,20);
        if(previousFrames!=snapshot_.frames||previousObservation!=snapshot_.observation.valid||
           reductionChanged||previousHeld!=heldReductionTenth_)repaint(analysisArea);
        if(previousGate!=bypass_){
            knobLook_.lamps=bypass_==armix::ui::BuiltInFxBypass::none;
            for(auto& knob:knobs_)knob.repaint();
            repaint(0,38,getWidth(),getHeight()-38);
        }
    }
    static void panel(juce::Graphics& g,juce::Rectangle<float> box,juce::uint32 top,juce::uint32 bottom) {
        g.setGradientFill(juce::ColourGradient(juce::Colour(top),0,box.getY(),juce::Colour(bottom),0,box.getBottom(),false));
        g.fillRoundedRectangle(box,3);
        g.setColour(juce::Colour(0xff11181c));g.drawRoundedRectangle(box,3,1);
    }
    static void text(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> box,float height,
                     juce::uint32 colour=0xffc3d3d0,juce::Justification align=juce::Justification::centredLeft) {
        g.setColour(juce::Colour(colour));
        g.setFont(juce::FontOptions(height));
        g.drawFittedText(value,box,align,1);
    }
    void drawAnalysis(juce::Graphics& g) const {
        text(g,"GAIN REDUCTION",{24,271,160,20},11,0xffebf6f7);
        text(g,"PEAK HOLD",{184,271,96,20},9,0xffe1bd78,juce::Justification::centredRight);
        text(g,juce::String(heldReductionTenth_*.1,1)+" dB",{24,290,240,34},27,0xffffdc91);
        const int marker=reductionMeter_.lane.markerRow(ReductionDisplay::cells);
        for(int i=0;i<ReductionDisplay::cells;++i) {
            g.setColour(juce::Colour(i==marker?0xffffe8b8:i<reductionMeter_.lane.lit?0xffefb955:0xff203037));
            g.fillRect(25+i*14,326,12,6);
        }
        text(g,"0",{24,334,18,15},10);
        text(g,"6",{99,334,18,15},10);
        text(g,"12",{174,334,18,15},10);
        text(g,"18 dB",{228,334,50,15},10,0xffc3d3d0,juce::Justification::centredRight);
        text(g,"FOCUS",{24,360,250,20},10);
        g.setColour(juce::Colour(0xff344744));g.fillRect(25,381,257,5);
        g.setColour(juce::Colour(0xffc7ab74));g.fillRect(25.f,381.f,257.f*juce::jlimit(0.f,1.f,snapshot_.lowerWeight),5.f);
        text(g,"4.6 kHz",{24,387,90,15},10);
        text(g,"8 kHz",{191,387,91,15},10,0xffc3d3d0,juce::Justification::centredRight);
        g.setColour(juce::Colour(0xff3b5151));g.drawVerticalLine(295,273,425);
        text(g,"BAND LEVEL  dBFS",{308,271,125,20},10,0xffebf6f7);
        const auto legend=[&](int x,const char* words,juce::uint32 colour) {
            g.setColour(juce::Colour(colour));g.fillRect(x,279,7,7);
            text(g,words,{x+11,271,90,20},9,colour);
        };
        legend(449,"INPUT",0xff65e4ed);legend(529,"AFTER",0xffffcb73);
        constexpr int chartTop=297,chartBottom=345,chartHeight=chartBottom-chartTop;
        constexpr std::array<int,3> ticks{0,-36,-72};
        for(const int tick:ticks){
            const int y=chartTop+(-tick)*chartHeight/72;
            g.setColour(juce::Colour(0xff22343b));g.drawHorizontalLine(y,340.f,614.f);
            text(g,juce::String(tick),{309,y-6,25,12},9,0xffa4b9c0,juce::Justification::centredRight);
        }
        constexpr std::array<const char*,5> labels{"3.2k","4.6k","6.3k","8.8k","12k"};
        const auto& o=snapshot_.observation;
        for(std::size_t i=0;i<labels.size();++i) {
            const int x=341+static_cast<int>(i)*55;
            text(g,labels[i],{x,348,50,14},10,0xffd1e1e5,juce::Justification::centred);
            if(o.valid) {
                const auto bar=[&](float db,int offset,juce::uint32 colour) {
                    const auto h=juce::jlimit(0.f,1.f,(db+72)/72)*float(chartHeight);
                    if(h<=0.f)return;
                    const auto ink=juce::Colour(colour);
                    g.setGradientFill(juce::ColourGradient(ink,float(x),float(chartBottom)-h,
                        ink.darker(.64f),float(x),float(chartBottom),false));
                    g.fillRect(float(x+offset),float(chartBottom)-h,11.f,h);
                };
                bar(o.inputDb[i],12,0xff65e4ed);bar(o.wetDb[i],27,0xffffcb73);
            }
        }
        const auto db=[&](float value){return o.valid?juce::String(value,1):juce::String::fromUTF8("—");};
        text(g,"ESS  "+db(o.essDb),{308,364,98,18},10);
        text(g,"SC  "+db(o.sidechainDb),{411,364,98,18},10);
        text(g,"DELTA  "+db(o.deltaDb),{514,364,100,18},10);
        text(g,juce::String::fromUTF8("ESS HISTORY · dBFS"),{308,394,175,18},10);
        text(g,o.valid?juce::String("Live"):juce::String::fromUTF8("Acquiring…"),{490,394,125,18},10,0xffc3d3d0,juce::Justification::centredRight);
        panel(g,{308,415,307,12},0xff080f12,0xff080f12);
        g.setColour(juce::Colour(0xffe7c18b));
        for(std::size_t i=0;i<history_.size();++i) {
            const auto dbValue=history_[(i+nextHistory_)%history_.size()];
            const float height=10*juce::jlimit(0.f,1.f,(dbValue+72)/72);
            g.fillRect(309.f+float(i)*9.5f,426.f-height,8.f,height);
        }
    }
    DeEzzerProcessor& processor_;
    juce::Image metal_,cap_;
    KnobLook knobLook_{cap_};
    static constexpr std::array<const char*,3> names_{"Amount","Sensitivity","Range"};
    std::array<juce::Slider,3> knobs_;
    juce::ComboBox preset_;
    armix::ui::FxCaptionPowerControl power_{"de-Ezzer Power",armix::ui::FxCaptionPowerFace::geq31Figma};
    juce::TextButton auto_{"Auto"},voice_{"Voice"},shelf_{"Shelf"},focused_{"Focused"};
    juce::TextButton mix_{"MIX"},ess_{"ESS"},sidechain_{"SC"},delta_{"DELTA"};
    armix::ui::FloatingCloseButton close_{"Close de-Ezzer"};
    std::function<bool()> access_;
    Submit submit_;
    std::function<Power()> readPower_;
    std::function<bool(bool)> writePower_;
    std::vector<UserPreset> userPresets_;
    std::function<std::vector<UserPreset>()> listPresets_;
    std::function<bool(juce::String,Settings)> savePreset_;
    std::function<std::optional<Settings>(juce::String)> recallPreset_;
    std::function<Cue()> readCue_;
    std::function<void(CueMode)> setCue_;
    Cue cue_{};
    Snapshot snapshot_{};
    ReductionDisplay reductionMeter_{};
    int heldReductionTenth_=0;
    std::array<float,32> history_{};
    std::size_t nextHistory_=0;
    std::uint64_t lastHistoryFrame_=0;
    juce::String status_;
    std::uint64_t pending_=0;
    armix::ui::FxParameterGesture<names_.size()> edits_;
    bool rejected_=false;
};

} // namespace armix::builtin_fx::de_ezzer

inline juce::AudioProcessorEditor* armix::builtin_fx::DeEzzerProcessor::createEditor() {
    return new de_ezzer::NativeEditor(*this);
}
