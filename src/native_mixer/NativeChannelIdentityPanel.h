// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include "../NativeChannelAppearanceStore.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>

namespace armix::native_mixer {
// Draft values are local to this view. Workspace and request revisions are
// captured from the accepted graph; only the canonical store can save them.
struct ChannelIdentityDraft {
    juce::String id,epoch,graph,roster,revision,workspace,title,name,color,icon;
    bool writable=false;

    static std::optional<ChannelIdentityDraft> read(const juce::var& snapshot,const juce::String& id){
        const auto graph=snapshot.getProperty("graph",{});
        const auto appearanceState=snapshot.getProperty("channelAppearance",{});
        if(snapshot.getProperty("mixerSession",{}).getProperty("authority",{}).toString()!="CHANNEL_ID"||
           appearanceState.getProperty("schema",{}).toString()!="arsonmix.native.channel-appearance.v1")return {};
        const auto channels=graph.getProperty("channels",{});
        const auto* rows=channels.getArray();if(!rows)return {};
        int ordinal=0;
        for(const auto& row:*rows){
            const auto main=row.getProperty("role",{}).toString()=="MAIN";
            if(!main)++ordinal;
            if(row.getProperty("id",{}).toString()!=id)continue;
            ChannelIdentityDraft d;
            d.id=id;d.title=main?juce::String("MAIN"):"CH "+juce::String(ordinal).paddedLeft('0',2);
            d.epoch=snapshot.getProperty("device",{}).getProperty("epoch",{}).toString();
            d.graph=graph.getProperty("revision",{}).toString();
            d.roster=graph.getProperty("rosterRevision",{}).toString();
            d.workspace=snapshot.getProperty("workspaceGeneration",{}).toString();
            d.revision=appearanceState.getProperty("revision",{}).toString();
            d.name=row.getProperty("name",{}).toString();d.color=main?"#9c6276":"#1699cd";
            d.icon=appearance::Store::icons().front();
            const auto entries=appearanceState.getProperty("entries",{});
            if(const auto* list=entries.getArray())for(const auto& entry:*list)
                if(entry.getProperty("id",{}).toString()==id){
                    d.name=entry.getProperty("name",{}).toString();
                    d.color=entry.getProperty("color",{}).toString();
                    d.icon=appearance::Store::resolvedIcon(entry);
                    break;
                }
            std::uint64_t check{};
            d.writable=appearanceState.getProperty("readOnly",{})==juce::var(false)&&
                (graph.getProperty("capabilities",{}).getProperty("callbackOwnsChannelIds",false)==juce::var(true)||
                 graph.getProperty("bindingState",{}).toString()=="NEEDS_REMAP")&&
                appearance::Store::decimal(d.id,check)&&appearance::Store::decimal(d.epoch,check)&&
                appearance::Store::decimal(d.graph,check)&&appearance::Store::decimal(d.roster,check)&&
                appearance::Store::decimal(d.revision,check,true)&&appearance::Store::decimal(d.workspace,check,true);
            return d;
        }
        return {};
    }
    bool sameValues(const ChannelIdentityDraft& d)const{
        return id==d.id&&name==d.name&&color.equalsIgnoreCase(d.color)&&icon==d.icon;
    }
    juce::var request()const{
        auto v=std::make_unique<juce::DynamicObject>();
        v->setProperty("requestId","native-identity-"+juce::Uuid().toString());
        v->setProperty("channelId",id);v->setProperty("deviceEpoch",epoch);
        v->setProperty("graphRevision",graph);v->setProperty("rosterRevision",roster);
        v->setProperty("appearanceRevision",revision);v->setProperty("name",name);
        v->setProperty("color",color);v->setProperty("icon",icon);v->setProperty("iconSelectionExplicit",true);
        return juce::var(v.release());
    }
};

class NativeChannelIdentityPanel final:public juce::Component {
    class Choice final:public juce::Button {
    public:
        Choice():juce::Button("Identity choice"){}
        juce::String value;
        std::optional<juce::Colour> swatch;
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            auto r=getLocalBounds().toFloat().reduced(.5f);
            auto selected=getToggleState();
            auto fill=swatch.value_or(juce::Colour(selected?0xff264956:0xff0c1b22));
            if(!isEnabled())fill=fill.withMultipliedSaturation(.35f);
            if(down)fill=fill.darker(.18f);else if(hover)fill=fill.brighter(.13f);
            g.setColour(fill);g.fillRoundedRectangle(r,4.f);
            if(!swatch||selected){
                g.setColour(juce::Colour(selected?0xffa0cbd9:0xff354954));
                g.drawRoundedRectangle(r,4.f,1.f);
            }
            if(!swatch&&isEnabled()&&(selected||hover||down)){
                const auto hue=juce::Colour(selected?0xff6ef4ff:0xff759cae);
                g.setColour(hue.withAlpha(down?.42f:selected?.26f:.13f));
                g.fillRoundedRectangle(r.reduced(1.f),3.f);
                g.setColour(hue.withAlpha(down?.95f:selected?.73f:.45f));
                g.drawRoundedRectangle(r,4.f,1.f);
            }
            if(hasKeyboardFocus(false)){
                const auto c=r.getCentre();
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x588be6fb),c.x,c.y,
                    juce::Colours::transparentBlack,c.x+r.getWidth()*.48f,c.y,true));
                g.fillRoundedRectangle(r.reduced(1.f),4.f);
            }
            g.setColour(juce::Colour(0xffedf8fd));g.setFont(juce::FontOptions(swatch?12.f:15.f));
            if(!swatch&&paintChannelIdentityGlyph(g,value,getLocalBounds(),19.f))return;
            g.drawFittedText(swatch?(selected?juce::String::fromUTF8("\xE2\x9C\x93"):juce::String{}):value,
                             getLocalBounds(),juce::Justification::centred,1);
        }
    };
    class Field final:public juce::TextEditor {
        void paint(juce::Graphics& g)override{
            auto r=getLocalBounds().toFloat();g.setColour(juce::Colour(0xff0a1920));g.fillRoundedRectangle(r,4.f);
            if(hasKeyboardFocus(true)){
                const auto c=juce::Point<float>{r.getX()+61.f,r.getCentreY()};
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x50599cac),c.x,c.y,
                    juce::Colours::transparentBlack,c.x+80.f,c.y,false));
                g.fillRoundedRectangle(r.reduced(2.f),4.f);
            }
            juce::TextEditor::paint(g);
        }
    };
