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
            if(hasKeyboardFocus(false)){
                const auto c=r.getCentre();
                g.setGradientFill(juce::ColourGradient(juce::Colour(0x588be6fb),c.x,c.y,
                    juce::Colours::transparentBlack,c.x+r.getWidth()*.48f,c.y,true));
                g.fillRoundedRectangle(r.reduced(1.f),4.f);
            }
            g.setColour(juce::Colour(0xffedf8fd));g.setFont(juce::FontOptions(swatch?12.f:15.f));
            if(!swatch&&paintInstrumentIcon(g,value,getLocalBounds(),19.f))return;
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
        static constexpr const char* palette[]={"#1699cd","#b92e41","#cf6b1e","#b28c27","#34a544","#168762",
                                               "#0e95c9","#066fa9","#7140b5","#b52893","#c32974","#586889"};
        static constexpr const char* colors[]={"Sky","Red","Copper","Gold","Green","Jade","Cyan","Blue","Violet","Magenta","Rose","Slate"};
        for(std::size_t i=0;i<icons.size();++i){
            auto& k=icons[i];k.value=glyphs[i];k.setTitle(iconNames[i]);k.setName(iconNames[i]);k.setToggleable(true);
            k.onClick=[this,i]{draft.icon=icons[i].value;refreshChoices();};addAndMakeVisible(k);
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
            panelSilicone(*b);b->setLookAndFeel(&actions);b->setToggleable(true);addAndMakeVisible(*b);
        }
        general.onClick=[this]{showInstrumentChoices(false);};
        instrument.onClick=[this]{showInstrumentChoices(true);};
        showInstrumentChoices(false);
        for(auto* b:{&cancel,&apply}){panelSilicone(*b);b->setLookAndFeel(&actions);addAndMakeVisible(*b);}
        cancel.onClick=[this]{if(onCancel)onCancel();};apply.onClick=[this]{attempt();};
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
        for(auto* bank:{&icons,&swatches})for(auto& b:*bank)b.setEnabled(draft.writable);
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
        for(const auto& [label,y]:std::array<std::pair<const char*,int>,3>{{{"NAME",8},{"ICON",62},{"CHANNEL COLOR",157}}})
            g.drawText(label,9,y,getWidth()-18,15,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(10.f));
        if(status.isNotEmpty())g.setColour(juce::Colour(0xffffbe9c));
        auto caption=juce::String("Name: up to 30 characters.");
        const auto index=appearance::findInstrumentIcon(draft.icon.toRawUTF8());
        if(index<appearance::instrumentIcons.size())caption="Selected: "+juce::String(appearance::instrumentIcons[index].label);
        g.drawFittedText(status.isNotEmpty()?status:caption,{9,234,getWidth()-18,23},juce::Justification::centredLeft,1);
    }
    void resized()override{
        const auto gridWidth=getWidth()-20;
        name.setBounds(9,23,getWidth()-20,UtilityMetrics::field);
        for(int i=0;i<12;++i){
            const int x=9+(i%6)*(gridWidth+4)/6;
            const int width=((i%6+1)*(gridWidth+4)/6)-((i%6)*(gridWidth+4)/6)-4;
            icons[std::size_t(i)].setBounds(x,85+(i/6)*33,width,29);
            swatches[std::size_t(i)].setBounds(x,173+(i/6)*31,width,24);
        }
        for(int i=0;i<int(instruments.size());++i){
            const int left=(i%8)*(gridWidth+4)/8;
            const int right=(i%8+1)*(gridWidth+4)/8;
            instruments[std::size_t(i)].setBounds(9+left,85+(i/8)*33,right-left-4,29);
        }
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
    std::array<Choice,12> icons,swatches;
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
