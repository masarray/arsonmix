// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeTitaniumCompressorEditor.h"
#include "NativeTitaniumCompressorAssets.h"
#include <cmath>

namespace armix::builtin_fx {
namespace {
juce::Image decode(const char* data,int bytes){
    return juce::ImageFileFormat::loadFrom(data,static_cast<size_t>(bytes));
}
void label(juce::Graphics& g,const juce::String& s,juce::Rectangle<int> box,float size=11,
           juce::Colour face=juce::Colour(0xffbad2dc),juce::Justification flag=juce::Justification::centred){
    g.setColour(face);g.setFont(juce::FontOptions(size));g.drawFittedText(s,box,flag,1,.8f);
}
}
NativeTitaniumCompressorEditor::NativeTitaniumCompressorEditor(ChannelCompressorProcessor& fx)
    : juce::AudioProcessorEditor(fx){
    using namespace NativeTitaniumCompressorAssets;
    metal=decode(compressor_brushed_jpg,compressor_brushed_jpgSize);
    look.cap=decode(compressor_knob_png,compressor_knob_pngSize);
    setLookAndFeel(&look);
    for(size_t i=0;i<knobs.size();++i){
        auto& k=knobs[i];const auto& c=controls[i];
        k.setTitle(c.label);k.setComponentID("titanium.comp."+juce::String(c.label));
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
        k.setRange(c.low,c.high,c.step);
        if(c.log)k.setSkewFactorFromMidPoint(std::sqrt(c.low*c.high));
        k.setWantsKeyboardFocus(true);k.setScrollWheelEnabled(false);
        k.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(i==1?0xffe0b761:0xff80d6ca));
        k.onValueChange=[this,i]{markEdit(i,float(knobs[i].getValue()));};
        addAndMakeVisible(k);
    }
    for(auto* c:{&preset,&save}){armix::native_mixer::panelLcd(*c);addAndMakeVisible(*c);}
    addAndMakeVisible(power);addAndMakeVisible(close);
    preset.onClick=[this]{choosePreset();};save.onClick=[this]{askSave();};
    presetName.setTextToShowWhenEmpty("Preset name",juce::Colour(0xff9bb1bc));
    presetName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11232f));
    presetName.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff507381));
    presetName.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff83d5de));
    presetName.setColour(juce::TextEditor::textColourId,juce::Colour(0xfff3fbff));
    presetName.setInputRestrictions(64);
    presetName.onReturnKey=[this]{finishSave(true);};
    presetName.onEscapeKey=[this]{finishSave(false);};
    addChildComponent(presetName);
    close.onClick=[this]{if(auto* w=findParentComponentOfClass<juce::DocumentWindow>())w->closeButtonPressed();};
    power.onClick=[this]{
        if(state&&state->canPower&&host.power){
            (void)host.power(!state->slotBypassed);
            timerCallback();
        }
    };
    setSize(795,377);timerCallback();startTimerHz(24);
}
NativeTitaniumCompressorEditor::~NativeTitaniumCompressorEditor(){stopTimer();setLookAndFeel(nullptr);}
void NativeTitaniumCompressorEditor::resized(){
    for(size_t i=0;i<knobs.size();++i)knobs[i].setBounds(controls[i].x,controls[i].y+24,44,44);
    preset.setBounds(264,7,130,24);save.setBounds(402,7,77,24);
    presetName.setBounds(264,7,215,24);
    power.setBounds(733,7,24,24);close.setBounds(761,7,24,24);
}
void NativeTitaniumCompressorEditor::mouseDown(const juce::MouseEvent& e){
    draggingTitle=e.y<36&&e.mods.isLeftButtonDown();
    if(draggingTitle&&getTopLevelComponent()!=this)dragger.startDraggingComponent(getTopLevelComponent(),e);
    draggingThreshold=false;
    if(state&&state->canEdit&&e.mods.isLeftButtonDown()){
        const auto t=state->accepted.thresholdDb;
        const auto at=juce::Point<float>{
            float(plot.getX())+(t+60.f)*float(plot.getWidth())/60.f,
            float(plot.getBottom())-(transfer(t,state->accepted)+60.f)*float(plot.getHeight())/60.f};
        draggingThreshold=at.getDistanceFrom(e.position)<9.f;
    }
}
void NativeTitaniumCompressorEditor::mouseDrag(const juce::MouseEvent& e){
    if(draggingTitle&&getTopLevelComponent()!=this)dragger.dragComponent(getTopLevelComponent(),e,nullptr);
    if(draggingThreshold&&state&&state->canEdit){
        const auto x=juce::jlimit(0.f,1.f,(e.position.x-float(plot.getX()))/float(plot.getWidth()));
        markEdit(1,std::round((x*60.f-60.f)*10.f)*.1f);
    }
}
void NativeTitaniumCompressorEditor::markEdit(std::size_t i,float x){
    if(!state||!state->canEdit||!host.edit)return;
    auto value=draft.value_or(submitted.value_or(state->accepted));
    chosenPreset.reset();value.*controls[i].member=x;addDraft(value);
}
void NativeTitaniumCompressorEditor::addDraft(Settings v){if(ChannelCompressor::validSettings(v))draft=v;}
void NativeTitaniumCompressorEditor::timerCallback(){sync(false);}
void NativeTitaniumCompressorEditor::sync(bool initial){
    if(!initial&&!isShowing()&&host.read){draft.reset();submitted.reset();draggingThreshold=false;draggingTitle=false;return;}
    state=host.read?host.read():std::optional<State>{};
    if(!state){draft.reset();submitted.reset();chosenPreset.reset();}
    if(state&&!state->pending)submitted.reset();
    if(!initial&&state&&state->canEdit&&!state->pending&&draft&&host.edit){
        auto working=*draft;draft.reset();
        if(host.edit(working))submitted=working;
        state=host.read?host.read():std::optional<State>{};
    }
    for(size_t i=0;i<knobs.size();++i){
        auto& k=knobs[i];
        if(state&&!k.isMouseButtonDown())
            k.setValue(draft.value_or(submitted.value_or(state->accepted)).*controls[i].member,juce::dontSendNotification);
        k.setEnabled(state&&state->canEdit);
    }
    const auto matches=[this](const Settings& target){
        for(const auto& c:controls)if(std::abs(state->accepted.*c.member-target.*c.member)>.0001f)return false;
        return true;
    };
    preset.setButtonText(state&&chosenPreset&&matches(chosenPreset->second)?chosenPreset->first:
        state&&matches(Settings{})?"Default...":"Presets...");
    preset.setEnabled(state&&state->canEdit&&host.list&&host.load);
    save.setEnabled(state&&state->canEdit&&!state->pending&&!draft&&bool(host.save));
    power.powered=state&&state->bypass==armix::ui::BuiltInFxBypass::none;
    power.setEnabled(state&&state->canPower&&bool(host.power));power.repaint();
    const auto now=juce::Time::getMillisecondCounterHiRes();
    if(state&&state->meterSerial!=lastMeterSerial){
        lastMeterSerial=state->meterSerial;lastMeterMs=now;
    }
    if(state&&now-lastMeterMs>300.){state->inputDb=state->outputDb=-96;state->reduction=0;}
    repaint();
}
void NativeTitaniumCompressorEditor::choosePreset(){
    if(!state||!host.list||!host.load)return;
    auto items=host.list();auto menu=armix::native_mixer::makeMixerSvgMenu();menu.addItem(1,"Default");
    if(!items.empty()){menu.addSeparator();for(size_t i=0;i<items.size();++i)menu.addItem(int(i+2),items[i].name);}
    auto safe=juce::Component::SafePointer<NativeTitaniumCompressorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset),
        [safe,items=std::move(items)](int r){
            if(!safe||!safe->isShowing()||r<=0||!safe->host.read||!safe->host.read()||!safe->host.load)return;
            if(r==1){safe->chosenPreset.reset();safe->addDraft(Settings{});}
            else if(size_t(r-2)<items.size())if(auto v=safe->host.load(items[size_t(r-2)].id)){
                safe->chosenPreset=std::pair{items[size_t(r-2)].name,*v};safe->addDraft(*v);
            }
        });
}
void NativeTitaniumCompressorEditor::askSave(){
    if(!state||state->pending||draft||!host.save)return;
    preset.setVisible(false);save.setVisible(false);
    presetName.clear();presetName.setVisible(true);presetName.grabKeyboardFocus();
}
void NativeTitaniumCompressorEditor::finishSave(bool commit){
    if(commit&&state&&!state->pending&&!draft&&host.save){
        const auto name=presetName.getText().trim();
        if(name.isNotEmpty()&&host.save(name))chosenPreset=std::pair{name,state->accepted};
    }
    presetName.setVisible(false);preset.setVisible(true);save.setVisible(true);
    preset.grabKeyboardFocus();
}
float NativeTitaniumCompressorEditor::transfer(float x,const Settings& s)noexcept{
    const float d=x-s.thresholdDb,half=s.kneeDb*.5f,ratio=1.f-1.f/s.ratio;
    return x-(d>half?d*ratio:(half>0&&d>-half)?ratio*(d+half)*(d+half)/(2.f*s.kneeDb):0.f);
}
juce::String NativeTitaniumCompressorEditor::valueText(std::size_t i,float v){
    if(i==0)return juce::String(v,1)+":1";
    if(i==4)return juce::String(juce::roundToInt(v*100))+"%";
    if(i>=5)return juce::String(v,v<10?1:0)+" ms";
    return juce::String(v,1)+" dB";
}
void NativeTitaniumCompressorEditor::paint(juce::Graphics& g){
    int w=getWidth(),h=getHeight();
    g.fillAll(juce::Colour(0xff161f25));
    juce::ColourGradient body{juce::Colour(0xff3d4a52),0.f,33.f,juce::Colour(0xff29373e),0.f,float(h),false};
    g.setGradientFill(body);g.fillRect(0,36,w,h-36);
    if(metal.isValid()){
        juce::Graphics::ScopedSaveState layer(g);g.reduceClipRegion(0,36,w,h-36);g.setOpacity(.16f);
        g.drawImage(metal,juce::Rectangle<float>(0,36,float(w),float(h-36)),juce::RectanglePlacement::stretchToFit);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff333f49),0.f,0.f,juce::Colour(0xff0c151d),0.f,36.f,false));g.fillRect(0,0,w,36);
    label(g,"Compressor",{16,0,90,36},13,juce::Colour(0xffe5f3f9),juce::Justification::centredLeft);
    if(!state)label(g,"No active instance",{505,0,166,36},10);
    g.setColour(juce::Colour(0xff6b7f89));g.drawRect(136,42,411,327);
    g.setColour(juce::Colour(0xff3d4f59));g.fillRect(137,43,409,325);
    g.setColour(juce::Colour(0xff111e25));g.fillRect(146,51,391,309);
    paintGraph(g);paintMeters(g);paintScale(g);
    label(g,"SIDECHAIN",{562,289,64,31},9,juce::Colour(0xffbdcdd3),juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff263c43));g.fillRoundedRectangle(642.f,293.f,136.f,27.f,4.f);
    label(g,"INTERNAL / STEREO LINK",{642,293,136,27},9);
    g.setColour(juce::Colour(0xff576871));g.drawRect(getLocalBounds());
}
void NativeTitaniumCompressorEditor::paintOverChildren(juce::Graphics& g){
    if(state)armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,state->bypass);
}
void NativeTitaniumCompressorEditor::paintGraph(juce::Graphics& g){
    const auto x=[](float db){return float(plot.getX())+(db+60.f)*float(plot.getWidth())/60.f;};
    const auto y=[](float db){return float(plot.getBottom())-(db+60.f)*float(plot.getHeight())/60.f;};
    for(int a=-60;a<=0;a+=12){
        g.setColour(juce::Colour(0xff29424e));
        g.drawHorizontalLine(int(y(float(a))),float(plot.getX()),float(plot.getRight())+1);
        g.drawVerticalLine(int(x(float(a))),float(plot.getY()),float(plot.getBottom())+1);
        label(g,juce::String(a),{147,int(y(float(a)))-7,24,13},10,juce::Colour(0xff8faeb8),juce::Justification::centredRight);
        label(g,juce::String(a),{int(x(float(a)))-15,plot.getBottom()+2,30,14},10,juce::Colour(0xff8faeb8));
    }
    label(g,"OUTPUT dB",{180,64,110,20},12,juce::Colour(0xffa7c8d5),juce::Justification::centredLeft);
    label(g,"INPUT",{340,64,65,20},12,juce::Colour(0xffa7c8d5),juce::Justification::centredRight);
    g.setColour(juce::Colour(0xff355260));const float dash[]{4,5};
    g.drawDashedLine({x(-60),y(-60),x(0),y(0)},dash,2,1.f);
    if(!state)return;
    juce::Path path;const auto& v=state->accepted;
    for(int i=0;i<=120;++i){float d=-60.f+float(i)*.5f;auto k=juce::Point<float>{x(d),y(transfer(d,v))};if(i==0)path.startNewSubPath(k);else path.lineTo(k);}
    g.setColour(juce::Colour(0xff83e3e4));g.strokePath(path,juce::PathStrokeType(1.8f));
    const auto cx=x(v.thresholdDb),cy=y(transfer(v.thresholdDb,v));g.fillEllipse(cx-4,cy-4,8,8);
}
void NativeTitaniumCompressorEditor::paintMeters(juce::Graphics& g){
    for(int i=0;i<3;++i){
        const int x=435+i*37;label(g,i==0?"IN":i==1?"OUT":"GR",{x-7,59,28,16},9);
        g.setColour(juce::Colour(0xff24434f));g.drawRect(x,79,14,259);
        float v=state?(i==0?state->inputDb:i==1?state->outputDb:state->reduction):(i==2?0.f:-96.f);
        auto f=i==2?juce::jlimit(0.f,1.f,v/36.f):juce::jlimit(0.f,1.f,(v+60.f)/60.f);
        for(int cell=0;cell<18;++cell){
            bool lit=(float(cell)+.25f)/18.f<f;
            g.setColour(juce::Colour(lit?(i==2?0xffdfb65c:0xff71c6ae):0xff08141b));
            g.fillRoundedRectangle(float(x+4),float(322-cell*14),6.f,11.f,1.f);
        }
        label(g,i==2?juce::String(v,1):v< -84.f?"--":juce::String(v,1),{x-11,338,36,18},9);
    }
}
void NativeTitaniumCompressorEditor::paintScale(juce::Graphics& g){
    for(size_t i=0;i<controls.size();++i){
        const auto& c=controls[i];
        label(g,c.label,{c.x, c.y,108,24},10,juce::Colour(i==1?0xffdfbb7b:0xffc1d4db));
        const auto box=juce::Rectangle<int>{c.x+50,c.y+32,i<=2?63:53,27};
        g.setColour(juce::Colour(0xff122129));g.fillRoundedRectangle(box.toFloat(),3.f);
        label(g,state?valueText(i,state->accepted.*c.member):"--",box,11,juce::Colour(0xffe3eff3));
    }
}
void NativeTitaniumCompressorEditor::KnobLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float f,float from,float to,juce::Slider& s){
    const auto b=juce::Rectangle<float>{float(x),float(y),float(w),float(h)}.withSizeKeepingCentre(43.f,43.f);
    const auto c=b.getCentre();const float r=20.f;
    g.setColour(juce::Colour(0xff5a6c75));juce::Path path;path.addCentredArc(c.x,c.y,r,r,0,from,to,true);g.strokePath(path,juce::PathStrokeType(1.2f));
    auto ink=s.findColour(juce::Slider::rotarySliderFillColourId);
    if(f>0){
        juce::Path arc;arc.addCentredArc(c.x,c.y,r,r,0,from,from+f*(to-from),true);
        g.setColour(ink.withAlpha(.20f));g.strokePath(arc,juce::PathStrokeType(4.f));
        g.setColour(ink);g.strokePath(arc,juce::PathStrokeType(1.5f));
    }
    if(cap.isValid())g.drawImage(cap,b.withSizeKeepingCentre(34.f,34.f));
    const auto a=from+f*(to-from);auto off=[&](float r2){return c+juce::Point<float>{std::sin(a)*r2,-std::cos(a)*r2};};
    g.setColour(ink);g.drawLine({off(6),off(13)},1.4f);
}
NativeTitaniumCompressorEditor::PowerButton::PowerButton():juce::Button("Compressor power"){
    using namespace NativeTitaniumCompressorAssets;
    if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(compressor_power_svg,compressor_power_svgSize)))
        glyph=juce::Drawable::createFromSVG(*xml);
    setWantsKeyboardFocus(true);
}
void NativeTitaniumCompressorEditor::PowerButton::paintButton(juce::Graphics& g,bool over,bool down){
    auto b=getLocalBounds().toFloat().reduced(.5f);
    g.setColour(juce::Colour(down?0xff294f46:over?0xff29434c:0xff172a31));g.fillRoundedRectangle(b,4.f);
    g.setColour(juce::Colour(0xff536b70));g.drawRoundedRectangle(b,4.f,1.f);
    if(glyph)glyph->drawWithin(g,b.reduced(4),juce::RectanglePlacement::centred,powered&&isEnabled()?1.f:.38f);
}
juce::AudioProcessorEditor* ChannelCompressorProcessor::createEditor(){return new NativeTitaniumCompressorEditor(*this);}
}
