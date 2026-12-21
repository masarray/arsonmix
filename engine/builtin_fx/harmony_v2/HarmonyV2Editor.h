// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyV2Processor.h"
#include "HarmonyPianoModel.h"
#include <bit>
#include "HarmonyVisualFormat.h"
#include "HarmonyV3Layout.h"
#include "HarmonyControlUX.h"
#include "../../../src/FxCaptionPowerControl.h"
#include "../../../src/ArSonFloatingCloseButton.h"
#include <BinaryData.h>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace arsonmix::harmony_v2 {
// Compact Titanium: original hardware knobs and a cached, opaque live piano.
// No WebView, no audio thread UI calls, no static example meter values.
class HarmonyV2Editor final : public juce::AudioProcessorEditor,private juce::Timer {
public:
    using Values=ParameterValues;
    struct MusicSource {std::uint64_t id=0;juce::String name;};
    struct HostPower {bool valid=false,slot=false,rack=false,global=false;};
    struct UserPreset {juce::String id,name;};
    explicit HarmonyV2Editor(HarmonyV2Processor& p):AudioProcessorEditor(p),fx_(p) {
        setOpaque(true);setResizable(false,false);
        skin_.largeKnob=loadImage("hv2_knob_pitch_png");
        skin_.compactKnob=loadImage("hv2_knob_small_png");
        skin_.brushedCap=loadImage("hv4_machined_cap_png");
        buildArtwork();
        for(std::size_t i=0;i<dials_.size();++i){
            auto& d=dials_[i];const auto index=dialIndices_[i];const auto& spec=parameterSpecs[index];
            d.setComponentID(juce::String("harmony-v2.")+spec.id);
            d.setName(spec.id);d.setTitle(spec.label);d.setTooltip(spec.label);
            if(index==4)d.setTooltip("Formant spectral target, normalized");
            d.setRange(spec.low,spec.high,spec.step);
            d.setSliderStyle(i>=6?juce::Slider::LinearHorizontal:juce::Slider::RotaryHorizontalVerticalDrag);
            d.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            d.setLookAndFeel(&skin_);
            d.setDoubleClickReturnValue(true,spec.initial);
            d.setMouseDragSensitivity(240);
            d.setVelocityModeParameters(.25,1,0.,true);
            if(index==7)d.setSkewFactorFromMidPoint(250.);
            if(index==8)d.setSkewFactorFromMidPoint(6000.);
            if(index!=4)d.setTooltip(juce::String(spec.label)+" | Ctrl-drag for precision; double-click to reset");
            else d.setTooltip("Bounded spectral-envelope target in Harmony/Shift; legacy local dilation | Ctrl-drag for precision");

            d.onDragStart=[this,i,index]{
                if(canEdit(index)&&!dragging_[i]){fx_.parameter(index).beginChangeGesture();dragging_[i]=true;}
            };
            d.onValueChange=[this,i,index]{
                if(!canEdit(index)){refresh();return;}
                write(index,static_cast<float>(dials_[i].getValue()),!dragging_[i]);
                if(!dragging_[i])refresh();
                if(i<layout::lcds.size())repaint(rect(layout::lcds[i]));
                else repaint(rect(layout::filterReadouts));
            };
            d.onDragEnd=[this,i,index]{
                if(dragging_[i]){fx_.parameter(index).endChangeGesture();dragging_[i]=false;}
                refresh();
            };
            addAndMakeVisible(d);
        }
        // Existing LCDs and filter readouts become native keyboard-accessible
        // entry targets. Transparent buttons preserve the approved raster.
        for(std::size_t i=0;i<entry_.size();++i){
            auto& b=entry_[i];const auto index=dialIndices_[i];
            b.setComponentID(juce::String("harmony-v2.value.")+parameterSpecs[index].id);
            b.setTitle(juce::String("Enter ")+parameterSpecs[index].label);
            b.setTooltip("Click to enter an exact value");
            b.setLookAndFeel(&skin_);b.onClick=[this,i]{promptValue(i);};addAndMakeVisible(b);
        }
        for(auto* box:{&preset_,&key_,&scale_,&mode_}){
            box->setLookAndFeel(&skin_);
            box->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff0b141b));
            box->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff435968));
            box->setColour(juce::ComboBox::textColourId,juce::Colour(0xffd6e5ed));
            box->setColour(juce::ComboBox::arrowColourId,juce::Colour(0xffc4d0d8));
            addAndMakeVisible(*box);
        }
        key_.setComponentID("harmony-v2.key");scale_.setComponentID("harmony-v2.scale");
        preset_.setComponentID("harmony-v2.preset");
        mode_.setComponentID("harmony-v2.mode");mode_.addItem("Legacy Harmony",1);mode_.addItem("Harmony",2);mode_.addItem("Shift",3);
        mode_.onChange=[this]{if(available()&&mode_.getSelectedId()>0){finishGestures();write(modeIndex,float(mode_.getSelectedId()-1),true);}refresh();};
        for(int i=0;i<12;++i)key_.addItem(keys_[i],i+1);
        scale_.addItem("Major",1);scale_.addItem("Natural Minor",2);
        key_.onChange=[this]{if(canEdit(0)&&key_.getSelectedId()>0)write(0,float(key_.getSelectedId()-1),true);refresh();};
        scale_.onChange=[this]{if(canEdit(1)&&scale_.getSelectedId()>0)write(1,float(scale_.getSelectedId()-1),true);refresh();};
        preset_.onChange=[this]{recall(preset_.getSelectedId());};
        for(juce::TextButton* b:{&ab_,static_cast<juce::TextButton*>(&bypass_)}){
            b->setLookAndFeel(&skin_);addAndMakeVisible(*b);
            b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff0b141b));
            b->setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff24576a));
        }
        ab_.setButtonText("A / B");ab_.setComponentID("harmony-v2.ab");
        ab_.setTooltip("Compare A/B settings");
        ab_.onClick=[this]{if(!available())return;finishGestures();(void)fx_.toggleComparison();refresh();};
        bypass_.setButtonText("");bypass_.setComponentID("harmony-v2.bypass");bypass_.setTitle("FX power");
        bypass_.onClick=[this]{if(!available()||!writePower_||!readPower_)return;
            const auto s=readPower_();if(s.valid&&!s.rack&&!s.global){(void)writePower_(!s.slot);refresh();}
        };
        musicKey_.setComponentID("harmony-v2.music-key");
        musicKey_.setTitle("Harmony music KEY source");
        musicKey_.setLookAndFeel(&skin_);
        musicKey_.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff0b141b));
        musicKey_.setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff18404b));
        musicKey_.onClick=[this]{showMusicSources();};
        addChildComponent(musicKey_);
        close_.setComponentID("harmony-v2.close");
        close_.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        addAndMakeVisible(close_);
        for(std::size_t i=0;i<voice_.size();++i){
            auto& b=voice_[i];b.setLookAndFeel(&skin_);b.setComponentID("harmony-v2.voice-"+juce::String(int(i+1)));
            b.setButtonText("");b.setTitle("Up to "+juce::String(int(i+1))+" backing voices");
            b.setTooltip("Set the number of backing voices here. Click again to reduce it.");
            b.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff0b141b));
            b.setColour(juce::TextButton::buttonOnColourId,juce::Colour(colours_[i+1]));
            b.onClick=[this,i]{if(!canEdit(2))return;const int n=int(fx_.values()[2]);
                write(2,float(n>=int(i+1)?i:i+1),true);refresh();};
            addAndMakeVisible(b);
        }
        refreshPresets();setSize(layout::width,layout::height);refresh();startTimerHz(60);
    }
    ~HarmonyV2Editor() override {
        musicKey_.setLookAndFeel(nullptr);
        stopTimer();
        for(std::size_t i=0;i<dials_.size();++i){
            if(dragging_[i])fx_.parameter(dialIndices_[i]).endChangeGesture();
            dials_[i].setLookAndFeel(nullptr);
        }
        for(auto* box:{&preset_,&key_,&scale_,&mode_})box->setLookAndFeel(nullptr);
        for(juce::TextButton* b:{&ab_,static_cast<juce::TextButton*>(&bypass_)})b->setLookAndFeel(nullptr);
        for(auto& b:voice_)b.setLookAndFeel(nullptr);
        for(auto& b:entry_)b.setLookAndFeel(nullptr);
    }
    bool artworkReady() const noexcept {return artworkReady_;}
    void bindHostAccess(std::function<bool()> access){access_=std::move(access);refresh();}
    void bindHostPower(std::function<bool(bool)> write,std::function<HostPower()> read){
        writePower_=std::move(write);readPower_=std::move(read);refresh();
    }
    void bindMusicSources(std::function<std::vector<MusicSource>()> sources,
                          std::function<bool(std::uint64_t)> select){
        listMusicSources_=std::move(sources);selectMusicSource_=std::move(select);refresh();
    }
    void bindHostPower(std::function<bool(bool)> write,std::function<HostPower()> read){
        writePower_=std::move(write);readPower_=std::move(read);refresh();
    }
    void bindUserPresets(std::function<std::vector<UserPreset>()> list,
                        std::function<juce::String(const juce::String&)> save,
                        std::function<std::optional<Values>(const juce::String&)> recall) {
        listPresets_=std::move(list);savePreset_=std::move(save);recallPreset_=std::move(recall);
        refreshPresets();refresh();
    }
    void resized() override {
        preset_.setBounds(rect(layout::preset));ab_.setBounds(rect(layout::compare));
        key_.setBounds(rect(layout::key));scale_.setBounds(rect(layout::scale));mode_.setBounds(rect(layout::mode));
        for(std::size_t i=0;i<dials_.size();++i)dials_[i].setBounds(rect(layout::dials[i]));
        for(std::size_t i=0;i<voice_.size();++i)voice_[i].setBounds(rect(layout::voiceButtons[i]));
        musicKey_.setBounds(338,66,165,24);
        bypass_.setBounds(rect(layout::bypass));close_.setBounds(rect(layout::close));
        for(std::size_t i=0;i<layout::lcds.size();++i)entry_[i].setBounds(rect(layout::lcds[i]));
        entry_[6].setBounds(rect(layout::hpValue));entry_[7].setBounds(rect(layout::lpValue));
    }
    void paint(juce::Graphics& g) override {
        // The window presents only opaque images: no alpha foreground or
        // gradient compositing into a partially invalidated Windows peer.
        if(chassis_.isValid())g.drawImageAt(chassis_,0,0);
        else g.fillAll(juce::Colour(0xff071219));
        if(pianoTileValid_&&g.clipRegionIntersects(pianoRegion_))
            g.drawImageAt(pianoTile_,pianoRegion_.getX(),pianoRegion_.getY());
        text(g,"HARMONY",layout::brand.x,layout::brand.y,layout::brand.w,layout::brand.h,22.f,0xffb9f4fc,juce::Justification::centred,juce::Font::bold);
        const bool shift=displayed_[modeIndex]==float(Mode::shift);
        const auto captionColour=shift?0xff60717c:0xff9daeb9;
        text(g,"KEY",layout::keyCaption.x,layout::keyCaption.y,layout::keyCaption.w,layout::keyCaption.h,10.f,captionColour);
        text(g,"SCALE",layout::scaleCaption.x,layout::scaleCaption.y,layout::scaleCaption.w,layout::scaleCaption.h,10.f,captionColour);
        // Values are independent live overlays below the hardware knobs.
        for(std::size_t i=0;i<layout::lcds.size();++i){
            const auto bounds=rect(layout::lcds[i]);
            if(!g.clipRegionIntersects(bounds))continue;
            const bool pitch=i==0, gain=i==5;
            digital(g,fixedDial(dials_[i].getValue()*(pitch||gain?1.:100.),pitch||gain?2:1),
                pitch?"st":gain?"dB":"%",bounds.toFloat(),i<2);
        }
        if(g.clipRegionIntersects(rect(layout::voices)))paintVoices(g,shift);
        constexpr const char* labels[]={"PITCH","FORMANT","DRIVE","WIDENER","MIX","OUTPUT GAIN"};
        for(std::size_t i=0;i<layout::labels.size();++i){
            const auto r=layout::labels[i];
            text(g,labels[i],r.x,r.y,r.w,r.h,11.f,0xffdce5e9);
        }
        // One shared passband rail; native slider positions remain authoritative.
        const auto hp=dials_[6].getX()+dials_[6].getPositionOfValue(dials_[6].getValue());
        const auto lp=dials_[7].getX()+dials_[7].getPositionOfValue(dials_[7].getValue());
        g.setColour(juce::Colour(0xff48d3e9).withAlpha(.16f));g.drawLine(hp,343.f,lp,343.f,4.f);
        g.setColour(juce::Colour(0xff48d3e9));g.drawLine(hp,343.f,lp,343.f,2.4f);
        const auto hi=layout::hpValue,lo=layout::lpValue;
        text(g,"HP  "+(dials_[6].getValue()==0.?juce::String("Off"):frequency(float(dials_[6].getValue()))),hi.x,hi.y,hi.w,hi.h,11.f,0xffbcecf7);
        text(g,"LP  "+frequency(float(dials_[7].getValue())),lo.x,lo.y,lo.w,lo.h,11.f,0xffbcecf7);
        text(g,"FILTERS",302,353,236,17,10.f,0xffb4c6cf);
        if(!artworkReady_)text(g,"Artwork unavailable",200,253,440,20,12.f,0xffe6a65b);
    }
    void paintOverChildren(juce::Graphics& g) override {
        armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),layout::captionHeight,bypassGate_);
    }
