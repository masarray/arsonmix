// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LimiterProcessor.h"
#include <functional>

namespace armix::builtin_fx {
// Canonical native editor uses the actual processor's accepted settings,
// retained host lease, bounded PCM analysis and extrema history.
class LimiterEditor final : public juce::AudioProcessorEditor, private juce::Timer,
    private juce::ComponentListener {
public:
    struct Power {bool valid=false,slot=false,rack=false,global=false;};
    struct UserPresetEntry {juce::String id,name;};
    explicit LimiterEditor(LimiterProcessor& processor)
        : juce::AudioProcessorEditor(processor),p_(processor){
        setOpaque(true);
        for(auto* c:{static_cast<juce::Component*>(&preset_),static_cast<juce::Component*>(&style_),
                     static_cast<juce::Component*>(&delivery_),static_cast<juce::Component*>(&gain_),
                     static_cast<juce::Component*>(&ceiling_),static_cast<juce::Component*>(&release_),
                     static_cast<juce::Component*>(&automatic_),static_cast<juce::Component*>(&lock_),
                     static_cast<juce::Component*>(&pin_),static_cast<juce::Component*>(&reset_),
                     static_cast<juce::Component*>(&power_),static_cast<juce::Component*>(&user_),static_cast<juce::Component*>(&customLufs_),
                     static_cast<juce::Component*>(&customTp_)})addAndMakeVisible(c);
        preset_.addItem("Custom",1);
        for(unsigned i=0;i<limiter::presets.size();++i)preset_.addItem(limiter::presets[i].name,static_cast<int>(i)+2);
        for(const auto* name:{"Natural","Punch","Smooth"})style_.addItem(name,style_.getNumItems()+1);
        for(unsigned i=0;i<LimiterProcessor::targets.size();++i)delivery_.addItem(LimiterProcessor::targets[i].name,static_cast<int>(i)+1);
        configureSlider(gain_,-12,18,.1," dB","Gain");
        configureSlider(ceiling_,-24,0,.1," dBFS","Sample ceiling");
        configureSlider(release_,20,1000,1," ms","Release");
        configureSlider(customLufs_,-36,-6,.1," LUFS","Custom loudness target");
        configureSlider(customTp_,-6,0,.1," dBTP","Custom true-peak target");
        automatic_.setButtonText("Auto release");lock_.setButtonText("Output lock");
        pin_.setButtonText("Pin analysis");reset_.setButtonText("Reset");power_.setButtonText("FX");
        power_.setClickingTogglesState(false);
        for(auto* box:{&preset_,&style_,&delivery_}){
            box->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff1c2933));
            box->setColour(juce::ComboBox::textColourId,juce::Colour(0xffe1e8ed));
            box->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff435564));
        }
        for(auto* button:{&automatic_,&lock_,&pin_})button->setColour(juce::ToggleButton::textColourId,juce::Colour(0xffc8d5de));
        preset_.onChange=[this]{const int id=preset_.getSelectedId();if(allowed()&&id>=2)note(p_.selectPreset(static_cast<unsigned>(id-2)));refreshControls();};
        style_.onChange=[this]{edit(false);};
        automatic_.onClick=[this]{edit(false);};
        gain_.onValueChange=[this]{edit(true);};ceiling_.onValueChange=[this]{edit(true);};release_.onValueChange=[this]{edit(true);};
        lock_.onClick=[this]{auto d=p_.delivery();d.outputLock=lock_.getToggleState();if(allowed())p_.setDelivery(d);refreshControls();};
        delivery_.onChange=[this]{auto d=p_.delivery();d.profile=delivery_.getSelectedId()-1;if(allowed())p_.setDelivery(d);refreshControls();resized();};
        customLufs_.onValueChange=[this]{editDelivery();};customTp_.onValueChange=[this]{editDelivery();};
        pin_.onClick=[this]{if(allowed()&&!p_.pinAnalysis(pin_.getToggleState()))message_="Analysis capacity occupied";refreshControls();};
        reset_.onClick=[this]{if(allowed()&&p_.resetAnalysis()){historyCount_=historyWrite_=0;maxGr_=0;message_="Measurement reset";}else message_="Analysis unavailable";repaint();};
        power_.onClick=[this]{if(allowed()&&readPower_&&setPower_){const auto state=readPower_();if(state.valid&&!state.rack&&!state.global)setPower_(!state.slot);}refreshControls();};
        user_.setButtonText("My presets");user_.onClick=[this]{openUserPresets();};
        preset_.setTitle("Factory preset");style_.setTitle("Release style");delivery_.setTitle("Delivery target");
        setSize(640,384);refreshControls();
    }
    ~LimiterEditor() override{
        stopTimer();if(observedWindow_)observedWindow_->removeComponentListener(this);
        if(active_){p_.endMeterHistory();p_.closeAnalysis();}
    }
    void bindHostAccess(std::function<bool()> access){access_=std::move(access);refreshControls();}
    void bindHostPower(std::function<bool(bool)> set,std::function<Power()> read){setPower_=std::move(set);readPower_=std::move(read);refreshControls();}
    void bindAnalysis(std::shared_ptr<LimiterProcessor::Analysis> slot){p_.bindAnalysis(std::move(slot));if(active_)p_.openAnalysis();}
    void bindUserPresetService(std::function<std::vector<UserPresetEntry>()> list,
        std::function<juce::String(const juce::String&)> save,
        std::function<std::optional<LimiterProcessor::Settings>(const juce::String&)> load){
        listUser_=std::move(list);saveUser_=std::move(save);loadUser_=std::move(load);refreshControls();
    }
    void visibilityChanged() override{syncVisibility();}
    void parentHierarchyChanged() override{
        auto* top=getTopLevelComponent();
        if(top==this)top=nullptr;
        if(observedWindow_!=top){if(observedWindow_)observedWindow_->removeComponentListener(this);observedWindow_=top;if(observedWindow_)observedWindow_->addComponentListener(this);}
        syncVisibility();
    }
    void resized() override{
        auto area=getLocalBounds().reduced(12);
        auto head=area.removeFromTop(28);power_.setBounds(head.removeFromRight(58).reduced(2));
        auto row=area.removeFromTop(28);preset_.setBounds(row.removeFromLeft(142).reduced(2));user_.setBounds(row.removeFromLeft(80).reduced(2));
        lock_.setBounds(row.removeFromLeft(116));style_.setBounds(row.removeFromLeft(112).reduced(2));automatic_.setBounds(row);
        auto controls=area.removeFromTop(66);
        gain_.setBounds(controls.removeFromLeft(204).withTrimmedTop(17).reduced(2));
        ceiling_.setBounds(controls.removeFromLeft(204).withTrimmedTop(17).reduced(2));
        release_.setBounds(controls.withTrimmedTop(17).reduced(2));
        historyArea_=area.removeFromTop(108).reduced(2);
        metersArea_=area.removeFromTop(51).reduced(2);
        auto target=area.removeFromTop(34);delivery_.setBounds(target.removeFromLeft(134).reduced(2));
        pin_.setBounds(target.removeFromRight(114));reset_.setBounds(target.removeFromRight(58).reduced(2));
        const bool custom=p_.delivery().profile==5;
        customLufs_.setVisible(custom);customTp_.setVisible(custom);
        customLufs_.setBounds(target.removeFromLeft(140).reduced(2));customTp_.setBounds(target.reduced(2));
        footer_=area;
    }
    void paint(juce::Graphics& g) override{
        const auto text=juce::Colour(0xffdbe4eb),sub=juce::Colour(0xff91a5b4);
        g.fillAll(juce::Colour(0xff121c24));
        g.setColour(text);g.setFont(19.f);g.drawText("Limiter",14,10,160,23,juce::Justification::centredLeft);
        g.setFont(12.f);g.setColour(sub);g.drawText("INSERT OUTPUT  |  0 SAMPLES  |  STEREO LINK 100%",156,10,410,23,juce::Justification::centredLeft);
        g.setFont(12.f);g.drawText("GAIN",16,71,175,16,juce::Justification::centredLeft);
        g.drawText("CEILING · dBFS",220,71,180,16,juce::Justification::centredLeft);
        g.drawText("RELEASE · ms",424,71,170,16,juce::Justification::centredLeft);
        paintHistory(g);
        const auto analysis=reading_.state==LimiterProcessor::Analysis::State::measured;
        const auto format=[analysis](bool valid,double v){return analysis&&valid?number(v):juce::String("--");};
        const std::array<juce::String,7> labels{"M LUFS","S LUFS","I LUFS","LRA LU","TP dBTP","MAX TP","MAX GR dB"};
        const std::array<juce::String,7> values{
            format(reading_.momentaryValid,reading_.momentary),format(reading_.shortTermValid,reading_.shortTerm),
            format(reading_.integratedValid,reading_.integrated),format(reading_.lraValid,reading_.lra),
            format(reading_.windowPeakValid,reading_.windowPeak),format(reading_.truePeakValid,reading_.truePeak),
            historyCount_?number(maxGr_):juce::String("--")};
        auto bank=metersArea_;
        const int cell=bank.getWidth()/static_cast<int>(labels.size());
        for(unsigned i=0;i<labels.size();++i){
            auto b=bank.removeFromLeft(cell).reduced(2);
            g.setColour(juce::Colour(0xff1a2630));g.fillRect(b);
            g.setColour(sub);g.setFont(11.f);g.drawText(labels[i],b.removeFromTop(17),juce::Justification::centred);
            g.setColour(i==4&&analysis&&reading_.windowPeakValid&&reading_.windowPeak>p_.target().dbtp?juce::Colour(0xfff2ad66):text);
            g.setFont(17.f);g.drawText(values[i],b,juce::Justification::centred);
        }
        if(p_.delivery().profile!=5){
            const auto t=p_.target();g.setColour(sub);g.setFont(12.f);
            g.drawText("Target "+number(t.lufs)+" LUFS  /  "+number(t.dbtp)+" dBTP (advisory)",150,295,285,30,juce::Justification::centredLeft);
        }
        auto f=footer_;g.setFont(12.f);g.setColour(sub);
        const auto label=stateName();
        g.drawText(label,f.removeFromTop(18),juce::Justification::centredLeft);
        juce::String advisory=message_;
        if(p_.pending())advisory=p_.timedOut()?"Callback timeout · awaiting terminal receipt":"Settings pending audio ACK";
        else if(p_.rejected())advisory="Edit rejected · accepted settings retained";
        else if(analysis&&reading_.truePeakValid&&reading_.truePeak>p_.target().dbtp)advisory="True peak above advisory target — adjust gain/ceiling";
        else if(analysis&&reading_.integratedValid)advisory="I deviation "+number(reading_.integrated-p_.target().lufs)+" LU · no automatic normalization";
        if(advisory.isEmpty())advisory="Sample ceiling is not reconstructed true-peak or encoder protection";
        g.setColour(juce::Colour(0xffc7d6e0));g.drawText(advisory,f,juce::Justification::centredLeft);
    }
