// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../src/ArSonFloatingCloseButton.h"
#include "../../../src/FxCaptionPowerControl.h"
#include <MultibandV41Binary.h>
#include <functional>
#include <optional>
#include <vector>
#include <cstdlib>
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace armix::builtin_fx {
namespace multiband_v41 {
using Param=multiband::Param;
using R=juce::Rectangle<int>;
using C=juce::Colour;
inline C colour(unsigned rgb){return C(0xff000000u|rgb);}
inline const std::array<C,4> bandColours{colour(0xffbc66),colour(0x69bfff),colour(0xff85bb),colour(0x53e2c4)};
inline const std::array<const char*,4> names{"LOW","LOW MID","HIGH MID","HIGH"};
inline juce::String db(double x){return juce::String(x,1);}
inline juce::String hz(double x){return x>=1000.?juce::String(x/1000.,2)+" kHz":juce::String(int(std::lround(x)))+" Hz";}
inline juce::String shortHz(double x){return x>=1000.?juce::String(x/1000.,1)+"k":juce::String(int(std::lround(x)))+" Hz";}
inline void text(juce::Graphics& g,juce::String s,R r,float size=11.f,C c=colour(0xb5c2c6),juce::Justification j=juce::Justification::centredLeft){
    g.setColour(c);g.setFont(juce::Font(juce::FontOptions(size*1.13f)));g.drawFittedText(s,r,j,1);
}
inline void panel(juce::Graphics& g,R r,C a,C b,float radius=7.f){
    const auto f=r.toFloat();
    g.setColour(colour(0x10171a).withAlpha(.55f));g.fillRoundedRectangle(f.translated(0,1),radius);
    g.setGradientFill(juce::ColourGradient(a,f.getX(),f.getY(),b,f.getX(),f.getBottom(),false));
    g.fillRoundedRectangle(f,radius);
    g.setColour(juce::Colours::white.withAlpha(.065f));g.drawRoundedRectangle(f.reduced(.5f),radius,.7f);
}
class Look final:public juce::LookAndFeel_V4 {
public:
    juce::Image thumb=juce::ImageCache::getFromMemory(MultibandV41Assets::thumb_png,MultibandV41Assets::thumb_pngSize);
    juce::Image fader=juce::ImageCache::getFromMemory(MultibandV41Assets::fader_png,MultibandV41Assets::fader_pngSize);
    juce::Font getTextButtonFont(juce::TextButton& b,int) override {
        return juce::Font(juce::FontOptions(b.getComponentID()=="multiband.power"?10.f:13.f));
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const C&,bool hover,bool down) override {
        const bool active=b.getToggleState();
        if (static_cast<bool>(b.getProperties().getWithDefault("bypassCaption",false))) {
            panel(g,b.getLocalBounds().reduced(0,1),
                  colour(hover&&b.isEnabled()?0x66513b:0x544635),
                  colour(down&&b.isEnabled()?0x2d241b:0x392e24),4.f);
            if (b.hasKeyboardFocus(false)) {
                g.setColour(colour(0xe5bb88).withAlpha(.18f));
                g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(1.f),4.f);
            }
            return;
        }
        const int band=int(b.getProperties().getWithDefault("bandIndex",-1));
        if(band>=0&&band<4){
            if(hover||down){g.setColour(bandColours[std::size_t(band)].withAlpha(down?.14f:.07f));g.fillRoundedRectangle(b.getLocalBounds().toFloat().reduced(1),3);}
        }else{
            const auto face=b.getLocalBounds().toFloat().reduced(.5f,1.f);
            const auto top=colour(!b.isEnabled()?0x252e34:active?0x3d6469:0x39434b).brighter(hover&&b.isEnabled()?.08f:0.f);
            const auto bottom=colour(!b.isEnabled()?0x20272c:active?0x263e43:0x252e35).darker(down&&b.isEnabled()?.16f:0.f);
            g.setGradientFill(juce::ColourGradient(top,0.f,face.getY(),bottom,0.f,face.getBottom(),false));g.fillRoundedRectangle(face,4);
            g.setColour(colour(active?0x526e72:0x48545c).withAlpha(b.isEnabled()?1.f:.45f));g.drawRoundedRectangle(face,4,.7f);
        }
        if(b.hasKeyboardFocus(false)){g.setColour(colour(0xa6b7c0));g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(1),4,1);}
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool hover,bool down) override {
        const int band=int(b.getProperties().getWithDefault("bandIndex",-1));
        if(band>=0&&band<4){
            const auto tint=bandColours[std::size_t(band)];
            text(g,juce::String(band+1).paddedLeft('0',2)+" "+b.getButtonText(),{10,1,b.getWidth()-12,13},11,b.isEnabled()?tint:colour(0x84939b));
            text(g,b.getProperties().getWithDefault("bandRange","").toString(),{10,14,b.getWidth()-12,12},10,colour(0xb4c2c7));
            return;
        }
        if (static_cast<bool>(b.getProperties().getWithDefault("bypassCaption",false))) {
            text(g,b.getButtonText(),b.getLocalBounds().reduced(2,0),9,colour(0xf0cb9f),juce::Justification::centred);
            return;
        }
        juce::LookAndFeel_V4::drawButtonText(g,b,hover,down);
    }
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        // Canonical travel for JUCE mouse/value mapping and the rendered cap.
        const int mode=int(slider.getProperties().getWithDefault("mode",0));
        juce::Slider::SliderLayout result{};
        result.sliderBounds=slider.getLocalBounds().reduced(0,mode==1?19:mode==2?6:13);
        return result;
    }
    void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                          juce::Slider::SliderStyle,juce::Slider& slider) override {
        const int mode=int(slider.getProperties().getWithDefault("mode",0));
        const float mid=float(x)+float(w)*.5f;
        const auto tint= C(static_cast<juce::uint32>(int(slider.getProperties().getWithDefault("tint",int(0xffe8a7c6u)))));
        if(mode==2){
            g.setColour(tint);g.fillRect(mid-2,pos-.75f,23.f,1.5f);g.fillEllipse(mid-6,pos-5.5f,11.f,11.f);
        }else{
            const juce::Rectangle<float> r(mid-5,float(y)-3,10,float(h)+6);
            g.setGradientFill(juce::ColourGradient(colour(0x20282b),r.getX(),r.getY(),colour(0x919b9d),r.getRight(),r.getY(),false));
            g.fillRoundedRectangle(r,4.f);
            g.setColour(colour(0x080e11));g.fillRoundedRectangle(r.reduced(2,2),3.f);
            if(mode==0){g.setColour(tint.withAlpha(.85f));g.fillRect(mid-1.25f,pos,2.5f,std::max(0.f,r.getBottom()-pos-3));}
            const auto& img=mode==1?fader:thumb;const float iw=mode==1?18.f:26.f,ih=mode==1?38.f:26.f;
            if(img.isValid())g.drawImage(img,juce::Rectangle<float>(mid-iw*.5f,pos-ih*.5f,iw,ih),juce::RectanglePlacement::stretchToFit);
        }
        if(slider.hasKeyboardFocus(false)){g.setColour(colour(0xb6c2c5));g.drawRoundedRectangle(slider.getLocalBounds().toFloat().reduced(1),4,1);}
    }
};
// Editable numeric labels and actual relative drag on the All-Bands fields.
class Number final:public juce::Label {
public:
    std::function<void()> start,end;
    std::function<void(double,bool)> drag;
    bool keyPressed(const juce::KeyPress& key) override {
        if(!isBeingEdited()&&(key.getKeyCode()==juce::KeyPress::returnKey||key.getKeyCode()==juce::KeyPress::F2Key)){showEditor();return true;}
        if(!isBeingEdited()&&drag&&(key.getKeyCode()==juce::KeyPress::upKey||key.getKeyCode()==juce::KeyPress::downKey)){
            if(start)start();drag(key.getKeyCode()==juce::KeyPress::upKey?1.:-1.,key.getModifiers().isShiftDown());if(end)end();return true;
        }
        return juce::Component::keyPressed(key);
    }
    void paint(juce::Graphics& g) override {juce::Label::paint(g);if(hasKeyboardFocus(false)&&!isBeingEdited()){g.setColour(colour(0x9caeb6));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1),3.f,1.f);}}
    void mouseDown(const juce::MouseEvent& e) override {dy_=0;moving_=false;juce::Label::mouseDown(e);}
    void mouseDrag(const juce::MouseEvent& e) override {
        if(!drag||isBeingEdited())return;
        const int now=e.getDistanceFromDragStartY();
        if(!moving_&&std::abs(now)<4)return;
        if(!moving_){moving_=true;if(start)start();}
        drag(double(dy_-now),e.mods.isShiftDown());dy_=now;
    }
    void mouseUp(const juce::MouseEvent& e) override {if(moving_){moving_=false;if(end)end();}else juce::Label::mouseUp(e);}
