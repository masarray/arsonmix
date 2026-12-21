// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "LimiterProcessor.h"
#include "../lms/LimiterDeliveryPalette.h"
#include "../../src/ArSonFloatingCloseButton.h"
#include "../../src/NativeTitaniumFxControls.h"
#include "../../src/NativeBuiltInFxBypassOverlay.h"
#include "../../src/native_mixer/NativeSvgMenu.h"
#include "../../src/native_mixer/NativeMixerMeterArtwork.h"
#include "../../src/MixerLedMeterPolicy.h"
#include <NativeLimiterArtwork.h>
#include <functional>

namespace armix::builtin_fx {
// Browser-free presentation of the same LimiterProcessor. It neither owns a
// second DSP nor drains the settings mailbox at audio rate. The processor's
// CONTROL timer settles its own commands even after the window is closed.
class LimiterNativeEditor final : public juce::AudioProcessorEditor,private juce::Timer {
    using P=LimiterProcessor;
    using Bypass=armix::ui::BuiltInFxBypass;
    using Lamp=armix::ui::titanium_fx::KnobLamp;
public:
    struct UserPreset {juce::String id,name;};
    struct Host {
        std::function<bool()> retained,canEdit;
        std::function<Bypass()> bypass;
        std::function<void()> toggle;
        juce::String channel;
        std::shared_ptr<P::Analysis> analysis;
        std::function<std::vector<UserPreset>()> list;
        std::function<bool(const juce::String&)> save;
        std::function<std::optional<P::Settings>(const juce::String&)> load;
    };
    explicit LimiterNativeEditor(P& p):AudioProcessorEditor(p),processor(p){
        setOpaque(true);setResizable(true,false);setResizeLimits(590,427,1000,670);
        for(unsigned i=0;i<dials.size();++i){
            auto& d=dials[i];d.setComponentID(ids[i]);d.setTitle(names[i]);d.setName(names[i]);
            d.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            d.setRotaryParameters(float(juce::MathConstants<double>::pi*1.25),float(juce::MathConstants<double>::pi*2.75),true);
            d.setBufferedToImage(true); // Meter repaints must not rerasterize the knob lamp.
            d.setLookAndFeel(&look);d.setTextBoxStyle(juce::Slider::TextBoxBelow,false,78,22);
            d.setRange(lo[i],hi[i],i==3?1.:.1);d.setNumDecimalPlacesToDisplay(i==3?0:1);
            d.setTextValueSuffix(i==0?" dB":i==3?" ms":" dBFS");d.setWantsKeyboardFocus(true);
            d.onDragStart=[this,i]{dragging[i]=true;};
            d.onDragEnd=[this,i]{dragging[i]=false;sync();};
            d.onValueChange=[this,i]{edit(i,dials[i].getValue());};addAndMakeVisible(d);
        }
        for(auto* b:{&preset,&natural,&punch,&smooth,&automatic,&delivery,&lock,&pin,&reset,&advanced,&savePreset,&cancelPreset,&saveAs,&morePresets}){
            b->setLookAndFeel(&look);b->setWantsKeyboardFocus(true);addAndMakeVisible(*b);
        }
        addAndMakeVisible(power);
        for(auto* b:{&natural,&punch,&smooth,&automatic,&lock,&pin,&advanced})b->setToggleable(true);
        automatic.setComponentID("limiter.auto");lock.setComponentID("limiter.output-lock");pin.setComponentID("limiter.analysis.pin");
        reset.setComponentID("limiter.analysis.reset");preset.setComponentID("limiter.preset");delivery.setComponentID("limiter.delivery");
        power.setComponentID("limiter.power");close.setComponentID("limiter.close");advanced.setComponentID("limiter.advanced");
        saveAs.setComponentID("limiter.save-as");morePresets.setComponentID("limiter.more");
        natural.setComponentID("limiter.natural");punch.setComponentID("limiter.punch");smooth.setComponentID("limiter.smooth");
        natural.onClick=[this]{style(0);};punch.onClick=[this]{style(1);};smooth.onClick=[this]{style(2);};
        preset.onClick=[this]{menu(preset,true);};delivery.onClick=[this]{menu(delivery,false);};
        saveAs.setTitle("Save accepted Limiter settings as preset");saveAs.onClick=[this]{if(available())showPresetSave(true);};
        morePresets.setTitle("More Limiter preset actions");morePresets.onClick=[this]{menu(morePresets,true);};
        automatic.setButtonText("Auto Release");
        automatic.onClick=[this]{auto v=processor.desired().settings;v.autoRelease=!v.autoRelease;submit(v,false);};
        lock.onClick=[this]{auto d=processor.delivery();d.outputLock=!d.outputLock;setDelivery(d);};
        pin.onClick=[this]{if(available()){if(!processor.pinAnalysis(!processor.pinned()))message="Analysis unavailable";sync();}};
        reset.onClick=[this]{if(available()){(void)processor.resetAnalysis();processor.beginMeterHistory();clearHistory();sync();}};
        advanced.onClick=[this]{
            const int base=getHeight()-(expanded?advancedHeight:0);expanded=!expanded;
            advanced.setToggleState(expanded,juce::dontSendNotification);
            setSize(getWidth(),base+(expanded?advancedHeight:0));sync();resized();repaint();
        };
        power.onClick=[this]{if(available()&&host.toggle)host.toggle();};
        customLufs.setComponentID("limiter.target-lufs");customTp.setComponentID("limiter.target-dbtp");
        setTargetControl(customLufs,-36,-6,"Target LUFS");
        setTargetControl(customTp,-6,0,"Target dBTP");
        customLufs.onValueChange=[this]{if(!syncing){auto d=processor.delivery();d.customLufs=float(customLufs.getValue());setDelivery(d);}};
        customTp.onValueChange=[this]{if(!syncing){auto d=processor.delivery();d.customDbtp=float(customTp.getValue());setDelivery(d);}};
        close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
        addAndMakeVisible(close);
        presetName.setComponentID("limiter.preset-name");presetName.setTitle("Limiter preset name");
        presetName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff12262f));
        presetName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffd7efea));
        presetName.setInputRestrictions(60);addChildComponent(presetName);
        savePreset.onClick=[this]{commitPresetName();};cancelPreset.onClick=[this]{showPresetSave(false);};
        presetName.onReturnKey=[this]{commitPresetName();};presetName.onEscapeKey=[this]{showPresetSave(false);};
        showPresetSave(false);setSize(704,467);sync();
    }
    ~LimiterNativeEditor()override{
        setHostVisible(false);
        for(auto& d:dials)d.setLookAndFeel(nullptr);
        for(auto* d:{&customLufs,&customTp})d->setLookAndFeel(nullptr);
        for(auto* b:{&preset,&natural,&punch,&smooth,&automatic,&delivery,&lock,&pin,&reset,&advanced,&savePreset,&cancelPreset,&saveAs,&morePresets})
            b->setLookAndFeel(nullptr);
    }
    void bindHost(Host h){host=std::move(h);lastControls.reset();refreshHostState();repaint(0,0,getWidth(),top);}
    void refreshHostState(){sync();}
    void setHostVisible(bool showing){
        if(showing==active)return;
        active=showing;
        if(active){
            clearHistory();
            if(retained()){
                processor.bindAnalysis(host.analysis);
                if(host.analysis){processor.openAnalysis();processor.beginMeterHistory();}
            }
            sync();startTimerHz(25);
        }else{stopTimer();dragging.fill(false);continuousEdit=false;processor.endMeterHistory();processor.closeAnalysis();}
    }
    bool choosePreset(unsigned i){
        if(!available()||processor.pending())return false;
        return didSubmit(processor.selectPreset(i));
    }
    bool chooseTarget(int i){auto d=processor.delivery();d.profile=i;return setDelivery(d);}
    bool chooseUserPreset(const juce::String& id){
        if(!available()||processor.pending()||!host.load)return false;
        auto values=host.load(id);
        if(!values)return false;
        if(processor.delivery().outputLock){
            const auto accepted=processor.accepted().settings;
            values->gainDb=accepted.gainDb;values->ceilingDb=accepted.ceilingDb;
        }
        return didSubmit(processor.submit({*values,-1},false));
    }
    void paint(juce::Graphics& g)override{
        auto b=getLocalBounds();
        g.fillAll(juce::Colour(0xff141a1d));
        g.drawImage(art().metal,b.toFloat(),juce::RectanglePlacement::stretchToFit);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x6b1d242a),b.getTopLeft().toFloat(),
            juce::Colour(0x9413191d),b.getBottomLeft().toFloat(),false));g.fillRect(b);
        g.setColour(juce::Colour(0x87708089));g.drawRoundedRectangle(b.toFloat().reduced(.5f),7.f,1);
        const auto header=captionBand();
        if(g.clipRegionIntersects(header)){
            captionLabel(g,"LIMITER",header.withTrimmedLeft(11).withWidth(77),15.f,0xffdcebe8,
                         juce::Justification::centredLeft);
            const auto channel=header.withTrimmedLeft(92).withRight(preset.getX()-6);
            if(channel.getWidth()>=28)
                captionLabel(g,host.channel,channel,9.f,0xffaebfc6,juce::Justification::centredLeft);
        }
        auto panel=plotBounds(); const auto pane=panels();
        const auto chart=panel.reduced(10,6).withTrimmedTop(20).withTrimmedBottom(32).withTrimmedRight(24);
        if(g.clipRegionIntersects(panel)){
            plotFace(g,panel);if(g.clipRegionIntersects(chart))drawPlot(g,chart);
            const std::array<int,5> marks{0,-12,-24,-48,-60};
            for(int db:marks){
                const int y=chart.getY()+chart.getHeight()*(-db)/60;
                label(g,juce::String(db),{chart.getRight()+2,y-5,21,10},8.f,0xff9fb5bd,juce::Justification::centredLeft);
            }
            for(int sec=3;sec>=0;--sec){
                const int x=chart.getX()+(3-sec)*(chart.getWidth()-20)/3;
                label(g,sec?juce::String(-sec)+"s":juce::String("now"),{x,chart.getBottom()+2,24,12},
                    8.f,0xff9db1b9,juce::Justification::centredLeft);
            }
            const auto plotHead=panel.withTrimmedLeft(12).withHeight(23);
            label(g,"DRIVEN",plotHead.withWidth(66),9.f,0xff7599a9);
            label(g,"LIMITED",plotHead.withTrimmedLeft(70).withWidth(72),9.f,0xff82e1d2);
            label(g,"GAIN REDUCTION",plotHead.withTrimmedLeft(146).withWidth(110),9.f,0xffe6aa72);
            label(g,"MAX GR  "+reading(maxGr,maxGr>0)+" dB",
                  panel.withTrimmedTop(panel.getHeight()-29).withTrimmedLeft(12).withWidth(99),
                  10.f,0xffe6aa72,juce::Justification::centredLeft);

        }
        if(g.clipRegionIntersects(pane.deck)){
            const auto tray=pane.deck.toFloat();
            g.setColour(juce::Colour(0xe305090c));g.fillRoundedRectangle(tray.translated(0.f,2.f),5.f);
            auto satin=juce::ColourGradient(juce::Colour(0xff4c5860),tray.getTopLeft(),
                juce::Colour(0xff222b31),tray.getBottomLeft(),false);
            satin.addColour(.15,juce::Colour(0xff343e45));g.setGradientFill(satin);g.fillRoundedRectangle(tray,5.f);
            g.setColour(juce::Colour(0x597a8a91));g.drawRoundedRectangle(tray.reduced(.5f),4.5f,1.f);
            for(unsigned i=0;i<dials.size();++i){
                auto r=dials[i].getBounds();
                label(g,names[i],r.withY(r.getY()-13).withHeight(13),10.f,i==1?0xffeec197:0xffc2d7dd);
            }

        }
        if(g.clipRegionIntersects(pane.right))paintMeterBox(g,pane.right);
        if(g.clipRegionIntersects(pane.readouts)){
            auto row=pane.readouts;
            constexpr int gap=9;
            const auto height=(row.getHeight()-2*gap)/3;
            const auto t=processor.target();
            metric(g,row.removeFromTop(height),"SHORT TERM / LUFS",analysis.shortTerm,analysis.shortTermValid,
                   armix::lms::limiterDeliveryInk(analysis.shortTerm,analysis.shortTermValid,t.lufs,false));
            row.removeFromTop(gap);
            metric(g,row.removeFromTop(height),"INTEGRATED / LUFS",analysis.integrated,analysis.integratedValid,
                   armix::lms::limiterDeliveryInk(analysis.integrated,analysis.integratedValid,t.lufs,false));
            row.removeFromTop(gap);
            metric(g,row,"TRUE PEAK / dBTP",analysis.windowPeak,analysis.windowPeakValid,
                   armix::lms::limiterDeliveryInk(analysis.windowPeak,analysis.windowPeakValid,t.dbtp,true));
        }
        if(g.clipRegionIntersects(pane.status))
            label(g,statusText(),pane.status.withTrimmedLeft(163),10.f,0xffa4bcc4,juce::Justification::centredLeft);
        if(expanded&&g.clipRegionIntersects(pane.options)){
            auto option=pane.options;
            const auto dst=processor.target();
            label(g,"DELIVERY TARGET / ADVISORY",option.withHeight(18).withWidth(173),9.f,0xffb4cbd1);
            label(g,reading(dst.lufs-1.0,true)+" to "+reading(dst.lufs+1.0,true)+" LUFS / "+reading(dst.dbtp,true)+" dBTP",
                  option.withTrimmedTop(20).withTrimmedLeft(177).withWidth(154).withHeight(23),10.f,0xffa7d9d3);
            const char* states[]{"Analysis unavailable","Warming","Measuring","Analysis stale","Analysis gap"};
            label(g,states[static_cast<unsigned>(analysis.state)],option.withTrimmedTop(47).withTrimmedLeft(345).withHeight(23),9.f,0xffb6c8cd);
            auto cards=option.withTrimmedTop(option.getHeight()-41).withTrimmedRight(3);
            const int cw=cards.getWidth()/3;
            metric(g,cards.removeFromLeft(cw),"M LUFS",analysis.momentary,analysis.momentaryValid);
            metric(g,cards.removeFromLeft(cw),"LRA LU",analysis.lra,analysis.lraValid);
            metric(g,cards,"MAX TP",analysis.truePeak,analysis.truePeakValid);
        }
    }
    void paintOverChildren(juce::Graphics& g)override{armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),top,bypass);}
    void resized()override{
        constexpr int key=armix::ui::FloatingCloseButton::extent;
        auto head=captionBand().reduced(9,0);
        close.setBounds(head.removeFromRight(key));
        head.removeFromRight(4);power.setBounds(head.removeFromRight(key));
        head.removeFromRight(8);
        smooth.setBounds(head.removeFromRight(56));head.removeFromRight(3);
        punch.setBounds(head.removeFromRight(52));head.removeFromRight(3);
        natural.setBounds(head.removeFromRight(56));head.removeFromRight(5);
        const auto prelude=std::clamp(getWidth()-572,112,132);
        auto presets=head.withTrimmedLeft(prelude-9).withSizeKeepingCentre(std::max(0,head.getWidth()-prelude+9),key);
        preset.setBounds(presets.removeFromLeft(std::min(144,std::max(95,presets.getWidth()-109))).withTrimmedRight(3));
        saveAs.setBounds(presets.removeFromLeft(77).withTrimmedRight(4));
        morePresets.setBounds(presets.removeFromLeft(28));
        auto save=getLocalBounds().withTrimmedTop(top+18).removeFromTop(30).withSizeKeepingCentre(std::min(385,getWidth()-30),29);
        cancelPreset.setBounds(save.removeFromRight(67));savePreset.setBounds(save.removeFromRight(60));
        presetName.setBounds(save.reduced(1));
        const auto plot=plotBounds();
        reset.setBounds(plot.withTrimmedTop(plot.getHeight()-29).withTrimmedLeft(115).withWidth(53).withHeight(24));
        auto pane=panels();
        prepareMeterBox(pane.right.getWidth(),pane.right.getHeight());
        auto deck=pane.deck.reduced(8,3).withTrimmedTop(15);
        deck=deck.withSizeKeepingCentre(std::min(440,deck.getWidth()),deck.getHeight());
        for(unsigned i=0;i<dials.size();++i){
            auto cell=deck.removeFromLeft(deck.getWidth()/int(dials.size()-i));
            const int kw=std::min(96,cell.getWidth()-4);
            dials[i].setBounds(cell.withSizeKeepingCentre(kw,std::min(108,cell.getHeight())));
        }
        const auto release=dials.back().getBounds();
        automatic.setBounds(release.withSizeKeepingCentre(102,reset.getHeight()).withY(reset.getY()).translated(-5,0));
        advanced.setBounds(pane.status.withWidth(154).withSizeKeepingCentre(154,28));
        auto option=pane.options;
        delivery.setBounds(option.withTrimmedTop(20).withWidth(170).withHeight(23));
        customLufs.setBounds(option.withTrimmedTop(20).withTrimmedLeft(332).withWidth(72).withHeight(23));
        customTp.setBounds(option.withTrimmedTop(20).withTrimmedLeft(412).withWidth(72).withHeight(23));
        lock.setBounds(option.withTrimmedTop(48).withWidth(226).withHeight(23));
        pin.setBounds(option.withTrimmedTop(48).withTrimmedLeft(233).withWidth(109).withHeight(23));
    }
