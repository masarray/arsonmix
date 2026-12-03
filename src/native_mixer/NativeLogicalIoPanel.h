// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
namespace armix::native_mixer {
// One editor for both sides; only draft controls are local. Registry
// data, pin inventory, admission and accepted state come from the bank.
class NativeLogicalIoPanel final:public juce::Component,private juce::Timer{
public:
    explicit NativeLogicalIoPanel(NativeMixerBank& b):bank(b){
        setOpaque(true);
        for(auto* button:{&input,&output,&close,&add,&rename,&remove,&bind,&unbind,&assign,&clear,&primary,&send}){
            addAndMakeVisible(*button);button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff26343a));button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        }
        for(auto* box:{&ports,&format,&left,&right,&channel,&destination}){
            addAndMakeVisible(*box);box->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff11181b));box->setColour(juce::ComboBox::textColourId,juce::Colour(0xffcce3ea));box->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff465158));
        }
        addAndMakeVisible(name);name.setInputRestrictions(48);name.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff11181b));
        name.setColour(juce::TextEditor::textColourId,juce::Colour(0xffdce7eb));
        addAndMakeVisible(confirm);confirm.setColour(juce::ToggleButton::textColourId,juce::Colour(0xffdce7eb));
        input.onClick=[this]{side(false);};output.onClick=[this]{side(true);};
        close.onClick=[this]{hide();};
        const auto changed=[this]{confirm.setToggleState(false,juce::dontSendNotification);update();};
        ports.onChange=[this]{loadPort();update();};format.onChange=changed;
        left.onChange=right.onChange=channel.onChange=destination.onChange=changed;
        name.onTextChange=changed;confirm.onClick=[this]{update();};
        add.onClick=[this]{submit("ADD");};rename.onClick=[this]{submit("RENAME");};remove.onClick=[this]{submit("REMOVE");};
        bind.onClick=[this]{submit("BIND");};unbind.onClick=[this]{submit("UNBIND");};assign.onClick=[this]{submit("ASSIGN");};clear.onClick=[this]{submit("CLEAR");};
        primary.onClick=[this]{cross(true);};send.onClick=[this]{cross(false);};
    }
    ~NativeLogicalIoPanel()override{stopTimer();}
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
        auto a=getLocalBounds().reduced(10);auto top=a.removeFromTop(32);
        close.setBounds(top.removeFromRight(64).reduced(2));output.setBounds(top.removeFromRight(105).reduced(2));input.setBounds(top.removeFromRight(105).reduced(2));
        a.removeFromTop(25);
        auto line=a.removeFromTop(30);ports.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));name.setBounds(line.removeFromLeft(line.getWidth()*2/3).reduced(2));format.setBounds(line.reduced(2));
        line=a.removeFromTop(30);add.setBounds(line.removeFromLeft(line.getWidth()/3).reduced(2));rename.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));remove.setBounds(line.reduced(2));
        a.removeFromTop(23);line=a.removeFromTop(30);left.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));right.setBounds(line.reduced(2));
        line=a.removeFromTop(30);bind.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));unbind.setBounds(line.reduced(2));
        a.removeFromTop(23);line=a.removeFromTop(30);channel.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));assign.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));clear.setBounds(line.reduced(2));
        confirm.setBounds(a.removeFromTop(28));a.removeFromTop(23);
        line=a.removeFromTop(30);destination.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));primary.setBounds(line.removeFromLeft(line.getWidth()/2).reduced(2));send.setBounds(line.reduced(2));
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawFaderMetal(g,getLocalBounds());
        g.setColour(juce::Colour(0xff65727a));g.drawRect(getLocalBounds());
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(13.f,juce::Font::bold));
        g.drawText("LOGICAL I/O",12,10,180,30,juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(11.f));g.setColour(juce::Colour(0xffa9bdc5));
        for(const auto& item:std::array<std::pair<int,const char*>,4>{{{44,"SESSION PORTS · stored in .smix"},{127,"VERIFIED HARDWARE PINS"},{210,"CHANNEL ASSIGNMENT"},{291,"INTERNAL CROSSPOINT · selected channel to destination"}}})
            g.drawText(item.second,12,item.first,getWidth()-24,20,juce::Justification::centredLeft,true);
        g.drawText(bank.logicalIoStatus(),12,getHeight()-30,getWidth()-24,22,juce::Justification::centredLeft,true);
    }
private:
    NativeMixerBank& bank;bool isOutput=false;juce::String key,logicalRevision;
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;
    std::vector<juce::String> portIds,channelIds,destinationIds,pinLabels;std::vector<int> pinIds;
    juce::TextButton input{"INPUTS"},output{"OUTPUTS"},close{"CLOSE"},add{"ADD"},rename{"RENAME"},remove{"REMOVE"},bind{"BIND"},unbind{"UNBIND"},assign{"ASSIGN"},clear{"CLEAR"},primary{"PRIMARY"},send{"SEND"};
    juce::ComboBox ports,format,left,right,channel,destination;
    juce::TextEditor name;juce::ToggleButton confirm{"Confirm hardware destination / update assigned channels"};
    static juce::String selected(const std::vector<juce::String>& ids,int i){return i>=0&&std::size_t(i)<ids.size()?ids[std::size_t(i)]:juce::String{};}
    int pin(const juce::ComboBox& b)const{const auto i=b.getSelectedId()-2;return i>=0&&std::size_t(i)<pinIds.size()?pinIds[std::size_t(i)]:-1;}
    void side(bool v){if(isOutput!=v){isOutput=v;key.clear();refresh();}}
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
        repaint(0,getHeight()-30,getWidth(),30);
    }
};
}
