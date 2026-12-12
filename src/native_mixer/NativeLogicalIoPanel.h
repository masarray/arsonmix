// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
namespace armix::native_mixer {
// One editor for both sides; only draft controls are local. Registry
// data, pin inventory, admission and accepted state come from the bank.
class NativeLogicalIoPanel final:public juce::Component,private juce::Timer{
public:
    explicit NativeLogicalIoPanel(NativeMixerBank& b):bank(b){
        setOpaque(true);setLookAndFeel(&look);panelTab(input,true);
        for(auto* button:{&input,&output,&add,&rename,&remove,&bind,&unbind,&assign,&clear,&primary,&send}){
            panelUtilityAction(*button);addAndMakeVisible(*button);button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff26343a));button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        }
        for(auto* box:{&ports,&format,&left,&right,&channel,&destination}){
            addAndMakeVisible(*box);box->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff11181b));box->setColour(juce::ComboBox::textColourId,juce::Colour(0xffcce3ea));box->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff465158));
        }
        addAndMakeVisible(name);name.setInputRestrictions(48);name.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11181b));
        name.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        addAndMakeVisible(confirm);confirm.setColour(juce::ToggleButton::textColourId,juce::Colour(0xffdce7eb));
        panelPrimary(bind);panelPrimary(assign);
        input.onClick=[this]{side(false);};output.onClick=[this]{side(true);};
        addAndMakeVisible(close);close.onClick=[this]{hide();};
        const auto changed=[this]{confirm.setToggleState(false,juce::dontSendNotification);update();};
        ports.onChange=[this]{loadPort();update();};format.onChange=changed;
        left.onChange=right.onChange=channel.onChange=destination.onChange=changed;
        name.onTextChange=changed;confirm.onClick=[this]{update();};
        add.onClick=[this]{submit("ADD");};rename.onClick=[this]{submit("RENAME");};remove.onClick=[this]{submit("REMOVE");};
        bind.onClick=[this]{submit("BIND");};unbind.onClick=[this]{submit("UNBIND");};assign.onClick=[this]{submit("ASSIGN");};clear.onClick=[this]{submit("CLEAR");};
        primary.onClick=[this]{cross(true);};send.onClick=[this]{cross(false);};
    }
    ~NativeLogicalIoPanel()override{stopTimer();setLookAndFeel(nullptr);}
    static constexpr bool utilityCaption=true;
    static constexpr int auxiliaryMinimumWidth=620,auxiliaryMinimumHeight=440;
    void setWindowCaption(bool hosted){windowCaption=hosted;close.setVisible(!hosted);resized();repaint();}
    void reset(){hide();}
    void open(){setVisible(true);toFront(false);key.clear();refresh();startTimerHz(4);}
    void hide(){stopTimer();setVisible(false);confirm.setToggleState(false,juce::dontSendNotification);}
    void visibilityChanged()override{if(!isShowing())stopTimer();}
    void refresh(){
        if(!isShowing())return;
        const auto& p=bank.routingProjection();const auto& s=bank.routingSnapshot();
        const auto reg=logicalRegistry(s,isOutput),d=s.getProperty("device",{});
        const auto next=decimalText(p.epoch)+"|"+decimalText(p.workspace)+"|"+decimalText(p.revision)+"|"+decimalText(p.roster)+"|"+juce::JSON::toString(reg,true)+"|"+
            juce::JSON::toString(d.getProperty(isOutput?"outputEndpoints":"inputEndpoints",{}),true)+"|"+juce::JSON::toString(d.getProperty(isOutput?"enabledOutputs":"enabledInputs",{}),true);
        if(key!=next){
            key=next;epoch=p.epoch;workspace=p.workspace;revision=p.revision;roster=p.roster;logicalRevision=reg.getProperty("revision",{}).toString();
            // No draft survives a producer topology/registry change.
            confirm.setToggleState(false,juce::dontSendNotification);
            portIds.clear();channelIds.clear();destinationIds.clear();pinIds.clear();pinLabels.clear();
            for(auto* x:{&ports,&format,&left,&right,&channel,&destination})x->clear(juce::dontSendNotification);
            ports.addItem("New logical port",1);ports.setSelectedId(1,juce::dontSendNotification);
            if(auto* list=reg.getProperty("ports",{}).getArray())for(const auto& x:*list){
                const auto id=decimalId(x.getProperty("id",{}));if(!id)continue;
                int used=0;bool remap=false;
                if(auto* refs=reg.getProperty("references",{}).getArray())for(const auto& ref:*refs)
                    if(ref.getProperty("portId",{})==decimalText(*id)){++used;remap|=ref.getProperty("state",{})==juce::var("NEEDS_REMAP");}
                portIds.push_back(decimalText(*id));ports.addItem(x.getProperty("name",{}).toString()+" · "+x.getProperty("format",{}).toString()+" · "+juce::String(used)+" used"+(remap?" · REMAP":""),int(portIds.size())+1);
            }
            format.addItem("Mono",1);format.addItem("Stereo",2);format.setSelectedId(isOutput?2:1,juce::dontSendNotification);
            const auto enabled=d.getProperty(isOutput?"enabledOutputs":"enabledInputs",{}),pins=d.getProperty(isOutput?"outputEndpoints":"inputEndpoints",{});
            left.addItem("Unselected",1);right.addItem("Unselected",1);
            if(enabled.isArray()&&pins.isArray())for(const auto& x:*pins.getArray()){
                const auto n=x.getProperty("port",{});const auto label=x.getProperty("label",{}).toString();
                if(!n.isInt()||int(n)<0||int(n)>=64||!enabled.getArray()->contains(n)||x.getProperty("active",{})!=juce::var(true)||label.isEmpty())continue;
                pinIds.push_back(int(n));pinLabels.push_back(label);auto title=juce::String(int(n)+1)+" · "+label;
                left.addItem(title,int(pinIds.size())+1);right.addItem(title,int(pinIds.size())+1);
            }
            for(const auto& c:p.channels){
                if(c.role!="MONITOR"){
                    destinationIds.push_back(decimalText(c.id));destination.addItem(c.name,int(destinationIds.size()));
                }
                if(isOutput||c.role=="INPUT"){
                    auto label=c.name;
                    if(auto* refs=reg.getProperty("references",{}).getArray())for(const auto& ref:*refs)
                        if(ref.getProperty("channelId",{})==decimalText(c.id)){
                            auto port=logicalPort(reg,ref.getProperty("portId",{}).toString());
                            label+=" · "+port.getProperty("name",{}).toString()+" ["+ref.getProperty("state",{}).toString()+"]";break;
                        }
                    channelIds.push_back(decimalText(c.id));channel.addItem(label,int(channelIds.size()));
                }
            }
            loadPort();
        }
        update();
    }
    void resized()override{
        auto a=getLocalBounds().reduced(8,0);auto top=a.removeFromTop(40);
        if(!windowCaption){close.setBounds(top.removeFromRight(24).withSizeKeepingCentre(24,24));top.removeFromRight(8);}output.setBounds(top.removeFromRight(112).reduced(3,4));input.setBounds(top.removeFromRight(116).reduced(3,4));
        const int col=(getWidth()-52)/2,x=20,x2=x+col+12;
        const int portW=col*51/100,nameW=col*29/100;
        ports.setBounds(x,91,portW-6,UtilityMetrics::field);name.setBounds(x+portW,91,nameW-6,UtilityMetrics::field);format.setBounds(x+portW+nameW,91,col-portW-nameW,UtilityMetrics::field);
        split3({x,131,col,UtilityMetrics::action},add,rename,remove);
        split2({x2,91,col,UtilityMetrics::field},left,right);split2({x2,131,col,UtilityMetrics::action},bind,unbind);
        channel.setBounds(x,231,col,UtilityMetrics::field);destination.setBounds(x2,231,col,UtilityMetrics::field);
        split2({x,271,col,UtilityMetrics::action},assign,clear);split2({x2,271,col,UtilityMetrics::action},primary,send);
        confirm.setBounds(x+10,320,getWidth()-60,45);
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawUtilityMetal(g,getLocalBounds());
        g.setColour(juce::Colour(0xffe2e9eb));g.setFont(juce::FontOptions(14.f,juce::Font::bold));
        if(!windowCaption)g.drawText("LOGICAL I/O",14,0,180,40,juce::Justification::centredLeft);
        const int col=(getWidth()-52)/2,x=20,x2=x+col+12;
        const auto section=[&](const char* label,int xx,int yy){
            bank.routingArtwork().drawUtilityMetal(g,{xx-6,yy-4,col+12,124},true);
            g.setColour(juce::Colour(0xff82bdb8));g.fillRect(xx,yy+7,2,12);
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
            g.setColour(juce::Colour(0xffdce9ef));
            g.drawFittedText(label,{xx+9,yy,col-12,25},juce::Justification::centredLeft,1,.9f);
        };
        section("01  Session ports",x,48);section("02  Verified hardware pins",x2,48);
        section("03  Channel assignment",x,184);section("04  Internal crosspoint",x2,184);
        g.setFont(juce::FontOptions(10.f));g.setColour(juce::Colour(0xffa8bbc3));
        const auto label=[&](const char* value,int xx,int yy,int w){g.drawText(value,xx,yy,w,18,juce::Justification::centredLeft,true);};
        label("Port",x,77,col*51/100);label("Name",x+col*51/100,77,col*29/100);label("Format",x+col*51/100+col*29/100,77,col*20/100);
        label("Left / mono",x2,77,col/2);label("Right",x2+col/2,77,col/2);
        label("Channel",x,216,col);label("Destination",x2,216,col);
        g.setColour(juce::Colour(0xff172226));g.fillRect(x,320,getWidth()-40,45);
        g.setColour(juce::Colour(0xff475a62));g.drawRect(x,320,getWidth()-40,45);
        g.setColour(juce::Colour(0xffa9bdc5));g.setFont(juce::FontOptions(11.f));
        if(getHeight()>=425)g.drawFittedText("Saved with the show. Hardware output edits may require verified mute.",x,376,getWidth()-40,30,juce::Justification::centredLeft,2);
        const auto status=bank.logicalIoStatus();g.setColour(juce::Colour(status.containsIgnoreCase("reject")||status.containsIgnoreCase("timeout")?0xffd6b77b:0xffadc2c8));
        g.drawText(status.isEmpty()?"Accepted state only":status,14,getHeight()-36,getWidth()-28,36,juce::Justification::centredLeft,true);
    }
