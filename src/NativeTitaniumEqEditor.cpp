// SPDX-License-Identifier: AGPL-3.0-only
#include "NativeTitaniumEqEditor.h"
#include "NativeTitaniumEqAssets.h"
#include "NativeTitaniumFxControls.h"
#include "../engine/builtin_fx/ChannelEqFactoryPresets.h"
#include <complex>

namespace armix::builtin_fx {
namespace {
void paintText(juce::Graphics& g,const juce::String& text,juce::Rectangle<int> b,int px=11,
               juce::Colour ink=juce::Colour(0xffb4cbd5),juce::Justification align=juce::Justification::centred){
    g.setColour(ink);g.setFont(juce::FontOptions(float(px)));g.drawFittedText(text,b,align,1,.8f);
}
const juce::Image& lensHalo(size_t band, const std::array<juce::uint32,8>& colours){
    // One shared set of small radial sprites on the UI thread, no per-frame blur.
    static const auto cache=[&]{
        std::array<juce::Image,8> images;
        for(size_t i=0;i<images.size();++i){
            auto& image=images[i];image=juce::Image(juce::Image::ARGB,48,48,true);
            juce::Graphics g(image);const auto hue=juce::Colour(colours[i]);
            juce::ColourGradient edge(hue.withAlpha(.57f),24.f,24.f,hue.withAlpha(0.f),48.f,24.f,true);
            edge.addColour(.38,hue.withAlpha(.37f));edge.addColour(.68,hue.withAlpha(.10f));
            g.setGradientFill(edge);g.fillEllipse(0.f,0.f,48.f,48.f);
        }
        return images;
    }();
    return cache[band];
}
}
NativeTitaniumEqEditor::NativeTitaniumEqEditor(ChannelEqProcessor& fx):AudioProcessorEditor(fx){
    using namespace NativeTitaniumEqAssets;
    metal=juce::ImageFileFormat::loadFrom(eq_brushed_jpg,eq_brushed_jpgSize);
    look.cap=juce::ImageFileFormat::loadFrom(eq_knob_png,eq_knob_pngSize);setLookAndFeel(&look);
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
    for(auto* b:{&preset,&save,&slope}){armix::native_mixer::panelLcd(*b);addAndMakeVisible(*b);}
    addAndMakeVisible(close);addChildComponent(presetName);
    presetName.setTextToShowWhenEmpty("Preset name",juce::Colour(0xff95b3be));
    presetName.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff101516));
    presetName.setColour(juce::TextEditor::textColourId,juce::Colour(0xffecf8fb));
    presetName.setInputRestrictions(64);presetName.onReturnKey=[this]{completeSave(true);};
    presetName.onEscapeKey=[this]{completeSave(false);};
    close.onClick=[this]{if(auto* wnd=findParentComponentOfClass<juce::DocumentWindow>())wnd->closeButtonPressed();};
    preset.onClick=[this]{showPresets();};save.onClick=[this]{beginSave();};
    addAndMakeVisible(power);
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
    for(size_t i=0;i<knobs.size();++i)knobs[i].setBounds(692,78+97*int(i),61,61);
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
    if(!first&&!isShowing()&&host.read){bandDrag.reset();drafts={};submitted.reset();return;}
    const auto priorBypass=state?state->bypass:armix::ui::BuiltInFxBypass::none;
    state=host.read?host.read():std::optional<State>{};
    if(!state){bandDrag.reset();drafts={};submitted.reset();}
    else if(!state->canEdit)bandDrag.reset();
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
    power.present(armix::ui::captionPowerFromReadback(state.has_value(),
        state ? state->bypass : armix::ui::BuiltInFxBypass::none),
        state && state->canPower && bool(host.power));
    preset.setEnabled(edit&&!state->pending&&!anyDraft()&&host.list&&host.recall);
    save.setEnabled(edit&&!state->pending&&!anyDraft()&&bool(host.save));
    const bool changed=refreshCurve();
    if(first||changed||priorBypass!=(state?state->bypass:armix::ui::BuiltInFxBypass::none))repaint();
}
bool NativeTitaniumEqEditor::refreshCurve(){
    if(!state){const bool changed=plotted.has_value();plotted.reset();curve.clear();return changed;}
    if(plotted&&plottedRate==state->rate&&std::equal(plotted->begin(),plotted->end(),
             state->bands.begin(),[](const auto& a,const auto& b){return same(a,b);}))return false;
    plotted=state->bands;plottedRate=state->rate;curve.clear();
    std::array<ChannelEq::PreparedBandEdit,ChannelEq::bandCount> compiled{};
    for(size_t n=0;n<compiled.size();++n){
        bandCurves[n].clear();bandFills[n].clear();
        (void)ChannelEq::prepareBandEdit(n,state->bands[n],state->rate,compiled[n]);
    }
    constexpr int steps=246;
    const auto left=float(plot.getX()),right=toX(maxHz());
    for(int i=0;i<=steps;++i){
        const auto x=left+(right-left)*float(i)/float(steps);
        const auto f=std::min(maxHz(),fromX(x));
        const auto z=std::polar(1.,-juce::MathConstants<double>::twoPi*f/state->rate);
        const auto zz=z*z;double mag=1.;
        for(size_t n=0;n<compiled.size();++n){
            const auto& b=compiled[n];if(b.sections==0||!state->bands[n].enabled)continue;
            double bandMag=1.;
            for(size_t j=0;j<b.sections;++j){
                const auto& c=b.coefficients[j];const auto divisor=std::abs(1.+c[3]*z+c[4]*zz);
                if(divisor>1.e-12)bandMag*=std::abs(c[0]+c[1]*z+c[2]*zz)/divisor;
            }
            mag*=bandMag;
            const auto y=toY(20.*std::log10(std::max(1.e-12,bandMag)));
            if(i==0)bandCurves[n].startNewSubPath(x,y);else bandCurves[n].lineTo(x,y);
        }
        const auto y=toY(20.*std::log10(std::max(1.e-12,mag)));
        if(i==0)curve.startNewSubPath(x,y);else curve.lineTo(x,y);
    }
    for(size_t n=0;n<bandCurves.size();++n){
        if(bandCurves[n].isEmpty())continue;
        auto& fill=bandFills[n];fill=bandCurves[n];
        fill.lineTo(right,toY(0));fill.lineTo(left,toY(0));fill.closeSubPath();
    }
    return true;
}
void NativeTitaniumEqEditor::mouseDown(const juce::MouseEvent& e){
    movingTitle=e.y<36&&e.mods.isLeftButtonDown();bandDrag.reset();
    if(movingTitle&&getTopLevelComponent()!=this)dragger.startDraggingComponent(getTopLevelComponent(),e);
    if(!state||!plot.expanded(7).contains(e.getPosition())||!e.mods.isLeftButtonDown())return;
    float distance=11.f;size_t closest=selected;
    for(size_t i=0;i<state->bands.size();++i){
        const auto& band=state->bands[i];const auto d=juce::Point<float>{toX(band.frequencyHz),toY(cut(i)?0:band.gainDb)}.getDistanceFrom(e.position);
        if(d<distance||(d==distance&&i==selected)){distance=d;closest=i;}
    }
    if(distance>=11.f)return;
    select(closest);
    if(state&&state->canEdit)bandDrag=BandDrag{closest,e.position,editableBand(closest)};
}
void NativeTitaniumEqEditor::mouseDrag(const juce::MouseEvent& e){
    if(movingTitle&&getTopLevelComponent()!=this)dragger.dragComponent(getTopLevelComponent(),e,nullptr);
    if(!bandDrag||!state||!state->canEdit)return;
    const auto& d=*bandDrag;const auto offset=e.position-d.start;
    const auto current=editableBand(d.index);
    auto value=current;
    // A click near the edge of a lens must not jump frequency/gain.
    value.frequencyHz=std::clamp(float(double(d.initial.frequencyHz)*
        std::pow(1000.,double(offset.x)/plot.getWidth())),20.f,float(maxHz()));
    if(!cut(d.index))value.gainDb=std::clamp(d.initial.gainDb-36.f*offset.y/float(plot.getHeight()),-18.f,18.f);
    if(same(current,value))return;
    // Publish enable and position in the same existing (lease-checked) band edit.
    // No separate Power action; rack/global bypass is independent.
    value.enabled=true;
    setDraft(d.index,value);
}
void NativeTitaniumEqEditor::showPresets(){
    if(!host.list||!host.recall||!state||!state->canEdit)return;
    using namespace peq_presets;
    auto entries=host.list();auto menu=armix::native_mixer::makeMixerSvgMenu();
    constexpr std::array<const char*,4> names{"Vocal & Singing","Podcast & Radio","Music","Utility"};
    std::array<juce::PopupMenu,4> groups;
    for(std::size_t i=0;i<factory.size();++i){
        const auto& p=factory[i];
        groups[static_cast<std::size_t>(p.group)].addItem(int(i+1),p.name);
    }
    for(std::size_t i=0;i<groups.size();++i)menu.addSubMenu(names[i],groups[i]);
    auto user=armix::native_mixer::makeMixerSvgMenu();
    for(std::size_t i=0;i<entries.size();++i)user.addItem(int(factory.size()+i+1),entries[i].name);
    menu.addSeparator();
    menu.addSubMenu("My Presets",user,!entries.empty());
    auto safe=juce::Component::SafePointer<NativeTitaniumEqEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset),[safe,entries=std::move(entries)](int n){
        if(!safe||!safe->isShowing()||n<=0||!safe->host.recall)return;
        const auto i=std::size_t(n-1);
        if(i<factory.size())(void)safe->host.recall(juce::String::fromUTF8(factory[i].id.data()));
        else if(i-factory.size()<entries.size())(void)safe->host.recall(entries[i-factory.size()].id);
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
    g.fillAll(juce::Colour(0xff202427));
    g.setColour(juce::Colour(0xff080c0e));g.fillRect(0,36,650,318);
    if(metal.isValid()){
        juce::Graphics::ScopedSaveState layer(g);g.reduceClipRegion(650,36,145,318);g.setOpacity(.23f);
        g.drawImage(metal,juce::Rectangle<float>{650,36,145,318},juce::RectanglePlacement::stretchToFit);
    }
    armix::ui::titanium_fx::paintCaption(g,getWidth());
    paintText(g,"ArSonMix / PARAMETRIC EQ",{17,0,280,36},12,juce::Colour(0xffdfedf5),juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff1b2022));g.fillRect(0,396,795,27);
    paintText(g,state?"NATIVE EQ  /  ACCEPTED READBACK":"NO CURRENT FX INSTANCE",{12,397,640,22},10,
        juce::Colour(0xff9eb9c2),juce::Justification::centredLeft);
    paintGraph(g);paintReadout(g);g.setColour(juce::Colour(0xff536872));g.drawRect(getLocalBounds());
}
void NativeTitaniumEqEditor::paintOverChildren(juce::Graphics& g){
    // Band switches retain their own glyphs; they are not insert power.
    for(std::size_t i=0;i<powers.size();++i){
        const auto c=powers[i].getBounds().toFloat().getCentre();
        g.setColour(juce::Colour(state&&state->bands[i].enabled?bandInk[i]:0xff78939f));
        juce::Path ring;ring.addCentredArc(c.x,c.y,4.2f,4.2f,0.f,.7f,juce::MathConstants<float>::twoPi-.7f,true);
        g.strokePath(ring,juce::PathStrokeType(1.15f));
        g.drawLine(c.x,c.y-5.6f,c.x,c.y-.9f,1.15f);
    }
    if(state)armix::ui::paintBuiltInFxBypass(g,getLocalBounds(),37,state->bypass);
}
void NativeTitaniumEqEditor::paintGraph(juce::Graphics& g){
    const std::array<float,10> marks{20,50,100,200,500,1000,2000,5000,10000,20000};
    for(float hz:marks){const auto x=toX(hz);g.setColour(juce::Colour(0xff283234));g.drawVerticalLine(int(x),float(plot.getY()),float(plot.getBottom()));
        paintText(g,hz<1000?juce::String(int(hz)):juce::String(int(hz/1000))+"k",{int(x)-14,323,28,22},10);}
    for(int db=-18;db<=18;db+=6){const auto y=toY(db);g.setColour(juce::Colour(0xff283234));g.drawHorizontalLine(int(y),float(plot.getX()),float(plot.getRight()));
        paintText(g,(db>0?"+":"")+juce::String(db),{3,int(y)-6,26,13},10,juce::Colour(0xffb5c2bf),juce::Justification::centredLeft);}
    if(!state)return;
    {
        juce::Graphics::ScopedSaveState clipped(g);g.reduceClipRegion(plot);
        const float zero=toY(0);
        for(size_t i=0;i<bandCurves.size();++i){
            const auto& shape=bandCurves[i];
            if(shape.isEmpty())continue;
            const auto bounds=shape.getBounds();
            const auto tone=juce::Colour(bandInk[i]);
            const bool focus=i==selected;
            const float strength=focus?.39f:.25f;
            if(bounds.getHeight()>=1.f){
                // A bell can cross unity; keep both lobes saturated away from zero.
                const float top=bounds.getY(),bottom=bounds.getBottom();
                const float lo=std::min(top,zero),hi=std::max(bottom,zero);
                juce::ColourGradient tint(tone.withAlpha(top<zero?strength:.025f),0.f,lo,
                    tone.withAlpha(bottom>zero?strength:.025f),0.f,hi,false);
                if(lo<zero&&zero<hi)tint.addColour((zero-lo)/(hi-lo),tone.withAlpha(.025f));
                g.setGradientFill(tint);g.fillPath(bandFills[i]);
                if(focus){g.setColour(tone.withAlpha(.20f));g.strokePath(shape,juce::PathStrokeType(5.f));}
                g.setColour(tone.withAlpha(focus?.96f:.72f));g.strokePath(shape,juce::PathStrokeType(focus?1.65f:1.f));
            }
        }
        // The composite is brighter than individual bands, never a fake spectrum.
        g.setColour(juce::Colour(0x2848bdfa));g.strokePath(curve,juce::PathStrokeType(7.f));
        g.setColour(juce::Colour(0x887ad7ff));g.strokePath(curve,juce::PathStrokeType(3.6f));
        g.setColour(juce::Colour(0xffd7f3ff));g.strokePath(curve,juce::PathStrokeType(1.65f));
    }
    const auto lens=[&](size_t i){
        const auto& b=state->bands[i];const auto x=toX(b.frequencyHz),y=toY(cut(i)?0:b.gainDb);
        const auto tone=juce::Colour(bandInk[i]);const bool focus=i==selected;
        if(b.enabled){
            const float halo=focus?39.f:30.f;
            g.setOpacity(focus?.90f:.68f);
            g.drawImage(lensHalo(i,bandInk),{x-halo*.5f,y-halo*.5f,halo,halo},juce::RectanglePlacement::stretchToFit);
            g.setOpacity(1.f);
        }
        g.setColour(juce::Colour(0xe0070c10));g.fillEllipse(x-7.f,y-6.f,14.f,14.f);
        juce::ColourGradient glass(b.enabled?tone.interpolatedWith(juce::Colours::white,.60f):tone.withMultipliedBrightness(.29f),x,y-6.f,
            b.enabled?tone.withMultipliedBrightness(.53f):juce::Colour(0xff0d171b),x,y+6.f,false);
        if(b.enabled)glass.addColour(.49,tone);
        g.setGradientFill(glass);g.fillEllipse(x-6.f,y-6.f,12.f,12.f);
        g.setColour(tone.withAlpha(b.enabled?.95f:.55f));g.drawEllipse(x-6.f,y-6.f,12.f,12.f,1.f);
        if(focus){
            g.setColour(tone.interpolatedWith(juce::Colours::white,.4f).withAlpha(b.enabled?.88f:.50f));
            g.drawEllipse(x-9.f,y-9.f,18.f,18.f,1.1f);
        }
    };
    for(size_t i=0;i<state->bands.size();++i)if(i!=selected)lens(i);
    lens(selected);
}
void NativeTitaniumEqEditor::paintReadout(juce::Graphics& g){
    const auto ink=juce::Colour(bandInk[selected]);paintText(g,bandNames[selected],{662,39,126,25},10,ink);
    for(int i=0;i<3;++i){
        if(i>0&&cut(selected))continue;
        const int y=63+97*i;paintText(g,i==0?"FREQ":i==1?"GAIN":"Q",{662,y,126,22},10);
        g.setColour(juce::Colour(0xff090d0f));g.fillRoundedRectangle(668,float(y+76),109,17,3);
        juce::String read="--";
        if(state){const auto& b=state->bands[selected];
            read=i==0?juce::String(b.frequencyHz,0)+" Hz":i==1?(cut(selected)?"--":juce::String(b.gainDb,1)+" dB"):juce::String(b.q,2);}
        paintText(g,read,{668,y+76,109,17},11);
    }
}
void NativeTitaniumEqEditor::KnobLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s){
    const auto ink=s.findColour(juce::Slider::rotarySliderFillColourId);
    using namespace armix::ui::titanium_fx;
    const auto lamp=s.isEnabled()?KnobLamp::bright:KnobLamp::inactive;
    paintKnob(g,x,y,w,h,pos,start,end,ink,cap,lamp,59.f,1.f,1.f,false,0.f);
}
juce::AudioProcessorEditor* ChannelEqProcessor::createEditor(){return new NativeTitaniumEqEditor(*this);}
}