private:int dy_=0;bool moving_=false;
};
inline double value(const multiband::Band& b,Param p,bool useLimiter){
    const auto& s=useLimiter?b.limiter:b.compressor;
    switch(p){
        case Param::threshold:return s.threshold;case Param::ratio:return s.ratio;case Param::range:return s.range;
        case Param::attack:return s.attackMs;case Param::release:return s.releaseMs;case Param::knee:return s.knee;
        case Param::makeup:return b.makeupDb;case Param::mix:return b.mix;case Param::stereoLink:return b.stereoLink;
    }return 0.;
}
inline juce::String format(double v,Param p){
    if(p==Param::ratio)return juce::String(v,1)+":1";
    if(p==Param::attack||p==Param::release)return juce::String(v,v<10.?1:0)+" ms";
    if(p==Param::mix||p==Param::stereoLink)return juce::String(v*100.,0)+"%";
    return juce::String(v,1)+" dB";
}
inline std::optional<double> parse(juce::String t,bool percent=false){
    const auto s=t.trim().toStdString();char* end=nullptr;
    const double v=std::strtod(s.c_str(),&end);
    if(end==s.c_str()||!std::isfinite(v))return {};
    const auto suffix=juce::String(end).trim();
    if(suffix.isNotEmpty()&&suffix!="dB"&&suffix!="ms"&&suffix!="%"&&suffix!=":1")return {};
    return percent?v*.01:v;
}
inline std::optional<double> parseFrequency(juce::String t){
    const auto raw=t.trim().toStdString();char* end=nullptr;
    const double value=std::strtod(raw.c_str(),&end);
    if(end==raw.c_str()||!std::isfinite(value))return {};
    const auto unit=juce::String(end).trim().toLowerCase();
    if(unit.isEmpty()||unit=="hz")return value;
    if(unit=="khz"||unit=="k")return value*1000.;
    return {};
}
}
class MultibandV41Editor final:public juce::AudioProcessorEditor,private juce::Timer {
    using R=multiband_v41::R;using C=multiband_v41::C;
    using Settings=multiband::Settings;using Param=multiband::Param;
    using Display=multiband::Display;using Editor=multiband::Editor;
    using Button=juce::TextButton;using Number=multiband_v41::Number;
public:
    explicit MultibandV41Editor(MultibandProcessor& p):AudioProcessorEditor(&p),p_(p){
        setLookAndFeel(&look_);setOpaque(true);setSize(1040,560);setResizable(false,false);
        using namespace multiband_v41;
        chassis_=juce::ImageCache::getFromMemory(MultibandV41Assets::chassis_png,MultibandV41Assets::chassis_pngSize);buildFaceplate();
        init(prev_,"<",[this]{preset((presetIndex_+2)%3);});init(next_,">",[this]{preset((presetIndex_+1)%3);});
        init(preset_,"Neutral / Manual",[this]{juce::PopupMenu m;m.addItem(1,"Neutral");m.addItem(2,"Mastering / Balanced");m.addItem(3,"Vocal Control");
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_),[safe=juce::Component::SafePointer<MultibandV41Editor>(this)](int i){if(safe&&i>0)safe->preset(i-1);});});
        alternate_=p_.requested();alternate_.soloMask=0;
        init(ab_,"A / B",[this]{auto old=p_.requested();old.soloMask=0;if(apply(alternate_)){alternate_=old;alternateActive_=!alternateActive_;refresh();}});
        init(undo_,"Undo",[this]{if(!undoStack_.empty()){const auto s=undoStack_.back(),old=p_.requested();if(apply(s,false)){undoStack_.pop_back();remember(redoStack_,old);refresh();}}});
        init(redo_,"Redo",[this]{if(!redoStack_.empty()){const auto s=redoStack_.back(),old=p_.requested();if(apply(s,false)){redoStack_.pop_back();remember(undoStack_,old);refresh();}}});
        addAndMakeVisible(power_);power_.onClick=[this]{powerClick();};init(bypass_,"Bypass",[this]{powerClick();});
        addAndMakeVisible(close_);close_.setTitle("Close Multiband Dynamics");close_.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        const std::array<const char*,5> displays{"Pre","Post","Both","GR","History"};
        for(std::size_t i=0;i<5;++i)init(display_[i],displays[i],[this,i]{vm_.display(static_cast<Display>(i));refresh();});
        init(learn_,"Learn",[this]{if(learnFrames_||proposal_){learnFrames_=0;proposal_.reset();refresh();return;}learnPower_.fill(0.);learnFrames_=1;learnRevision_=p_.revision();learnStart_=juce::Time::getMillisecondCounterHiRes();refresh();});
        init(learnApply_,"Apply",[this]{if(proposal_){auto s=p_.requested();s.crossover=*proposal_;apply(s);proposal_.reset();refresh();}});
        init(minus_,"-",[this]{changeTopology(false);});minus_.setTooltip("Merge selected group with an adjacent group; retain phase-matched LR4 analysis");
        init(plus_,"+",[this]{changeTopology(true);});plus_.setTooltip("Restore a boundary within a merged group, up to four groups");
        for(std::size_t i=0;i<4;++i){
            init(band_[i],names[i],[this,i]{vm_.select(i);refresh();});band_[i].getProperties().set("bandIndex",int(i));
            init(solo_[i],"S",[this,i]{auto s=p_.requested();const auto bit=std::uint8_t(1u<<i);s.soloMask=s.soloMask==bit?0:bit;apply(s);});
            solo_[i].setTooltip("Solo band in program output; click again to clear");
            init(bandBypass_[i],"B",[this,i]{auto s=p_.requested();s.band[i].bypass=!s.band[i].bypass;apply(s);});
            init(details_[i],"Details",[this,i]{vm_.select(i);vm_.editor(Editor::compressor);layout();refresh();});details_[i].setComponentID("multiband.details."+juce::String(int(i)));
            for(std::size_t j=0;j<3;++j){initNumber(quick_[i*3+j]);quick_[i*3+j].setComponentID("multiband.quick."+juce::String(int(i))+"."+juce::String(int(j)));const auto q=quickParams_[j];
                quick_[i*3+j].onTextChange=[this,i,j,q]{numberEdit(quick_[i*3+j],i,q,false);};
                quick_[i*3+j].drag=[this,i,q](double d,bool fine){dragParam(i,q,false,d,fine);};}
        }
        init(all_,"All",[this]{vm_.editor(vm_.editor()==Editor::allBands?Editor::compressor:Editor::allBands);layout();refresh();});
        init(link_,"Link: Off",[this]{linked_=!linked_;refresh();});
        init(stage_,"Enabled",[this]{auto s=p_.requested();auto& b=s.band[vm_.selected()];auto& st=limiter()?b.limiter:b.compressor;st.enabled=!st.enabled;apply(s);});
        init(limiter_,"Limiter >",[this]{vm_.editor(limiter()?Editor::compressor:Editor::limiter);layout();refresh();});
        init(expert_,"Expert",[this]{vm_.editor(vm_.editor()==Editor::expert?Editor::compressor:Editor::expert);layout();refresh();});
        init(back_,"Compressor",[this]{vm_.editor(Editor::compressor);layout();refresh();});
        init(peak_,"Peak",[this]{setDetector(multiband::Detector::peak);});init(rms_,"RMS",[this]{setDetector(multiband::Detector::rms);});
        init(env_,"Env",[this]{setDetector(multiband::Detector::envelope);});env_.setTooltip("Rectified envelope: 5 ms rise / 50 ms fall, before gain smoothing");
        init(adaptive_,"Auto rel.",[this]{auto s=p_.requested();s.band[vm_.selected()].adaptive=!s.band[vm_.selected()].adaptive;apply(s);});
        init(autoGain_,"Auto gain",[this]{auto s=p_.requested();auto& b=s.band[vm_.selected()];b.autoMakeup=!b.autoMakeup;apply(s);});
        init(stereo_,"Stereo",[this]{auto s=p_.requested();s.midSide=false;apply(s);});
        init(ms_,"M/S",[this]{auto s=p_.requested();s.midSide=true;apply(s);});ms_.setTooltip("Mid/Side dynamics; use Expert link to vary independent M/S gain reduction");
        init(gainMatch_,"Gain Match",[this]{startMatch();});gainMatch_.setTooltip("Measure one second of program and match output trim; click again to cancel. Up to +6 dB, with measured peak headroom.");
        init(inLink_,"Link",[this]{toggleTrimLink(0);});init(outLink_,"Link",[this]{toggleTrimLink(1);});
        inLink_.setTooltip("Toggle stereo link; select L or R beneath the input meter when unlinked");outLink_.setTooltip("Toggle stereo link; select L or R beneath the output meter when unlinked");
        init(reset_,"Reset max / clip",[this]{p_.resetHolds();});
        init(clearSolo_,"Clear Solo",[this]{auto s=p_.requested();s.soloMask=0;apply(s);});
        for(std::size_t i=0;i<6;++i){initSlider(sliders_[i],0);initNumber(values_[i]);
            sliders_[i].onValueChange=[this,i]{if(refreshing_)return;const auto q=controlParam(i);edit(vm_.selected(),q,limiter(),multiband::fromNormalized(sliders_[i].getValue(),multiband::descriptor(q)));};
            values_[i].onTextChange=[this,i]{numberEdit(values_[i],vm_.selected(),controlParam(i),limiter());};
            values_[i].drag=[this,i](double d,bool fine){dragParam(vm_.selected(),controlParam(i),limiter(),d,fine);};
        }
        initSlider(threshold_,2);initNumber(thresholdValue_);threshold_.onValueChange=[this]{if(!refreshing_)edit(vm_.selected(),Param::threshold,limiter(),multiband::fromNormalized(threshold_.getValue(),multiband::descriptor(Param::threshold)));};
        thresholdValue_.onTextChange=[this]{numberEdit(thresholdValue_,vm_.selected(),Param::threshold,limiter());};
        thresholdValue_.drag=[this](double d,bool fine){dragParam(vm_.selected(),Param::threshold,limiter(),d,fine);};
        for(std::size_t i=0;i<2;++i){initSlider(trim_[i],1);initNumber(trimValue_[i]);trim_[i].onValueChange=[this,i]{if(!refreshing_)trimEdit(i,-24.+48.*trim_[i].getValue());};
            trimValue_[i].onTextChange=[this,i]{if(auto v=multiband_v41::parse(trimValue_[i].getText()))trimEdit(i,*v);refresh();};
            trimValue_[i].drag=[this,i](double d,bool fine){const auto s=p_.requested();trimEdit(i,trimRead(s,i)+d*(fine?.025:.25));};}
        initNumber(mixValue_);mixValue_.onTextChange=[this]{if(auto v=multiband_v41::parse(mixValue_.getText(),true)){auto s=p_.requested();s.mix=std::clamp(*v,0.,1.);apply(s);}refresh();};
        mixValue_.drag=[this](double d,bool fine){auto s=p_.requested();s.mix=std::clamp(s.mix+d*(fine?.0005:.005),0.,1.);apply(s);};
        initNumber(knee_);initNumber(stereoLink_);knee_.onTextChange=[this]{numberEdit(knee_,vm_.selected(),Param::knee,false);};
        stereoLink_.onTextChange=[this]{numberEdit(stereoLink_,vm_.selected(),Param::stereoLink,false);};
        knee_.drag=[this](double d,bool fine){dragParam(vm_.selected(),Param::knee,false,d,fine);};
        stereoLink_.drag=[this](double d,bool fine){dragParam(vm_.selected(),Param::stereoLink,false,d,fine);};
        init(exDetector_,"Peak",[this]{setDetector(static_cast<multiband::Detector>((static_cast<unsigned>(p_.requested().band[vm_.selected()].detector)+1)%3));});
        init(exRelease_,"Manual",[this]{auto s=p_.requested();s.band[vm_.selected()].adaptive=!s.band[vm_.selected()].adaptive;apply(s);});
        for(std::size_t i=0;i<3;++i){initNumber(cross_[i]);cross_[i].onTextChange=[this,i]{if(auto v=multiband_v41::parseFrequency(cross_[i].getText()))setCrossover(i,*v);refresh();};
            cross_[i].drag=[this,i](double d,bool fine){setCrossover(i,p_.requested().crossover[i]*std::exp(d*(fine?.001:.01)));};}
        power_.setComponentID("multiband.power");all_.setComponentID("multiband.all");limiter_.setComponentID("multiband.limiter");threshold_.setComponentID("multiband.threshold");
        expert_.setComponentID("multiband.expert");stage_.setComponentID("multiband.stage");link_.setComponentID("multiband.link");undo_.setComponentID("multiband.undo");redo_.setComponentID("multiband.redo");ab_.setComponentID("multiband.ab");
        learn_.setComponentID("multiband.learn");learnApply_.setComponentID("multiband.learn.apply");reset_.setComponentID("multiband.reset");
        peak_.setComponentID("multiband.peak");rms_.setComponentID("multiband.rms");adaptive_.setComponentID("multiband.adaptive");
        for(std::size_t i=0;i<5;++i)display_[i].setComponentID("multiband.display."+juce::String(int(i)));
        for(std::size_t i=0;i<4;++i)bandBypass_[i].setComponentID("multiband.bandBypass."+juce::String(int(i)));
        for(std::size_t i=0;i<4;++i){band_[i].setComponentID("multiband.band."+juce::String(int(i)));solo_[i].setComponentID("multiband.solo."+juce::String(int(i)));}
        for(std::size_t i=0;i<6;++i){sliders_[i].setComponentID("multiband.slider."+juce::String(int(i)));values_[i].setComponentID("multiband.value."+juce::String(int(i)));}
        for(std::size_t i=0;i<2;++i)trim_[i].setComponentID("multiband.trim."+juce::String(int(i)));
        for(std::size_t i=0;i<3;++i)cross_[i].setComponentID("multiband.cross."+juce::String(int(i)));
        mixValue_.setComponentID("multiband.mix");knee_.setComponentID("multiband.knee");stereoLink_.setComponentID("multiband.stereoLink");
        next_.setComponentID("multiband.preset.next");prev_.setComponentID("multiband.preset.prev");
        thresholdValue_.setComponentID("multiband.threshold.value");gainMatch_.setComponentID("multiband.gainMatch");
        minus_.setComponentID("multiband.band.remove");plus_.setComponentID("multiband.band.add");
        bypass_.setComponentID("multiband.bypass");env_.setComponentID("multiband.env");autoGain_.setComponentID("multiband.autoGain");stereo_.setComponentID("multiband.stereo");ms_.setComponentID("multiband.ms");inLink_.setComponentID("multiband.trim.link.0");outLink_.setComponentID("multiband.trim.link.1");
        for(std::size_t i=0;i<2;++i)trimValue_[i].setComponentID("multiband.trim.value."+juce::String(int(i)));
        thresholdValue_.setFont(juce::Font(juce::FontOptions(29.f)));thresholdValue_.setJustificationType(juce::Justification::centredLeft);
        for(auto& v:values_)v.setFont(juce::Font(juce::FontOptions(18.f)));
        layout();refresh();startTimerHz(10);
    }
    ~MultibandV41Editor() override {stopTimer();p_.setAnalyzerVisible(false);auto s=p_.requested();if(s.soloMask){s.soloMask=0;p_.submit(s);}setLookAndFeel(nullptr);}
    bool assetsValid() const noexcept{return chassis_.getWidth()==256&&chassis_.getHeight()==128&&look_.thumb.getWidth()==78&&look_.thumb.getHeight()==78&&look_.fader.getWidth()==36&&look_.fader.getHeight()==77;}
    // Message-thread qualification uses the same live timer as the operator.
    void refreshForQualification(){timerCallback();}
    void bindHostPower(std::function<bool(bool)> set,std::function<int()> read){setPower_=std::move(set);readPower_=std::move(read);refresh();}
    void setHostVisible(bool b){if(hostVisible_==b)return;hostVisible_=b;p_.setAnalyzerVisible(b);meterValid_=specValid_=false;historySize_=historyPos_=0;
        if(b){multiband::Binding::Snapshot m;for(int i=0;i<8&&p_.pollMeter(m);++i){}multiband::SpectrumFrame f;for(int i=0;i<4&&p_.pollSpectrum(f);++i){} }
        else{learnFrames_=0;proposal_.reset();if(matchActive_)finishMatch("Gain Match","Measurement cancelled: editor hidden");auto s=p_.requested();if(s.soloMask){s.soloMask=0;p_.submit(s);}}
        startTimerHz(b?30:10);refresh();}
    void visibilityChanged() override {setHostVisible(isShowing());}
    void resized() override {layout();}
    // Native background hit test: actual child controls keep their gestures.
    bool headerDraggableAt(juce::Point<int> p) {
        return getLocalBounds().contains(p)&&p.y<48&&getComponentAt(p)==this;
    }
    void mouseDown(const juce::MouseEvent& e) override {
        draggingWindow_=false;
        if(!e.mods.isLeftButtonDown())return;
        if(headerDraggableAt(e.getPosition())){
            if(auto* w=findParentComponentOfClass<juce::DocumentWindow>()){
                windowDrag_.startDraggingComponent(w,e);draggingWindow_=true;
            }
            return;
        }
        for(std::size_t i=0;i<2;++i){const int x=i?982:888;if(e.y>=446&&e.y<=462&&e.x>=x-4&&e.x<=x+24){selectTrimChannel(i,e.x>=x+8);return;}}
        const auto current=p_.requested();const auto& band=current.band[vm_.selected()];
        const auto& stage=limiter()?band.limiter:band.compressor;
        if(stage.threshold>=-60.&&e.getPosition().toFloat().getDistanceFrom(transferHandle(stage))<11.f){
            draggingTransfer_=true;transferLastX_=e.x;beginGesture();return;
        }
        if(vm_.display()!=Display::history&&e.y>=91&&e.y<=220&&e.x>=38&&e.x<=590){
            const auto s=p_.requested();double best=10.;dragCross_=-1;
            for(int i=0;i<3;++i){if(!(s.splitMask&(1u<<i)))continue;const double d=std::abs(e.x-frequencyX(s.crossover[std::size_t(i)]));if(d<best){best=d;dragCross_=i;}}
            if(dragCross_>=0)beginGesture();else{std::size_t band=0;while(band<3&&e.x>frequencyX(s.crossover[band]))++band;vm_.select(multiband::bandRoot(s.splitMask,band));refresh();}
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if(draggingTransfer_){const auto current=p_.requested();const auto& b=current.band[vm_.selected()];const double old=limiter()?b.limiter.threshold:b.compressor.threshold;
            edit(vm_.selected(),Param::threshold,limiter(),old+double(e.x-transferLastX_)*60./171.*(e.mods.isShiftDown()?.1:1.));transferLastX_=e.x;return;}
        if(dragCross_>=0){setCrossover(std::size_t(dragCross_),20.*std::pow(1000.,std::clamp((e.x-38.)/552.,0.,1.)));return;}
        if(draggingWindow_)if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())windowDrag_.dragComponent(w,e,nullptr);
    }
    void mouseUp(const juce::MouseEvent&) override {draggingWindow_=false;if(dragCross_>=0||draggingTransfer_){dragCross_=-1;draggingTransfer_=false;endGesture();}}
    void paint(juce::Graphics& g) override {
        using namespace multiband_v41;
        g.drawImageAt(faceplate_,0,0);
        text(g,"Multiband Dynamics",{16,12,278,24},18,colour(0xe5e7e5));
        text(g,"SPECTRUM",{27,68,82,12},10,colour(0xe4ebeb));text(g,powerState_==1||powerState_==2?"DRY · BYPASSED":"24 dB/oct",
            {368,69,94,13},9,colour(powerState_==1||powerState_==2?0xe5bb88:0xa5b4b9),juce::Justification::centred);
        graph(g);transfer(g);bandReadouts(g);io(g);deck(g);
        text(g,"CROSSOVER",{16,539,84,12},10);text(g,juce::String(int(multiband::bandCount(settings_.splitMask)))+" bands",{424,539,220,12},10,colour(0xa3a7ac),juce::Justification::centred);
        text(g,juce::String(p_.getSampleRate()/1000.,1)+" kHz  /  "+juce::String(p_.getLatencySamples())+" samples",{821,539,134,13},10,colour(0xa3a7ac),juce::Justification::centredRight);
        text(g,"FX MIX",{958,534,72,10},8,colour(0xa3a7ac),juce::Justification::centred);
        if(pendingReadback_||(meterValid_&&(meter_.meter.activeSplitMask!=settings_.splitMask||meter_.meter.topologyWet<.999)))text(g,"PENDING",{742,17,78,13},10,colour(0xe5bb88),juce::Justification::centredRight);
        if(settings_.soloMask)text(g,"SOLO / PROGRAM",{735,31,145,12},9,colour(0xe5bb88));
    }
    void paintOverChildren(juce::Graphics& g) override {
        const auto gate=armix::ui::builtInFxBypass(powerState_>=0,powerState_==1,powerState_==2,false);
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),48,gate);
    }
