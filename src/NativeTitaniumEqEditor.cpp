// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeTitaniumEqEditor.h"
#include "NativeTitaniumEqAssets.h"
#include <complex>

namespace armix::builtin_fx {
namespace {
void paintText(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> b,int px=11,
               juce::Colour ink=juce::Colour(0xffb4cbd5),juce::Justification align=juce::Justification::centred){
    g.setColour(ink);g.setFont(juce::FontOptions(float(px)));g.drawFittedText(text,b,align,1,.8f);
}
}
NativeTitaniumEqEditor::NativeTitaniumEqEditor(ChannelEqProcessor& fx):AudioProcessorEditor(fx){
    using namespace NativeTitaniumEqAssets;
    metal=juce::ImageFileFormat::loadFrom(eq_brushed_jpg,eq_brushed_jpgSize);
    look.cap=juce::ImageFileFormat::loadFrom(eq_knob_png,eq_knob_pngSize);setLookAndFeel(&look);
    if(auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(eq_power_svg,eq_power_svgSize)))
        powerFace=juce::Drawable::createFromSVG(*xml);
    for(size_t i=0;i<knobs.size();++i){
        auto& k=knobs[i];k.setTitle(i==0?"Frequency":i==1?"Gain":"Q");
        k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);k.setScrollWheelEnabled(false);
        k.onValueChange=[this,i]{editKnob(i,float(knobs[i].getValue()));};addAndMakeVisible(k);
    }
    for(size_t i=0;i<selects.size();++i){
        auto& k=selects[i];k.setButtonText(bandNames[i]);k.onClick=[this,i]{select(i);};
        k.setColour(juce::TextButton::textColourOffId,juce::Colour(bandInk[i]));
        auto& p=powers[i];p.setButtonText({});p.setTitle(juce::String(bandNames[i])+" enable");
        p.onClick=[this,i]{toggleBand(i);};
        armix::native_mixer::panelRibbonGlass(k);armix::native_mixer::panelLcd(p);
        addAndMakeVisible(k);addAndMakeVisible(p);
    }
    for(auto* b:{&preset,&save,&power,&slope}){armix::native_mixer::panelLcd(*b);addAndMakeVisible(*b);}
    addAndMakeVisible(close);addChildComponent(presetName);
    presetName.setTextToShowWhenEmpty("Preset name",juce::Colour(0xff95b3be));
    presetName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff0f2532));
    presetName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffecf8fb));
    presetName.setInputRestrictions(64);presetName.onReturnKey=[this]{completeSave(true);};
    presetName.onEscapeKey=[this]{completeSave(false);};
    close.onClick=[this]{if(auto* wnd=findParentComponentOfClass<juce::DocumentWindow>())wnd->closeButtonPressed();};
    preset.onClick=[this]{showPresets();};save.onClick=[this]{beginSave();};
    power.setButtonText({});power.setTitle("Parametric EQ power");
    power.onClick=[this]{if(state&&state->canPower&&host.power)(void)host.power(!state->slotBypassed);};
    slope.onClick=[this]{
        if(!state||!state->canEdit||!cut(selected))return;
        auto value=editableBand(selected);
        value.slope=value.slope==Slope::db12?Slope::db24:Slope::db12;
        setDraft(selected,value);
    };
    setSize(795,423);sync(true);startTimerHz(24);
}
NativeTitaniumEqEditor::~NativeTitaniumEqEditor(){stopTimer();setLookAndFeel(nullptr);}
void NativeTitaniumEqEditor::bindHost(Host h){host=std::move(h);sync(true);}
void NativeTitaniumEqEditor::resized(){
    for(size_t i=0;i<knobs.size();++i)knobs[i].setBounds(695,82+97*int(i),53,53);
    for(size_t i=0;i<selects.size();++i){
        const int x=9+97*int(i);
        selects[i].setBounds(x,363,69,29);powers[i].setBounds(x+69,363,24,29);
    }
    preset.setBounds(332,7,125,24);save.setBounds(467,7,72,24);presetName.setBounds(332,7,207,24);
    power.setBounds(733,7,24,24);close.setBounds(761,7,24,24);slope.setBounds(668,331,109,20);
}
double NativeTitaniumEqEditor::maxHz()const{return state?std::clamp(state->rate*.45,20.1,20000.):20000.;}
float NativeTitaniumEqEditor::toX(double f){return float(plot.getX())+float(std::log(std::clamp(f,20.,20000.)/20.)/std::log(1000.))*float(plot.getWidth());}
float NativeTitaniumEqEditor::toY(double d){return float(plot.getY())+float((18.-std::clamp(d,-18.,18.))/36.)*float(plot.getHeight());}
double NativeTitaniumEqEditor::fromX(float x){return 20.*std::pow(1000.,std::clamp(double(x-plot.getX())/plot.getWidth(),0.,1.));}
bool NativeTitaniumEqEditor::same(const Band& a,const Band& b){
    return a.enabled==b.enabled&&a.slope==b.slope&&std::abs(a.frequencyHz-b.frequencyHz)<.001f&&
        std::abs(a.gainDb-b.gainDb)<.0001f&&std::abs(a.q-b.q)<.0001f;
}
void NativeTitaniumEqEditor::select(size_t n){selected=n;sync(true);}
void NativeTitaniumEqEditor::setDraft(size_t i,Band b){
    if(!state||!state->canEdit)return;
    b.frequencyHz=std::clamp(b.frequencyHz,20.f,float(maxHz()));
    ChannelEq::PreparedBandEdit check;
    if(ChannelEq::prepareBandEdit(i,b,state->rate,check))drafts[i]=b;
}
void NativeTitaniumEqEditor::toggleBand(size_t i){
    if(!state)return;
    auto b=editableBand(i);
    b.enabled=!b.enabled;setDraft(i,b);
}
void NativeTitaniumEqEditor::editKnob(size_t i,float x){
    if(!state||!state->canEdit)return;
    auto b=editableBand(selected);
    if(i==0)b.frequencyHz=x;else if(i==1)b.gainDb=x;else b.q=x;
    setDraft(selected,b);
}
Band NativeTitaniumEqEditor::editableBand(size_t i)const{
    return drafts[i].value_or(submitted&&submitted->index==i?submitted->value:state->bands[i]);
}
bool NativeTitaniumEqEditor::anyDraft()const{
    return std::any_of(drafts.begin(),drafts.end(),[](const auto& x){return x.has_value();});
}
void NativeTitaniumEqEditor::sync(bool first){
    if(!first&&!isShowing()&&host.read){movingBand=false;drafts={};submitted.reset();return;}
    state=host.read?host.read():std::optional<State>{};
    if(!state){drafts={};submitted.reset();}
    if(state&&!state->pending)submitted.reset();
    if(!first&&state&&state->canEdit&&!state->pending&&host.edit){
        for(size_t n=0;n<drafts.size();++n){
            const auto index=(nextDraft+n)%drafts.size();
            if(!drafts[index])continue;
            const auto value=*drafts[index];drafts[index].reset();nextDraft=(index+1)%drafts.size();
            if(host.edit(index,value))submitted=Draft{index,value};
            state=host.read();break;
        }
    }
    if(state){
        auto value=editableBand(selected);
        if(std::abs(knobs[0].getMaximum()-maxHz())>.001){
            knobs[0].setRange(20.,maxHz(),.1);
            knobs[0].setSkewFactorFromMidPoint(std::sqrt(maxHz()*20.));
        }
        if(knobs[1].getMinimum()!=-18.)knobs[1].setRange(-18.,18.,.1);
        if(knobs[2].getMinimum()!=.2)knobs[2].setRange(.2,12.,.01);
        const std::array<float,3> values{value.frequencyHz,value.gainDb,value.q};
        for(size_t n=0;n<knobs.size();++n){
            auto& k=knobs[n];k.setColour(juce::Slider::rotarySliderFillColourId,juce::Colour(bandInk[selected]));
            if(!k.isMouseButtonDown())k.setValue(values[n],juce::dontSendNotification);
        }
        for(size_t n=0;n<powers.size();++n){
            powers[n].setToggleState(state->bands[n].enabled,juce::dontSendNotification);
            selects[n].setToggleState(n==selected,juce::dontSendNotification);
        }
        slope.setButtonText(value.slope==Slope::db12?"12 dB/oct":"24 dB/oct");
    }
    const bool edit=state&&state->canEdit;
    for(size_t n=0;n<knobs.size();++n){knobs[n].setEnabled(edit&&!(cut(selected)&&n>0));knobs[n].setVisible(!(cut(selected)&&n>0));}
    for(auto& p:powers)p.setEnabled(edit);
    slope.setVisible(cut(selected));slope.setEnabled(edit);
    power.setEnabled(state&&state->canPower&&bool(host.power));
    power.setToggleState(state&&state->bypass==armix::ui::BuiltInFxBypass::none,juce::dontSendNotification);
    preset.setEnabled(edit&&!state->pending&&!anyDraft()&&host.list&&host.recall);
    save.setEnabled(edit&&!state->pending&&!anyDraft()&&bool(host.save));
    refreshCurve();repaint();
}
void NativeTitaniumEqEditor::refreshCurve(){
    if(!state){plotted.reset();curve.clear();return;}
    if(plotted&&plottedRate==state->rate&&std::equal(plotted->begin(),plotted->end(),
             state->bands.begin(),[](auto& a,auto& b){return same(a,b);}))return;
    plotted=state->bands;plottedRate=state->rate;curve.clear();
    std::array<ChannelEq::PreparedBandEdit,8> compiled{};
    for(size_t n=0;n<compiled.size();++n)(void)ChannelEq::prepareBandEdit(n,state->bands[n],state->rate,compiled[n]);
    for(int i=0;i<=246;++i){
        const auto x=float(plot.getX())+(toX(maxHz())-float(plot.getX()))*float(i)/246.f;
        const auto f=std::min(maxHz(),fromX(x));
        const auto z=std::polar(1.,-juce::MathConstants<double>::twoPi*f/state->rate);
        const auto zz=z*z;double mag=1.;
        for(const auto& b:compiled)for(size_t j=0;j<b.sections;++j){
            const auto& c=b.coefficients[j];const auto divisor=std::abs(1.+c[3]*z+c[4]*zz);
            if(divisor>1.e-12)mag*=std::abs(c[0]+c[1]*z+c[2]*zz)/divisor;
        }
        const auto y=toY(20.*std::log10(std::max(1.e-12,mag)));
        if(i==0)curve.startNewSubPath(x,y);else curve.lineTo(x,y);
    }
}
void NativeTitaniumEqEditor::mouseDown(const juce::MouseEvent& e){
    movingTitle=e.y<36&&e.mods.isLeftButtonDown();movingBand=false;
    if(movingTitle&&getTopLevelComponent()!=this)dragger.startDraggingComponent(getTopLevelComponent(),e);
    if(!state||!plot.contains(e.getPosition())||!e.mods.isLeftButtonDown())return;
    float distance=1000;size_t closest=0;
    for(size_t i=0;i<state->bands.size();++i){
        const auto& band=state->bands[i];auto d=juce::Point<float>{toX(band.frequencyHz),toY(cut(i)?0:band.gainDb)}.getDistanceFrom(e.position);
        if(d<distance){distance=d;closest=i;}
    }
    if(distance<11){select(closest);movingBand=state&&state->canEdit;}
}
void NativeTitaniumEqEditor::mouseDrag(const juce::MouseEvent& e){
    if(movingTitle&&getTopLevelComponent()!=this)dragger.dragComponent(getTopLevelComponent(),e,nullptr);
    if(!movingBand||!state||!state->canEdit)return;
    auto b=editableBand(selected);
    b.frequencyHz=float(fromX(e.position.x));
    if(!cut(selected))b.gainDb=std::clamp(18.f-36.f*(e.position.y-float(plot.getY()))/float(plot.getHeight()),-18.f,18.f);
    setDraft(selected,b);
}
void NativeTitaniumEqEditor::showPresets(){
    if(!host.list||!host.recall||!state||!state->canEdit)return;
    auto entries=host.list();auto menu=armix::native_mixer::makeMixerSvgMenu();
    if(entries.empty())menu.addItem(1,"No saved presets",false);
    for(size_t i=0;i<entries.size();++i)menu.addItem(int(i+1),entries[i].name);
    auto safe=juce::Component::SafePointer<NativeTitaniumEqEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset),[safe,entries=std::move(entries)](int n){
        if(safe&&safe->isShowing()&&n>0&&size_t(n)<=entries.size()&&safe->host.recall)
            (void)safe->host.recall(entries[size_t(n-1)].id);
    });
}
void NativeTitaniumEqEditor::beginSave(){
    if(!state||state->pending||anyDraft()||!host.save)return;
    preset.setVisible(false);save.setVisible(false);presetName.clear();presetName.setVisible(true);presetName.grabKeyboardFocus();
}
void NativeTitaniumEqEditor::completeSave(bool yes){
    if(yes&&state&&!state->pending&&!anyDraft()&&host.save){
        const auto name=presetName.getText().trim();if(name.isNotEmpty())(void)host.save(name);
    }
    presetName.setVisible(false);preset.setVisible(true);save.setVisible(true);preset.grabKeyboardFocus();
}
void NativeTitaniumEqEditor::paint(juce::Graphics& g){
    g.fillAll(juce::Colour(0xff223038));
    g.setColour(juce::Colour(0xff112330));g.fillRect(0,36,650,318);
    if(metal.isValid()){
        juce::Graphics::ScopedSaveState layer(g);g.reduceClipRegion(650,36,145,318);g.setOpacity(.23f);
        g.drawImage(metal,juce::Rectangle<float>{650,36,145,318},juce::RectanglePlacement::stretchToFit);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff33424d),0,0,juce::Colour(0xff101b22),0,36,false));
    g.fillRect(0,0,795,36);
    paintText(g,"ArSonMix / PARAMETRIC EQ",{17,0,280,36},12,juce::Colour(0xffdfedf5),juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff1d2b34));g.fillRect(0,396,795,27);
    paintText(g,state?"NATIVE EQ  /  ACCEPTED READBACK":"NO CURRENT FX INSTANCE",{12,397,640,22},10,
        juce::Colour(0xff9eb9c2),juce::Justification::centredLeft);
    paintGraph(g);paintReadout(g);g.setColour(juce::Colour(0xff536872));g.drawRect(getLocalBounds());
}
void NativeTitaniumEqEditor::paintOverChildren(juce::Graphics& g){
    if(state)armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,state->bypass);
    if(powerFace)powerFace->drawWithin(g,power.getBounds().toFloat().reduced(4),juce::RectanglePlacement::centred,
        state&&state->canPower&&state->bypass==armix::ui::BuiltInFxBypass::none?1.f:.35f);
    // The caption segment is a real power button, not a 3-letter label
    // forced into its narrow Figma hit area.
    for(std::size_t i=0;i<powers.size();++i){
        const auto c=powers[i].getBounds().toFloat().getCentre();
        g.setColour(juce::Colour(state&&state->bands[i].enabled?bandInk[i]:0xff78939f));
        juce::Path ring;ring.addCentredArc(c.x,c.y,4.2f,4.2f,0.f,.7f,juce::MathConstants<float>::twoPi-.7f,true);
        g.strokePath(ring,juce::PathStrokeType(1.15f));
        g.drawLine(c.x,c.y-5.6f,c.x,c.y-.9f,1.15f);
    }
}
void NativeTitaniumEqEditor::paintGraph(juce::Graphics& g){
    const std::array<float,10> marks{20,50,100,200,500,1000,2000,5000,10000,20000};
    for(float hz:marks){const auto x=toX(hz);g.setColour(juce::Colour(0xff253e4e));g.drawVerticalLine(int(x),float(plot.getY()),float(plot.getBottom()));
        paintText(g,hz<1000?juce::String(int(hz)):juce::String(int(hz/1000))+"k",{int(x)-14,323,28,22},10);}
    for(int db=-18;db<=18;db+=6){const auto y=toY(db);g.setColour(juce::Colour(0xff253e4e));g.drawHorizontalLine(int(y),float(plot.getX()),float(plot.getRight()));
        paintText(g,(db>0?"+":"")+juce::String(db),{3,int(y)-6,26,13},10,juce::Colour(0xffa0bdca),juce::Justification::centredLeft);}
    if(!state)return;
    g.setColour(juce::Colour(0xff90e8ee));g.strokePath(curve,juce::PathStrokeType(1.75f));
    for(size_t i=0;i<8;++i){const auto& b=state->bands[i];const auto x=toX(b.frequencyHz),y=toY(cut(i)?0:b.gainDb);
        const auto tone=juce::Colour(bandInk[i]);g.setColour(tone.withAlpha(.19f));if(i==selected)g.fillEllipse(x-12,y-12,24,24);
        g.setColour(b.enabled?tone:juce::Colour(0xff162c39));g.fillEllipse(x-5,y-5,10,10);
        g.setColour(tone);g.drawEllipse(x-5,y-5,10,10,1.5f);}
}
void NativeTitaniumEqEditor::paintReadout(juce::Graphics& g){
    const auto ink=juce::Colour(bandInk[selected]);paintText(g,bandNames[selected],{662,39,126,25},10,ink);
    for(int i=0;i<3;++i){
        if(i>0&&cut(selected))continue;
        const int y=63+97*i;paintText(g,i==0?"FREQ":i==1?"GAIN":"Q",{662,y,126,22},10);
        g.setColour(juce::Colour(0xff15232e));g.fillRoundedRectangle(668,float(y+76),109,17,3);
        juce::String read="--";
        if(state){const auto& b=state->bands[selected];
            read=i==0?juce::String(b.frequencyHz,0)+" Hz":i==1?(cut(selected)?"--":juce::String(b.gainDb,1)+" dB"):juce::String(b.q,2);}
        paintText(g,read,{668,y+76,109,17},11);
    }
}
void NativeTitaniumEqEditor::KnobLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s){
    auto b=juce::Rectangle<float>{float(x),float(y),float(w),float(h)}.withSizeKeepingCentre(49,49);
    auto c=b.getCentre();auto ink=s.findColour(juce::Slider::rotarySliderFillColourId);
    auto arc=[&](float angle,float thickness,juce::Colour col){
        juce::Path p;p.addCentredArc(c.x,c.y,23,23,0,start,angle,true);g.setColour(col);g.strokePath(p,juce::PathStrokeType(thickness));};
    arc(end,1.f,juce::Colour(0xff526a75));if(pos>0){const auto a=start+pos*(end-start);arc(a,3.7f,ink.withAlpha(.18f));arc(a,1.5f,ink);}
    if(cap.isValid())g.drawImage(cap,b.withSizeKeepingCentre(39,39));
    const auto a=start+pos*(end-start);
    auto at=[&](float r){return c+juce::Point<float>{std::sin(a)*r,-std::cos(a)*r};};
    g.setColour(ink);g.drawLine({at(8.f),at(16.f)},1.3f);
}
juce::AudioProcessorEditor* ChannelEqProcessor::createEditor(){return new NativeTitaniumEqEditor(*this);}
}