private:
    armix::ui::BuiltInFxBypass bypassGate_=armix::ui::BuiltInFxBypass::none;
    friend struct HarmonyV2EditorVisualProbe;
    static juce::Rectangle<int> rect(layout::Rect r){return {r.x,r.y,r.w,r.h};}
    static juce::Image loadImage(const char* name){
        int bytes=0;const auto* p=BinaryData::getNamedResource(name,bytes);
        return p&&bytes>0?juce::ImageFileFormat::loadFrom(p,static_cast<std::size_t>(bytes)):juce::Image{};
    }
    static void drawImage(juce::Graphics& g,const juce::Image& image,juce::Rectangle<float> r){
        if(image.isValid())g.drawImage(image,r,juce::RectanglePlacement::stretchToFit);
    }
    static void text(juce::Graphics& g,const juce::String& s,int x,int y,int w,int h,float size,
                     std::uint32_t colour=0xffc4d0d8,juce::Justification align=juce::Justification::centred,int style=juce::Font::plain){
        g.setFont(juce::Font(juce::FontOptions(size,style)));
        // Engraved labels over polished metal need a dark optical separation.
        // Draw only static label shadows; meters and digital digits stay unchanged.
        if(y==12||y==211||y==378){
            g.setColour(juce::Colour(0xd9000000));
            g.drawFittedText(s,x,y+1,w,h,align,1);
        }
        g.setColour(juce::Colour(colour));
        g.drawFittedText(s,x,y,w,h,align,1);
    }
    static juce::String frequency(float hz){
        return hz>=1000.f?juce::String(hz/1000.f,1)+" kHz":juce::String(hz,0)+" Hz";
    }
    // Render only digits and units,
    // centred as a single line; independent of the physical knob face.
    static void digital(juce::Graphics& g,const std::string& digits,const juce::String& unit,
                        juce::Rectangle<float> r,bool big) {
        const float h=big?17.f:14.f,w=h*.52f,spacing=big?2.2f:1.7f;
        constexpr unsigned masks[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
        const auto width=[&](char c){return c=='.'?w*.30f:c=='-'?w*.65f:w;};
        float total=0.f;for(char c:digits)total+=width(c)+spacing;total-=spacing;
        const float unitW=big?21.f:19.f,unitGap=big?4.f:3.f;
        float x=r.getCentreX()-(total+unitGap+unitW)*.5f,y=r.getCentreY()-h*.5f;
        const float thickness=big?2.1f:1.85f;
        for(char c:digits){
            const float dw=width(c),inset=big?1.5f:1.f;
            const unsigned mask=c>='0'&&c<='9'?masks[c-'0']:c=='-'?0x40u:0u;
            const std::array<juce::Line<float>,7> seg{{
                {x+inset,y,x+dw-inset,y},{x+dw,y+inset,x+dw,y+h*.5f-inset},
                {x+dw,y+h*.5f+inset,x+dw,y+h-inset},{x+inset,y+h,x+dw-inset,y+h},
                {x,y+h*.5f+inset,x,y+h-inset},{x,y+inset,x,y+h*.5f-inset},
                {x+inset,y+h*.5f,x+dw-inset,y+h*.5f}}};
            g.setColour(juce::Colour(0xffc1f8ff));
            if(c=='.')g.fillEllipse(x+dw*.5f-1.f,y+h-1.4f,thickness+1.f,thickness+1.f);
            else for(std::size_t k=0;k<seg.size();++k)if(mask&(1u<<k))g.drawLine(seg[k],thickness);
            x+=dw+spacing;
        }
        text(g,unit,int(x-spacing+unitGap),int(y),int(unitW),int(h),12.f,0xffa9d7e2);
    }
    struct Skin final:juce::LookAndFeel_V4 {
        juce::Image largeKnob,compactKnob,brushedCap;
        juce::Font getComboBoxFont(juce::ComboBox&) override{return juce::Font(juce::FontOptions(12.f));}
        static void consoleInset(juce::Graphics& g,juce::Rectangle<float> r,bool enabled,bool down,bool over){
            const auto alpha=enabled?1.f:.42f;
            juce::ColourGradient fill(juce::Colour(down?0xff0d2834:0xff070d13).withAlpha(alpha),0.f,r.getY(),
                juce::Colour(over?0xff284451:0xff15222c).withAlpha(alpha),0.f,r.getBottom(),false);
            g.setGradientFill(fill);g.fillRoundedRectangle(r,2.f);
            g.setColour(juce::Colour(0xff354957).withAlpha(alpha));g.drawRoundedRectangle(r,2.f,1.f);
        }
        void drawComboBox(juce::Graphics& g,int width,int height,bool down,int,int,int,int,juce::ComboBox& box) override {
            const auto r=juce::Rectangle<float>(0.f,0.f,float(width),float(height)).reduced(.5f);
            consoleInset(g,r,box.isEnabled(),down,box.isMouseOver());
            const float x=float(width)-10.f,y=float(height)*.5f;
            juce::Path chevron;chevron.startNewSubPath(x-2.5f,y-1.f);chevron.lineTo(x,y+1.5f);chevron.lineTo(x+2.5f,y-1.f);
            g.setColour(juce::Colour(0xffc4d0d8).withAlpha(box.isEnabled()?1.f:.42f));
            g.strokePath(chevron,juce::PathStrokeType(1.f));
        }
        void positionComboBoxText(juce::ComboBox& box,juce::Label& label) override {
            label.setBounds(3,1,box.getWidth()-17,box.getHeight()-2);
            label.setFont(getComboBoxFont(box));label.setJustificationType(juce::Justification::centred);
        }
        juce::Font getTextButtonFont(juce::TextButton&,int) override{return juce::Font(juce::FontOptions(11.f));}
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour& background,
                                  bool over,bool down) override {
            if(b.getComponentID().startsWith("harmony-v2.value.")){
                if(b.isEnabled()&&(over||b.hasKeyboardFocus(true))){g.setColour(juce::Colour(0xff72e5f3).withAlpha(.55f));g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(1.f),3.f,1.f);}return;
            }
            if(b.getComponentID()=="harmony-v2.bypass"){
                const auto r=b.getLocalBounds().toFloat().reduced(.5f);
                const bool on=b.isEnabled()&&!b.getToggleState();
                consoleInset(g,r,b.isEnabled(),down,over);
                g.setColour(juce::Colour(on?0xff72e5f3:0xff77848c).withMultipliedAlpha(b.isEnabled()?1.f:.55f));
                const auto centre=r.getCentre();
                juce::Path symbol;symbol.addCentredArc(centre.x,centre.y+.5f,5.f,5.f,0.f,.8f,5.4831853f,true);
                symbol.startNewSubPath(centre.x,centre.y-7.f);symbol.lineTo(centre.x,centre.y-.8f);
                g.strokePath(symbol,juce::PathStrokeType(1.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                return;
            }
            if(b.getComponentID()=="harmony-v2.ab"){
                consoleInset(g,b.getLocalBounds().toFloat().reduced(.5f),b.isEnabled(),down,over||b.getToggleState());return;
            }
            if(!b.getComponentID().startsWith("harmony-v2.voice-")){
                juce::LookAndFeel_V4::drawButtonBackground(g,b,background,over,down);return;
            }
            const auto r=b.getLocalBounds().toFloat().reduced(.5f);
            g.setColour(juce::Colour(down?0xff163d49:over?0xff18313c:0xff0b161d));g.fillRoundedRectangle(r,3.f);
            g.setColour(juce::Colour(0xff526b78));g.drawRoundedRectangle(r,3.f,.8f);
            const bool on=b.getToggleState()&&b.isEnabled();
            const auto lamp=r.withSizeKeepingCentre(6.f,6.f);
            const auto accent=b.findColour(juce::TextButton::buttonOnColourId);
            if(on){g.setColour(accent.withAlpha(.22f));g.fillEllipse(lamp.expanded(2.f));}
            g.setColour(on?accent:juce::Colour(0xff283e49));g.fillEllipse(lamp);
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float position,
                             float,float,juce::Slider& s) override {
            const auto r=juce::Rectangle<float>(float(x),float(y),float(w),float(h));
            const auto& im=w>=90?largeKnob:compactKnob;
            drawImage(g,im,r);
            // V4 photographic machined titanium cap; keep Harmony's existing
            // shadowed socket, dynamic arc and recessed LED groove.
            const float d=std::min(r.getWidth(),r.getHeight());
            drawImage(g,brushedCap,r.withSizeKeepingCentre(d*.72f,d*.72f));
            const auto centre=r.getCentre();const float radius=d*.387f;
            constexpr float a=-2.35f,b=2.35f;
            const float angle=a+(b-a)*position;
            const float stroke=w>=90?3.7f:2.6f;
            juce::Path track;track.addCentredArc(centre.x,centre.y,radius,radius,0,a,b,true);
            g.setColour(juce::Colour(0xff091218));g.strokePath(track,juce::PathStrokeType(stroke+2.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            if(position>.0001f){
                juce::Path arc;arc.addCentredArc(centre.x,centre.y,radius,radius,0,a,angle,true);
                g.setColour(juce::Colour(0xff29cbe6).withAlpha(.20f));
                g.strokePath(arc,juce::PathStrokeType(stroke+3.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                g.setColour(juce::Colour(0xff56e8fb));
                g.strokePath(arc,juce::PathStrokeType(stroke,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            }
            if(!s.isEnabled()){g.setColour(juce::Colour(0xff091219).withAlpha(.56f));g.fillEllipse(r.reduced(d*.08f));} // preserve cap artwork; dim unavailable controls
        }
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                             juce::Slider::SliderStyle,juce::Slider&) override{
            (void)x;(void)w;
            const float cy=float(y)+float(h)*.5f;
            const auto thumb=juce::Rectangle<float>(pos-4.f,cy-9.f,8.f,18.f);
            g.setColour(juce::Colour(0xff0a1117));g.fillRoundedRectangle(thumb.expanded(1.f),2.f);
            juce::ColourGradient steel(juce::Colour(0xff91a4ab),thumb.getX(),cy,
                juce::Colour(0xff34444b),thumb.getRight(),cy,false);
            steel.addColour(.43,juce::Colour(0xffb6c7cc));
            g.setGradientFill(steel);g.fillRoundedRectangle(thumb,2.f);
            g.setColour(juce::Colour(0xff8cd8e7));g.drawLine(pos,cy-6.f,pos,cy+6.f,1.f);
        }
    };
    static void panel(juce::Graphics& g,juce::Rectangle<float> r,float radius,
                      std::uint32_t top,std::uint32_t bottom,std::uint32_t rim=0){
        juce::ColourGradient fill(juce::Colour(top),0.f,r.getY(),juce::Colour(bottom),0.f,r.getBottom(),false);
        g.setGradientFill(fill);g.fillRoundedRectangle(r,radius);
        if(rim){g.setColour(juce::Colour(rim));g.drawRoundedRectangle(r.reduced(.5f),radius,1.f);}
    }
    void buildArtwork(){
        // Compose once at logical size. Keep the original knob PNGs; no giant
        // old faceplate or resampled artwork over live input controls.
        chassis_=juce::Image(juce::Image::RGB,layout::width,layout::height,true,juce::SoftwareImageType{});
        pianoTile_=juce::Image(juce::Image::RGB,layout::piano.w,layout::piano.h,true,juce::SoftwareImageType{});
        artworkReady_=chassis_.isValid()&&pianoTile_.isValid()
            &&skin_.largeKnob.isValid()&&skin_.compactKnob.isValid()&&skin_.brushedCap.isValid();
        if(!artworkReady_)return;
        {
            juce::Graphics g(chassis_);
            g.fillAll(juce::Colour(0xff101820));
            panel(g,{0.f,0.f,float(layout::width),float(layout::height)},8.f,0xff33414a,0xff101820,0xff56636c);
            panel(g,rect(layout::headerInterior).toFloat(),6.f,0xff34444d,0xff202e37);
            panel(g,rect(layout::content).toFloat(),7.f,0xff26343d,0xff15212b);
            paintHardwareOrnaments(g);
            paintPianoBezel(g);
            panel(g,rect(layout::bottomInterior).toFloat(),7.f,0xff101920,0xff222d35);
            panel(g,rect(layout::filterReadouts).toFloat(),7.f,0xff0a1218,0xff16232b,0xff364c57);
            g.setColour(juce::Colour(0xff344f5e));g.fillRoundedRectangle({294.f,340.f,252.f,4.f},2.f);
            for(auto lc:layout::lcds)panel(g,rect(lc).toFloat(),4.f,0xff080f14,0xff080f14,0xff364c57);
            for(int i=0;i<4;++i){
                const auto x=layout::voices.x+layout::voiceSpacing*i;
                panel(g,{float(x),216.f,float(layout::voiceWidth),44.f},5.f,0xff0b151c,0xff16252e,0xff314956);
                g.setColour(juce::Colour(colours_[std::size_t(i)]));
                g.fillRoundedRectangle({float(x+8),225.f,2.f,25.f},1.f);
            }
        }
        pianoBase_=chassis_.getClippedImage(pianoRegion_);
        rebuildPianoTile();
    }
    void rebuildPianoTile(){
        if(!pianoTile_.isValid()||!pianoBase_.isValid())return;
        {
            juce::Graphics tile(pianoTile_);
            tile.drawImageAt(pianoBase_,0,0);
            tile.addTransform(juce::AffineTransform::translation(float(-pianoRegion_.getX()),float(-pianoRegion_.getY())));
            paintPiano(tile);
        }
        pianoTileValid_=true;
    }
    void paintVoices(juce::Graphics& g,bool shift){
        const char* names[]={"INPUT",shift?"SHIFTED":"THIRD",shift?"--":"FIFTH",shift?"--":"LOWER THIRD"};
        for(std::size_t i=0;i<piano_.midi.size();++i){
            const int x=layout::voices.x+layout::voiceSpacing*int(i)+16;
            const bool enabled=i==0||(shift?i==1:displayed_[2]>=float(i));
            text(g,names[i],x,221,90,14,10.f,enabled?0xffb8cdd6:0xff71838d,juce::Justification::centredLeft);
            juce::String value=enabled?"--":"OFF";
            if(piano_.midi[i]>=0){
                value=noteName(piano_.midi[i]).c_str();
                if(i==0)value+="  "+juce::String(fixedDial(visual_.pitchHz,0).c_str())+" Hz";
                else{
                    const auto st=12.f*std::log2(visual_.ratios[i-1]);
                    value+="  "+juce::String(st>=0.f?"+":"")+juce::String(fixedDial(st,1).c_str())+" st";
                }
            }
            text(g,value,x,236,90,16,12.f,enabled?0xffe2eef2:0xff74858d,
                juce::Justification::centredLeft,juce::Font::bold);
        }
    }
    static void paintHardwareOrnaments(juce::Graphics& g){
        for(const float x:{20.f,716.f}){
            const juce::Rectangle<float> face{x,62.f,104.f,186.f};
            panel(g,face,5.f,0xff273741,0xff131f29,0xff435765);
            for(const float y:{69.f,241.f})for(const float dx:{7.f,97.f}){
                g.setColour(juce::Colour(0xff091018));g.fillEllipse(x+dx-3.f,y-2.f,6.f,6.f);
                g.setColour(juce::Colour(0xff78939e));g.drawLine(x+dx-1.4f,y+1.7f,x+dx+1.5f,y-1.f,1.f);
            }
            for(int k=0;k<7;++k){
                const auto left=x+31.f+6.f*float(k);
                g.setColour(juce::Colour(0xff0c1820));g.fillRoundedRectangle(left,234.f,3.f,6.f,1.f);
                g.setColour(juce::Colour(0xff405968));g.fillRect(left,239.f,3.f,1.f);
            }
        }
    }
    static void paintPianoBezel(juce::Graphics& g){
        const auto lens=rect(layout::piano).toFloat();
        juce::ColourGradient bezel(juce::Colour(0xff243743),0.f,lens.getY(),
            juce::Colour(0xff091017),0.f,lens.getBottom(),false);
        bezel.addColour(.12,juce::Colour(0xff111d27));
        g.setGradientFill(bezel);g.fillRoundedRectangle(lens,7.f);
        g.setColour(juce::Colour(0xff354955));g.drawRoundedRectangle(lens.reduced(.5f),7.f,1.f);
        panel(g,{152.f,94.f,536.f,101.f},5.f,0xff091822,0xff040a10,0xff2c5365);
        g.setColour(juce::Colour(0xff142934));
        for(int i=0;i<21;++i){
            const auto x=158.f+25.f*float(i);
            g.drawVerticalLine(int(x),97.f,126.f);
        }
    }
    struct PianoLight {
        static constexpr int holdTicks=5;
        int note=-1,hold=0,brightness=0; // quantized display only; 30 Hz
        bool operator==(const PianoLight&) const noexcept = default;
        void update(int next) noexcept {
            if(next>=0){
                if(note!=next){note=next;brightness=5;}
                brightness=std::min(12,brightness+3);
                hold=holdTicks;
            }else if(hold>0)--hold;
            else if(brightness>0){if(--brightness==0)note=-1;}
        }
    };
    void paintTesla(juce::Graphics& g){
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(153,94,534,98);
        for(std::size_t i=0;i<lights_.size();++i){
            const float level=float(lights_[i].brightness)/12.f;
            if(level<=0.f)continue;
            const auto colour=juce::Colour(colours_[i]);
            const float phase=float(waveTick_)*.20f+float(i)*1.17f;
            const float left=164.f+37.f*float(i),right=676.f-36.f*float(i);
            juce::Path wave;
            for(int j=0;j<=32;++j){
                const auto t=float(j)/32.f;
                const auto arch=std::sin(juce::MathConstants<float>::pi*t);
                const auto ripple=std::sin(t*24.f+phase)*2.5f+std::sin(t*49.f-phase)*1.1f;
                const auto x=left+(right-left)*t;
                const auto y=140.f-arch*(39.f-2.f*float(i)+ripple);
                if(j==0)wave.startNewSubPath(x,y);else wave.lineTo(x,y);
            }
            g.setColour(colour.withAlpha(.12f*level));g.strokePath(wave,juce::PathStrokeType(8.f));
            g.setColour(colour.withAlpha(.25f*level));g.strokePath(wave,juce::PathStrokeType(3.f));
            g.setColour(colour.brighter(.64f).withAlpha(.91f*level));
            g.strokePath(wave,juce::PathStrokeType(1.05f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
    }
    void paintPiano(juce::Graphics& g){
        text(g,"LIVE PIANO",152,69,140,20,11.f,0xffb8d0dc,juce::Justification::centredLeft);
        const bool shift=displayed_[modeIndex]==float(Mode::shift);
        if(!musicKey_.isVisible())text(g,shift?"SHIFT":"MANUAL KEY",544,69,144,20,10.f,0xff8da9b8,juce::Justification::centredRight);
        paintTesla(g); // decorative energy arcs from accepted voices, behind the physical keys
        g.setColour(juce::Colour(0xff05090d));g.fillRoundedRectangle({154.f,126.f,532.f,68.f},3.f);
        constexpr float left=156.f,top=128.f,step=528.f/21.f;
        for(int layer=0;layer<2;++layer){
            int whiteIndex=0;
            for(int i=0;i<PianoNotes::keyCount;++i){
                const bool white=PianoNotes::isWhite(i);
                const float x=left+step*float(whiteIndex);
                if(white)++whiteIndex;
                if((layer==0)!=white)continue;
                const float w=white?step-1.5f:step*.62f,h=white?62.f:39.f;
                const juce::Rectangle<float> key{white?x:x-w*.5f,top,w,h};
                unsigned roles=0;
                std::size_t voice=0;
                int brightness=0;
                for(std::size_t j=0;j<lights_.size();++j)if(lights_[j].note==piano_.first+i&&lights_[j].brightness>0){
                    roles|=1u<<j;
                    if(lights_[j].brightness>brightness){voice=j;brightness=lights_[j].brightness;}
                }
                const float amount=float(brightness)/12.f;
                const auto accent=juce::Colour(colours_[voice]);
                if(!white){
                    g.setColour(juce::Colour(0xbb000000));
                    g.fillRoundedRectangle(key.expanded(1.f,0.f).translated(0.f,2.f),3.f);
                }
                const auto topColour=juce::Colour(white?0xff8795a0:0xff101923).interpolatedWith(accent.darker(.75f),amount);
                const auto endColour=juce::Colour(white?0xff89969f:0xff080d11).interpolatedWith(accent.brighter(.56f),amount);
                juce::ColourGradient face(topColour,0.f,top,endColour,0.f,key.getBottom(),false);
                if(white){
                    face.addColour(.18,juce::Colour(0xffccd4d7).interpolatedWith(accent,amount));
                    face.addColour(.85,juce::Colour(0xffe5eaec).interpolatedWith(accent.brighter(.62f),amount));
                }else face.addColour(.79,juce::Colour(0xff283742).interpolatedWith(accent,amount));
                g.setGradientFill(face);g.fillRoundedRectangle(key,white?2.f:3.f);
                g.setColour(roles?endColour:juce::Colour(white?0x70f3f9ff:0x7063737e));
                g.fillRect(key.getX()+2.f,key.getBottom()-3.f,w-4.f,1.f);
                if(roles||i%12==0)
                    text(g,noteName(piano_.first+i).c_str(),int(key.getX()),int(key.getBottom())-18,
                        int(w),14,white?9.f:7.f,roles?0xff10212b:0xff40515e);
                const auto count=std::popcount(roles);
                const float gap=(w-4.f)/4.f;
                float marker=key.getCentreX()-.5f*gap*float(count);
                for(std::size_t j=0;j<colours_.size();++j)if(roles&(1u<<j)){
                    g.setColour(juce::Colour(colours_[j]).brighter(.45f).withAlpha(float(lights_[j].brightness)/12.f));
                    g.fillRect(marker,key.getBottom()-2.f,std::max(1.f,gap-1.f),2.f);marker+=gap;
                }
            }
        }

    }
    bool available() const {return access_&&access_()&&artworkReady_;}
    bool canEdit(std::size_t i) const {
        return available()&&editableParameter(i,static_cast<Mode>(int(fx_.values()[modeIndex])));
    }
    void finishGestures(){
        for(std::size_t i=0;i<dragging_.size();++i)if(dragging_[i]){
            fx_.parameter(dialIndices_[i]).endChangeGesture();dragging_[i]=false;
        }
    }
    bool commitText(std::size_t dial,const juce::String& input){
        if(dial>=dialIndices_.size()||!canEdit(dialIndices_[dial]))return false;
        const auto value=parseControlValue(dialIndices_[dial],input.toStdString());
        if(!value)return false;
        finishGestures();write(dialIndices_[dial],*value,true);refresh();return true;
    }
    void promptValue(std::size_t dial){
        const auto index=dialIndices_[dial];if(!canEdit(index))return;
        const auto& spec=parameterSpecs[index];
        const bool percent=index==4||index==5||index==6||index==9;
        const juce::String unit=percent?"%":index==3?"st":index==10?"dB":"Hz";
        const float factor=percent?100.f:1.f;
        auto* dialog=new juce::AlertWindow(juce::String(spec.label),
            "Enter "+juce::String(spec.low*factor,2)+" to "+juce::String(spec.high*factor,2)+" "+unit,
            juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("value",juce::String(fx_.values()[index]*factor,2),unit);
        dialog->addButton("Apply",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<HarmonyV2Editor> weak(this);
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([weak,dialog,dial](int result){
            if(result==1&&weak!=nullptr&&!weak->commitText(dial,dialog->getTextEditorContents("value"))&&
                weak->canEdit(dialIndices_[dial]))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    "Invalid value","Enter a number within the displayed range.");
        }),true);
    }
    void write(std::size_t i,float value,bool complete){
        if(!canEdit(i)||!std::isfinite(value))return;
        auto& p=fx_.parameter(i);
        const auto normalized=p.convertTo0to1(value);
        if(normalized==p.convertTo0to1(p.get()))return;
        if(complete)p.beginChangeGesture();
        p.setValueNotifyingHost(normalized);
        if(complete)p.endChangeGesture();
    }
    void refreshPresets(){
        user_=listPresets_?listPresets_():std::vector<UserPreset>{};
        preset_.clear(juce::dontSendNotification);preset_.addItem("Custom",99);
        for(std::size_t i=0;i<factoryPresets.size();++i)preset_.addItem(factoryPresets[i].name,int(i+1));
        for(std::size_t i=0;i<user_.size();++i)preset_.addItem(user_[i].name,1000+int(i));
        if(savePreset_)preset_.addItem("Save As...",9000);
    }
    void recall(int id){
        if(!available())return;
        if(id==9000){promptSave();refresh();return;}
        finishGestures();
        if(id>0&&id<=int(factoryPresets.size())){
            auto v=factoryPresets[std::size_t(id-1)].values;const auto old=fx_.values();
            v[0]=old[0];v[1]=old[1];(void)fx_.applyValues(v);
        }else if(id>=1000&&id<1000+int(user_.size())&&recallPreset_){
            if(const auto v=recallPreset_(user_[std::size_t(id-1000)].id)){
                if(fx_.applyValues(*v)){userSelected_=user_[std::size_t(id-1000)].id;userSound_=fx_.values();}
            }
        }
        refresh();
    }
    void promptSave(){
        if(!available()||!savePreset_||!fx_.stateSnapshotQuiescent())return;
        auto* dialog=new juce::AlertWindow("Save Harmony V2 preset","Save confirmed settings",juce::MessageBoxIconType::NoIcon,this);
        dialog->addTextEditor("name","","Preset name:");
        dialog->addButton("Save",1,juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<HarmonyV2Editor> weak(this);
        dialog->enterModalState(true,juce::ModalCallbackFunction::create([weak,dialog](int result){
            if(result!=1||weak==nullptr||!weak->available()||!weak->savePreset_||
                !weak->fx_.stateSnapshotQuiescent())return;
            const auto id=weak->savePreset_(dialog->getTextEditorContents("name").trim());
            if(id.isNotEmpty()){
                weak->userSelected_=id;weak->userSound_=weak->fx_.values();weak->refreshPresets();weak->refresh();
            }
        }),true);
    }
    bool musicKeyAvailable() const {
        return bool(listMusicSources_)&&bool(selectMusicSource_)&&fx_.hasLiveLead()&&
            displayed_[modeIndex]==float(Mode::harmony);
    }
    void refreshMusicSource(bool ok){
        const bool visible=musicKeyAvailable();
        if(musicKey_.isVisible()!=visible){
            musicKey_.setVisible(visible);
            rebuildPianoTile();
            repaint(pianoRegion_);
        }
        musicKey_.setEnabled(ok&&visible);
        if(!visible)return;
        const auto source=fx_.musicSourceChannel();
        const auto estimate=source?fx_.musicKeyObservation():armix::harmony::MusicKeyEstimate{};
        const int display=source==0?-2:estimate.valid()?estimate.key+12*estimate.scale:-1;
        if(display!=musicDisplay_){
            musicDisplay_=display;
            if(display==-2)musicKey_.setButtonText("KEY: Manual");
            else if(display==-1)musicKey_.setButtonText("KEY: Manual fallback");
            else musicKey_.setButtonText(juce::String("KEY: ")+keys_[estimate.key]+(estimate.scale==0?" major":" minor"));
        }
        if(source!=musicTooltipSource_){
            musicTooltipSource_=source;
            musicKey_.setTooltip(source==0?"Choose a separate music channel or keep the manual key and scale.":
                "Music guides key and chords when reliable. Manual settings are used while listening or if music stops.");
        }
    }
    bool applyMusicSourceChoice(std::uint64_t id){
        if(!musicKeyAvailable()||!available()||!selectMusicSource_(id))return false;
        refresh();
        return true;
    }
    void showMusicSources(){
        if(!musicKeyAvailable()||!available())return;
        const auto choices=listMusicSources_();
        const auto current=fx_.musicSourceChannel();
        juce::PopupMenu menu;
        menu.addItem(1,"Manual key / scale",true,current==0);
        if(!choices.empty())menu.addSeparator();
        for(std::size_t i=0;i<choices.size();++i)
            menu.addItem(int(i)+2,choices[i].name,true,choices[i].id==current);
        auto safe=juce::Component::SafePointer<HarmonyV2Editor>(this);
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&musicKey_),
            [safe,choices](int result){
                if(!safe||result<1||result>int(choices.size())+1)return;
                (void)safe->applyMusicSourceChoice(result==1?0:choices[std::size_t(result-2)].id);
            });
    }
    void refresh(){
        const bool ok=available();
        const auto v=fx_.values();
        const bool modeChanged=v[modeIndex]!=displayed_[modeIndex];
        const bool changed=v!=displayed_;displayed_=v;
        refreshMusicSource(ok);
        for(std::size_t i=0;i<dials_.size();++i){
            const bool enabled=ok&&editableParameter(dialIndices_[i],static_cast<Mode>(int(v[modeIndex])));
            if(!enabled&&dragging_[i]){fx_.parameter(dialIndices_[i]).endChangeGesture();dragging_[i]=false;}
            dials_[i].setEnabled(enabled);entry_[i].setEnabled(enabled);
            if(!dragging_[i])dials_[i].setValue(v[dialIndices_[i]],juce::dontSendNotification);
        }
        const bool shift=v[modeIndex]==float(Mode::shift);
        key_.setEnabled(ok&&!shift);scale_.setEnabled(ok&&!shift);preset_.setEnabled(ok);ab_.setEnabled(ok);mode_.setEnabled(ok);
        mode_.setSelectedId(int(v[modeIndex])+1,juce::dontSendNotification);
        ab_.setButtonText(fx_.comparisonBActive()?"B / A":"A / B");
        ab_.setToggleState(fx_.comparisonBActive(),juce::dontSendNotification);
        ab_.setTooltip(fx_.comparisonBActive()?"B active — switch to A":"A active — switch to B");
        if(changed||dials_[0].getTooltip()=="Pitch")dials_[0].setTooltip(shift?"Independent wet pitch in semitones":v[modeIndex]==float(Mode::harmony)?"Harmony register transpose; octave-folded within supported ratio":"Legacy backing transpose; out-of-range roles muted");
        if(changed){
            const auto tip=fx_.hasLiveLead()&&v[modeIndex]==float(Mode::harmony)?
                "Backing send: original vocal stays at unity, zero added lead latency. Allow sum headroom.":
                !fx_.hasLiveLead()?"Historical aligned session (40 ms PDC). Reinsert Harmony V2 for live zero-PDC topology.":"Wet/dry mix; shifted wet signal has intrinsic lookback";
            for(std::size_t i=0;i<dials_.size();++i)if(dialIndices_[i]==9){dials_[i].setTooltip(tip);entry_[i].setTooltip(tip);}
        }
        key_.setSelectedId(int(v[0])+1,juce::dontSendNotification);
        scale_.setSelectedId(int(v[1])+1,juce::dontSendNotification);
        int selection=99;
        for(std::size_t i=0;i<factoryPresets.size();++i){
            auto factory=factoryPresets[i].values;factory[0]=v[0];factory[1]=v[1];
            bool same=true;for(std::size_t j=0;j<v.size();++j)if(std::abs(v[j]-factory[j])>.0011f)same=false;
            if(same){selection=int(i+1);break;}
        }
        if(userSelected_.isNotEmpty()&&userSound_==v){
            for(std::size_t i=0;i<user_.size();++i)if(user_[i].id==userSelected_)selection=1000+int(i);
        }
        preset_.setSelectedId(selection,juce::dontSendNotification);
        for(std::size_t i=0;i<voice_.size();++i){
            voice_[i].setEnabled(ok&&!shift);voice_[i].setToggleState(!shift&&v[2]>=float(i+1),juce::dontSendNotification);
        }
        const auto power=readPower_?readPower_():HostPower{};
        bypass_.setEnabled(ok&&power.valid&&!power.rack&&!power.global&&bool(writePower_));
        bypass_.setTooltip(power.global?"Global FX off":power.rack?"Rack FX off":!power.valid?"FX offline":power.slot?"Enable Harmony":"Bypass Harmony");
        const auto nextGate=armix::ui::builtInFxBypass(power.valid,power.slot,power.rack,power.global);
        bypass_.present(armix::ui::captionPowerFromReadback(power.valid,nextGate),bypass_.isEnabled());
        const bool gateChanged=bypassGate_!=nextGate;bypassGate_=nextGate;
        if(modeChanged||gateChanged||!ok||!power.valid){
            lastFrameMs_=0;
            advancePresentation(false,modeChanged);
        }
        if(changed||gateChanged)repaint();
    }
    void timerCallback() override {
        if(!isShowing()){
            if(visual_.sequence||piano_.midi!=PianoNotes{}.midi){visual_={};advancePresentation(false);}
            lastFrameMs_=0;pianoDivider_=refreshDivider_=0;return;
        }
        const auto now=juce::Time::getMillisecondCounterHiRes();
        HarmonyV2Processor::VisualSnapshot next;
        if(fx_.readVisual(next)&&next.sequence!=visual_.sequence){visual_=next;lastFrameMs_=now;}
        const auto power=readPower_?readPower_():HostPower{};
        const bool fresh=available()&&power.valid&&!power.slot&&!power.rack&&!power.global&&
            lastFrameMs_>0&&now-lastFrameMs_<200.;
        // Limit raster composition to 30 Hz. Keep host control/automation
        // refresh at its existing cadence; stationary keys never repaint.
        if(++pianoDivider_==2){
            pianoDivider_=0;
            advancePresentation(fresh);
        }
        if(++refreshDivider_==3){refreshDivider_=0;refresh();}
    }
    void advancePresentation(bool fresh,bool modeChanged=false){
        const auto previous=piano_;
        const bool shift=displayed_[modeIndex]==float(Mode::shift);
        piano_.update(visual_.stems,visual_.ratios,visual_.pitchHz,fresh,
                      displayed_[9]<=0.f?0:shift?1:std::clamp(int(displayed_[2]),0,3));
        const auto previousLights=lights_;
        bool animate=false;
        if(!fresh||modeChanged){lights_={};waveTick_=0;lastWaveSequence_=0;}
        if(fresh){
            const int audible=displayed_[9]<=0.f?0:shift?1:std::clamp(int(displayed_[2]),0,3);
            for(std::size_t i=0;i<lights_.size();++i){
                if(int(i)>audible)lights_[i]={};
                else lights_[i].update(piano_.midi[i]);
            }
            if(lastWaveSequence_!=visual_.sequence){
                lastWaveSequence_=visual_.sequence;
                animate=std::any_of(lights_.begin(),lights_.end(),[](const auto& light){return light.brightness>0;});
                if(animate)waveTick_=(waveTick_+1)%4096u;
            }
        }
        if(modeChanged||piano_.first!=previous.first||lights_!=previousLights||animate){
            rebuildPianoTile();repaint(pianoRegion_);
        }
        if(piano_!=previous)repaint(rect(layout::voices));
    }
    static constexpr const char* keys_[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    inline static const juce::Rectangle<int> pianoRegion_{layout::piano.x,layout::piano.y,layout::piano.w,layout::piano.h};
    static constexpr std::array<std::size_t,8> dialIndices_{{3,4,5,6,9,10,7,8}};
    static constexpr std::array<std::uint32_t,4> colours_{{0xff65e5fb,0xff62e6a5,0xffbd9ef9,0xffffbe65}};
    HarmonyV2Processor& fx_;
    Skin skin_;
    juce::Image chassis_,pianoBase_,pianoTile_;
    bool pianoTileValid_=false;
    std::array<juce::Slider,8> dials_{};
    std::array<bool,8> dragging_{};
    std::array<juce::TextButton,3> voice_{};
    std::array<juce::TextButton,8> entry_{};
    juce::ComboBox preset_,key_,scale_,mode_;juce::TextButton ab_,musicKey_;
    std::function<std::vector<MusicSource>()> listMusicSources_;
    std::function<bool(std::uint64_t)> selectMusicSource_;
    int musicDisplay_=-3;
    std::uint64_t musicTooltipSource_=~std::uint64_t{0};
    armix::ui::FxCaptionPowerControl bypass_{"FX power"};
    armix::ui::FloatingCloseButton close_{"Close Harmony V2"};
    std::function<bool()> access_;std::function<bool(bool)> writePower_;std::function<HostPower()> readPower_;
    std::function<std::vector<UserPreset>()> listPresets_;std::function<juce::String(const juce::String&)> savePreset_;
    std::function<std::optional<Values>(const juce::String&)> recallPreset_;
    std::vector<UserPreset> user_;juce::String userSelected_;Values userSound_{},displayed_=defaultValues();
    PianoNotes piano_;HarmonyV2Processor::VisualSnapshot visual_{};
    std::array<PianoLight,4> lights_{};
    std::uint32_t waveTick_=0,lastWaveSequence_=0;
    double lastFrameMs_=0;
    int refreshDivider_=0,pianoDivider_=0;bool artworkReady_=false;
};
inline juce::AudioProcessorEditor* HarmonyV2Processor::createEditor(){
    auto editor=std::make_unique<HarmonyV2Editor>(*this);
    return editor->artworkReady()?editor.release():nullptr;
}
}
