// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeTitaniumCompressorEditor.h"
#include "NativeTitaniumCompressorAssets.h"
#include "NativeCompressorPresets.h"
#include "EmbeddedInterLookAndFeel.h"
#include "native_mixer/NativeMixerMeterArtwork.h"
#include <cmath>

namespace armix::builtin_fx {
namespace {
namespace meter=armix::native_mixer::meter_art;
const juce::Rectangle<int> meterBounds{426,55,111,301};
constexpr int meterRows=18,meterHeight=meterRows*meter::meterPitch,meterTop=79;
constexpr int laneX(int i){return 437+i*34;}
// Cache a one-pixel halo on each edge of the lit LED strip. Padding
// is transparent in the etched gaps; inactive LEDs use the unchanged deck.
juce::Image opticalLedRamp(const juce::Image& raw,bool topDown){
    const int w=raw.getWidth(),h=raw.getHeight();
    juce::Image lit(juce::Image::ARGB,w+2,h,true);
    for(int y=0;y<h;++y){
        for(int x=0;x<w;++x)lit.setPixelAt(x+1,y,raw.getPixelAt(x,y));
        const int phase=(topDown?y:h-1-y)%meter::meterPitch;
        if(phase>=meter::meterCell)continue;
        const auto glow=raw.getPixelAt(w/2,y).withAlpha(.24f);
        lit.setPixelAt(0,y,glow);lit.setPixelAt(w+1,y,glow);
    }
    return lit;
}
float cleanMeter(float v,float fallback){return std::isfinite(v)?v:fallback;}
void meterLabel(juce::Graphics& g,const juce::String& s,juce::Rectangle<int> box,juce::Colour ink,bool scale=false){
    static const auto text=armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f,true,true);
    static const auto ticks=armix::ui::EmbeddedInterLookAndFeel::cssSize(8.f,true,true);
    g.setFont(scale?ticks:text);
    g.setColour(ink);
    g.drawFittedText(s,box,juce::Justification::centred,1,.85f);
}
int shownTenth(float v){return juce::roundToInt(10.f*v);}
float levelDb(float v){return juce::jlimit(-96.f,24.f,cleanMeter(v,-96.f));}
float grDb(float v){return juce::jlimit(0.f,120.f,cleanMeter(v,0.f));}
int levelCells(float v){return juce::roundToInt(meterRows*juce::jlimit(0.f,1.f,(v+60.f)/60.f));}
int reductionCells(float v){return static_cast<int>(std::ceil(meterRows*juce::jlimit(0.f,1.f,v/36.f)));}

juce::Image decode(const char* data,int bytes){
    return juce::ImageFileFormat::loadFrom(data,static_cast<size_t>(bytes));
}
void label(juce::Graphics& g,const juce::String& s,juce::Rectangle<int> box,float size=11,
           juce::Colour face=juce::Colour(0xffbad2dc),juce::Justification flag=juce::Justification::centred){
    g.setColour(face);g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,true));g.drawFittedText(s,box,flag,1,.8f);
}
}
NativeTitaniumCompressorEditor::NativeTitaniumCompressorEditor(ChannelCompressorProcessor& fx)
    : juce::AudioProcessorEditor(fx){
    using namespace NativeTitaniumCompressorAssets;
    metal=decode(compressor_brushed_jpg,compressor_brushed_jpgSize);
    look.cap=decode(compressor_knob_png,compressor_knob_pngSize);
    {
        auto levels=meter::layers(meterHeight);
        auto reduction=meter::layers(meterHeight,true);
        levelRamp=opticalLedRamp(levels.first,false);levelGrille=std::move(levels.second);
        reductionRamp=opticalLedRamp(reduction.first,true);reductionGrille=std::move(reduction.second);
        meterDeck=juce::Image(juce::Image::ARGB,meterBounds.getWidth(),meterBounds.getHeight(),true);
        juce::Graphics deck(meterDeck);
        deck.setOrigin(-meterBounds.getPosition());
        meter::box(deck,meterBounds.toFloat(),meterBounds.getWidth()-9,meter::Trim::matteBlack);
        for(int i=0;i<3;++i){
            const int x=laneX(i);
            meterLabel(deck,i==0?"IN":i==1?"OUT":"GR",{x-10,59,30,16},
                  juce::Colour(i==2?0xffffcb75:0xffc8e0e9));
            meter::lane(deck,x,meterTop,meterHeight,meter::Trim::matteBlack);
        }
        const int rail=laneX(2)+meter::laneWidth+2;
        for(int db:{0,12,24,36}){
            const int y=meterTop+db*meterHeight/36;
            deck.setColour(juce::Colour(0xff6e573b));deck.drawHorizontalLine(y,float(rail),float(rail+3));
            meterLabel(deck,juce::String(db==0?0:-db),{rail+3,y-5,17,10},juce::Colour(0xffc2a276),true);
        }
    }
    setLookAndFeel(&look);
    for(size_t i=0;i<knobs.size();++i){
        auto& k=knobs[i];const auto& c=controls[i];
        k.setTitle(c.label);k.setComponentID("titanium.comp."+juce::String(c.label));
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,
                              juce::MathConstants<float>::pi*2.75f,true);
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
    presetName.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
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
    for(size_t i=0;i<knobs.size();++i)knobs[i].setBounds(controls[i].centreX-28,controls[i].captionY+17,56,56);
    preset.setBounds(246,7,175,24);save.setBounds(429,7,77,24);
    presetName.setBounds(246,7,260,24);
    power.setBounds(733,7,24,24);close.setBounds(761,7,24,24);
}
void NativeTitaniumCompressorEditor::mouseDown(const juce::MouseEvent& e){
    draggingTitle=e.y<36&&e.mods.isLeftButtonDown();
    if(draggingTitle&&getTopLevelComponent()!=this)dragger.startDraggingComponent(getTopLevelComponent(),e);
    graphDrag=e.mods.isLeftButtonDown()?graphHandleAt(e.position):GraphControl::none;
    if(graphDrag!=GraphControl::none){
        const auto& shown=*presentedSettings();
        graphAnchor=e.position;
        graphStart=graphDrag==GraphControl::threshold?shown.thresholdDb:shown.ratio;
        presentGraphPointer(graphDrag);
    }
}
void NativeTitaniumCompressorEditor::mouseDrag(const juce::MouseEvent& e){
    if(draggingTitle&&getTopLevelComponent()!=this)dragger.dragComponent(getTopLevelComponent(),e,nullptr);
    if(!state||!state->canEdit||graphDrag==GraphControl::none)return;
    const bool threshold=graphDrag==GraphControl::threshold;
    const auto delta=e.position-graphAnchor;
    const float candidate=threshold?graphStart+delta.x*(60.f/float(plot.getWidth()))
        :graphStart*std::exp2(juce::jlimit(-8.f,8.f,delta.y/56.f));
    const auto& control=controls[threshold?1:0];
    const auto next=juce::jlimit(control.low,control.high,std::round(candidate*10.f)/10.f);
    const auto* shown=presentedSettings();
    if(shown&&std::abs(shown->*control.member-next)>.005f)markEdit(threshold?1:0,next);
}
void NativeTitaniumCompressorEditor::mouseUp(const juce::MouseEvent& e){
    graphDrag=GraphControl::none;draggingTitle=false;presentGraphPointer(graphHandleAt(e.position));
}
void NativeTitaniumCompressorEditor::mouseMove(const juce::MouseEvent& e){presentGraphPointer(graphHandleAt(e.position));}
void NativeTitaniumCompressorEditor::mouseExit(const juce::MouseEvent&){
    if(graphDrag==GraphControl::none)presentGraphPointer(GraphControl::none);
}
juce::Point<float> NativeTitaniumCompressorEditor::transferPoint(float db,const Settings& s)noexcept{
    return {float(plot.getX())+(db+60.f)*float(plot.getWidth())/60.f,
            float(plot.getBottom())-(transfer(db,s)+60.f)*float(plot.getHeight())/60.f};
}
NativeTitaniumCompressorEditor::GraphControl NativeTitaniumCompressorEditor::graphHandleAt(juce::Point<float> pointer)const noexcept{
    if(!state||!state->canEdit||!host.edit)return GraphControl::none;
    const auto& s=*presentedSettings();
    const auto th=transferPoint(s.thresholdDb,s).getDistanceFrom(pointer);
    const auto ra=transferPoint(0.f,s).translated(12.f,0.f).getDistanceFrom(pointer);
    if(th<=10.f&&th<=ra)return GraphControl::threshold;
    return ra<=10.f?GraphControl::ratio:GraphControl::none;
}
void NativeTitaniumCompressorEditor::presentGraphPointer(GraphControl mode){
    if(graphHover==mode)return;
    graphHover=mode;
    setMouseCursor(mode==GraphControl::threshold?juce::MouseCursor::LeftRightResizeCursor:
                   mode==GraphControl::ratio?juce::MouseCursor::UpDownResizeCursor:juce::MouseCursor::NormalCursor);
    repaint(plot.expanded(20));
}
void NativeTitaniumCompressorEditor::markEdit(std::size_t i,float x){
    if(!state||!state->canEdit||!host.edit)return;
    auto value=draft.value_or(submitted.value_or(state->accepted));
    chosenPreset.reset();value.*controls[i].member=x;
    if(!ChannelCompressor::validSettings(value))return;
    addDraft(value);
    if(graphDrag!=GraphControl::none)knobs[i].setValue(x,juce::dontSendNotification);
    repaint(readoutBounds(controls[i]));
    if(i<3)repaint(plot.expanded(20));
}
const NativeTitaniumCompressorEditor::Settings* NativeTitaniumCompressorEditor::presentedSettings()const noexcept{
    return state?(draft?&*draft:submitted?&*submitted:&state->accepted):nullptr;
}
void NativeTitaniumCompressorEditor::addDraft(Settings v){if(ChannelCompressor::validSettings(v))draft=v;}
void NativeTitaniumCompressorEditor::timerCallback(){sync(false);}
void NativeTitaniumCompressorEditor::sync(bool initial){
    if(!initial&&!isShowing()&&host.read){draft.reset();submitted.reset();graphDrag=GraphControl::none;presentGraphPointer(GraphControl::none);draggingTitle=false;return;}
    const auto previous=state;
    const auto* before=presentedSettings();
    const auto previousShown=before?std::optional<Settings>(*before):std::nullopt;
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
        if(const auto* shown=presentedSettings();shown&&!k.isMouseButtonDown())
            k.setValue(shown->*controls[i].member,juce::dontSendNotification);
        k.setEnabled(state&&state->canEdit);
    }
    const auto matches=[this](const Settings& target){
        const auto* shown=presentedSettings();
        if(!shown)return false;
        for(const auto& c:controls)if(std::abs(shown->*c.member-target.*c.member)>.0001f)return false;
        return true;
    };
    preset.setButtonText(state&&chosenPreset&&matches(chosenPreset->second)?chosenPreset->first:
        state&&matches(channelCompressorFactoryDefault)?"Default":"Presets...");
    preset.setEnabled(state&&state->canEdit&&bool(host.edit));
    save.setEnabled(state&&state->canEdit&&!state->pending&&!draft&&bool(host.save));
    power.present(armix::ui::captionPowerFromReadback(state.has_value(),
        state ? state->bypass : armix::ui::BuiltInFxBypass::none),
        state && state->canPower && bool(host.power));
    const auto now=juce::Time::getMillisecondCounterHiRes();
    if(state&&state->meterSerial!=lastMeterSerial){
        lastMeterSerial=state->meterSerial;lastMeterMs=now;
    }
    if(state&&now-lastMeterMs>300.){state->inputDb=state->outputDb=-96;state->reduction=0;}
    bool bodyChanged=initial||previous.has_value()!=state.has_value();
    if(previous&&state){
        bodyChanged|=previous->bypass!=state->bypass;
        if(const auto* shown=presentedSettings();previousShown&&shown){
            bool curveChanged=false;
            for(size_t i=0;i<controls.size();++i){
                const auto& c=controls[i];
                if((*previousShown).*c.member!=shown->*c.member){
                    repaint(readoutBounds(c));
                    curveChanged|=i<3;
                }
            }
            if(curveChanged)repaint(plot.expanded(20));
        }
    }
    if(bodyChanged)repaint();
    else if(previous&&state){
        const auto changed=[](float before,float after,auto normalize,auto segments){
            return shownTenth(normalize(before))!=shownTenth(normalize(after))||
                   segments(normalize(before))!=segments(normalize(after));
        };
        if(changed(previous->inputDb,state->inputDb,levelDb,levelCells)||
           changed(previous->outputDb,state->outputDb,levelDb,levelCells)||
           changed(previous->reduction,state->reduction,grDb,reductionCells))repaint(meterBounds);
    }
}
void NativeTitaniumCompressorEditor::choosePreset(){
    using namespace compressor_presets;
    if(!state||!state->canEdit||!host.edit)return;
    auto menu=armix::native_mixer::makeMixerSvgMenu();
    auto vocal=armix::native_mixer::makeMixerSvgMenu();
    auto live=armix::native_mixer::makeMixerSvgMenu();
    for(std::size_t i=0;i<factory.size();++i){
        const auto& entry=factory[i];
        const auto text=juce::String::fromUTF8(entry.name)+"   +"+juce::String(entry.settings.makeupDb,1)+" dB";
        const bool selected=chosenPreset&&chosenPreset->first==juce::String::fromUTF8(entry.name);
        (entry.group==Group::vocal?vocal:live).addItem(firstFactoryId+int(i),text,true,selected);
    }
    menu.addItem(1,"Default");
    menu.addSeparator();
    menu.addSubMenu("Vocal",vocal);
    menu.addSubMenu("Live",live);
    auto items=host.list&&host.load?host.list():std::vector<Preset>{};
    if(!items.empty()){
        auto user=armix::native_mixer::makeMixerSvgMenu();
        for(size_t i=0;i<items.size();++i)user.addItem(firstUserId+int(i),items[i].name);
        menu.addSeparator();menu.addSubMenu("User presets",user);
    }
    auto safe=juce::Component::SafePointer<NativeTitaniumCompressorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset),
        [safe,items=std::move(items)](int r){
            if(!safe||!safe->isShowing()||r<=0||!safe->host.read)return;
            const auto current=safe->host.read();
            if(!current||!current->canEdit)return;
            if(r==1){safe->chosenPreset.reset();safe->addDraft(channelCompressorFactoryDefault);}
            else if(r>=firstFactoryId&&r<firstFactoryId+int(factory.size())){
                const auto& entry=factory[std::size_t(r-firstFactoryId)];
                safe->chosenPreset=std::pair{juce::String::fromUTF8(entry.name),entry.settings};
                safe->addDraft(entry.settings);
            }else if(r>=firstUserId&&std::size_t(r-firstUserId)<items.size()&&safe->host.load){
                const auto& item=items[std::size_t(r-firstUserId)];
                if(auto v=safe->host.load(item.id)){
                    safe->chosenPreset=std::pair{item.name,*v};safe->addDraft(*v);
                }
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
    if(!state)label(g,"No active instance",{516,0,150,36},10);
    g.setColour(juce::Colour(0xff6b7f89));g.drawRect(136,42,411,327);
    g.setColour(juce::Colour(0xff3d4f59));g.fillRect(137,43,409,325);
    g.setColour(juce::Colour(0xff111e25));g.fillRect(146,51,391,309);
    if(g.clipRegionIntersects({146,51,280,309}))paintGraph(g);
    if(g.clipRegionIntersects(meterBounds))paintMeters(g);
    if(g.clipRegionIntersects({0,36,136,h-36})||g.clipRegionIntersects({548,36,w-548,h-36}))paintScale(g);
    label(g,"SIDECHAIN",{562,303,64,31},9,juce::Colour(0xffbdcdd3),juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff263c43));g.fillRoundedRectangle(642.f,307.f,136.f,27.f,4.f);
    label(g,"INTERNAL / STEREO LINK",{642,307,136,27},9);
    g.setColour(juce::Colour(0xff576871));g.drawRect(getLocalBounds());
}
void NativeTitaniumCompressorEditor::paintOverChildren(juce::Graphics& g){
    if(state)armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,state->bypass);
}
void NativeTitaniumCompressorEditor::paintGraph(juce::Graphics& g){
    const auto x=[](float db){return float(plot.getX())+(db+60.f)*float(plot.getWidth())/60.f;};
    const auto y=[](float db){return float(plot.getBottom())-(db+60.f)*float(plot.getHeight())/60.f;};
    const auto* settings=presentedSettings();
    juce::Path curve;
    if(settings){
        // Transfer glow below the curve; theoretical gain reduction is the
        // gap to unity above the curve. The GR LED still shows live DSP telemetry.
        juce::Path gr;
        const auto startDb=juce::jlimit(-60.f,0.f,settings->thresholdDb-settings->kneeDb*.5f);
        gr.startNewSubPath(x(startDb),y(startDb));
        for(int i=0;i<=120;++i){
            const float db=-60.f+float(i)*.5f;
            const auto p=juce::Point<float>{x(db),y(transfer(db,*settings))};
            if(i==0)curve.startNewSubPath(p);else curve.lineTo(p);
            if(db>startDb)gr.lineTo(p);
        }
        auto transferFill=curve;
        transferFill.lineTo(x(0),y(-60));transferFill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x4a23dccb),0,y(0),
            juce::Colour(0x0b158e98),0,y(-60),false));
        g.fillPath(transferFill);
        if(settings->ratio>1.f&&startDb<0.f){
            gr.lineTo(x(0),y(0));gr.closeSubPath();
            const float lower=std::max(y(transfer(0,*settings)),y(0)+1.f);
            g.setGradientFill(juce::ColourGradient(juce::Colour(0x4dffbd60),0,y(0),
                juce::Colour(0x20d58239),0,lower,false));
            g.fillPath(gr);
        }
    }
    static const auto tickFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(8.5f,false,true);
    for(int a=-60;a<=0;a+=12){
        g.setColour(juce::Colour(0xff29424e));
        g.drawHorizontalLine(int(y(float(a))),float(plot.getX()),float(plot.getRight())+1);
        g.drawVerticalLine(int(x(float(a))),float(plot.getY()),float(plot.getBottom())+1);
        const juce::String tick(a);
        g.setColour(juce::Colour(0xff8faeb8));g.setFont(tickFont);
        g.drawFittedText(tick,{147,int(y(float(a)))-7,24,13},juce::Justification::centredRight,1);
        g.drawFittedText(tick,{int(x(float(a)))-15,plot.getBottom()+2,30,14},juce::Justification::centred,1);
    }
    label(g,"OUTPUT dB",{180,64,110,20},12,juce::Colour(0xffa7c8d5),juce::Justification::centredLeft);
    label(g,"INPUT",{340,64,65,20},12,juce::Colour(0xffa7c8d5),juce::Justification::centredRight);
    g.setColour(juce::Colour(0xff355260));const float dash[]{4,5};
    g.drawDashedLine({x(-60),y(-60),x(0),y(0)},dash,2,1.f);
    label(g,"GAIN REDUCTION",{294,87,110,13},9,juce::Colour(0xffe0aa67));
    if(!settings)return;
    g.setColour(juce::Colour(0x2480f1df));g.strokePath(curve,juce::PathStrokeType(4.f));
    g.setColour(juce::Colour(0xff80f1df));g.strokePath(curve,juce::PathStrokeType(1.65f));
    auto handle=[&](juce::Point<float> p,juce::Colour colour,GraphControl control,float radius){
        const bool hot=graphHover==control||graphDrag==control;
        const auto r=radius+(hot?1.f:0.f);
        const juce::Rectangle<float> cell{p.x-r,p.y-r,r*2.f,r*2.f};
        g.setColour(juce::Colour(0xff142530));g.fillEllipse(cell);
        g.setColour(colour);g.drawEllipse(cell,hot?2.f:1.4f);
    };
    const auto anchor=transferPoint(0.f,*settings);
    const auto ratio=anchor.translated(12.f,0.f);
    const auto teal=juce::Colour(0xff85f5df);
    const auto amber=juce::Colour(0xffffcc78);
    g.setColour(teal.withAlpha(.6f));g.drawLine({anchor,ratio},1.f);
    handle(transferPoint(settings->thresholdDb,*settings),amber,GraphControl::threshold,6.f);
    handle(ratio,teal,GraphControl::ratio,5.f);
    label(g,juce::String::fromUTF8("THRESHOLD \xe2\x86\x94"),{269,344,84,13},9,amber);
    label(g,juce::String::fromUTF8("RATIO \xe2\x86\x95"),{365,344,54,13},9,teal);
}
void NativeTitaniumCompressorEditor::paintMeters(juce::Graphics& g){
    g.drawImageAt(meterDeck,meterBounds.getX(),meterBounds.getY());
    for(int i=0;i<3;++i){
        const bool gr=i==2;
        const int x=laneX(i);
        const float v=gr?grDb(state?state->reduction:0.f)
                        :levelDb(state?(i==0?state->inputDb:state->outputDb):-96.f);
        const int height=meter::meterPitch*(gr?reductionCells(v):levelCells(v));
        if(height>0){
            juce::Graphics::ScopedSaveState clip(g);
            if(g.reduceClipRegion(x+1,gr?meterTop:meterTop+meterHeight-height,meter::meterWidth+2,height))
                g.drawImageAt(gr?reductionRamp:levelRamp,x+1,meterTop);
        }
        g.drawImageAt(gr?reductionGrille:levelGrille,x+2,meterTop);
        meterLabel(g,gr?juce::String(shownTenth(v)==0?0.f:-v,1):
                   v< -84.f?juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e"):juce::String(v,1),
                   {x-11,337,32,16},juce::Colour(gr?0xffffcb75:0xffd2e5eb));
    }
}
void NativeTitaniumCompressorEditor::paintScale(juce::Graphics& g){
    const auto* shown=presentedSettings();
    static const auto numeral=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,false,true);
    for(size_t i=0;i<controls.size();++i){
        const auto& c=controls[i];
        const Rect caption{c.centreX-52,c.captionY,104,15};
        if(g.clipRegionIntersects(caption))
            label(g,c.label,caption,10,juce::Colour(i==1?0xffdfbb7b:0xffc9dce2));
        const auto box=readoutBounds(c);
        if(!g.clipRegionIntersects(box))continue;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff102029),0,float(box.getY()),
            juce::Colour(0xff172b33),0,float(box.getBottom()),false));
        g.fillRoundedRectangle(box.toFloat(),4.f);
        g.setColour(juce::Colour(0xff304852));g.drawRoundedRectangle(box.toFloat().reduced(.5f),3.5f,1.f);
        g.setColour(juce::Colour(0xffe8f6fa));g.setFont(numeral);
        g.drawFittedText(shown?valueText(i,shown->*c.member):"--",box,juce::Justification::centred,1,.85f);
    }
}
void NativeTitaniumCompressorEditor::KnobLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float f,float from,float to,juce::Slider& s){
    const auto b=juce::Rectangle<float>{float(x),float(y),float(w),float(h)}.withSizeKeepingCentre(56.f,56.f);
    const auto c=b.getCentre();const float r=25.f;
    g.setColour(juce::Colour(0xff5a6c75));juce::Path path;path.addCentredArc(c.x,c.y,r,r,0,from,to,true);g.strokePath(path,juce::PathStrokeType(1.2f));
    auto ink=s.findColour(juce::Slider::rotarySliderFillColourId);
    if(f>0){
        juce::Path arc;arc.addCentredArc(c.x,c.y,r,r,0,from,from+f*(to-from),true);
        g.setColour(ink.withAlpha(.11f));g.strokePath(arc,juce::PathStrokeType(5.5f));
        g.setColour(ink.withAlpha(.20f));g.strokePath(arc,juce::PathStrokeType(3.8f));
        g.setColour(ink);g.strokePath(arc,juce::PathStrokeType(1.5f));
    }
    if(cap.isValid())g.drawImage(cap,b.withSizeKeepingCentre(54.f,54.f).translated(0.f,2.f));
    const auto a=from+f*(to-from);auto off=[&](float r2){return c+juce::Point<float>{std::sin(a)*r2,-std::cos(a)*r2};};
    const juce::Line<float> pointer{off(9),off(17)};
    g.setColour(ink.withAlpha(.21f));g.drawLine(pointer,3.6f);
    g.setColour(ink);g.drawLine(pointer,1.6f);
}
juce::AudioProcessorEditor* ChannelCompressorProcessor::createEditor(){return new NativeTitaniumCompressorEditor(*this);}
}