private:
    static constexpr int top=36,deckHeight=150,advancedHeight=128;
    static constexpr double historySeconds=3.;
    inline static constexpr std::array<const char*,4> ids{"limiter.gain","limiter.threshold","limiter.ceiling","limiter.release"};
    inline static constexpr std::array<const char*,4> names{"GAIN","THRESHOLD","CEILING","RELEASE"};
    inline static constexpr std::array<double,4> lo{-12,-19,-24,20},hi{18,11,0,1000};
    struct Art{juce::Image metal,cap;};
    static const Art& art(){
        using namespace NativeLimiterArtworkBinary;
        static const Art a{juce::ImageFileFormat::loadFrom(limiter_metal_jpg,limiter_metal_jpgSize),
            juce::ImageFileFormat::loadFrom(limiter_cap_png,limiter_cap_pngSize)};return a;
    }
    struct Areas{juce::Rectangle<int> left,right,deck,readouts,status,options;};
    Areas panels()const{
        auto b=getLocalBounds().reduced(getWidth()<680?10:14,0).withTrimmedTop(top+14).withTrimmedBottom(6);
        auto options=expanded?b.removeFromBottom(advancedHeight):juce::Rectangle<int>{};
        const auto status=b.removeFromBottom(30);b.removeFromBottom(8);
        auto lower=b.removeFromBottom(deckHeight);b.removeFromBottom(14);
        const int rightWidth=std::clamp(getWidth()*27/100,164,204);
        auto right=b.removeFromRight(rightWidth);b.removeFromRight(10);
        auto readouts=lower.removeFromRight(rightWidth);lower.removeFromRight(10);
        return {b,right,lower,readouts,status,options};
    }
    juce::Rectangle<int> plotBounds()const{return panels().left;}
    juce::Rectangle<int> captionBand()const{
        return getLocalBounds().removeFromTop(top).withSizeKeepingCentre(getWidth(),armix::ui::FloatingCloseButton::extent).translated(0,2);
    }
    static juce::Font face(float size){return armix::ui::EmbeddedInterLookAndFeel::font(size,true,true);}
    static juce::Font lcdFont(float size){
        using namespace NativeLimiterArtworkBinary;
        static const auto doto=juce::Typeface::createSystemTypefaceFor(limiter_doto_ttf,limiter_doto_ttfSize);
        return doto?juce::Font(juce::FontOptions(doto).withHeight(size)):face(size);
    }
    static void luminousNumber(juce::Graphics& g,const juce::String& value,juce::Rectangle<int> area,
                               float size,juce::Colour ink,bool glow=true,
                               juce::Justification align=juce::Justification::centred){
        if(area.isEmpty()||value.isEmpty())return;
        const auto r=area.toFloat();
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(lcdFont(size),value,r.getX(),r.getY(),r.getWidth(),r.getHeight(),align,1,.72f);
        juce::Path dots;
        glyphs.createPath(dots);
        if(dots.isEmpty())return;
        const auto alignInk=juce::AffineTransform::translation(0.f,r.getCentreY()-dots.getBounds().getCentreY());
        // One extra bounded outline pass, not a blur, added timer or DSP work.
        if(glow){
            g.setColour(ink.withMultipliedAlpha(.24f));
            g.strokePath(dots,juce::PathStrokeType(1.f,juce::PathStrokeType::curved),alignInk);
        }
        g.setColour(ink);g.fillPath(dots,alignInk);
    }
    static constexpr float rotorCapScale=1.22f,rotorCapOffset=0.f;
    static void captionLabel(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> bounds,
                             float size,juce::uint32 colour,juce::Justification align){
        if(bounds.isEmpty()||text.isEmpty())return;
        const auto b=bounds.toFloat();
        juce::GlyphArrangement shaped;
        shaped.addFittedText(face(size),text,b.getX(),b.getY(),b.getWidth(),b.getHeight(),align,1,.7f);
        // Align visible ink, not metrics from glyphs of different heights.
        juce::Path ink;
        shaped.createPath(ink);
        if(ink.isEmpty())return;
        g.setColour(juce::Colour(colour));
        g.fillPath(ink,juce::AffineTransform::translation(0.f,b.getCentreY()-ink.getBounds().getCentreY()));
    }
    static void label(juce::Graphics& g,juce::String text,juce::Rectangle<int> b,float size,juce::uint32 colour,
                      juce::Justification align=juce::Justification::centred){
        g.setColour(juce::Colour(colour));g.setFont(face(size));
        g.drawFittedText(text,b,align,1,.7f);
    }
    static void lcd(juce::Graphics& g,juce::Rectangle<int> b){
        g.setColour(juce::Colour(0xff050b0f));g.fillRoundedRectangle(b.toFloat(),4);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff13242c),b.getTopLeft().toFloat(),
            juce::Colour(0xff0a151b),b.getBottomRight().toFloat(),false));g.fillRoundedRectangle(b.toFloat().reduced(2),2);
    }
    // Figma 1030:12157, matte recessed glass used by the canonical plot and meter shell.
    static void plotFace(juce::Graphics& g,juce::Rectangle<int> bounds){
        const auto r=bounds.toFloat();
        g.setColour(juce::Colour(0x409db3bb));g.fillRoundedRectangle(r.translated(0.f,1.f),5.f);
        g.setColour(juce::Colour(0xff05090b));g.fillRoundedRectangle(r,5.f);
        const auto well=r.reduced(2.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0a171f),well.getTopLeft(),
            juce::Colour(0xff101e25),well.getBottomLeft(),false));
        g.fillRoundedRectangle(well,3.f);
    }
    struct Look final:juce::LookAndFeel_V4 {
        bool manualRelease=false;
        Look(){setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff0a1318));
            setColour(juce::Slider::textBoxOutlineColourId,juce::Colour(0xff24343c));
            setColour(juce::Slider::textBoxTextColourId,juce::Colour(0xffd7efea));}
        juce::Label* createSliderTextBox(juce::Slider& d)override{
            auto* l=juce::LookAndFeel_V4::createSliderTextBox(d);
            if(d.getComponentID().startsWith("limiter.")&&d.getSliderStyle()==juce::Slider::RotaryHorizontalVerticalDrag){
                l->setComponentID("limiter.lcd.value");
                l->setFont(lcdFont(13.f));
            }else l->setFont(face(12.f));
            return l;
        }
        void drawLabel(juce::Graphics& g,juce::Label& l)override{
            if(l.getComponentID()!="limiter.lcd.value"||l.isBeingEdited()){
                juce::LookAndFeel_V4::drawLabel(g,l);return;
            }
            const auto bounds=l.getLocalBounds();
            const auto glass=bounds.toFloat().reduced(.5f);
            g.setColour(l.findColour(juce::Label::backgroundColourId));g.fillRoundedRectangle(glass,2.f);
            g.setColour(l.findColour(juce::Label::outlineColourId));g.drawRoundedRectangle(glass,2.f,1.f);
            const auto ink=l.findColour(juce::Label::textColourId);
            luminousNumber(g,l.getText(),bounds.reduced(2,1),l.getFont().getHeight(),
                l.isEnabled()?ink:ink.withMultipliedAlpha(.52f),l.isEnabled(),l.getJustificationType());
        }
        static bool isCaptionButton(const juce::String& id){
            return id=="limiter.preset"||id=="limiter.save-as"||id=="limiter.more"||
                   id=="limiter.natural"||id=="limiter.punch"||id=="limiter.smooth";
        }
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool over,bool down)override{
            const auto id=b.getComponentID();
            const auto ink=juce::Colour(id=="limiter.auto"?0xff6fe7ba:id=="limiter.advanced"?0xff6ee5fd:0xff64cef1);
            const bool caption=isCaptionButton(id);
            const auto hit=b.getLocalBounds().toFloat();
            // Shared key face paints at 22 px tall here, matching the 24 px X/Power hitbox.
            const auto face=caption?hit.expanded(0.f,1.5f).translated(0.f,1.f):hit;
            if(caption||id=="limiter.auto"||id=="limiter.analysis.reset"||id=="limiter.advanced"){
                paintApprovedLens(g,hit,b.getToggleState(),id=="limiter.auto",b.isEnabled(),over,down,b.hasKeyboardFocus(false));
                return;
            }
            (void)armix::ui::titanium_fx::paintKey(g,face,ink,
                b.getToggleState(),b.isEnabled(),over,down,b.hasKeyboardFocus(false));
        }
        // Approved Neon V2 lens values. Keep the glow in the cap and draw
        // fixed local strokes instead of a per-paint blur image.
        static void paintApprovedLens(juce::Graphics& g,juce::Rectangle<float> hit,
                                     bool selected,bool aqua,bool enabled,bool hover,bool down,bool focused){
            hover&=enabled;down&=enabled;focused&=enabled;
            const bool lit=selected||down;
            const auto r=hit.reduced(.25f).translated(0.f,down?.5f:0.f);
            const auto mix=[&](juce::uint32 hex){const auto c=juce::Colour(hex);
                return enabled?c:c.withMultipliedSaturation(.42f).darker(.22f);};
            if(lit){
                const auto outer=mix(aqua?0xff00a6bbu:0xff0063e1u);
                const auto inner=mix(aqua?0xff006f7du:0xff003f96u);
                juce::ColourGradient optic(outer,r.getTopLeft(),outer,r.getTopRight(),false);
                optic.addColour(.18,mix(aqua?0xff007d8cu:0xff0047a9u));
                optic.addColour(.52,inner);optic.addColour(.82,mix(aqua?0xff007d8cu:0xff0047a9u));
                g.setGradientFill(optic);g.fillRoundedRectangle(r,4.4f);
                g.setColour(juce::Colour(0x443cf9ff));g.drawRoundedRectangle(r.reduced(1.35f),3.1f,2.f);
                g.setColour(juce::Colour(0xff3cf9ff));g.drawRoundedRectangle(r.reduced(.7f),3.7f,.6f);
            }else{
                g.setGradientFill(juce::ColourGradient(mix(hover?0xff4078b8u:0xff3466a2u),r.getTopLeft(),
                    mix(0xff142d4fu),r.getBottomLeft(),false));
                g.fillRoundedRectangle(r,4.4f);
                g.setColour(mix(focused?0xff90d5f2u:0xff6286adu));
                g.drawRoundedRectangle(r.reduced(.7f),3.7f,focused?1.f:.38f);
            }
        }
        void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool over,bool down)override{
            const auto bounds=b.getLocalBounds().reduced(4,1).translated(0,down?1:0);
            const juce::uint32 ink=!b.isEnabled()?0xff9ca6acu:b.getToggleState()||down?0xffb3f5e7u:over?0xfff3f9fau:0xffd2dce0u;
            if(isCaptionButton(b.getComponentID()))
                captionLabel(g,b.getButtonText(),bounds,10.f,ink,juce::Justification::centred);
            else label(g,b.getButtonText(),bounds,10.5f,ink);
        }
        void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float n,float a,float z,juce::Slider& s)override{
            const auto id=s.getComponentID();
            const auto colour=juce::Colour(id=="limiter.threshold"?0xffffb46d:id=="limiter.ceiling"?0xffff8aa0:
                id=="limiter.release"?0xff70dba9:0xff71e0f6);
            const float diameter=float(std::min({w,h,84}));
            const auto centre=juce::Point<float>{float(x)+float(w)*.5f,float(y)+float(h)*.5f};
            // Extra contact depth under the original PNG. The knob component
            // is buffered; there is no animated blur or meter-driven shadow.
            const auto foot=centre.translated(0.f,diameter*.23f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0x38020507),foot,
                juce::Colours::transparentBlack,foot.translated(diameter*.32f,0.f),true));
            g.fillEllipse(juce::Rectangle<float>{0.f,0.f,diameter*.61f,diameter*.23f}.withCentre(foot));
            g.setOpacity(1.f); // the shadow fill must not tint the photographed cap
            armix::ui::titanium_fx::paintKnob(g,x,y,w,h,n,a,z,colour,art().cap,
                id=="limiter.release"&&!manualRelease?Lamp::inactive:Lamp::bright,diameter,
                rotorCapScale,.48f,true,rotorCapOffset); // cap, arc and pointer share one optical axis
        }
    } look;
    struct Dial final:juce::Slider{
        bool automatic=false;
        juce::String getTextFromValue(double value)override{
            return automatic?juce::String("AUTO"):juce::Slider::getTextFromValue(value);
        }
    };
    P& processor;Host host;
    std::array<Dial,4> dials;
    juce::Slider customLufs,customTp;
    juce::TextButton preset{"Preset"},natural{"Natural"},punch{"Punch"},smooth{"Smooth"},automatic{"Auto"},
        delivery{"Balanced"},lock{"Lock gain & ceiling on preset recall"},pin{"Pin analysis"},reset{"Reset"},
        advanced{"Metering & options"},
        savePreset{"Save"},cancelPreset{"Cancel"},saveAs{"+ Save As"},
        morePresets{juce::String::fromUTF8("\xe2\x80\xa6")};
    juce::TextEditor presetName;
    armix::ui::FxCaptionPowerControl power{"Limiter power",armix::ui::FxCaptionPowerFace::limiterGreen};
    armix::ui::FloatingCloseButton close{"Close Limiter"};
    Bypass bypass=Bypass::none;
    std::array<P::Meter,256> history{};
    std::size_t write=0,count=0;
    double maxGr=0.;
    P::Meter presented;
    P::Analysis::Reading analysis;
    juce::String message;
    bool syncing=false,active=false,expanded=false,continuousEdit=false;
    std::array<bool,4> dragging{};
    juce::String paintedStatus;
    juce::String statusText()const{
        return juce::String(processor.getLatencySamples())+" SAMPLES   "+
            (message.isNotEmpty()?message:processor.timedOut()?"Waiting for audio":
                processor.pending()&&!continuousEdit?"Applying...":
                analysis.windowPeakValid&&analysis.windowPeak>0.0?"True peak above 0 dBTP / lower ceiling or gain":"");
    }
    void invalidateStatus(){
        auto value=statusText();
        if(value!=paintedStatus){paintedStatus=std::move(value);repaint(panels().status);}
    }
    struct ReadoutLane {
        armix::ui::meter::LaneState cells;
        int tenth=-960;
    };
    std::array<ReadoutLane,5> meterLanes{}; // IN L/R, shared GR, OUT L/R
    juce::Image meterDeck,levelRamp,levelGrille,reductionRamp,reductionGrille;
    int meterRows=0,ledY=0;
    std::array<int,5> ledX{};
    bool retained()const{return host.retained&&host.retained();}
    bool available()const{return retained()&&host.canEdit&&host.canEdit()&&processor.isReady();}
    static double gr(const P::Meter& m){return -20.*std::log10(std::clamp(double(m.minimumGain),.0000001,1.));}
    static double peak(double p){return p>0.?20.*std::log10(p):-60.;}
    static juce::String reading(double v,bool ok){return ok&&std::isfinite(v)?juce::String(v,1):juce::String::fromUTF8("\xe2\x80\x94");}
    static void metric(juce::Graphics& g,juce::Rectangle<int> b,const char* title,double v,bool ok,
                       juce::uint32 ink=0xffa6e1d8){
        g.setColour(juce::Colour(0xff101f27));g.fillRoundedRectangle(b.toFloat(),4.f);
        label(g,title,b.withTrimmedTop(4).withHeight(14),9.f,0xffa5bcc4);
        luminousNumber(g,reading(v,ok),b.withTrimmedTop(20).withHeight(19),17.f,juce::Colour(ink),ok);
    }
    void setTargetControl(juce::Slider& d,double mn,double mx,const char* title){
        d.setTitle(title);d.setName(title);d.setLookAndFeel(&look);
        d.setSliderStyle(juce::Slider::LinearHorizontal);d.setTextBoxStyle(juce::Slider::TextBoxRight,false,61,20);
        d.setRange(mn,mx,.1);d.setWantsKeyboardFocus(true);addAndMakeVisible(d);
    }
    bool setDelivery(P::Delivery d){
        if(!available()||processor.pending()||!processor.setDelivery(d)){sync();return false;}
        message.clear();sync();
        repaint(panels().readouts);
        if(expanded)repaint(panels().options);
        return true;
    }
    void showPresetSave(bool visible){
        presetName.setVisible(visible);savePreset.setVisible(visible);cancelPreset.setVisible(visible);
        if(visible){
            presetName.setText("",false);presetName.setTextToShowWhenEmpty("Preset name",juce::Colour(0xff87969b));
            presetName.toFront(false);savePreset.toFront(false);cancelPreset.toFront(false);presetName.grabKeyboardFocus();
        }
    }
    void commitPresetName(){
        const auto name=presetName.getText().trim();
        if(name.isEmpty())return;
        if(available()&&!processor.pending()&&host.save&&host.save(name)){
            message="Preset saved";showPresetSave(false);
        }else message="Preset not saved";
        repaint(panels().status);
    }
    void menu(juce::Button& target,bool forPreset){
        auto m=armix::native_mixer::makeMixerSvgMenu();std::vector<UserPreset> users;
        if(forPreset){
            unsigned i=0;for(const auto& p:limiter::presets){m.addItem(int(i+1),p.name,true,int(i)==processor.accepted().preset);++i;}
            if(host.list)users=host.list();
            if(!users.empty()){m.addSeparator();m.addSectionHeader("My presets");}
            for(std::size_t n=0;n<users.size();++n)m.addItem(1000+int(n),users[n].name);
            if(host.save){m.addSeparator();m.addItem(900,"Save accepted settings as preset...");}
        }else{
            unsigned i=0;for(const auto& p:P::targets){m.addItem(int(i+1),p.name,true,int(i)==processor.delivery().profile);++i;}
        }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target),
            [safe=juce::Component::SafePointer<LimiterNativeEditor>(this),forPreset,users=std::move(users)](int i){
                if(!safe||!safe->isShowing()||i<=0)return;
                if(!forPreset){safe->chooseTarget(i-1);return;}
                if(i==900){if(safe->available())safe->showPresetSave(true);return;}
                if(i>=1000){const auto j=std::size_t(i-1000);if(j<users.size())safe->chooseUserPreset(users[j].id);return;}
                safe->choosePreset(unsigned(i-1));
            });
    }
    bool didSubmit(P::Submit s){
        const bool ok=s!=P::Submit::busy&&s!=P::Submit::rejected;
        message=ok?juce::String{}:juce::String("Edit not accepted");sync();return ok;
    }
    void submit(P::Settings s,bool continuous){
        if(!available()){sync();return;}
        const auto outcome=processor.submit({s,-1},continuous);
        if(continuous&&(outcome==P::Submit::queued||outcome==P::Submit::coalesced))continuousEdit=true;
        (void)didSubmit(outcome);
    }
    void style(int i){auto s=processor.desired().settings;s.style=static_cast<limiter::Style>(i);submit(s,false);}
    void edit(unsigned i,double value){
        if(syncing)return;
        auto s=processor.desired().settings;
        switch(i){
            case 0:s.gainDb=float(value);break;
            case 1:s.gainDb=std::clamp(s.ceilingDb-float(value),-12.f,18.f);break;
            case 2:s.ceilingDb=float(value);break;
            default:if(s.autoRelease){sync();return;}s.releaseMs=float(value);break;
        }
        submit(s,true);
    }
    struct ControlPresentation {
        P::Selection desired,accepted;
        P::Delivery delivery;
        std::array<bool,4> owned;
        Bypass bypass;
        bool editable,pending,continuous,expanded,pinned,powerReadback,hasAnalysis,canSave;
        bool operator==(const ControlPresentation&)const noexcept=default;
    };
    std::optional<ControlPresentation> lastControls;
    void sync(){
        // The plot timer may tick often without a new control receipt. Do not
        // reproject its meter-only frames onto sliders and child controls.
        juce::ScopedValueSetter<bool> g(syncing,true);
        const auto s=processor.desired().settings;
        const auto a=processor.accepted();const auto d=processor.delivery();
        const bool pending=processor.pending();
        const bool gesture=std::any_of(dragging.begin(),dragging.end(),[](bool value){return value;});
        if(!pending&&!gesture)continuousEdit=false;
        const bool editable=available(),discrete=editable&&(!pending||continuousEdit);
        const auto next=host.bypass?host.bypass():Bypass::none;
        const bool powerReadback=retained()&&bool(host.bypass);
        std::array<bool,4> owned{};
        for(unsigned i=0;i<dials.size();++i)
            owned[i]=dragging[i]||dials[i].isMouseButtonDown()||(dials[i].hasKeyboardFocus(true)&&!dials[i].hasKeyboardFocus(false));
        const ControlPresentation state{{s,-1},a,d,owned,next,editable,pending,continuousEdit,expanded,
            processor.pinned(),powerReadback,bool(host.analysis),bool(host.save)};
        invalidateStatus();
        if(lastControls==state)return;
        lastControls=state;
        auto& threshold=dials[1];const auto min=double(s.ceilingDb)-18.,max=double(s.ceilingDb)+12.;
        if(!owned[1]&&std::abs(threshold.getMinimum()-min)>.002)threshold.setRange(min,max,.1);
        const std::array<double,4> values{s.gainDb,s.ceilingDb-s.gainDb,s.ceilingDb,s.releaseMs};
        const auto def=limiter::presets.front().settings;
        for(unsigned i=0;i<4;++i){
            auto& dial=dials[i];dial.setEnabled(editable&&(i!=3||!s.autoRelease));
            if(!owned[i])dial.setValue(values[i],juce::dontSendNotification);
            const double defaults[]{def.gainDb,s.ceilingDb-def.gainDb,def.ceilingDb,def.releaseMs};
            dial.setDoubleClickReturnValue(true,defaults[i]);
        }
        if(dials[3].automatic!=a.settings.autoRelease){
            dials[3].automatic=a.settings.autoRelease;look.manualRelease=!a.settings.autoRelease;
            dials[3].updateText();dials[3].repaint();
        }
        automatic.setToggleState(a.settings.autoRelease,juce::dontSendNotification);
        natural.setToggleState(a.settings.style==limiter::Style::natural,juce::dontSendNotification);
        punch.setToggleState(int(a.settings.style)==1,juce::dontSendNotification);
        smooth.setToggleState(int(a.settings.style)==2,juce::dontSendNotification);
        const auto name=a.preset>=0?juce::String(limiter::presets[std::size_t(a.preset)].name):juce::String("Custom");
        if(!gesture&&!continuousEdit&&preset.getButtonText()!=name)preset.setButtonText(name);
        lock.setToggleState(d.outputLock,juce::dontSendNotification);pin.setToggleState(processor.pinned(),juce::dontSendNotification);
        delivery.setButtonText(processor.target().name);
        for(auto* b:{&delivery,&lock,&pin})b->setVisible(expanded);
        const bool custom=expanded&&d.profile==5;
        customLufs.setVisible(custom);customTp.setVisible(custom);customLufs.setEnabled(discrete);customTp.setEnabled(discrete);
        if(!customLufs.isMouseButtonDown())customLufs.setValue(d.customLufs,juce::dontSendNotification);
        if(!customTp.isMouseButtonDown())customTp.setValue(d.customDbtp,juce::dontSendNotification);
        for(auto* b:{&preset,&natural,&punch,&smooth,&automatic,&delivery,&lock,&morePresets})b->setEnabled(discrete);
        pin.setEnabled(discrete&&bool(host.analysis));
        saveAs.setEnabled(discrete&&bool(host.save));
        reset.setEnabled(editable&&bool(host.analysis));
        if(next!=bypass){bypass=next;repaint(0,top,getWidth(),getHeight()-top);}
        power.present(armix::ui::captionPowerFromReadback(powerReadback,bypass),
            editable&&bool(host.toggle)&&bypass!=Bypass::global&&bypass!=Bypass::rack);
    }
    void clearHistory(){
        write=count=0;maxGr=0;presented={};meterLanes={};
        repaint(plotBounds());repaint(panels().right);
    }
    // The test peer drives the same consumer without relying on the host
    // OS timer to fire while its message loop is not running.
    friend struct LimiterNativeEditorTestPeer;
    void timerCallback()override{ servicePresentation(juce::Time::getMillisecondCounterHiRes()); }
    void servicePresentation(double now){
        if(!retained()){
            processor.pinAnalysis(false);setHostVisible(false);sync();repaint();return;
        }
        P::Meter m;bool updated=false,meterChanged=false;
        for(unsigned i=0;i<8&&processor.popMeter(m);++i){
            if(count&&m.serial!=presented.serial)clearHistory();
            presented=m;history[write]=m;write=(write+1)%history.size();count=std::min(count+1,history.size());
            maxGr=std::max(maxGr,gr(m));updated=true;
            // Drain in order so short peaks in earlier packets are not lost.
            meterChanged|=updateMeterBox(true,m,now);
        }
        if(!updated)meterChanged=updateMeterBox(false,presented,now);
        if(host.analysis)(void)processor.openAnalysis();
        const auto next=processor.analysisReading();
        const bool analysisChanged=analysis.state!=next.state||
            analysis.generation!=next.generation||analysis.segment!=next.segment||
            analysis.shortTermValid!=next.shortTermValid||analysis.integratedValid!=next.integratedValid||
            analysis.windowPeakValid!=next.windowPeakValid||
            (next.shortTermValid&&analysis.shortTerm!=next.shortTerm)||
            (next.integratedValid&&analysis.integrated!=next.integrated)||
            (next.windowPeakValid&&analysis.windowPeak!=next.windowPeak);
        const bool detailsChanged=analysisChanged||analysis.momentaryValid!=next.momentaryValid||
            analysis.lraValid!=next.lraValid||analysis.truePeakValid!=next.truePeakValid||
            (next.momentaryValid&&analysis.momentary!=next.momentary)||
            (next.lraValid&&analysis.lra!=next.lra)||(next.truePeakValid&&analysis.truePeak!=next.truePeak);
        analysis=next;sync();
        const auto pane=panels();
        if(meterChanged)repaint(pane.right);
        if(analysisChanged)repaint(pane.readouts);
        if(updated)repaint(plotBounds());
        if(expanded&&detailsChanged)repaint(pane.options);
    }
    void drawPlot(juce::Graphics& g,juce::Rectangle<int> bounds){
        if(bounds.isEmpty())return;
        const auto b=bounds.toFloat();juce::Graphics::ScopedSaveState save(g);g.reduceClipRegion(bounds);
        g.setColour(juce::Colour(0xff1f353e));
        for(int i=0;i<=6;++i){const int y=int(b.getY()+b.getHeight()*float(i)/6.f);g.drawHorizontalLine(y,b.getX(),b.getRight());}
        for(int i=0;i<=5;++i){const int x=int(b.getX()+b.getWidth()*float(i)/5.f);g.drawVerticalLine(x,b.getY(),b.getBottom());}
        if(count<2||processor.acceptedSampleRate()<=0)return;
        for(unsigned lane=0;lane<3;++lane){
            juce::Path trace;bool start=true;double elapsed=0;
            float left=b.getRight();
            for(std::size_t k=0;k<count&&elapsed<=historySeconds;++k){
                const auto& m=history[(write+history.size()-1-k)%history.size()];
                const auto x=b.getRight()-float(elapsed/historySeconds)*b.getWidth();
                const auto db=lane==0?peak(m.driven):lane==1?peak(m.output):gr(m);
                const auto frac=lane==2?std::clamp(db/12.,0.,1.):std::clamp(-db/60.,0.,1.);
                const auto y=b.getY()+float(frac)*b.getHeight();
                left=x;
                if(start){trace.startNewSubPath(x,y);start=false;}else trace.lineTo(x,y);
                elapsed+=double(m.frames)/processor.acceptedSampleRate();
            }
            const auto ink=juce::Colour(lane==0?0xff8aa4b4:lane==1?0xff77ead6:0xffffb36a);
            if(lane!=0&&!trace.isEmpty()){
                const auto y=lane==2?b.getY():b.getBottom();
                auto filled=trace;filled.lineTo(left,y);filled.lineTo(b.getRight(),y);filled.closeSubPath();
                g.setGradientFill(juce::ColourGradient(ink.withAlpha(.22f),b.getX(),b.getY(),
                    ink.withAlpha(.02f),b.getX(),b.getBottom(),false));g.fillPath(filled);
            }
            g.setColour(ink);g.strokePath(trace,juce::PathStrokeType(1.3f));
        }
    }
    void prepareMeterBox(int w,int h){
        using namespace armix::native_mixer::meter_art;
        if(w<=0||h<64)return;
        if(meterDeck.isValid()&&meterDeck.getWidth()==w&&meterDeck.getHeight()==h)return;
        const int rows=std::max(1,(h-52)/meterPitch);
        const int height=rows*meterPitch;
        ledY=26+(h-52-height)/2;
        if(rows!=meterRows){
            meterRows=rows;
            auto [level,grille]=layers(height);
            auto [reduction,grGrille]=layers(height,true);
            levelRamp=opticalLedRamp(level,false);levelGrille=std::move(grille);
            reductionRamp=opticalLedRamp(reduction,true);reductionGrille=std::move(grGrille);
            meterLanes={};
        }
        meterDeck=juce::Image(juce::Image::ARGB,w,h,true);
        juce::Graphics g(meterDeck);
        // Close the gaps between the five optical lanes, not between the LED steps.
        // Artwork, gradient, grille, LED pitch and calibrated levels stay canonical.
        const int centre=w/2,pitch=std::min(35,(w-50)/4);
        const std::array<int,5> c{centre-2*pitch,centre-pitch,centre,centre+pitch,centre+2*pitch};
        const int inMid=(c[0]+c[1])/2,outMid=(c[3]+c[4])/2;
        plotFace(g,{0,0,w,h});
        label(g,"IN",{inMid-21,3,42,17},10.f,0xffd2e5eb);
        label(g,"GR",{centre-15,3,30,17},10.f,0xffffcb75);
        label(g,"OUT",{outMid-21,3,42,17},10.f,0xffd2e5eb);
        const char* names[]{"L","R","","L","R"};
        for(unsigned i=0;i<c.size();++i){
            ledX[i]=c[i]-laneWidth/2;
            label(g,names[i],{c[i]-7,17,14,11},8.f,0xffa2bac5);
            lane(g,ledX[i],ledY,height,Trim::matteBlack);
        }
        for(int tick=0;tick<=3;++tick){
            const int y=ledY+tick*height/3;
            for(unsigned i=0;i<c.size();++i){
                const bool reduction=i==2;
                luminousNumber(g,juce::String(-(reduction?12:20)*tick),
                      {c[i]+laneWidth/2+2,y-4,15,10},8.5f,juce::Colour(reduction?0xffe8b373:0xffa7bcc5),
                      false,juce::Justification::centredLeft);
            }
        }
    }
    bool updateMeterBox(bool fresh,const P::Meter& m,double now){
        if(meterRows<=0)return false;
        const auto level=[](float v){return v>0.f&&std::isfinite(v)?float(20.*std::log10(v)):-96.f;};
        const auto db=fresh?std::array<float,5>{level(m.inputL),level(m.inputR),float(gr(m)),
            level(m.outputL),level(m.outputR)}:std::array<float,5>{};
        bool changed=false;
        for(unsigned i=0;i<db.size();++i){
            auto& row=meterLanes[i];
            const auto normalized=i==2?-60.f+60.f*std::clamp(db[i]/36.f,0.f,1.f):db[i];
            const int lit=row.cells.lit,held=row.cells.peak;
            (void)row.cells.observe(fresh,normalized,now,meterRows);
            const int quiet=i==2?0:-960;
            const int next=fresh?juce::roundToInt(10.f*db[i]):
                (now-row.cells.lastFrame>100.?quiet:row.tenth);
            changed|=lit!=row.cells.lit||held!=row.cells.peak||next!=row.tenth;
            row.tenth=next;
        }
        return changed;
    }
    void paintMeterBox(juce::Graphics& g,juce::Rectangle<int> b)const{
        using namespace armix::native_mixer::meter_art;
        if(meterDeck.isNull())return;
        g.drawImageAt(meterDeck,b.getX(),b.getY());
        const int height=meterRows*meterPitch,top=b.getY()+ledY;
        const int numberWidth=std::min(30,ledX[1]-ledX[0]-2);
        for(unsigned i=0;i<meterLanes.size();++i){
            const bool reduction=i==2;
            const int x=b.getX()+ledX[i];
            const auto state=meterLanes[i];
            const auto& ramp=reduction?reductionRamp:levelRamp;
            const auto blit=[&](int first,int length){
                if(length>0)g.drawImage(ramp,x+1,top+first,meterWidth+2,length,0,first,meterWidth+2,length);
            };
            const int lit=state.cells.lit*meterPitch,held=state.cells.peak*meterPitch;
            blit(reduction?0:height-lit,lit);
            // Draw one complete held LED even after the live bar falls.
            if(held>lit)blit(reduction?held-meterPitch:height-held,meterPitch);
            g.drawImageAt(reduction?reductionGrille:levelGrille,x+2,top);
            const auto number=reduction?juce::String(state.tenth<=0?0.f:-float(state.tenth)/10.f,1):
                state.tenth<=-840?juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e"):juce::String(float(state.tenth)/10.f,1);
            luminousNumber(g,number,{x+laneWidth/2-numberWidth/2,b.getBottom()-21,numberWidth,16},11.f,
                           juce::Colour(reduction?0xffffcb75:0xffd2e5eb),reduction?state.tenth>0:state.tenth>-840);
        }
    }
};
inline juce::AudioProcessorEditor* LimiterProcessor::createEditor(){return new LimiterNativeEditor(*this);}
} // namespace armix::builtin_fx