private:
    struct Point {float input=-60,output=-60,gr=0;};
    static juce::String number(double value){return std::isfinite(value)?juce::String(value,1):juce::String("-inf");}
    static float db(float linear){return linear>0?static_cast<float>(20*std::log10(double(linear))):-120.f;}
    static void configureSlider(juce::Slider& s,double min,double max,double step,const char* suffix,const char* title){
        s.setSliderStyle(juce::Slider::LinearHorizontal);s.setRange(min,max,step);
        s.setTextBoxStyle(juce::Slider::TextBoxRight,false,75,22);s.setTextValueSuffix(suffix);s.setTitle(title);
        s.setColour(juce::Slider::trackColourId,juce::Colour(0xff36aaa9));
        s.setColour(juce::Slider::thumbColourId,juce::Colour(0xffe1e8ed));
        s.setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffe1e8ed));
        s.setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff1c2933));
        s.setColour(juce::Slider::textBoxOutlineColourId,juce::Colour(0xff435564));
    }
    bool allowed() const{return access_?access_():!p_.published();}
    void note(LimiterProcessor::Submit v){
        if(v==LimiterProcessor::Submit::busy)message_="Finish pending transaction first";
        else if(v==LimiterProcessor::Submit::rejected)message_="Edit rejected";
        else message_.clear();
    }
    void edit(bool continuous){
        if(!allowed()){refreshControls();return;}
        auto s=p_.desired();s.preset=-1;s.settings.gainDb=static_cast<float>(gain_.getValue());
        s.settings.ceilingDb=static_cast<float>(ceiling_.getValue());s.settings.releaseMs=static_cast<float>(release_.getValue());
        s.settings.style=static_cast<limiter::Style>(style_.getSelectedId()-1);s.settings.autoRelease=automatic_.getToggleState();
        note(p_.submit(s,continuous));refreshControls();
    }
    void editDelivery(){
        auto d=p_.delivery();d.customLufs=static_cast<float>(customLufs_.getValue());d.customDbtp=static_cast<float>(customTp_.getValue());
        if(allowed())p_.setDelivery(d);refreshControls();
    }
    void openUserPresets(){
        if(!allowed()||p_.pending()||!listUser_||!saveUser_||!loadUser_)return;
        const auto items=listUser_();
        juce::PopupMenu menu;menu.addItem(1,"Save accepted settings as...");menu.addSeparator();
        for(std::size_t i=0;i<items.size();++i)menu.addItem(static_cast<int>(i)+2,items[i].name);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&user_),
            [safe=juce::Component::SafePointer<LimiterEditor>(this),items](int result){
                if(!safe||!safe->allowed()||safe->p_.pending()||result<=0)return;
                if(result==1){
                    auto* dialog=new juce::AlertWindow("Save Limiter preset","Save current confirmed sound",juce::MessageBoxIconType::NoIcon,safe.getComponent());
                    dialog->addTextEditor("name","","Name");
                    dialog->addButton("Save",1,juce::KeyPress(juce::KeyPress::returnKey));
                    dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
                    dialog->enterModalState(true,juce::ModalCallbackFunction::create([safe,dialog](int choice){
                        if(choice==1&&safe&&safe->allowed()&&!safe->p_.pending()){
                            auto id=safe->saveUser_(dialog->getTextEditorContents("name").trim());
                            safe->message_=id.isNotEmpty()?"User preset saved":"Preset save rejected";safe->refreshControls();
                        }
                    }),true);
                    return;
                }
                const auto i=static_cast<std::size_t>(result-2);if(i>=items.size())return;
                if(auto settings=safe->loadUser_(items[i].id)){
                    if(safe->p_.delivery().outputLock){const auto current=safe->p_.accepted().settings;
                        settings->gainDb=current.gainDb;settings->ceilingDb=current.ceilingDb;}
                    safe->note(safe->p_.submit({*settings,-1},false));
                }else safe->message_="Preset load rejected";
                safe->refreshControls();
            });
    }
    void refreshControls(){
        const auto s=p_.desired();const auto d=p_.delivery();const auto on=juce::dontSendNotification;
        preset_.setSelectedId(s.preset+2,on);style_.setSelectedId(static_cast<int>(s.settings.style)+1,on);
        gain_.setValue(s.settings.gainDb,on);ceiling_.setValue(s.settings.ceilingDb,on);release_.setValue(s.settings.releaseMs,on);
        automatic_.setToggleState(s.settings.autoRelease,on);lock_.setToggleState(d.outputLock,on);
        pin_.setToggleState(p_.pinned(),on);delivery_.setSelectedId(d.profile+1,on);
        customLufs_.setValue(d.customLufs,on);customTp_.setValue(d.customDbtp,on);
        const bool can=allowed()&&p_.isReady(),discrete=can&&!p_.pending();
        user_.setEnabled(discrete&&bool(listUser_)&&bool(saveUser_)&&bool(loadUser_));
        preset_.setEnabled(discrete);style_.setEnabled(discrete);automatic_.setEnabled(discrete);
        gain_.setEnabled(can&&!p_.timedOut());ceiling_.setEnabled(can&&!p_.timedOut());release_.setEnabled(can&&!p_.timedOut()&&!s.settings.autoRelease);
        for(auto* c:{static_cast<juce::Component*>(&lock_),static_cast<juce::Component*>(&pin_),static_cast<juce::Component*>(&reset_),
                     static_cast<juce::Component*>(&delivery_),static_cast<juce::Component*>(&customLufs_),static_cast<juce::Component*>(&customTp_)})c->setEnabled(can);
        const auto power=readPower_?readPower_():Power{};
        power_.setEnabled(can&&power.valid&&!power.rack&&!power.global&&bool(setPower_));
        power_.setButtonText(!power.valid?"FX --":power.global||power.rack?"RACK OFF":power.slot?"FX OFF":"FX ON");
        repaint();
    }
    void syncVisibility(){
        const bool visible=isShowing();
        if(visible==active_)return;
        active_=visible;
        if(visible){p_.beginMeterHistory();p_.openAnalysis();startTimerHz(25);}
        else{stopTimer();p_.endMeterHistory();p_.closeAnalysis();}
    }
    void componentVisibilityChanged(juce::Component&) override{syncVisibility();}
    void componentBeingDeleted(juce::Component& c) override{if(&c==observedWindow_)observedWindow_=nullptr;}
    void timerCallback() override{
        if(!isShowing()){syncVisibility();return;}
        if(allowed()&&++ticks_%25==0)p_.openAnalysis();
        if(!allowed()){p_.pinAnalysis(false);p_.closeAnalysis();}
        LimiterProcessor::Meter m;
        for(unsigned i=0;i<8&&p_.popMeter(m);++i){
            Point h{db(m.driven),db(m.output),-db(m.minimumGain)};
            history_[historyWrite_]=h;historyWrite_=(historyWrite_+1)%history_.size();
            historyCount_=std::min(historyCount_+1,history_.size());maxGr_=std::max(maxGr_,double(h.gr));
        }
        reading_=p_.analysisReading();refreshControls();
    }
    juce::String stateName() const{
        using State=LimiterProcessor::Analysis::State;
        juce::String s;
        switch(reading_.state){
        case State::measured:s="MEASURED · segment "+juce::String(static_cast<juce::int64>(reading_.segment));break;
        case State::warming:s="WARMING · waiting for valid windows";break;
        case State::gap:s="ANALYSIS GAP · restarting measurement";break;
        case State::stale:s="STALE · no recent insert PCM";break;
        default:s="ANALYSIS UNAVAILABLE · offline, unsupported or capacity occupied";break;
        }
        if(reading_.droppedFrames)s+=" · dropped "+juce::String(static_cast<juce::int64>(reading_.droppedFrames));
        return s;
    }
    void paintHistory(juce::Graphics& g){
        auto b=historyArea_;g.setColour(juce::Colour(0xff0e171e));g.fillRect(b);
        g.setColour(juce::Colour(0xffa7b8c5));g.setFont(11.f);
        g.drawText("POST-DRIVE / POST-LIMIT · dBFS",b.removeFromTop(15).reduced(4,0),juce::Justification::centredLeft);
        auto peaks=b.removeFromTop(57).reduced(6,2);auto gr=b.reduced(6,2);
        g.setColour(juce::Colour(0xff334450));
        for(float v:{0.f,-24.f,-48.f}){const float y=peaks.getY()+peaks.getHeight()*(18-v)/78.f;g.drawHorizontalLine(static_cast<int>(y),float(peaks.getX()),float(peaks.getRight()));}
        g.drawHorizontalLine(gr.getY(),float(gr.getX()),float(gr.getRight()));
        const auto trace=[&](juce::Colour colour,int series,juce::Rectangle<int> area){
            juce::Path path;
            for(std::size_t i=0;i<historyCount_;++i){
                const auto& h=history_[(historyWrite_+history_.size()-historyCount_+i)%history_.size()];
                const auto v=series==0?h.input:series==1?h.output:h.gr;
                const float x=area.getRight()-float(historyCount_-1-i)*area.getWidth()/float(history_.size()-1);
                const float fraction=series==2?std::clamp(v/24.f,0.f,1.f):std::clamp((18-v)/78.f,0.f,1.f);
                const float y=area.getY()+fraction*area.getHeight();
                if(i==0)path.startNewSubPath(x,y);else path.lineTo(x,y);
            }
            g.setColour(colour);g.strokePath(path,juce::PathStrokeType(1.2f));
        };
        trace(juce::Colour(0xff8b9fae),0,peaks);trace(juce::Colour(0xff43c9be),1,peaks);trace(juce::Colour(0xffe6a45d),2,gr);
        g.setColour(juce::Colour(0xffe6a45d));g.drawText("GR 0–24 dB",gr.reduced(2),juce::Justification::topLeft);
        if(historyCount_){const auto& h=history_[(historyWrite_+history_.size()-1)%history_.size()];
            g.setColour(juce::Colour(0xff43c9be));g.drawText("OUT "+number(h.output)+" dBFS",peaks,juce::Justification::topRight);}
    }
    LimiterProcessor& p_;
    juce::ComboBox preset_,style_,delivery_;
    juce::Slider gain_,ceiling_,release_,customLufs_,customTp_;
    juce::ToggleButton automatic_,lock_,pin_;
    juce::TextButton reset_,power_,user_;
    std::function<std::vector<UserPresetEntry>()> listUser_;
    std::function<juce::String(const juce::String&)> saveUser_;
    std::function<std::optional<LimiterProcessor::Settings>(const juce::String&)> loadUser_;
    juce::Rectangle<int> historyArea_,metersArea_,footer_;
    std::array<Point,180> history_{};std::size_t historyCount_=0,historyWrite_=0;
    double maxGr_=0;LimiterProcessor::Analysis::Reading reading_{};
    std::function<bool()> access_;std::function<bool(bool)> setPower_;std::function<Power()> readPower_;
    juce::Component* observedWindow_=nullptr;
    juce::String message_;
    unsigned ticks_=0;bool active_=false;
};
inline juce::AudioProcessorEditor* LimiterProcessor::createEditor(){return new LimiterEditor(*this);}
} // namespace armix::builtin_fx