public:
    explicit NativeChannelIdentityPanel(const HardwareArtwork&) : NativeChannelIdentityPanel() {}
    NativeChannelIdentityPanel() {
        setOpaque(true);setSize(302,304);
        addAndMakeVisible(name);
        name.setTitle("Channel name");
        name.setFont(juce::FontOptions(13.f,juce::Font::bold));name.setIndents(9,5);
        name.setInputRestrictions(30);
        name.setColour(juce::TextEditor::textColourId,juce::Colour(0xfff0fcff));
        for(auto c:{juce::TextEditor::backgroundColourId,juce::TextEditor::outlineColourId,juce::TextEditor::focusedOutlineColourId})
            name.setColour(c,juce::Colours::transparentBlack);
        name.onReturnKey=[this]{attempt();};name.onEscapeKey=[this]{if(onCancel)onCancel();};
        const auto& glyphs=appearance::Store::icons();
        static constexpr const char* iconNames[]={"Note","Music","Notes","Microphone","Guitar","Piano","Drums","Headphones","Faders","Circle","Ring","Grid"};
        static constexpr const char* palette[]={
            "#00bfe8","#4b7cff","#665cff","#9859ef","#ce4de7","#ed4485",
            "#f05058","#ef7437","#e99b32","#d7b52c","#90be35","#36b965",
            "#18b892","#21aabd","#348cbd","#596f9f","#ad638f","#8290a1"};
        static constexpr const char* colors[]={
            "Electric Cyan","Cobalt","Indigo","Violet","Orchid","Hot Pink",
            "Coral","Tangerine","Amber","Gold","Lime","Spring Green",
            "Jade","Teal","Azure","Steel Blue","Rose","Silver Steel"};
        static_assert(sizeof(palette)/sizeof(*palette)==std::tuple_size_v<decltype(swatches)>);
        static_assert(sizeof(colors)==sizeof(palette));
        for(std::size_t i=0;i<icons.size();++i){
            auto& k=icons[i];k.value=glyphs[i];k.setTitle(iconNames[i]);k.setName(iconNames[i]);k.setToggleable(true);
            k.onClick=[this,i]{draft.icon=icons[i].value;refreshChoices();};addAndMakeVisible(k);
        }
        for(std::size_t i=0;i<swatches.size();++i){
            auto& c=swatches[i];c.value=palette[i];c.swatch=juce::Colour::fromString("ff"+c.value.substring(1));c.setTitle(colors[i]);c.setName(colors[i]);c.setToggleable(true);
            c.onClick=[this,i]{draft.color=swatches[i].value;refreshChoices();};addAndMakeVisible(c);
        }
        for(std::size_t i=0;i<instruments.size();++i){
            const auto& spec=appearance::instrumentIcons[i];
            auto& b=instruments[i];b.value=spec.id;b.setTitle(spec.label);b.setName(spec.label);
            b.setTooltip(spec.label);b.setToggleable(true);
            b.onClick=[this,i]{draft.icon=instruments[i].value;refreshChoices();};
            addChildComponent(b);
        }
        for(auto* b:{&general,&instrument}){
            panelUtilityAction(*b);b->setLookAndFeel(&actions);b->setToggleable(true);addAndMakeVisible(*b);
        }
        general.onClick=[this]{showInstrumentChoices(false);};
        instrument.onClick=[this]{showInstrumentChoices(true);};
        showInstrumentChoices(false);
        for(auto* b:{&cancel,&apply}){panelUtilityAction(*b);b->setLookAndFeel(&actions);addAndMakeVisible(*b);}
        panelUtilityHue(cancel,UtilityHue::orange);panelUtilityHue(apply,UtilityHue::cyan);
        panelPrimary(apply);cancel.onClick=[this]{if(onCancel)onCancel();};apply.onClick=[this]{attempt();};
    }
    ~NativeChannelIdentityPanel()override{
        for(auto* b:{&cancel,&apply,&general,&instrument})b->setLookAndFeel(nullptr);
    }
    std::function<void(const ChannelIdentityDraft&)> submit;
    std::function<void()> onCancel;
    const juce::String& channelId()const{return draft.id;}
    void begin(ChannelIdentityDraft value){
        draft=std::move(value);resetStatus();name.setText(draft.name,false);name.setReadOnly(!draft.writable);
        apply.setEnabled(draft.writable);
        for(auto& b:icons)b.setEnabled(draft.writable);
        for(auto& b:swatches)b.setEnabled(draft.writable);
        for(auto& b:instruments)b.setEnabled(draft.writable);
        showInstrumentChoices(appearance::Store::isInstrument(draft.icon));
        if(!draft.writable)reject("Channel identity is read-only.");
    }
    void reset(){draft={};name.setText({},false);resetStatus();}
    void focusName(){if(draft.writable){name.grabKeyboardFocus();name.selectAll();}}
    void reject(juce::String error){status=std::move(error);repaint();}
    void paint(juce::Graphics& g)override{
        HardwareArtwork::drawPopupChassis(g,getLocalBounds());
        g.setColour(juce::Colour(0xff3e5864));g.drawRect(getLocalBounds());
        g.setFont(juce::FontOptions(10.f,juce::Font::bold));g.setColour(juce::Colour(0xff97b7c6));
        for(const auto& [label,y]:std::array<std::pair<const char*,int>,3>{{{"NAME",8},{"ICON",62},{"CHANNEL COLOR",169}}})
            g.drawText(label,9,y,getWidth()-18,15,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(10.f));
        if(status.isNotEmpty())g.setColour(juce::Colour(0xffffbe9c));
        auto caption=juce::String("Name: up to 30 characters.");
        const auto index=appearance::findInstrumentIcon(draft.icon.toRawUTF8());
        if(index<appearance::instrumentIcons.size())caption="Selected: "+juce::String(appearance::instrumentIcons[index].label);
        g.drawFittedText(status.isNotEmpty()?status:caption,{9,246,getWidth()-18,16},juce::Justification::centredLeft,1);
    }
    void resized()override{
        const auto gridWidth=getWidth()-20;
        name.setBounds(9,23,getWidth()-20,UtilityMetrics::field);
        const auto place=[gridWidth](auto& choices,int columns,int top,int pitch,int height){
            for(int i=0;i<int(choices.size());++i){
                const int col=i%columns;
                const int left=col*(gridWidth+4)/columns;
                const int right=(col+1)*(gridWidth+4)/columns;
                choices[std::size_t(i)].setBounds(9+left,top+(i/columns)*pitch,right-left-4,height);
            }
        };
        place(icons,6,84,28,25);
        place(instruments,7,84,28,25);
        place(swatches,6,185,20,17);
        general.setBounds(76,58,100,26);instrument.setBounds(180,58,getWidth()-190,26);
        cancel.setBounds(getWidth()-171,263,77,UtilityMetrics::action);apply.setBounds(getWidth()-90,263,77,UtilityMetrics::action);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::escapeKey){if(onCancel)onCancel();return true;}
        return false;
    }
