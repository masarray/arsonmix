// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyV2Processor.h"
#include "HarmonyWaveformModel.h"
#include "HarmonyVisualFormat.h"
#include <BinaryData.h>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace arsonmix::harmony_v2 {
// Original approved Titanium V2 PNG/SVG layers, dynamic native controls,
// no WebView, no audio thread UI calls, no static example meter values.
class HarmonyV2Editor final : public juce::AudioProcessorEditor,private juce::Timer {
public:
    using Values=ParameterValues;
    struct HostPower {bool valid=false,slot=false,rack=false,global=false;};
    struct UserPreset {juce::String id,name;};
    explicit HarmonyV2Editor(HarmonyV2Processor& p):AudioProcessorEditor(p),fx_(p) {
        setOpaque(true);setResizable(false,false);
        skin_.largePitch=loadImage("hv2_knob_pitch_png");
        skin_.largeFormant=loadImage("hv2_knob_formant_png");
        skin_.compactKnob=loadImage("hv2_knob_small_png");
        skin_.brushedCap=loadImage("hv2_brushed_cap_png");
        buildArtwork();
        for(std::size_t i=0;i<dials_.size();++i){
            auto& d=dials_[i];const auto index=dialIndices_[i];const auto& spec=parameterSpecs[index];
            d.setComponentID(juce::String("harmony-v2.")+spec.id);
            d.setName(spec.id);d.setTitle(spec.label);d.setTooltip(spec.label);
            if(index==4)d.setTooltip("Local waveform dilation, not a vocal-tract model");
            d.setRange(spec.low,spec.high,spec.step);
            d.setSliderStyle(i>=6?juce::Slider::LinearHorizontal:juce::Slider::RotaryHorizontalVerticalDrag);
            d.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
            d.setLookAndFeel(&skin_);
            d.setDoubleClickReturnValue(true,spec.initial);
            d.onDragStart=[this,i,index]{
                if(available()){fx_.parameter(index).beginChangeGesture();dragging_[i]=true;}
            };
            d.onValueChange=[this,i,index]{
                if(!available())return;
                write(index,static_cast<float>(dials_[i].getValue()),!dragging_[i]);
                if(i>=6)repaint(410,484,232,34);
            };
            d.onDragEnd=[this,i,index]{
                if(dragging_[i]){fx_.parameter(index).endChangeGesture();dragging_[i]=false;}
            };
            addAndMakeVisible(d);
        }
        for(auto* box:{&preset_,&key_,&scale_}){
            box->setLookAndFeel(&skin_);
            box->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff0b141b));
            box->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff435968));
            box->setColour(juce::ComboBox::textColourId,juce::Colour(0xff92efff));
            box->setColour(juce::ComboBox::arrowColourId,juce::Colour(0xff92efff));
            addAndMakeVisible(*box);
        }
        key_.setComponentID("harmony-v2.key");scale_.setComponentID("harmony-v2.scale");
        preset_.setComponentID("harmony-v2.preset");
        for(int i=0;i<12;++i)key_.addItem(keys_[i],i+1);
        scale_.addItem("Major",1);scale_.addItem("Natural Minor",2);
        key_.onChange=[this]{if(available()&&key_.getSelectedId()>0)write(0,float(key_.getSelectedId()-1),true);};
        scale_.onChange=[this]{if(available()&&scale_.getSelectedId()>0)write(1,float(scale_.getSelectedId()-1),true);};
        preset_.onChange=[this]{recall(preset_.getSelectedId());};
        for(auto* b:{&ab_,&bypass_}){
            b->setLookAndFeel(&skin_);addAndMakeVisible(*b);
            b->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff0b141b));
            b->setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff24576a));
        }
        ab_.setButtonText("A / B");ab_.setComponentID("harmony-v2.ab");
        ab_.setTooltip("Store or swap comparison state");
        ab_.onClick=[this]{if(!available())return;auto current=fx_.values();
            if(other_) {const auto next=*other_;if(fx_.applyValues(next))other_=current;}
            else other_=current;
            ab_.setToggleState(other_.has_value(),juce::dontSendNotification);
        };
        bypass_.setButtonText("Bypass");bypass_.setComponentID("harmony-v2.bypass");
        bypass_.onClick=[this]{if(!available()||!writePower_||!readPower_)return;
            const auto s=readPower_();if(s.valid&&!s.rack&&!s.global)(void)writePower_(!s.slot);
        };
        for(std::size_t i=0;i<voice_.size();++i){
            auto& b=voice_[i];b.setLookAndFeel(&skin_);b.setComponentID("harmony-v2.voice-"+juce::String(int(i+1)));
            b.setButtonText("");b.setTitle(juce::String("Harmony voice ")+juce::String(int(i+1)));
            b.setTooltip("Enable harmony voices through this role");
            b.setColour(juce::TextButton::buttonColourId,juce::Colour(0xff0b141b));
            b.setColour(juce::TextButton::buttonOnColourId,juce::Colour(0xff226177));
            b.onClick=[this,i]{if(!available())return;const int n=int(fx_.values()[2]);
                write(2,float(n>=int(i+1)?i:i+1),true);};
            addAndMakeVisible(b);
        }
        refreshPresets();setSize(1040,612);refresh();startTimerHz(60);
    }
    ~HarmonyV2Editor() override {
        stopTimer();
        for(std::size_t i=0;i<dials_.size();++i){
            if(dragging_[i])fx_.parameter(dialIndices_[i]).endChangeGesture();
            dials_[i].setLookAndFeel(nullptr);
        }
        for(auto* box:{&preset_,&key_,&scale_})box->setLookAndFeel(nullptr);
        for(auto* b:{&ab_,&bypass_})b->setLookAndFeel(nullptr);
        for(auto& b:voice_)b.setLookAndFeel(nullptr);
    }
    bool artworkReady() const noexcept {return artworkReady_;}
    void bindHostAccess(std::function<bool()> access){access_=std::move(access);refresh();}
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
        preset_.setBounds(224,15,185,25);ab_.setBounds(424,15,66,25);
        key_.setBounds(716,15,55,25);scale_.setBounds(847,15,165,25);
        const std::array<juce::Rectangle<int>,8> bounds{{
            {28,121,174,174},{846,169,168,168},{64,460,82,82},{253,460,82,82},
            {711,460,82,82},{890,460,82,82},{416,490,112,30},{528,490,108,30}}};
        for(std::size_t i=0;i<dials_.size();++i)dials_[i].setBounds(bounds[i]);
        for(std::size_t i=0;i<voice_.size();++i)voice_[i].setBounds(484+143*int(i),373,18,17);
        bypass_.setBounds(20,581,78,19);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff071219));
        if(back_.isValid())g.drawImageAt(back_,0,0);
        if(g.clipRegionIntersects(waveRegion_))paintWave(g);
        if(front_.isValid())g.drawImageAt(front_,0,0);
        text(g,"HARMONY",24,10,190,29,22.f,0xffe4edf1,juce::Justification::centredLeft,juce::Font::bold);
        g.setColour(juce::Colour(0xff52dcfa));g.fillRoundedRectangle(25.f,40.f,36.f,1.5f,.75f);
        text(g,"KEY",676,15,36,25,10.f);text(g,"SCALE",790,15,53,25,10.f);
        text(g,"HARMONY VOICES",281,78,210,22,13.f,0xffd3dfe8,juce::Justification::centredLeft,juce::Font::bold);
        text(g,juce::String(keys_[std::clamp(int(displayed_[0]),0,11)])+
            (displayed_[1]==0?" MAJOR":" MINOR"),688,78,96,22,10.f,0xff84b2c3);
        text(g,"PITCH",40,296,150,22,12.f);text(g,"FORMANT",855,337,150,22,12.f);
        const char* names[]={"INPUT","THIRD","FIFTH","LOWER THIRD"};
        for(int i=0;i<4;++i){
            const int x=262+143*i;
            g.setColour(juce::Colour(colours_[i]));g.fillRect(x-10,372,2,17);
            const bool enabled=i==0||displayed_[2]>=float(i);
            if(i<3){g.setColour(juce::Colour(0xff29414b));g.fillRect(x+108,366,1,29);}
            text(g,names[i],x,363,108,14,10.f,enabled?0xffb8cdd6:0xff63747d,juce::Justification::centredLeft);
            juce::String value="-- st";
            if(i==0)value=visual_.pitchHz>=65.f&&model_.lanes()[0].level>.012f?
                juce::String(fixedDial(visual_.pitchHz,0).c_str())+" Hz":"-- Hz";
            else if(!enabled)value="OFF";
            else if(visual_.ratios[std::size_t(i-1)]>0.f&&model_.lanes()[std::size_t(i)].level>.012f){
                const auto st=12.f*std::log2(visual_.ratios[std::size_t(i-1)]);
                value=juce::String(st>=0.f?"+":"")+juce::String(fixedDial(st,1).c_str())+" st";
            }
            text(g,value,x,378,103,20,14.f,enabled?0xffe2eef2:0xff74858d,juce::Justification::centredLeft);
        }
        text(g,"Drive",59,539,92,17,12.f);text(g,"Widener",248,539,92,17,12.f);
        text(g,"Mix",706,539,92,17,12.f);text(g,"Output Gain",885,539,92,17,12.f);
        text(g,"FILTERS",476,460,120,21,11.f);
        // One shared passband rail; native positions are authoritative.
        const auto hp=dials_[6].getX()+dials_[6].getPositionOfValue(dials_[6].getValue());
        const auto lp=dials_[7].getX()+dials_[7].getPositionOfValue(dials_[7].getValue());
        g.setColour(juce::Colour(0xff080f14));g.fillRoundedRectangle(416.f,502.f,220.f,7.f,3.5f);
        g.setColour(juce::Colour(0xff51626b));g.drawRoundedRectangle(416.f,502.f,220.f,7.f,3.5f,.8f);
        g.setColour(juce::Colour(0xff48d3e9));g.drawLine(hp,505.f,lp,505.f,2.4f);
        text(g,frequency(displayed_[7]),416,522,95,18,12.f,0xffbcecf7);
        text(g,frequency(displayed_[8]),563,522,95,18,12.f,0xffbcecf7);
        text(g,"HP",416,539,95,14,9.f);text(g,"LP",563,539,95,14,9.f);
        text(g,"OUTPUT",764,579,65,20,9.f);
        const float maximum=std::max(output_[0],output_[1]);
        for(int channel=0;channel<2;++channel)for(int segment=0;segment<20;++segment){
            const float db=20.f*std::log10(std::max(1.e-5f,output_[std::size_t(channel)]));
            const bool on=segment<float(20)*std::clamp((db+48.f)/48.f,0.f,1.f);
            g.setColour(juce::Colour(on?0xff42cce9:0xff263b49));
            g.fillRect(838.f+6.2f*float(segment),585.f+8.f*float(channel),4.7f,4.f);
        }
        text(g,maximum>.0001f?juce::String(20.f*std::log10(maximum),1)+" dB":"-- dB",966,579,65,21,10.f,0xffb5e8f5);
        if(!artworkReady_)text(g,"Artwork unavailable",300,420,440,20,12.f,0xffe6a65b);
    }