private:
    NativePanelLook look;
    armix::ui::FloatingCloseButton close{"Close Logical I/O"};
    static void split2(juce::Rectangle<int> a,juce::Component& l,juce::Component& r){auto b=a.removeFromLeft(a.getWidth()/2);l.setBounds(b.withTrimmedRight(3));r.setBounds(a.withTrimmedLeft(3));}
    static void split3(juce::Rectangle<int> a,juce::Component& l,juce::Component& m,juce::Component& r){auto b=a.removeFromLeft(a.getWidth()/3);l.setBounds(b.withTrimmedRight(4));b=a.removeFromLeft(a.getWidth()/2);m.setBounds(b.reduced(2,0));r.setBounds(a.withTrimmedLeft(4));}
    NativeMixerBank& bank;bool isOutput=false,windowCaption=false;juce::String key,logicalRevision;
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;
    std::vector<juce::String> portIds,channelIds,destinationIds,pinLabels;std::vector<int> pinIds;
    juce::TextButton input{"INPUTS"},output{"OUTPUTS"},add{"ADD"},rename{"RENAME"},remove{"REMOVE"},bind{"BIND"},unbind{"UNBIND"},assign{"ASSIGN"},clear{"CLEAR"},primary{"PRIMARY"},send{"SEND"};
    juce::ComboBox ports,format,left,right,channel,destination;
    juce::TextEditor name;juce::ToggleButton confirm{"Confirm hardware destination / update assigned channels"};
    static juce::String selected(const std::vector<juce::String>& ids,int i){return i>=0&&std::size_t(i)<ids.size()?ids[std::size_t(i)]:juce::String{};}
    int pin(const juce::ComboBox& b)const{const auto i=b.getSelectedId()-2;return i>=0&&std::size_t(i)<pinIds.size()?pinIds[std::size_t(i)]:-1;}
    void side(bool v){if(isOutput!=v){isOutput=v;panelTab(input,!v);panelTab(output,v);key.clear();refresh();}}
    void timerCallback()override{refresh();}
    void loadPort(){
        const auto data=logicalRegistry(bank.routingSnapshot(),isOutput);
        auto p=data.getProperty("ports",{}).isArray()?logicalPort(data,selected(portIds,ports.getSelectedId()-2)):juce::var{};
        name.setText(p.getProperty("name",{}).toString(),false);
        format.setSelectedId(isOutput||p.getProperty("format",{})==juce::var("STEREO")?2:1,juce::dontSendNotification);
        left.setSelectedId(1,juce::dontSendNotification);right.setSelectedId(1,juce::dontSendNotification);
        const auto d=bank.routingSnapshot().getProperty("device",{});
        if(p.getProperty("bound",{})==juce::var(true)&&p.getProperty("backend",{})==d.getProperty("backend",{})&&p.getProperty("playback",{})==d.getProperty("playbackDevice",{})&&(isOutput||p.getProperty("capture",{})==d.getProperty("captureDevice",{}))){
            for(std::size_t i=0;i<pinIds.size();++i){
                if(p.getProperty("left",{})==juce::var(pinIds[i])&&p.getProperty("leftName",{})==pinLabels[i])left.setSelectedId(int(i)+2,juce::dontSendNotification);
                if(p.getProperty("right",{})==juce::var(pinIds[i])&&p.getProperty("rightName",{})==pinLabels[i])right.setSelectedId(int(i)+2,juce::dontSendNotification);
            }
        }
        confirm.setToggleState(false,juce::dontSendNotification);
    }
    LogicalIoDraft draft(const char* op)const{
        LogicalIoDraft q;q.output=isOutput;q.confirmed=confirm.getToggleState();q.operation=op;q.name=name.getText().trim();q.format=format.getSelectedId()==2?"STEREO":"MONO";
        q.port=selected(portIds,ports.getSelectedId()-2);q.channel=selected(channelIds,channel.getSelectedId()-1);
        q.left=pin(left);q.leftName=selected(pinLabels,left.getSelectedId()-2);
        if(q.format=="STEREO"){q.right=pin(right);q.rightName=selected(pinLabels,right.getSelectedId()-2);}
        return q;
    }
    void submit(const char* op){
        auto q=draft(op);
        bank.editLogical(q,epoch,workspace,revision,roster,logicalRevision);
        confirm.setToggleState(false,juce::dontSendNotification);update();
    }
    void cross(bool isPrimary){
        const auto a=decimalId(juce::var(selected(channelIds,channel.getSelectedId()-1))),b=decimalId(juce::var(selected(destinationIds,destination.getSelectedId()-1)));
        if(a&&b)bank.crosspoint(*a,*b,isPrimary,epoch,workspace,revision,roster);
        update();
    }
    void update(){
        format.setEnabled(!isOutput&&ports.getSelectedId()==1);right.setEnabled(format.getSelectedId()==2);
        for(const auto& item:std::array<std::pair<juce::TextButton*,const char*>,7>{{{&add,"ADD"},{&rename,"RENAME"},{&remove,"REMOVE"},{&bind,"BIND"},{&unbind,"UNBIND"},{&assign,"ASSIGN"},{&clear,"CLEAR"}}})
            item.first->setEnabled(bank.logicalAllowed(draft(item.second)));
        const auto& p=bank.routingProjection();
        const auto a=decimalId(juce::var(selected(channelIds,channel.getSelectedId()-1))),b=decimalId(juce::var(selected(destinationIds,destination.getSelectedId()-1)));
        const auto* c=a?p.find(*a):nullptr;const auto* d=b?p.find(*b):nullptr;
        bool valid=bank.routingReady()&&c&&d&&a!=b&&p.allows(*c,"APPLY_WIRE_TRANSACTION");
        bool hasSend=false,blocked=false;
        if(valid)for(const auto& e:p.edges)if(e.from==*a&&e.to==*b){hasSend|=!e.primary&&e.enabled;blocked|=e.primary||!e.enabled;}
        primary.setButtonText(valid&&c->out==*b?"CLEAR PRIMARY":"SET PRIMARY");
        send.setButtonText(hasSend?"REMOVE SEND":"ADD SEND");
        primary.setEnabled(valid);send.setEnabled(valid&&d->role!="MAIN"&&d->role!="MONITOR"&&!blocked);
        repaint(0,getHeight()-36,getWidth(),36);
    }
};
}