private:
    MultibandProcessor& p_;multiband_v41::Look look_;juce::Image chassis_,faceplate_;
    multiband::ViewModel vm_;Settings settings_{},alternate_{};
    std::vector<Settings> undoStack_,redoStack_;
    std::optional<Settings> gestureStart_;
    bool matchActive_=false;
    std::uint64_t matchRevision_=0,matchGeneration_=0,matchSample_=0,matchFrames_=0,matchWarmUntil_=0;
    double matchStart_=0.,matchIn_=0.,matchOut_=0.,matchPeak_=0.;
    juce::String matchCaption_{"Gain Match"};
    std::array<Button,5> display_;std::array<Button,4> band_,solo_,bandBypass_,details_;
    Button prev_,next_,preset_,ab_,undo_,redo_,bypass_,learn_,learnApply_,minus_,plus_,all_,link_,stage_,limiter_,expert_,back_,peak_,rms_,env_,adaptive_,autoGain_,stereo_,ms_,gainMatch_,inLink_,outLink_,reset_,clearSolo_,exDetector_,exRelease_;
    armix::ui::FxCaptionPowerControl power_{"Multiband FX power"};
    armix::ui::FloatingCloseButton close_{"Close Multiband Dynamics"};
    std::array<juce::Slider,6> sliders_;juce::Slider threshold_;std::array<juce::Slider,2> trim_;
    std::array<Number,6> values_;Number thresholdValue_,mixValue_,knee_,stereoLink_;
    std::array<Number,2> trimValue_;std::array<Number,3> cross_;std::array<Number,12> quick_;
    multiband::Binding::Snapshot meter_{};multiband::SpectrumAnalysis analysis_;multiband::Spectra spectra_{};
    struct History {std::uint64_t sample=0;std::array<double,4> gr{};};
    std::array<History,180> history_{};std::size_t historyPos_=0,historySize_=0;
    std::array<double,multiband::fftBins> learnPower_{};unsigned learnFrames_=0;std::uint64_t learnRevision_=0;double learnStart_=0;
    std::optional<std::array<double,3>> proposal_;
    std::function<bool(bool)> setPower_;std::function<int()> readPower_;
    std::array<bool,2> trimRight_{};
    bool linked_=false,refreshing_=false,gesture_=false,hostVisible_=false,meterValid_=false,specValid_=false,pendingReadback_=false;
    int presetIndex_=0,dragCross_=-1,powerState_=-1;
    double meterTime_=0,specTime_=0;
    juce::ComponentDragger windowDrag_;bool draggingWindow_=false,draggingTransfer_=false,alternateActive_=false;int transferLastX_=0;
    static constexpr std::array<Param,6> compParams_{Param::ratio,Param::range,Param::attack,Param::release,Param::makeup,Param::mix};
    static constexpr std::array<Param,5> limitParams_{Param::threshold,Param::ratio,Param::attack,Param::release,Param::knee};
    static constexpr std::array<Param,3> quickParams_{Param::threshold,Param::ratio,Param::makeup};
    bool limiter() const {return vm_.editor()==Editor::limiter;}
    Param controlParam(std::size_t i) const {return limiter()?limitParams_[std::min(i,std::size_t(4))]:compParams_[i];}
    static juce::String paramName(Param p){switch(p){case Param::threshold:return "Threshold";case Param::ratio:return "Ratio";case Param::range:return "GR Range";case Param::attack:return "Attack";case Param::release:return "Release";case Param::knee:return "Knee";case Param::makeup:return "Makeup";case Param::mix:return "Band Mix";case Param::stereoLink:return "Stereo Link";}return {};}
    void init(Button& b,juce::String label,std::function<void()> fn){addAndMakeVisible(b);b.setButtonText(label);b.setColour(Button::textColourOffId,multiband_v41::colour(0xc4cdd0));b.setColour(Button::textColourOnId,multiband_v41::colour(0xa7e1d4));b.onClick=std::move(fn);}
    static void unavailable(Button& b,const char* why){b.setEnabled(false);b.setTooltip(why);}
    void initNumber(Number& n){addAndMakeVisible(n);n.setFont(juce::Font(juce::FontOptions(14.f)));n.setJustificationType(juce::Justification::centred);n.setColour(juce::Label::textColourId,multiband_v41::colour(0xe8eded));n.setEditable(false,true,false);n.setWantsKeyboardFocus(true);n.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);n.setTooltip("Drag up/down; Shift for fine adjustment; double-click or Enter to type; Esc cancels");n.start=[this]{beginGesture();};n.end=[this]{endGesture();};}
    void initSlider(juce::Slider& s,int mode){s.getProperties().set("mode",mode);addAndMakeVisible(s);s.setSliderStyle(juce::Slider::LinearVertical);s.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);s.setRange(0.,1.,.0001);s.setSliderSnapsToMousePosition(false);s.setScrollWheelEnabled(false);s.setMouseDragSensitivity(150);s.setWantsKeyboardFocus(true);s.onDragStart=[this]{beginGesture();};s.onDragEnd=[this]{endGesture();};}
    void place(juce::Component& c,R r,bool visible=true){c.setBounds(r);c.setVisible(visible);}
    void layout(){
        const bool all=vm_.editor()==Editor::allBands,ex=vm_.editor()==Editor::expert,lim=limiter(),normal=!all&&!ex;
        place(prev_,{310,10,26,28});place(preset_,{340,10,184,28});place(next_,{528,10,26,28});place(ab_,{572,10,52,28});place(undo_,{628,10,48,28});place(redo_,{680,10,48,28});place(power_,{973,12,24,24});place(close_,{1001,12,24,24});
        const int x[]{113,160,208,255,296},w[]{43,43,43,37,65};
        for(std::size_t i=0;i<5;++i)place(display_[i],{x[i],64,w[i],23});
        place(minus_,{470,64,25,23});place(plus_,{499,64,25,23});place(learn_,{528,64,65,23},!proposal_.has_value());place(learnApply_,{528,64,65,23},proposal_.has_value());
        for(std::size_t i=0;i<4;++i){const int bx=24+178*int(i);place(band_[i],{bx,241,115,43});const bool active=multiband::activeBand(settings_.splitMask,i);place(solo_[i],{bx+116,243,25,22},active);place(bandBypass_[i],{bx+144,243,25,22},active);const int qx=19+206*int(i);
            place(details_[i],{qx+10,443,182,21},all&&active);
            for(std::size_t j=0;j<3;++j)place(quick_[i*3+j],{qx+74,332+32*int(j),116,25},all&&active);}
        place(all_,{740,241,94,19});place(link_,{740,264,94,20});place(clearSolo_,{818,12,94,24},settings_.soloMask!=0);
        place(stage_,{lim?458:390,307,lim?75:69,23},normal);place(back_,{713,307,116,23},ex||lim);
        place(threshold_,{136,323,44,149},!all);place(thresholdValue_,{29,345,102,30},!all);place(reset_,{29,451,100,15},!all);
        for(std::size_t i=0;i<6;++i){const int center=lim?317+116*int(i):310+94*int(i);const bool show=normal&&(!lim||i<5);
            place(sliders_[i],{center-13,334,26,94},show);place(values_[i],{center-44,441,88,21},show);}
        place(knee_,{270,360,132,28},ex);place(exDetector_,{412,360,132,28},ex);place(stereoLink_,{554,360,132,28},ex);place(exRelease_,{696,421,132,28},ex);
        place(limiter_,{26,484,105,24},!all);place(expert_,{136,484,76,24},!all);
        place(peak_,{224,493,48,20},!all&&!ex);place(rms_,{276,493,47,20},!all&&!ex);place(env_,{327,493,45,20},!all&&!ex);
        place(adaptive_,{384,484,82,24},!all&&!ex);place(autoGain_,{471,484,84,24},!all&&!ex);place(stereo_,{571,493,60,20},!all);place(ms_,{636,493,49,20},!all);
        for(std::size_t i=0;i<2;++i){place(trim_[i],{i?1007:857,112,24,333});place(trimValue_[i],{i?959:865,467,36,19});}
        place(inLink_,{901,465,31,21});place(outLink_,{995,465,31,21});place(bypass_,{864,495,78,24});place(gainMatch_,{948,495,78,24});
        for(std::size_t i=0;i<3;++i)place(cross_[i],{108+94*int(i),536,90,20},(settings_.splitMask&(1u<<i))!=0);place(mixValue_,{962,544,66,16});
    }
    void refresh(){
        using namespace multiband_v41;refreshing_=true;const auto oldMask=settings_.splitMask;settings_=p_.requested();if(oldMask!=settings_.splitMask){vm_.select(multiband::bandRoot(settings_.splitMask,vm_.selected()));layout();}pendingReadback_=!p_.stateSnapshotQuiescent();const auto& b=settings_.band[vm_.selected()];const bool lim=limiter();
        const auto& st=lim?b.limiter:b.compressor;
        auto toggle=[](Button& x,bool on){x.setToggleState(on,juce::dontSendNotification);};
        auto number=[](Number& n,juce::String v){if(!n.isBeingEdited())n.setText(v,juce::dontSendNotification);};
        for(std::size_t i=0;i<5;++i)toggle(display_[i],std::size_t(vm_.display())==i);
        for(std::size_t i=0;i<4;++i){toggle(band_[i],vm_.selected()==i);
            const bool active=multiband::activeBand(settings_.splitMask,i);const auto end=multiband::bandEnd(settings_.splitMask,i);
            const auto range=active?shortHz(i?settings_.crossover[i-1]:20.)+" - "+shortHz(end<3?settings_.crossover[end]:20000.):"Into band "+juce::String(int(multiband::bandRoot(settings_.splitMask,i)+1));
            band_[i].setButtonText(active?juce::String(names[i]):"MERGED");band_[i].setEnabled(active);
            band_[i].getProperties().set("bandRange",range);band_[i].setTooltip(active?juce::String(names[i])+" / "+range:range);
            toggle(solo_[i],(settings_.soloMask&(1u<<i))!=0);toggle(bandBypass_[i],settings_.band[i].bypass);
            for(std::size_t j=0;j<3;++j)number(quick_[i*3+j],format(value(settings_.band[i],quickParams_[j],false),quickParams_[j]));}
        toggle(all_,vm_.editor()==Editor::allBands);learn_.setEnabled(settings_.splitMask!=0);toggle(link_,linked_);link_.setButtonText(linked_?"Link: All":"Link: Off");
        toggle(stage_,st.enabled);stage_.setButtonText(st.enabled?"Enabled":"Disabled");toggle(limiter_,lim);toggle(expert_,vm_.editor()==Editor::expert);
        toggle(peak_,b.detector==multiband::Detector::peak);toggle(rms_,b.detector==multiband::Detector::rms);toggle(env_,b.detector==multiband::Detector::envelope);toggle(adaptive_,b.adaptive);toggle(autoGain_,b.autoMakeup);toggle(stereo_,!settings_.midSide);toggle(ms_,settings_.midSide);
        autoGain_.setTooltip("Curve makeup "+db(multiband::autoMakeupDb(b))+" dB; manual offset "+db(b.makeupDb)+" dB; effective "+db(std::clamp(b.makeupDb+multiband::autoMakeupDb(b),-24.,24.))+" dB");
        exDetector_.setButtonText(b.detector==multiband::Detector::peak?"Peak":b.detector==multiband::Detector::rms?"RMS":"Env");exRelease_.setButtonText(b.adaptive?"Adaptive":"Manual");toggle(exRelease_,b.adaptive);
        number(knee_,format(b.compressor.knee,Param::knee));number(stereoLink_,format(b.stereoLink,Param::stereoLink));
        threshold_.getProperties().set("tint",int(bandColours[vm_.selected()].getARGB()));if(!threshold_.isMouseButtonDown())threshold_.setValue(multiband::toNormalized(st.threshold,multiband::descriptor(Param::threshold)),juce::dontSendNotification);number(thresholdValue_,juce::String(st.threshold,1));
        for(std::size_t i=0;i<6;++i){auto q=controlParam(i);auto v=value(b,q,lim);sliders_[i].getProperties().set("tint",int(bandColours[vm_.selected()].getARGB()));if(!sliders_[i].isMouseButtonDown())sliders_[i].setValue(multiband::toNormalized(v,multiband::descriptor(q)),juce::dontSendNotification);number(values_[i],format(v,q));}
        for(std::size_t i=0;i<2;++i){const double v=trimRead(settings_,i);if(!trim_[i].isMouseButtonDown())trim_[i].setValue((v+24.)/48.,juce::dontSendNotification);number(trimValue_[i],db(v));
            const bool linked=i?settings_.outputLinked:settings_.inputLinked;auto& button=i?outLink_:inLink_;toggle(button,linked);
            trim_[i].setTooltip(linked?"Linked stereo trim":trimRight_[i]?"Right channel trim":"Left channel trim");}
        for(std::size_t i=0;i<3;++i)number(cross_[i],hz(settings_.crossover[i]));
        number(mixValue_,format(settings_.mix,Param::mix));powerState_=readPower_?readPower_():-1;
        const auto gate=armix::ui::builtInFxBypass(powerState_>=0,powerState_==1,powerState_==2,false);
        power_.present(armix::ui::captionPowerFromReadback(powerState_>=0,gate),powerState_==0||powerState_==1);
        bypass_.setEnabled(power_.isEnabled());toggle(bypass_,powerState_==1||powerState_==2);
        gainMatch_.setEnabled(powerState_==0&&settings_.soloMask==0);gainMatch_.setButtonText(matchCaption_);toggle(gainMatch_,matchActive_);
        toggle(ab_,alternateActive_);ab_.setTooltip(alternateActive_?"Active B; click to swap to A":"Active A; click to swap to B");
        refreshPreset();undo_.setEnabled(!undoStack_.empty());redo_.setEnabled(!redoStack_.empty());clearSolo_.setVisible(settings_.soloMask!=0);learn_.setButtonText(learnFrames_?"Cancel":"Learn");learn_.setVisible(!proposal_);learnApply_.setVisible(proposal_.has_value());if(proposal_)learn_.setVisible(true);
        if(proposal_){learn_.setButtonText("Cancel");learn_.setBounds(462,64,62,23);}else learn_.setBounds(528,64,65,23);
        minus_.setVisible(!proposal_);plus_.setVisible(!proposal_);minus_.setEnabled(settings_.splitMask!=0);plus_.setEnabled(settings_.splitMask!=7);
        refreshing_=false;repaint();
    }
    void powerClick(){if(setPower_&&(powerState_==0||powerState_==1)){(void)setPower_(powerState_==0);refresh();}}
    static void remember(std::vector<Settings>& h,Settings s){s.soloMask=0;if(h.size()==32)h.erase(h.begin());h.push_back(s);}
    void beginGesture(){if(!gesture_){gestureStart_=p_.requested();gesture_=true;}}
    void endGesture(){if(gestureStart_){auto old=*gestureStart_,now=p_.requested();old.soloMask=now.soloMask=0;if(old!=now){remember(undoStack_,old);redoStack_.clear();}}gestureStart_.reset();gesture_=false;refresh();}
    bool apply(const Settings& s,bool record=true){const auto old=p_.requested();if(s==old)return true;if(!p_.submit(s)){refresh();return false;}
        proposal_.reset();learnFrames_=0;if(matchActive_)finishMatch("Gain Match","Measurement cancelled: settings changed");
        auto oldPersistent=old,newPersistent=s;oldPersistent.soloMask=newPersistent.soloMask=0;
        if(record&&!gesture_&&oldPersistent!=newPersistent){remember(undoStack_,old);redoStack_.clear();}refresh();return true;}
    void edit(std::size_t i,Param q,bool lim,double v){Settings next;if(multiband::ViewModel::edit(p_.requested(),next,i,q,v,lim,linked_?multiband::rootMask(p_.requested().splitMask):0))apply(next);else refresh();}
    void numberEdit(Number& n,std::size_t i,Param q,bool lim){if(refreshing_)return;if(auto v=multiband_v41::parse(n.getText(),q==Param::mix||q==Param::stereoLink))edit(i,q,lim,*v);refresh();}
    void dragParam(std::size_t i,Param q,bool lim,double delta,bool fine){const auto d=multiband::descriptor(q);const auto old=multiband_v41::value(p_.requested().band[i],q,lim);edit(i,q,lim,multiband::fromNormalized(multiband::toNormalized(old,d)+delta*(fine?.0006:.006),d));}
    void changeTopology(bool add){
        auto s=p_.requested();const auto root=multiband::bandRoot(s.splitMask,vm_.selected());const auto end=multiband::bandEnd(s.splitMask,root);int boundary=-1;
        if(add){if(root<end)boundary=int(root);else for(int i=0;i<3;++i)if(!(s.splitMask&(1u<<i))){boundary=i;break;}}
        else if(end<3)boundary=int(end);else if(root>0)boundary=int(root)-1;
        if(boundary<0)return;const auto bit=std::uint8_t(1u<<boundary);
        s.splitMask=std::uint8_t(add?s.splitMask|bit:s.splitMask&~bit);s.soloMask=0;
        if(apply(s)){vm_.select(multiband::bandRoot(s.splitMask,root));refresh();}
    }
    void setCrossover(std::size_t i,double f){Settings s;if(multiband::ViewModel::moveBoundary(p_.requested(),s,i,std::min(f,20000.),p_.getSampleRate()*.45))apply(s);else refresh();}
    void finishMatch(const char* caption,const char* reason){
        matchActive_=false;matchCaption_=caption;gainMatch_.setTooltip(reason);
    }
    void startMatch(){
        if(matchActive_){finishMatch("Gain Match","Measurement cancelled");refresh();return;}
        if(!readPower_||readPower_()!=0||p_.requested().soloMask||!p_.stateSnapshotQuiescent()){
            finishMatch("Gain Match","Enable FX, clear solo and wait for pending parameter ACK before measuring");refresh();return;
        }
        matchRevision_=p_.revision();matchGeneration_=meterValid_?meter_.generation:0;
        matchSample_=meterValid_?meter_.meter.samplePosition:0;matchWarmUntil_=0;
        matchFrames_=0;matchIn_=matchOut_=matchPeak_=0.;matchStart_=juce::Time::getMillisecondCounterHiRes();
        matchActive_=true;matchCaption_="Cancel";gainMatch_.setTooltip("Measuring input and output RMS from native audio; click to cancel");refresh();
    }
    void collectMatch(const multiband::Binding::Snapshot& snap){
        if(!matchActive_)return;
        const auto& m=snap.meter;
        if(matchGeneration_&&matchGeneration_!=snap.generation){finishMatch("Gain Match","Measurement cancelled: audio graph changed");return;}
        if(m.revision!=matchRevision_||m.bypass||m.fxWet<.999||m.topologyWet<.999||m.activeSplitMask!=p_.requested().splitMask||m.rate<=0.||!m.frames||m.samplePosition<=matchSample_)return;
        if(m.samplePosition<m.frames||(matchFrames_&&!multiband::Binding::contiguousMeterWindow(matchSample_,m))){
            finishMatch("Retry match","Measurement cancelled: missing audio telemetry; no gain adjustment");return;
        }
        matchGeneration_=snap.generation;matchSample_=m.samplePosition;
        if(!matchWarmUntil_){matchWarmUntil_=m.samplePosition+static_cast<std::uint64_t>(m.rate*.20);return;}
        if(m.samplePosition-m.frames<matchWarmUntil_)return;
        matchFrames_+=m.frames;matchIn_+=m.inputPower[0]+m.inputPower[1];matchOut_+=m.outputPower[0]+m.outputPower[1];
        matchPeak_=std::max({matchPeak_,m.outputPeak[0],m.outputPeak[1]});
        if(matchFrames_<static_cast<std::uint64_t>(m.rate))return;
        const double floor=double(matchFrames_)*2.*std::pow(10.,-55./10.);
        if(matchIn_<floor||matchOut_<floor||!std::isfinite(matchIn_)||!std::isfinite(matchOut_)||!std::isfinite(matchPeak_)){
            finishMatch("No signal","Insufficient program signal; output trim unchanged");return;
        }
        if(matchPeak_>=1.){finishMatch("Check clip","Output already clipped; correct gain before matching");return;}
        const double wanted=10.*std::log10(matchIn_/matchOut_);
        const double delta=std::clamp(std::min(wanted,-1.-multiband::levelDb(matchPeak_)),-12.,6.);
        auto s=p_.requested();const double previous=s.outputDb;
        const double right=s.outputLinked?s.outputDb:s.outputRightDb;
        const double correction=std::clamp(delta,-24.-std::min(previous,right),24.-std::max(previous,right));
        s.outputDb=previous+correction;s.outputRightDb=right+correction;
        const bool limited=std::abs(correction-wanted)>.25;
        // One explicit, undoable trim transaction; no continuous gain chasing and no DSP state duplication.
        matchActive_=false;
        if(apply(s))finishMatch(limited?"Limited":"Matched",limited?"Output trim adjusted within correction/headroom limits; full RMS match was not possible":"Output trim updated from measured RMS; click to measure again");
        else finishMatch("Gain Match","Output trim request rejected; unchanged");
    }
    double trimRead(const Settings& s,std::size_t i)const {
        const bool linked=i?s.outputLinked:s.inputLinked;
        return i?(linked||!trimRight_[i]?s.outputDb:s.outputRightDb):(linked||!trimRight_[i]?s.inputDb:s.inputRightDb);
    }
    void trimEdit(std::size_t i,double v){auto s=p_.requested();auto& left=i?s.outputDb:s.inputDb;auto& right=i?s.outputRightDb:s.inputRightDb;const bool linked=i?s.outputLinked:s.inputLinked;
        v=std::clamp(v,-24.,24.);if(linked)left=right=v;else (trimRight_[i]?right:left)=v;apply(s);}
    void toggleTrimLink(std::size_t i){auto s=p_.requested();auto& linked=i?s.outputLinked:s.inputLinked;auto& left=i?s.outputDb:s.inputDb;auto& right=i?s.outputRightDb:s.inputRightDb;
        if(linked){right=left;linked=false;trimRight_[i]=false;}
        else {linked=true;left=right=(left+right)*.5;trimRight_[i]=false;}
        apply(s);}
    void selectTrimChannel(std::size_t i,bool right){const auto s=p_.requested();if(i?s.outputLinked:s.inputLinked)return;trimRight_[i]=right;refresh();}
    void setDetector(multiband::Detector d){auto s=p_.requested();s.band[vm_.selected()].detector=d;apply(s);}
    static multiband::Band presetBand(int i){multiband::Band v;v.compressor.ratio=i==0?1.:i==1?1.6:2.5;v.compressor.threshold=i==1?-18.:-24.;v.compressor.knee=6.;v.compressor.attackMs=i==2?12.:25.;v.compressor.releaseMs=i==2?90.:150.;v.compressor.range=i==1?-4.:-8.;return v;}
    void refreshPreset(){for(int i=0;i<3;++i){const auto b=presetBand(i);if(std::all_of(settings_.band.begin(),settings_.band.end(),[&](const auto& value){return value==b;})){presetIndex_=i;preset_.setButtonText(i==0?"Neutral":i==1?"Mastering / Balanced":"Vocal Control");return;}}preset_.setButtonText("Manual");}
    void preset(int i){Settings s=p_.requested();s.soloMask=0;for(auto& b:s.band)b=presetBand(i);if(apply(s)){presetIndex_=i;refresh();}}
    void timerCallback() override {
        p_.serviceControl();if(!hostVisible_)return;
        const double now=juce::Time::getMillisecondCounterHiRes();const auto oldProposal=proposal_;const auto oldLearning=learnFrames_!=0;const auto oldMatch=matchActive_;
        if(matchActive_&&(!readPower_||readPower_()!=0||p_.revision()!=matchRevision_||!p_.stateSnapshotQuiescent()||p_.requested().soloMask))finishMatch("Gain Match","Measurement cancelled: processing state changed");
        multiband::Binding::Snapshot m;for(unsigned i=0;i<8&&p_.pollMeterWindow(m);++i){if(m.generation!=meter_.generation||m.meter.samplePosition<meter_.meter.samplePosition)historySize_=historyPos_=0;meter_=m;meterValid_=true;meterTime_=now;collectMatch(m);
            History h;h.sample=m.meter.samplePosition;for(std::size_t i=0;i<4;++i)h.gr[i]=std::min(m.meter.compressorGr[i][0],m.meter.compressorGr[i][1]);history_[historyPos_]=h;historyPos_=(historyPos_+1)%history_.size();historySize_=std::min(historySize_+1,history_.size());}
        if(now-meterTime_>250.)meterValid_=false;
        multiband::SpectrumFrame f;if(p_.pollSpectrum(f)&&f.revision==p_.revision()){spectra_=analysis_.analyze(f);specTime_=now;specValid_=true;
            if(learnFrames_&&spectra_.revision!=learnRevision_)learnFrames_=0;
            if(learnFrames_){for(std::size_t i=0;i<learnPower_.size();++i)learnPower_[i]+=std::pow(10.,spectra_.pre[i]*.1);if(++learnFrames_>=13){makeProposal();learnFrames_=0;}}}
        if(now-specTime_>350.||spectra_.revision!=p_.revision())specValid_=false;
        if(learnFrames_&&now-learnStart_>3000.)learnFrames_=0;
        if(matchActive_&&now-matchStart_>5000.)finishMatch("No signal","Measurement timed out; output trim unchanged");
        if(p_.requested()!=settings_||pendingReadback_!=!p_.stateSnapshotQuiescent()||(readPower_&&readPower_()!=powerState_)||oldProposal!=proposal_||oldLearning!=(learnFrames_!=0)||oldMatch!=matchActive_)refresh();
        else {repaint(735,10,180,36);repaint(14,59,830,231);repaint(19,303,235,169);repaint(858,54,174,472);if(vm_.editor()==Editor::allBands)repaint(19,303,818,169);}
    }
    void makeProposal(){
        if(!specValid_||spectra_.rate<=0)return;double sum=0.;for(std::size_t i=1;i<learnPower_.size();++i)sum+=learnPower_[i];if(sum<.0001)return;
        auto s=p_.requested();
        if(s.splitMask!=7){const unsigned count=multiband::bandCount(s.splitMask);if(count<2)return;unsigned target=1;std::size_t boundary=0;double cumulative=0.;
            for(std::size_t bin=1;bin<learnPower_.size()&&target<count;++bin){cumulative+=learnPower_[bin];while(target<count&&cumulative>=sum*double(target)/count){while(boundary<3&&!(s.splitMask&(1u<<boundary)))++boundary;if(boundary>=3)return;Settings next;const double hz=std::clamp(bin*spectra_.rate/multiband::fftSize,60.,std::min(14000.,spectra_.rate*.45));if(multiband::ViewModel::moveBoundary(s,next,boundary,hz,spectra_.rate*.45))s=next;++boundary;++target;}}
            multiband::Prepared prepared;if(s.crossover!=p_.requested().crossover&&multiband::Core::prepareSettings(s,p_.getSampleRate(),1,prepared))proposal_=s.crossover;return;}
        std::array<double,3> c{};double a=0.;std::size_t j=0;
        for(std::size_t i=1;i<learnPower_.size()&&j<3;++i){a+=learnPower_[i];while(j<3&&a>=sum*(j+1)*.25){c[j]=i*spectra_.rate/multiband::fftSize;++j;}}
        c[0]=std::clamp(c[0],60.,600.);c[1]=std::clamp(c[1],std::max(400.,c[0]*1.12),4000.);c[2]=std::clamp(c[2],std::max(2500.,c[1]*1.12),std::min(14000.,spectra_.rate*.45));
        s.crossover=c;multiband::Prepared prepared;if(multiband::Core::prepareSettings(s,p_.getSampleRate(),1,prepared))proposal_=c;
    }
    void surface(juce::Graphics& g,R r,unsigned top,unsigned bottom,int radius){using namespace multiband_v41;
        panel(g,r,colour(top),colour(bottom),float(radius));
        if(chassis_.isValid()){
            juce::Graphics::ScopedSaveState save(g);juce::Path p;p.addRoundedRectangle(r.toFloat().reduced(1),float(radius));
            g.reduceClipRegion(p);g.setTiledImageFill(chassis_,0,0,.065f);g.fillRect(r);
        }
    }
    void buildFaceplate(){
        using namespace multiband_v41;
        // Cache only static chassis; labels, controls, meters and FFT remain live.
        faceplate_=juce::Image(juce::Image::RGB,1040,560,true);
        juce::Graphics g(faceplate_);g.fillAll(colour(0x182128));
        surface(g,{0,0,1040,560},0x252f36,0x182128,11);
        surface(g,{0,0,1040,48},0x343e45,0x20282f,8);
        surface(g,{8,54,842,472},0x252f36,0x182128,6);
        panel(g,{14,59,830,231},colour(0x111d25),colour(0x0c151b),7);
        surface(g,{14,298,830,222},0x29343b,0x20292f,6);
        surface(g,{858,54,174,472},0x29343c,0x19232a,6);
        surface(g,{0,532,1040,28},0x252f36,0x182128,6);
    }
    static float frequencyX(double f){return float(38.+552.*std::log(std::clamp(f,20.,20000.)/20.)/std::log(1000.));}
    std::array<double,4> weights(double f) const {
        const double rate=std::max(32000.,p_.getSampleRate());f=std::clamp(f,1.,rate*.499);const double v=std::tan(multiband::pi*f/rate);
        std::array<double,3> low{};for(std::size_t i=0;i<3;++i){const double x=v/std::tan(multiband::pi*settings_.crossover[i]/rate);const double x2=x*x;low[i]=1./(1.+x2*x2);}
        std::array<double,4> w{low[0]*low[1],(1.-low[0])*low[1],(1.-low[1])*low[2],(1.-low[1])*(1.-low[2])};
        for(std::size_t i=1;i<4;++i)if(!multiband::activeBand(settings_.splitMask,i)){w[multiband::bandRoot(settings_.splitMask,i)]+=w[i];w[i]=0.;}return w;
    }
    // Static response geometry is reused during metering; rebuild only when its inputs change.
    struct ResponseCache {
        std::array<double,3> crossover{};
        double rate=0.;
        unsigned mask=0;
        std::array<juce::Path,4> line,fill;
    } response_;
    void updateResponse(){
        const double rate=std::max(32000.,p_.getSampleRate());
        if(response_.rate==rate&&response_.crossover==settings_.crossover&&response_.mask==settings_.splitMask)return;
        response_.rate=rate;response_.crossover=settings_.crossover;response_.mask=settings_.splitMask;
        for(auto& p:response_.line)p.clear();
        const double scale=std::log(1000.)/552.;
        for(int x=0;x<=552;x+=3){
            const auto a=weights(20.*std::exp(scale*x));
            for(std::size_t b=0;b<4;++b){
                if(!multiband::activeBand(response_.mask,b))continue;
                const float y=113.f+106.f*float(std::clamp(-multiband::levelDb(a[b])/48.,0.,1.));
                if(x==0)response_.line[b].startNewSubPath(38.f,y);else response_.line[b].lineTo(38.f+x,y);
            }
        }
        for(std::size_t b=0;b<4;++b){
            auto& fill=response_.fill[b];fill=response_.line[b];
            if(!fill.isEmpty()){fill.lineTo(590.f,219.f);fill.lineTo(38.f,219.f);fill.closeSubPath();}
        }
    }
    bool litResponse(std::size_t b) const {
        return powerState_!=1&&powerState_!=2&&!settings_.band[b].bypass;
    }
    static void responseLight(juce::Graphics& g,const juce::Path& path,multiband_v41::C tint,bool focus,bool lit){
        if(focus&&lit){g.setColour(tint.withAlpha(.15f));g.strokePath(path,juce::PathStrokeType(5.f));}
        g.setColour(tint.withAlpha(lit?(focus?1.f:.67f):.36f));
        g.strokePath(path,juce::PathStrokeType(focus?1.8f:1.15f));
    }
    void graph(juce::Graphics& g){
        using namespace multiband_v41;const R plot{38,113,552,106};
        const bool hist=vm_.display()==Display::history,gr=vm_.display()==Display::spectralGr;
        for(int i=0;i<5;++i){const float y=113.f+106.f*i/4;g.setColour(colour(0x637987).withAlpha(.20f));g.drawHorizontalLine(int(y),38,590);text(g,juce::String(hist||gr?-3*i:-12*i),{24,int(y)-5,13,10},8,colour(0x8c9da4),juce::Justification::centredRight);
            if(!hist&&!gr)text(g,juce::String(-24*i),{591,int(y)-5,25,10},8,colour(0x8c9da4));}
        if(hist){
            for(std::size_t b=0;b<4;++b){if(!multiband::activeBand(settings_.splitMask,b))continue;juce::Path p;bool started=false;for(std::size_t i=0;i<historySize_;++i){const auto& h=history_[(historyPos_+history_.size()-historySize_+i)%history_.size()];const auto& latest=history_[(historyPos_+history_.size()-1)%history_.size()];if(h.sample>latest.sample)continue;const double age=double(latest.sample-h.sample)/std::max(32000.,p_.getSampleRate());if(age>5.)continue;
                const float x=590.f-float(age/5.*552.),y=113.f+float(std::clamp(-h.gr[b]/12.,0.,1.)*106.);if(!started){p.startNewSubPath(x,y);started=true;}else p.lineTo(x,y);}
                if(meterValid_){g.setColour(bandColours[b]);g.strokePath(p,juce::PathStrokeType(1.3f));}}
            text(g,"5 s",{38,221,60,12},9);text(g,"Now",{530,221,60,12},9,colour(0xa7b4b9),juce::Justification::centredRight);text(g,"GAIN REDUCTION HISTORY / dB",{38,231,552,12},9);return;
        }
        for(double f:{20.,50.,100.,200.,500.,1000.,5000.,20000.}){const float x=frequencyX(f);g.setColour(colour(0x637987).withAlpha(.14f));g.drawVerticalLine(int(x),113,219);text(g,f>=1000.?juce::String(f/1000.,0)+"k":juce::String(f,0),{int(x)-15,220,30,12},9,colour(0x8c9da4),juce::Justification::centred);}
        {
            juce::Graphics::ScopedSaveState saved(g);g.reduceClipRegion(plot);
            if(gr&&meterValid_){juce::Path p;for(int i=0;i<=552;i+=3){const double f=20.*std::pow(1000.,i/552.);const auto a=weights(f);double amp=0.;for(std::size_t b=0;b<4;++b)amp+=a[b]*multiband::dbGain(std::min(meter_.meter.compressorGr[b][0],meter_.meter.compressorGr[b][1]));const float y=113.f+106.f*float(std::clamp(-multiband::levelDb(amp)/12.,0.,1.));if(i==0)p.startNewSubPath(38,y);else p.lineTo(38.f+i,y);}g.setColour(colour(0xe8a7c6));g.strokePath(p,juce::PathStrokeType(1.6f));}
            else if(!gr){
                updateResponse();
                const auto focus=vm_.selected();
                for(std::size_t b=0;b<4;++b){
                    if(response_.fill[b].isEmpty())continue;
                    const auto tint=bandColours[b];
                    const float amount=litResponse(b)?(b==focus?.27f:.13f):.055f;
                    g.setGradientFill(juce::ColourGradient(tint.withAlpha(amount),0.f,113.f,
                                                          tint.withAlpha(0.f),0.f,219.f,false));
                    g.fillPath(response_.fill[b]);
                }
                for(std::size_t b=0;b<4;++b)
                    if(b!=focus&&!response_.line[b].isEmpty())responseLight(g,response_.line[b],bandColours[b],false,litResponse(b));
                responseLight(g,response_.line[focus],bandColours[focus],true,litResponse(focus));
                if(specValid_){auto trace=[&](const auto& a,C c){juce::Path p;bool started=false;for(int x=0;x<=552;x+=2){const double f=20.*std::pow(1000.,x/552.);if(f>spectra_.rate*.5)break;const double bin=f/spectra_.rate*multiband::fftSize;const auto lo=std::min(std::size_t(bin),a.size()-1);const auto hi=std::min(lo+1,a.size()-1);const double v=double(a[lo])+(double(a[hi])-double(a[lo]))*(bin-double(lo));const float y=113.f+106.f*float(std::clamp(-v/96.,0.,1.));if(!started){p.startNewSubPath(38.f+x,y);started=true;}else p.lineTo(38.f+x,y);}g.setColour(c);g.strokePath(p,juce::PathStrokeType(1.f));};
                    if(vm_.display()!=Display::post)trace(spectra_.pre,colour(0x93a8b3).withAlpha(.72f));if(vm_.display()!=Display::pre)trace(spectra_.post,colour(0xe8a7c6).withAlpha(.85f));}
            }
        }
        for(std::size_t i=0;i<3;++i){if(!(settings_.splitMask&(1u<<i)))continue;const float x=frequencyX(settings_.crossover[i]);g.setColour(colour(0x9cb8c6).withAlpha(.8f));g.drawVerticalLine(int(x),104,219);g.fillEllipse(x-3,101,6,6);text(g,hz(settings_.crossover[i]),{int(x)-26,91,52,11},9,colour(0xd5e6ea),juce::Justification::centred);}
        if(proposal_)for(std::size_t i=0;i<3;++i){if(!(settings_.splitMask&(1u<<i)))continue;const double f=(*proposal_)[i];const float x=frequencyX(f);g.setColour(colour(0xe5bb88));for(int y=107;y<218;y+=7)g.drawVerticalLine(int(x),float(y),float(y+4));text(g,hz(f),{int(x)-23,209,46,11},9,colour(0xe5bb88),juce::Justification::centred);}
        text(g,gr?"ESTIMATED COMP GR / dB":"FILTER RESPONSE / dB",{38,231,245,11},9);
        text(g,gr?(meterValid_?"":"No telemetry"):specValid_?"FFT / dBFS":"Awaiting audio",{300,231,294,11},9,colour(0x9caeb6),juce::Justification::centredRight);
    }
    static juce::Point<float> transferHandle(const multiband::Stage& s){const double in=std::clamp(s.threshold,-60.,0.);const double out=std::clamp(in+multiband::gainLaw(in,s),-60.,0.);return {651.f+float((in+60.)/60.*171.),201.f-float((out+60.)/60.*105.)};}
    void transfer(juce::Graphics& g){
        using namespace multiband_v41;const auto& b=settings_.band[vm_.selected()];const auto& st=limiter()?b.limiter:b.compressor;
        const auto tint=bandColours[vm_.selected()];text(g,juce::String(int(vm_.selected()+1)).paddedLeft('0',2)+(limiter()?" / LIMITER TRANSFER":" / COMP TRANSFER"),{624,68,205,12},10,tint);
        for(int i=0;i<3;++i){const int x=651+i*85,y=96+i*52;g.setColour(colour(0x536b7a).withAlpha(.28f));g.drawVerticalLine(x,96,201);g.drawHorizontalLine(y,651,822);text(g,juce::String(-30*i),{624,y-5,22,11},8,colour(0x9caeb6),juce::Justification::centredRight);text(g,juce::String(-60+30*i),{x-12,204,24,11},8,colour(0x9caeb6),juce::Justification::centred);}
        g.setColour(colour(0x697d88));g.drawLine(651,201,822,96,.7f);juce::Path p;for(int i=0;i<=171;++i){const double in=-60.+60.*i/171.;const double out=in+multiband::gainLaw(in,st);const float y=201.f-float((out+60.)/60.*105.);if(i==0)p.startNewSubPath(651,y);else p.lineTo(651.f+i,y);}
        {juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(651,96,172,106);auto fill=p;fill.lineTo(822,201);fill.lineTo(651,201);fill.closeSubPath();const bool lit=litResponse(vm_.selected());g.setGradientFill(juce::ColourGradient(tint.withAlpha(lit?.25f:.075f),0.f,96.f,tint.withAlpha(0.f),0.f,201.f,false));g.fillPath(fill);responseLight(g,p,tint,true,lit);}
        if(st.threshold>=-60.){const auto h=transferHandle(st);g.setColour(tint);g.fillEllipse(h.x-3.f,h.y-3.f,6.f,6.f);}
        text(g,"IN / OUT / dBFS",{651,225,171,12},9,colour(0x9caeb6),juce::Justification::centred);
    }
    void bandReadouts(juce::Graphics& g){using namespace multiband_v41;
        for(std::size_t i=0;i<4;++i){const int x=24+178*int(i);const bool selected=i==vm_.selected();const auto tint=bandColours[i];const bool lit=litResponse(i)&&multiband::activeBand(settings_.splitMask,i);g.setGradientFill(juce::ColourGradient(colour(0x28343b).interpolatedWith(tint,lit?(selected?.22f:.075f):.035f),float(x),241.f,colour(0x182229),float(x),284.f,false));g.fillRoundedRectangle(float(x),float(241),174,43,4);g.setColour(bandColours[i].withAlpha(selected?1.f:.65f));g.fillRect(x+3,245,2,33);
            if(!multiband::activeBand(settings_.splitMask,i))continue;
            const auto gr=meterValid_?std::min(meter_.meter.compressorGr[i][0],meter_.meter.compressorGr[i][1]):0.;
            text(g,meterValid_?db(gr)+" dB":"--",{x+104,269,65,12},9,bandColours[i],juce::Justification::centredRight);g.setColour(colour(0x121b21));g.fillRoundedRectangle(float(x+10),273,92,4,2);if(meterValid_){g.setColour(bandColours[i]);g.fillRoundedRectangle(float(x+10),273,92.f*float(std::clamp(-gr/12.,0.,1.)),4,2);}
        }}
    static void lane(juce::Graphics& g,int x,int y,int h,double dbValue,bool gr,bool valid,double floor=-60.){
        using namespace multiband_v41;const int cells=(h+13)/14;g.setColour(colour(0x0a1217));g.fillRoundedRectangle(float(x-2),float(y-2),10.f,float(h+4),2.f);
        const double fraction=valid?std::clamp(gr?-dbValue/12.:(dbValue-floor)/(-floor),0.,1.):0.;
        const int lit=int(std::ceil(fraction*cells));
        for(int i=0;i<cells;++i){const int cy=y+i*14;const bool active=gr?i<lit:i>=cells-lit;const float t=float(i)/float(std::max(1,cells-1));
            // Exact V51 release WebView gradient stops, sampled per hardware cell.
            const std::array<float,8> stops{0.f,.24f,.43f,.62f,.74f,.85f,.94f,1.f};
            const std::array<unsigned,8> ramp{0x139b3d,0x37d443,0x68ed35,0xcce732,0xf1d82d,0xffab22,0xf87824,0xe83e2e};
            const float u=1.f-t;std::size_t k=0;while(k+2<stops.size()&&u>stops[k+1])++k;
            C c=gr?colour(0xe7b478):colour(ramp[k]).interpolatedWith(colour(ramp[k+1]),std::clamp((u-stops[k])/(stops[k+1]-stops[k]),0.f,1.f));
            if(!active)c=colour(0x26343b);g.setGradientFill(juce::ColourGradient(c.brighter(.22f),float(x),float(cy),c.darker(.33f),float(x+6),float(cy+12),false));g.fillRect(x,cy,6,std::min(12,y+h-cy));}
    }
    void io(juce::Graphics& g){using namespace multiband_v41;const auto& m=meter_.meter;
        text(g,"INPUT",{862,62,62,13},10,colour(0xb5c2c6),juce::Justification::centred);text(g,"OUTPUT",{966,62,62,13},10,colour(0xb5c2c6),juce::Justification::centred);
        text(g,"dBFS",{925,62,40,12},9,colour(0xb5c2c6),juce::Justification::centred);text(g,"Peak",{925,77,40,12},9,colour(0xb5c2c6),juce::Justification::centred);text(g,"RMS",{925,94,40,12},9,colour(0xb5c2c6),juce::Justification::centred);
        for(std::size_t i=0;i<2;++i){const int x=i?982:888;const auto& peaks=i?m.outputPeak:m.inputPeak;const auto& powers=i?m.outputPower:m.inputPower;
            const auto& clip=i?m.outputClip:m.inputClip;const int tx=i?966:862;
            auto pair=[&](const auto& vals,bool rms){if(!meterValid_)return juce::String("--    --");return db(multiband::levelDb(rms?std::sqrt(vals[0]/std::max<std::uint64_t>(1,m.frames)):vals[0]))+"  "+db(multiband::levelDb(rms?std::sqrt(vals[1]/std::max<std::uint64_t>(1,m.frames)):vals[1]));};
            text(g,pair(peaks,false),{tx,77,62,12},9,colour(0xd1dddd),juce::Justification::centred);text(g,pair(powers,true),{tx,94,62,12},9,colour(0xb5c2c6),juce::Justification::centred);
            for(std::size_t c=0;c<2;++c){lane(g,x+12*int(c),113,333,multiband::levelDb(peaks[c]),false,meterValid_);if(meterValid_&&clip[c]){g.setColour(colour(0xe46d51));g.fillEllipse(float(x+12*int(c)),106,6,5);}}
            const bool linked=i?settings_.outputLinked:settings_.inputLinked;
            if(!linked){g.setColour(colour(0x3d6469));g.fillRoundedRectangle(float(x+(trimRight_[i]?8:-4)),447.f,16.f,15.f,3.f);}
            text(g,"L",{x-4,449,12,11},8,linked||trimRight_[i]?colour(0xb5c2c6):colour(0xe8eded),juce::Justification::centred);
            text(g,"R",{x+8,449,16,11},8,linked||!trimRight_[i]?colour(0xb5c2c6):colour(0xe8eded),juce::Justification::centred);}
        for(int d:{0,-3,-6,-10,-15,-20,-30,-40,-50,-60})text(g,juce::String(d),{926,108+int(-d/60.*333),38,11},9,colour(0x9eabb0),juce::Justification::centred);
    }
    void deck(juce::Graphics& g){using namespace multiband_v41;const bool all=vm_.editor()==Editor::allBands,ex=vm_.editor()==Editor::expert,lim=limiter();const auto i=vm_.selected();const auto tint=bandColours[i];const auto& m=meter_.meter;
        if(all){for(std::size_t b=0;b<4;++b){const int x=19+206*int(b);panel(g,{x,303,202,169},colour(0x304049),colour(0x1c292f),6);if(!multiband::activeBand(settings_.splitMask,b)){text(g,"Merged into band "+juce::String(int(multiband::bandRoot(settings_.splitMask,b)+1)),{x+10,309,182,16},11,colour(0x87959b));continue;}text(g,names[b],{x+10,309,182,16},12,bandColours[b]);for(std::size_t j=0;j<3;++j)text(g,paramName(quickParams_[j]),{x+10,333+32*int(j),64,23},10);text(g,meterValid_?db(std::min(m.compressorGr[b][0],m.compressorGr[b][1]))+" dB GR":"--",{x+10,425,182,15},11,bandColours[b]);}return;}
        panel(g,{19,303,235,169},colour(0x26353c),colour(0x16242b),7);panel(g,{19,477,820,38},colour(0x2d3a42),colour(0x17242b),6);
        text(g,juce::String("BAND ")+juce::String(int(i+1)).paddedLeft('0',2)+" / "+names[i],{29,311,112,13},9,tint);
        text(g,"THRESHOLD",{29,333,102,12},10);text(g,"dBFS",{29,375,76,10},8);
        const auto& gr=lim?m.limiterGr:m.compressorGr;text(g,lim?"LIMITER GR / dB":"COMP GR / dB",{29,397,102,12},10);text(g,meterValid_?db(std::min(gr[i][0],gr[i][1])):"--",{29,409,102,30},26,tint);
        if(!lim&&meterValid_)text(g,"Max "+db(std::min(m.maxCompressorGr[i][0],m.maxCompressorGr[i][1])),{29,437,102,10},9);
        for(std::size_t c=0;c<2;++c){lane(g,154+12*int(c),329,137,multiband::levelDb(m.detectorPeak[i][c]),false,meterValid_,-80.);lane(g,188+12*int(c),329,137,gr[i][c],true,meterValid_);}
        text(g,"dBFS",{119,307,31,10},8);text(g,settings_.midSide?"M S":"L R",{152,316,27,10},8,colour(0xa5b4b9),juce::Justification::centred);text(g,"GR / dB",{182,307,55,11},9);for(int d:{0,-20,-40,-60,-80})text(g,juce::String(d),{124,324+int(-d/80.*137),23,10},8,colour(0xa5b4b9),juce::Justification::centredRight);for(int d:{0,-3,-6,-9,-12})text(g,juce::String(d),{212,324+int(-d/12.*137),31,10},8);
        text(g,lim?"LIMITER / BAND "+juce::String(int(i+1)):ex?"EXPERT / BAND + GLOBAL":"COMPRESSOR",{268,311,180,15},12,colour(0xe2e9ea));
        if(ex){const char* row1[]{"Knee","Band detector","Band stereo link","Sidechain"},*row2[]{"Global crossover","Global phase","Global lookahead","Band release mode"};
            for(int j=0;j<4;++j){text(g,row1[j],{270+142*j,342,134,12},10);text(g,row2[j],{270+142*j,403,134,12},10);}
            text(g,"Internal",{696,360,132,28},11,colour(0xaab8be),juce::Justification::centred);text(g,"24 dB/oct",{270,421,132,28},11,colour(0xaab8be),juce::Justification::centred);text(g,"Minimum",{412,421,132,28},11,colour(0xaab8be),juce::Justification::centred);text(g,"0 ms",{554,421,132,28},11,colour(0xaab8be),juce::Justification::centred);
        }else for(std::size_t j=0;j<(lim?5u:6u);++j){const int x=lim?317+116*int(j):310+94*int(j);text(g,!lim&&j==4&&settings_.band[i].autoMakeup?juce::String("Makeup +")+db(multiband::autoMakeupDb(settings_.band[i])):paramName(controlParam(j)),{x-44,428,88,13},10,colour(0xb5c2c6),juce::Justification::centred);}
        if(!ex)text(g,"Detector",{224,479,70,11},9);text(g,"GLOBAL MODE",{571,479,97,11},9);
    }
};
inline juce::AudioProcessorEditor* MultibandProcessor::createEditor(){return new MultibandV41Editor(*this);}
}