private:
    NativePanelLook actions;
    Field name;
    std::array<Choice,12> icons;
    std::array<Choice,18> swatches;
    static_assert(appearance::instrumentIcons.size()>14&&appearance::instrumentIcons.size()<=21);
    std::array<Choice,appearance::instrumentIcons.size()> instruments;
    juce::TextButton general{"General"},instrument{"Instruments"};
    juce::TextButton cancel{"Cancel"},apply{"Apply"};
    ChannelIdentityDraft draft;
    juce::String status;
    void resetStatus(){status.clear();repaint();}
    void showInstrumentChoices(bool show){
        general.setToggleState(!show,juce::dontSendNotification);
        instrument.setToggleState(show,juce::dontSendNotification);
        for(auto& b:icons)b.setVisible(!show);
        for(auto& b:instruments)b.setVisible(show);
        refreshChoices();
    }
    void refreshChoices(){
        for(auto& k:icons)k.setToggleState(k.value==draft.icon,juce::dontSendNotification);
        for(auto& b:instruments)b.setToggleState(b.value==draft.icon,juce::dontSendNotification);
        for(auto& c:swatches)c.setToggleState(c.value.equalsIgnoreCase(draft.color),juce::dontSendNotification);
        repaint();
    }
    void attempt(){
        if(!draft.writable||!submit)return;
        auto edit=draft;edit.name=name.getText().trim();
        if(!appearance::Store::validName(edit.name)){reject("Use 1-30 characters for the channel name.");return;}
        resetStatus();submit(edit);
    }
};
}