private:
    friend struct HarmonyV2EditorVisualProbe;
    static juce::Image loadImage(const char* name){
        int bytes=0;const auto* p=BinaryData::getNamedResource(name,bytes);
        return p&&bytes>0?juce::ImageFileFormat::loadFrom(p,static_cast<std::size_t>(bytes)):juce::Image{};
    }
    static void drawImage(juce::Graphics& g,const juce::Image& image,juce::Rectangle<float> r){
        if(image.isValid())g.drawImage(image,r,juce::RectanglePlacement::stretchToFit);
    }
    static void text(juce::Graphics& g,const juce::String& s,int x,int y,int w,int h,float size,
                     std::uint32_t colour=0xffc4d0d8,juce::Justification align=juce::Justification::centred,int style=juce::Font::plain){
        g.setColour(juce::Colour(colour));g.setFont(juce::Font(juce::FontOptions(size,style)));
        g.drawFittedText(s,x,y,w,h,align,1);
    }
    static juce::String frequency(float hz){
        return hz>=1000.f?juce::String(hz/1000.f,1)+" kHz":juce::String(hz,0)+" Hz";
    }
    // Fixed LCD apertures, larger digits and narrow decimal/minus glyphs.
    static void digital(juce::Graphics& g,const std::string& digits,const juce::String& unit,
                        juce::Rectangle<float> r,bool big) {
        const float h=big?21.f:12.f,w=h*.52f,spacing=big?2.6f:1.4f;
        const auto panel=r.withSizeKeepingCentre(big?78.f:43.f,big?42.f:27.f);
        g.setColour(juce::Colour(0xff060e13));g.fillRoundedRectangle(panel,3.f);
        g.setColour(juce::Colour(0xff6b8088));g.drawRoundedRectangle(panel,3.f,.9f);
        g.setColour(juce::Colour(0xff20373f));g.drawRoundedRectangle(panel.reduced(2.f),2.f,.65f);
        constexpr unsigned masks[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
        const auto width=[&](char c){return c=='.'?w*.30f:c=='-'?w*.65f:w;};
        float total=0.f;for(char c:digits)total+=width(c)+spacing;total-=spacing;
        float x=panel.getCentreX()-total*.5f,y=panel.getY()+(big?5.f:4.f);
        const float thickness=big?2.f:1.4f;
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
        text(g,unit,int(panel.getX()),int(y+h+2.f),int(panel.getWidth()),big?11:8,big?10.f:8.f,0xff9ac8d4);
    }
    struct Skin final:juce::LookAndFeel_V4 {
        juce::Image largePitch,largeFormant,compactKnob,brushedCap;
        juce::Font getComboBoxFont(juce::ComboBox&) override{return juce::Font(juce::FontOptions(11.f));}
        juce::Font getTextButtonFont(juce::TextButton&,int) override{return juce::Font(juce::FontOptions(11.f));}
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour& background,
                                  bool over,bool down) override {
            if(!b.getComponentID().startsWith("harmony-v2.voice-")){
                juce::LookAndFeel_V4::drawButtonBackground(g,b,background,over,down);return;
            }
            const auto r=b.getLocalBounds().toFloat().reduced(.5f);
            g.setColour(juce::Colour(down?0xff163d49:over?0xff18313c:0xff0b161d));g.fillRoundedRectangle(r,3.f);
            g.setColour(juce::Colour(0xff526b78));g.drawRoundedRectangle(r,3.f,.8f);
            const bool on=b.getToggleState()&&b.isEnabled();
            const auto lamp=r.withSizeKeepingCentre(6.f,6.f);
            if(on){g.setColour(juce::Colour(0xff46e1f6).withAlpha(.22f));g.fillEllipse(lamp.expanded(2.f));}
            g.setColour(juce::Colour(on?0xff83edfb:0xff283e49));g.fillEllipse(lamp);
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float position,
                             float,float,juce::Slider& s) override {
            const auto r=juce::Rectangle<float>(float(x),float(y),float(w),float(h));
            const auto& im=s.getName()=="pitch"?largePitch:s.getName()=="formant"?largeFormant:compactKnob;
            drawImage(g,im,r);
            // Reuse the actual accepted SonKu brushed-steel PNG cap; keep
            // Harmony's shadowed chassis/socket and the recessed LED groove.
            const float d=std::min(r.getWidth(),r.getHeight());
            drawImage(g,brushedCap,r.withSizeKeepingCentre(d*.72f,d*.72f));
            const auto centre=r.getCentre();const float radius=d*.387f;
            constexpr float a=-2.35f,b=2.35f;
            const float angle=a+(b-a)*position;
            const float stroke=w>100?4.8f:3.1f;
            juce::Path track;track.addCentredArc(centre.x,centre.y,radius,radius,0,a,b,true);
            g.setColour(juce::Colour(0xff091218));g.strokePath(track,juce::PathStrokeType(stroke+2.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            if(position>.0001f){
                juce::Path arc;arc.addCentredArc(centre.x,centre.y,radius,radius,0,a,angle,true);
                g.setColour(juce::Colour(0xff29cbe6).withAlpha(.20f));
                g.strokePath(arc,juce::PathStrokeType(stroke+3.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                g.setColour(juce::Colour(0xff56e8fb));
                g.strokePath(arc,juce::PathStrokeType(stroke,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            }
            const auto name=s.getName();const bool pitch=name=="pitch",output=name=="output";
            digital(g,fixedDial(s.getValue()*(pitch||output?1.:100.),pitch||output?1:0),
                pitch?"st":output?"dB":"%",r,w>100);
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
    void buildArtwork(){
        const auto lcd=loadImage("hv2_lcd_png");
        // Figma image fill is 314x185 but its approved canvas slot is 1040x612.
        // Resample the static backplane ONCE, not at 60 Hz or at source pixel size.
        if(lcd.isValid()){
            back_=juce::Image(juce::Image::ARGB,1040,612,true);
            juce::Graphics bg(back_);
            drawImage(bg,lcd,{0,0,1040,612});
        }
        front_=juce::Image(juce::Image::ARGB,1040,612,true);
        juce::Graphics g(front_);
        const auto left=loadImage("hv2_cheek_left_png"),right=loadImage("hv2_cheek_right_png"),
            lower=loadImage("hv2_lower_panel_png"),rails=loadImage("hv2_header_footer_png");
        // Restore high-resolution SonKu graphite grain on the original alpha
        // silhouettes, composited only once at editor creation.
        const auto graphite=loadImage("hv2_brushed_graphite_jpg");
        const auto metal=[&](const juce::Image& mask,juce::Rectangle<float> bounds){
            drawImage(g,mask,bounds);
            if(graphite.isValid()&&mask.isValid()){
                juce::Graphics::ScopedSaveState state(g);
                g.setTiledImageFill(graphite,0,0,.55f);
                g.drawImage(mask,bounds,juce::RectanglePlacement::stretchToFit,true);
            }
        };
        metal(left,{6,50,272,394});metal(right,{799,50,235,394});
        metal(lower,{7,444,1026,127});drawImage(g,rails,{0,0,1040,612});
        artworkReady_=back_.isValid()&&left.isValid()&&right.isValid()&&lower.isValid()&&rails.isValid()&&
            skin_.largePitch.isValid()&&skin_.largeFormant.isValid()&&skin_.compactKnob.isValid()&&skin_.brushedCap.isValid()&&graphite.isValid();
        // Avoid baked example controls and duplicate chrome.
        g.setColour(juce::Colour(0xff627580).withAlpha(.24f));
        for(const int x:{202,385,667,839})g.drawVerticalLine(x,468.f,550.f);
    }
    void paintWave(juce::Graphics& g){
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(waveRegion_);
        // Explicit idle baseline, not an example sinusoid or blank LCD.
        if(!model_.active()){g.setColour(juce::Colour(0xff39636e));g.drawHorizontalLine(230,133.f,913.f);}
        for(int i=3;i>=0;--i){
            const auto lane=std::size_t(i);const auto& model=model_.lanes()[lane];
            if(model.level<.012f)continue;
            juce::Path path;
            for(std::size_t point=0;point<HarmonyWaveformModel::points;++point){
                const float t=float(point)/float(HarmonyWaveformModel::points-1);
                const float x=133.f+780.f*t,y=230.f+105.f*std::clamp(model_.y(lane,point)*(lane==0?1.f:1.24f),-1.f,1.f);
                if(point==0)path.startNewSubPath(x,y);else path.lineTo(x,y);
            }
            const float opacity=std::min(1.f,(model.level-.012f)*1.55f);
            const auto c=juce::Colour(colours_[lane]);
            const auto core=juce::Colour(cores_[lane]);
            juce::ColourGradient gradient(c.withAlpha(0.f),133.f,230.f,c.withAlpha(0.f),913.f,230.f,false);
            gradient.addColour(.14,c.withAlpha(.47f*opacity));
            gradient.addColour(.43,c.withAlpha(opacity));
            gradient.addColour(.64,c.withAlpha(.97f*opacity));
            gradient.addColour(.89,c.withAlpha(.47f*opacity));
            juce::ColourGradient halo(c.withAlpha(0.f),133.f,230.f,c.withAlpha(0.f),913.f,230.f,false);
            halo.addColour(.24,c.withAlpha(.12f*opacity));halo.addColour(.50,c.withAlpha(.24f*opacity));halo.addColour(.76,c.withAlpha(.12f*opacity));
            g.setGradientFill(halo);g.strokePath(path,juce::PathStrokeType(7.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            g.setGradientFill(gradient);g.strokePath(path,juce::PathStrokeType(2.9f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
            juce::ColourGradient shine(core.withAlpha(0.f),133.f,230.f,core.withAlpha(0.f),913.f,230.f,false);
            shine.addColour(.14,core.withAlpha(.30f*opacity));shine.addColour(.50,core.withAlpha(.86f*opacity));shine.addColour(.86,core.withAlpha(.30f*opacity));
            g.setGradientFill(shine);
            g.strokePath(path,juce::PathStrokeType(1.45f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
    }
    bool available() const {return access_&&access_()&&artworkReady_;}
    void write(std::size_t i,float value,bool complete){
        if(!available())return;
        auto& p=fx_.parameter(i);
        if(complete)p.beginChangeGesture();
        p.setValueNotifyingHost(p.convertTo0to1(value));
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
    void refresh(){
        const bool ok=available();
        const auto v=fx_.values();
        const bool changed=v!=displayed_;displayed_=v;
        for(std::size_t i=0;i<dials_.size();++i){
            dials_[i].setEnabled(ok);
            if(!dragging_[i])dials_[i].setValue(v[dialIndices_[i]],juce::dontSendNotification);
        }
        key_.setEnabled(ok);scale_.setEnabled(ok);preset_.setEnabled(ok);ab_.setEnabled(ok);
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
            voice_[i].setEnabled(ok);voice_[i].setToggleState(v[2]>=float(i+1),juce::dontSendNotification);
        }
        const auto power=readPower_?readPower_():HostPower{};
        bypass_.setEnabled(ok&&power.valid&&!power.rack&&!power.global&&bool(writePower_));
        bypass_.setButtonText(power.global?"GLOBAL OFF":power.rack?"RACK OFF":power.valid?"Bypass":"Offline");
        bypass_.setToggleState(power.slot||power.rack||power.global,juce::dontSendNotification);
        if(changed)repaint();
    }
    void timerCallback() override {
        if(!isShowing()){model_.reset();visual_={};output_={};lastFrameMs_=lastTickMs_=0;return;}
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto dt=lastTickMs_>0?(now-lastTickMs_)*.001:1./60.;lastTickMs_=now;
        HarmonyV2Processor::VisualSnapshot next;
        if(fx_.readVisual(next)&&next.sequence!=visual_.sequence){visual_=next;lastFrameMs_=now;}
        const auto power=readPower_?readPower_():HostPower{};
        const bool fresh=available()&&power.valid&&!power.slot&&!power.rack&&!power.global&&
            lastFrameMs_>0&&now-lastFrameMs_<200.;
        advancePresentation(fresh,dt);
        if(++refreshDivider_==3){refreshDivider_=0;refresh();}
    }
    void advancePresentation(bool fresh,double dt){
        const auto oldLanes=model_.lanes();const auto oldOutput=output_;
        model_.advance(visual_.stems,visual_.ratios,visual_.pitchHz,fresh,dt);
        for(std::size_t i=0;i<output_.size();++i){
            const float target=fresh?visual_.output[i]:0.f;
            output_[i]+=(target-output_[i])*static_cast<float>(-std::expm1(-std::clamp(dt,0.,.1)/(target>output_[i]?.034:.145)));
            if(target==0.f&&output_[i]<.0001f)output_[i]=0.f;
        }
        bool waveChanged=false;
        for(std::size_t i=0;i<oldLanes.size();++i){
            const auto& a=oldLanes[i];const auto& b=model_.lanes()[i];
            waveChanged|=(a.level>=.012f||b.level>=.012f)&&(a.level!=b.level||a.cycles!=b.cycles||a.phase!=b.phase);
        }
        if(waveChanged)repaint(waveRegion_);
        if(waveChanged)repaint(250,359,555,43);
        if(oldOutput!=output_)repaint(765,579,270,23);
    }
    // Exact Figma waveform horizontal extent; cheek PNGs are painted above it.
    inline static const juce::Rectangle<int> waveRegion_{133,105,781,250};
    static constexpr std::array<std::size_t,8> dialIndices_{{3,4,5,6,9,10,7,8}};
    static constexpr const char* keys_[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    static constexpr std::array<std::uint32_t,4> colours_{{0xffacf4ff,0xff02dffb,0xff00aada,0xff07858c}};
    static constexpr std::array<std::uint32_t,4> cores_{{0xfff7ffff,0xffbaffff,0xff6de8fc,0xff54dbdc}};
    HarmonyV2Processor& fx_;
    Skin skin_;
    juce::Image back_,front_;
    std::array<juce::Slider,8> dials_{};
    std::array<bool,8> dragging_{};
    std::array<juce::TextButton,3> voice_{};
    juce::ComboBox preset_,key_,scale_;juce::TextButton ab_,bypass_;
    std::function<bool()> access_;std::function<bool(bool)> writePower_;std::function<HostPower()> readPower_;
    std::function<std::vector<UserPreset>()> listPresets_;std::function<juce::String(const juce::String&)> savePreset_;
    std::function<std::optional<Values>(const juce::String&)> recallPreset_;
    std::vector<UserPreset> user_;juce::String userSelected_;Values userSound_{},displayed_=defaultValues();
    std::optional<Values> other_;
    HarmonyWaveformModel model_;HarmonyV2Processor::VisualSnapshot visual_{};
    std::array<float,2> output_{};double lastFrameMs_=0,lastTickMs_=0;
    int refreshDivider_=0;bool artworkReady_=false;
};
inline juce::AudioProcessorEditor* HarmonyV2Processor::createEditor(){
    auto editor=std::make_unique<HarmonyV2Editor>(*this);
    return editor->artworkReady()?editor.release():nullptr;
}
}
