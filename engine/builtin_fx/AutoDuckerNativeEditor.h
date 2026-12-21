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
          metal_(graphiteMetal()),
          knobLook_(juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::gain_png,NativeMixerArtworkBinary::gain_pngSize)) {
        setLookAndFeel(&knobLook_);
        for(auto* key:{&editSources_,&advanced_,&applySources_,&cancelSources_}){
            key->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff343638));
            key->setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff34443c));
            key->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffe7e8e5));
            key->setColour(juce::TextButton::textColourOnId,juce::Colour(0xffc6f1dc));
        }
        applySources_.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff35483e));
        preset_.setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff151718));
        preset_.setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff515354));
        preset_.setColour(juce::ComboBox::textColourId,juce::Colour(0xfff1f2ee));
        preset_.setColour(juce::ComboBox::arrowColourId,juce::Colour(0xffd0d2cb));
        for(auto* child:std::array<juce::Component*,5>{&preset_,&power_,&close_,&editSources_,&advanced_})addAndMakeVisible(child);
        sourceViewport_.setViewedComponent(&sourceRows_,false);
        sourceViewport_.setScrollBarsShown(true,false);
        for(auto* child:std::array<juce::Component*,3>{&sourceViewport_,&applySources_,&cancelSources_})
            addChildComponent(child);
        for(std::size_t i=0;i<knobs_.size();++i) {
            auto& knob=knobs_[i];
            const auto& field=fields_[i];
            knob.setTitle(juce::String::fromUTF8(field.name));
            // Approved Figma: threshold amber, remaining value arcs seafoam.
            knob.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(i==0?0xffffae36:0xff25f8ca));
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
            if(pickerOpen_){closeSourcePicker();return;}
            if(!access_||!access_()||!sources_||!setSources_)return;
            openSourcePicker();
        };
        applySources_.onClick=[this]{applySourceDraft();};
        cancelSources_.onClick=[this]{setStatus("");closeSourcePicker();};
        advanced_.onClick=[this]{
            advancedOpen_=!advancedOpen_;
            advanced_.setToggleState(advancedOpen_,juce::dontSendNotification);
            resizePanels();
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
    bool keyPressed(const juce::KeyPress& key) override {
        if(pickerOpen_&&key==juce::KeyPress::escapeKey){setStatus("");closeSourcePicker();return true;}
        return false;
    }
    void paintOverChildren(juce::Graphics& g) override {
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),39,bypass_);
    }
    void resized() override {
        preset_.setBounds(519,7,128,25);
        power_.setBounds(657,7,24,24);close_.setBounds(685,7,24,24);
        editSources_.setBounds(290,61,76,25);
        advanced_.setBounds(11,335,698,30);
        const int bottom=getHeight();
        sourceViewport_.setBounds(21,219,678,bottom-267);
        applySources_.setBounds(586,bottom-37,113,25);
        cancelSources_.setBounds(486,bottom-37,92,25);
        advanced_.setVisible(!pickerOpen_);
        for(std::size_t i=0;i<knobs_.size();++i) {
            const int x=i<5?51+static_cast<int>(i)*138:51+static_cast<int>(i-5)*138;
            knobs_[i].setBounds(x,i<5?224:396,64,64);
            knobs_[i].setVisible(!pickerOpen_&&(i<5||advancedOpen_));
        }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff303130));
        g.drawImageWithin(metal_,0,0,getWidth(),getHeight(),juce::RectanglePlacement::fillDestination);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x1aeeede5),0.f,0.f,
            juce::Colour(0x43000000),0.f,float(getHeight()),false));
        g.fillRect(getLocalBounds());
        surface(g,{0,0,720,39},0xff363736,0xff202120);
        g.setColour(juce::Colour(0x61000000));
        g.fillRect(0,39,720,2);
        lcd(g,{11,49,366,134});
        lcd(g,{385,49,324,134});
        if(!pickerOpen_){
            deck(g,{11,193,698,133});
            if(advancedOpen_)deck(g,{11,370,698,109});
        }
        label(g,"ARSONMIX",{11,0,68,39},10);
        label(g,"Auto Ducker",{84,0,116,39},16,juce::Justification::centredLeft,0xfff3fbff,true);
        label(g,name_,{210,0,284,39},12,juce::Justification::centredLeft,0xffaeb7b2);
        label(g,juce::String::fromUTF8("TRIGGERS · ")+juce::String(static_cast<int>(state_.count)),{21,60,250,26},10);
        for(std::size_t i=0;i<std::min<std::size_t>(state_.count,3);++i) {
            const int y=94+static_cast<int>(i)*16;
            const auto id=state_.sources[i];
            const auto found=std::find_if(sourceLabels_.begin(),sourceLabels_.end(),[id](const auto& source){return source.id==id;});
            label(g,found==sourceLabels_.end()?"Channel "+juce::String(std::to_string(id)):found->name,{33,y,78,17},10);
            float db=-72.f;
            bool available=false;
            if(meterFresh_)for(std::size_t j=0;j<meter_.ids.size();++j)
                if(meter_.ids[j]==id&&meter_.available[j]){
                    available=true;
                    db=juce::Decibels::gainToDecibels(std::sqrt(meter_.power[j]),-72.f);
                    break;
                }
            const bool lamp=available&&bypass_==armix::ui::BuiltInFxBypass::none;
            rail(g,{113,y+5,164,8},lamp?(db+72.f)/72.f:0.f,false);
            label(g,available?juce::String(db,0)+" dB":(meterFresh_?"No signal path":""),
                  {284,y,85,17},10,juce::Justification::centredRight);
        }
        const auto note=state_.count==0?"No trigger selected. Choose the mic or another channel.":
            state_.count>3?"Showing 3 of "+juce::String(static_cast<int>(state_.count))+" triggers. Edit sources to see all.":
            juce::String("Any selected source above threshold triggers ducking.");
        label(g,status_.isEmpty()?note:status_,{21,143,347,30},10);
        if(pickerOpen_){
            const int bottom=getHeight();
            lcd(g,{11.f,193.f,698.f,static_cast<float>(bottom-204)});
            label(g,"SELECT TRIGGER SOURCES",{21,195,370,21},11);
            label(g,juce::String(static_cast<int>(sourceDraft_.size()))+" selected",{21,bottom-37,160,25},11);
        }
        label(g,"GAIN REDUCTION",{396,57,140,21},10);
        const float gr=meterFresh_?-juce::Decibels::gainToDecibels(meter_.gain,-36.f):0.f;
        const bool reducing=state_.count>0&&meterFresh_&&gr>=.1f&&
            bypass_==armix::ui::BuiltInFxBypass::none;
        label(g,meterFresh_?juce::String(std::max(0.f,gr),1)+" dB":juce::String::fromUTF8("— dB"),
              {397,79,296,39},28,juce::Justification::centredLeft,reducing?0xffffc25b:0xffd8eaf0,true);
        rail(g,{397,124,300,11},reducing?gr/36.f:0.f,true);
        static constexpr std::array<const char*,5> phases{"Ready","Attack","Ducking","Hold","Release"};
        const auto phase=state_.count==0?"No trigger selected":!meterFresh_?"Waiting for audio":
            phases[static_cast<std::size_t>(juce::jlimit(0,4,meter_.phase))];
        label(g,juce::String::fromUTF8("POST FADER · ")+phase,{397,153,300,21},10);
        for(std::size_t i=0;!pickerOpen_&&i<(advancedOpen_?fields_.size():5u);++i) {
            const int x=11+static_cast<int>(i<5?i:i-5)*138;
            label(g,juce::String::fromUTF8(fields_[i].name).toUpperCase(),{x,i<5?199:371,138,23},10,juce::Justification::centred);
            lcd(g,{static_cast<float>(x+38),i<5?292.f:459.f,72,22});
            label(g,juce::String(knobs_[i].getValue(),fields_[i].step<1?1:0),
                  {x+38,i<5?292:459,72,22},12,juce::Justification::centred,
                  i==0?0xffffd696:0xffa7ffea,true);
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
        void drawButtonBackground(juce::Graphics& g,juce::Button& button,const juce::Colour& colour,
                                  bool hover,bool pressed) override {
            const auto r=button.getLocalBounds().toFloat().reduced(.75f);
            const auto enabled=button.isEnabled();
            const auto top=pressed?colour.darker(.12f):hover&&enabled?colour.brighter(.12f):colour;
            g.setColour(juce::Colour(0x75000000));
            g.fillRoundedRectangle(r.translated(0.f,1.f),4.f);
            surface(g,r,top.getARGB(),colour.darker(.35f).getARGB());
            if(enabled&&button.hasKeyboardFocus(false)){
                g.setColour(juce::Colour(0xff9fe8cc));
                g.drawRoundedRectangle(r.reduced(1.f),3.f,1.f);
            }
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float progress,float,float,juce::Slider& knob) override {
            const auto pigment=knob.findColour(juce::Slider::rotarySliderFillColourId);
            paintKnob(g,{float(x),float(y),float(w),float(h)},progress,lamps&&knob.isEnabled(),pigment,cap);
        }
        static void paintKnob(juce::Graphics& g,juce::Rectangle<float> bounds,float progress,
                              bool lit,juce::Colour pigment,const juce::Image& cap){
            const auto area=bounds.reduced(3);
            g.setColour(juce::Colour(0xff111213));g.fillEllipse(area);
            const auto centre=area.getCentre();
            const float start=juce::degreesToRadians(-135.f), end=juce::degreesToRadians(135.f);
            const float angle=start+progress*(end-start);
            const float radius=area.getWidth()*.5f-2.f;
            juce::Path track;
            track.addCentredArc(centre.x,centre.y,radius,radius,0.f,start,end,true);
            g.setColour(juce::Colour(0xff343839));
            g.strokePath(track,juce::PathStrokeType(2.1f));
            if(lit&&progress>0.f){
                juce::Path acceptedArc;
                acceptedArc.addCentredArc(centre.x,centre.y,radius,radius,0.f,start,angle,true);
                armix::ui::fx_illumination::stroke(g,acceptedArc,
                    pigment,2.35f);
            }
            // The hardware cap and its contact shadow are static; only the lit indicator turns.
            const auto capArea=area.reduced(7.f);
            const auto shadow=capArea.expanded(2.5f).translated(0.f,2.f);
            const auto shadowCentre=shadow.getCentre();
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xec000000),shadowCentre,
                juce::Colour(0x00000000),{shadow.getRight(),shadowCentre.y},true));
            g.fillEllipse(shadow);
            g.setColour(juce::Colours::white); // solid cap must not inherit the shadow brush
            g.drawImage(cap,capArea,juce::RectanglePlacement::centred);
            juce::Path pointer;
            pointer.startNewSubPath(centre.getPointOnCircumference(20.f,angle));
            pointer.lineTo(centre.getPointOnCircumference(14.f,angle));
            if(lit)armix::ui::fx_illumination::stroke(g,pointer,pigment,1.55f);
            else{
                g.setColour(juce::Colour(0xff79848a));
                g.strokePath(pointer,juce::PathStrokeType(1.45f));
            }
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
             if(fx_.stateSnapshotQuiescent()&&pending_) {
                setStatus(matches(state_.dynamics,*pending_)?"":"Edit rejected");
                pending_.reset();edits_.complete();
            }
            flushEdits();
        }
        const auto serial=meter_.serial;
        const auto now=juce::Time::getMillisecondCounter();
        (void)fx_.readMeter(meter_);
        if(serial!=meter_.serial)lastMeterMs_=now;
        const bool fresh=meter_.serial!=0&&now-lastMeterMs_<700u;
        if(fresh!=meterFresh_||serial!=meter_.serial){meterFresh_=fresh;repaint(11,49,698,134);}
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
        editSources_.setEnabled(pickerOpen_||(live&&bool(sources_)&&bool(setSources_)));
        applySources_.setEnabled(pickerOpen_&&ready&&sourceDraftChanged());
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
    void resizePanels() {
        setSize(720,advancedOpen_?490:377);
        resized();repaint();
    }
    bool sourceDraftChanged() const {
        return sourceDraft_.size()!=state_.count||
            !std::equal(sourceDraft_.begin(),sourceDraft_.end(),state_.sources.begin());
    }
    void openSourcePicker() {
        sourceLabels_=sources_();
        const auto state=fx_.acceptedSettings();
        sourceDraft_.assign(state.sources.begin(),state.sources.begin()+state.count);
        auto options=sourceLabels_;
        for(const auto id:sourceDraft_)
            if(std::none_of(options.begin(),options.end(),[id](const auto& s){return s.id==id;}))
                options.push_back({id,"Unavailable channel "+juce::String(std::to_string(id))});
        sourceButtons_.clear();
        for(const auto& option:options){
            auto button=std::make_unique<juce::ToggleButton>(option.name);
            button->setColour(juce::ToggleButton::textColourId,juce::Colour(0xffe6f3f6));
            button->setColour(juce::ToggleButton::tickColourId,juce::Colour(0xff51ffe0));
            button->setColour(juce::ToggleButton::tickDisabledColourId,juce::Colour(0xff626963));
            const auto id=option.id;
            button->setToggleState(std::binary_search(sourceDraft_.begin(),sourceDraft_.end(),id),
                                   juce::dontSendNotification);
            button->setBounds(0,static_cast<int>(sourceButtons_.size())*25,649,25);
            button->onClick=[this,id,view=button.get()]{
                const auto at=std::lower_bound(sourceDraft_.begin(),sourceDraft_.end(),id);
                if(at!=sourceDraft_.end()&&*at==id)sourceDraft_.erase(at);
                else if(sourceDraft_.size()<state_.sources.size())sourceDraft_.insert(at,id);
                else {view->setToggleState(false,juce::dontSendNotification);setStatus("Up to 32 triggers.");}
                refresh();repaint();
            };
            sourceRows_.addAndMakeVisible(*button);
            sourceButtons_.push_back(std::move(button));
        }
        sourceRows_.setSize(649,static_cast<int>(sourceButtons_.size())*25);
        sourceViewport_.setViewPosition(0,0);
        pickerOpen_=true;
        sourceViewport_.setVisible(true);applySources_.setVisible(true);cancelSources_.setVisible(true);
        setStatus(options.empty()?"No other channels are available.":"");
        resizePanels();refresh();
        if(!sourceButtons_.empty())sourceButtons_.front()->grabKeyboardFocus();
    }
    void closeSourcePicker() {
        pickerOpen_=false;
        sourceViewport_.setVisible(false);applySources_.setVisible(false);cancelSources_.setVisible(false);
        sourceButtons_.clear();sourceDraft_.clear();
        resizePanels();refresh();
        if(editSources_.isEnabled())editSources_.grabKeyboardFocus();
    }
    void applySourceDraft() {
        if(!pickerOpen_||!sourceDraftChanged()||!setSources_)return;
        if(!access_||!access_()||!fx_.stateSnapshotQuiescent()){
            setStatus("Mixer is finishing an edit. Your selections are kept.");
            return;
        }
        auto next=fx_.acceptedSettings();
        next.sources={};next.count=static_cast<std::uint32_t>(sourceDraft_.size());
        std::copy(sourceDraft_.begin(),sourceDraft_.end(),next.sources.begin());
        const auto error=setSources_(next);
        if(error.isNotEmpty()){
            if(error=="AUTO_DUCKER_ROUTING_CYCLE")setStatus("That channel feeds back into this route. Choose another.");
            else if(error=="AUTO_DUCKER_SOURCE_UNAVAILABLE")setStatus("A source is no longer available. Uncheck it and retry.");
            else if(error=="AUTO_DUCKER_REQUIRES_STABLE_LIVE_GRAPH")setStatus("Routing is changing. Your selections are kept.");
            else setStatus(error);
            return;
        }
        setStatus("");
        closeSourcePicker();
    }
    static const juce::Image& graphiteMetal(){
        // The approved brushed texture is cached once, with its blue cast
        // removed. Do not convert pixels or blur a shadow on each repaint.
        static const auto texture=[]{
            auto image=juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::autoduckerbrushedv6_png,
                NativeMixerArtworkBinary::autoduckerbrushedv6_pngSize).createCopy();
            if(!image.isValid())return image;
            for(int y=0;y<image.getHeight();++y)for(int x=0;x<image.getWidth();++x){
                const auto c=image.getPixelAt(x,y);
                const auto luminance=(54*int(c.getRed())+183*int(c.getGreen())+19*int(c.getBlue()))/256;
                const auto shade=static_cast<juce::uint8>(juce::jlimit(0,255,26+(luminance*3)/5));
                image.setPixelAt(x,y,juce::Colour(shade,shade,shade,c.getAlpha()));
            }
            return image;
        }();
        return texture;
    }
    static void surface(juce::Graphics& g,juce::Rectangle<float> area,juce::uint32 top,juce::uint32 bottom){
        g.setGradientFill(juce::ColourGradient(juce::Colour(top),area.getTopLeft(),
            juce::Colour(bottom),area.getBottomLeft(),false));
        g.fillRoundedRectangle(area,4.f);
    }
    static void deck(juce::Graphics& g,juce::Rectangle<float> area){
        surface(g,area.translated(0.f,1.f),0x12000000,0x65000000);
        surface(g,area,0x15595a55,0x2b121412);
    }
    static void lcd(juce::Graphics& g,juce::Rectangle<float> area){
        // One recessed rim: shadow at the top, quiet reflection at the lip.
        surface(g,area,0xff0b0d0d,0xff444744);
        surface(g,area.reduced(1.f),0xff090c0c,0xff101413);
    }
    static void label(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> area,float height,
                      juce::Justification align=juce::Justification::centredLeft,
                      juce::uint32 colour=0xffd4dad6,bool bold=false) {
        g.setColour(juce::Colour(colour));
        g.setFont(juce::FontOptions(height,bold?juce::Font::bold:juce::Font::plain));
        g.drawFittedText(value,area,align,1);
    }
    static void rail(juce::Graphics& g,juce::Rectangle<int> area,float value,bool reduction) {
        constexpr int step=8,cell=6;
        const auto cells=area.getWidth()/step;
        const auto lit=juce::jlimit(0,cells,static_cast<int>(std::ceil(juce::jlimit(0.f,1.f,value)*cells)));
        g.setColour(juce::Colour(0xff202626));
        for(int i=0;i<cells;++i)
            g.fillRect(area.getX()+i*step,area.getY(),cell,area.getHeight());
        if(!lit)return;
        // Fixed absolute ramp, clipped to quantised LEDs. Only the signal lights the rail.
        juce::ColourGradient ramp(
            juce::Colour(reduction?0xffed821b:0xff00a5a4),float(area.getX()),0.f,
            juce::Colour(reduction?0xffffe076:0xff7dffde),float(area.getRight()),0.f,false);
        g.setGradientFill(ramp);
        for(int i=0;i<lit;++i)
            g.fillRect(area.getX()+i*step,area.getY(),cell,area.getHeight());
        g.setColour(juce::Colour(reduction?0xfffff4bd:0xffdcfff5));
        g.fillRect(area.getX()+(lit-1)*step,area.getY(),cell,2);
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
    juce::Component sourceRows_;
    juce::Viewport sourceViewport_;
    std::vector<std::unique_ptr<juce::ToggleButton>> sourceButtons_;
    std::vector<std::uint64_t> sourceDraft_;
    juce::TextButton applySources_{"Apply"},cancelSources_{"Cancel"};
    bool pickerOpen_=false;
    Settings state_{};
    AutoDuckerProcessor::Meter meter_{};
    std::uint32_t lastMeterMs_=0;
    bool meterFresh_=false;
    std::optional<AutoDuckerSettings> pending_;
    armix::ui::FxParameterGesture<fields_.size()> edits_;
    juce::String name_,status_;
    bool advancedOpen_=false;
};

inline juce::AudioProcessorEditor* AutoDuckerProcessor::createEditor() {
    return new AutoDuckerNativeEditor(*this);
}

} // namespace armix::builtin_fx
