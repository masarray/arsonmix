// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"
#include "NativePatchAxisHighlight.h"
namespace armix::native_mixer {
struct PinCell {juce::String face;bool enabled=false;bool operator==(const PinCell&)const=default;};
struct PinRow {std::uint64_t id=0;juce::String name,bus;std::vector<PinCell> cells;juce::uint32 accent=0xff86a8b6;bool operator==(const PinRow&)const=default;};
inline std::vector<PinRow> pinRows(const MixerProjection& p,const juce::var& s,bool output,const std::vector<int>& pins,bool ready){
    std::vector<PinRow> rows;
    const bool admitted=output?physicalPatchAdmitted(p,s):inputPatchAdmitted(p,s);
    if(output)for(const auto* bus:{"MAIN","MONITOR"}){
        const bool monitor=juce::String(bus)=="MONITOR";
        const auto pair=busPairReadback(s,monitor);if(!pair.isArray()||pair.size()!=2)continue;
        const auto choices=ready?busPairs(p,s,monitor):std::vector<BusPair>{};
        PinRow row{0,bus,bus,{}};
        for(int pin:pins){
            const auto face=pair[0]==juce::var(pin)?"L":pair[1]==juce::var(pin)?"R":"";
            const bool available=std::any_of(choices.begin(),choices.end(),[pin](const auto& c){return c.left==pin||c.right==pin;});
            row.cells.push_back({admitted?face:"",admitted&&available});
        }rows.push_back(std::move(row));
    }
    for(const auto& c:p.channels){
        if(output?(c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN"):c.role!="INPUT")continue;
        PinRow row{c.id,c.name,{},{},channelIdentityFace(c.name,c.icon,c.role,c.color,c.displayOrdinal).accent.getARGB()};
        const bool can=ready&&(!output||!hasLogicalOutputReference(s,c.id));
        const auto choices=can?physicalChoices(p,s,c.id,output):std::vector<PhysicalChoice>{};
        const auto ext=physicalRow(s.getProperty("externalOutputs",{}),c.id,"channelId");
        const auto source=physicalRow(s.getProperty("graph",{}).getProperty("channels",{}),c.id,"id").getProperty("source",{});
        for(int pin:pins){
            juce::String face;
            if(admitted&&output){
                if(ext.getProperty("physicalLeft",{})==juce::var(pin))face="L";
                else if(ext.getProperty("physicalRight",{})==juce::var(pin))face="R";
                if(face.isNotEmpty()&&ext.getProperty("status",{})!=juce::var("LIVE"))face+=" · "+ext.getProperty("status",{}).toString();
                else if(face.isNotEmpty()&&s.getProperty("device",{}).getProperty("outputArmed",{})!=juce::var(true))face+=" · MUTED";
            }else if(admitted&&!output&&source.getProperty("bindingState",{})!=juce::var("NEEDS_REMAP")){
                const auto key="in:"+juce::String(pin);
                if(source.getProperty("portId",{})==key)face=source.getProperty("sourceFormat",{})==juce::var("MONO")?"M":"L";
                else if(source.getProperty("portIdRight",{})==key)face="R";
                if(face.isNotEmpty()&&source.getProperty("requestedSwitchTicket",{})!=source.getProperty("appliedSwitchTicket",{}))face+=" · PENDING";
            }
            const bool canSelect=std::any_of(choices.begin(),choices.end(),[pin](const auto& x){return x.left==pin||x.right==pin;});
            row.cells.push_back({face,can&&(canSelect||(face.isNotEmpty()&&!choices.empty()))});
        }
        rows.push_back(std::move(row));
    }
    return rows;
}
class NativePhysicalPinMatrix final:public juce::Component,private juce::TableListBoxModel{
public:
    explicit NativePhysicalPinMatrix(NativeMixerBank& b):bank(b){
        setLookAndFeel(&look);
        for(auto* button:std::array<juce::TextButton*,5>{&prev,&next,&inputSide,&outputSide,&openAudioIo}){
            panelUtilityAction(*button);addAndMakeVisible(*button);
        }
        panelUtilityHue(inputSide,UtilityHue::cyan);panelUtilityHue(outputSide,UtilityHue::green);
        prev.onClick=[this]{if(page){--page;refresh();}};
        next.onClick=[this]{if((page+1)*pageSize<total){++page;refresh();}};
        panelTab(inputSide,true);
        openAudioIo.onClick=[this]{if(bank.onOpenAudioIo)bank.onOpenAudioIo();};
        openAudioIo.setVisible(false);
        inputSide.onClick=[this]{selectSide(false);};outputSide.onClick=[this]{selectSide(true);};
        axes.repaint=[this]{table.repaint();table.getHeader().repaint();};
        addAndMakeVisible(table);table.setModel(this);table.setRowHeight(34);table.setHeaderHeight(32);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff1d2022));
    }
    ~NativePhysicalPinMatrix()override{axes.repaint={};table.setModel(nullptr);setLookAndFeel(nullptr);}
    void paintOverChildren(juce::Graphics& g)override{drawPatchAxisHeader(g,*this,table,axes);}
    void visibilityChanged()override{if(!isShowing())axes.clear();}
    void refresh(){
        if(!isShowing())return;
        const auto& p=bank.routingProjection();const auto& s=bank.routingSnapshot();
        const auto inventory=verifiedPhysicalPins(s,output);total=inventory.size();if(page*pageSize>=total)page=0;
        std::vector<int> ids;juce::StringArray names;std::size_t i=0;
        for(const auto& [n,label]:inventory){if(i>=page*pageSize&&i<(page+1)*pageSize){ids.push_back(n);names.add(juce::String(n+1)+" "+label);}++i;}
        const bool changed=ids!=pins||names!=headers||sideChanged!=output;
        if(changed){
            axes.clear();
            pins=std::move(ids);headers=names;sideChanged=output;
            table.getHeader().removeAllColumns();table.getHeader().addColumn("CHANNEL / PORTS",1,145,100,260);
            for(int n=0;n<headers.size();++n)table.getHeader().addColumn(headers[n],n+2,84,58,240);
            fitTableColumns(table,headers.size(),158,65);
        }
        const bool ready=bank.routingReady();
        const bool context=epoch!=p.epoch||workspace!=p.workspace||revision!=p.revision||roster!=p.roster;
        epoch=p.epoch;workspace=p.workspace;revision=p.revision;roster=p.roster;
        auto data=pinRows(p,s,output,pins,ready);
        if(changed||context||data!=rows){rows=std::move(data);table.updateContent();table.repaint();}
        const bool paged=total>pageSize;
        prev.setVisible(paged);next.setVisible(paged);
        prev.setEnabled(page>0);next.setEnabled((page+1)*pageSize<total);
        table.setVisible(total>0);
        openAudioIo.setVisible(total==0&&bool(bank.onOpenAudioIo));
        const auto device=s.getProperty("device",{});
        const auto name=device.getProperty(output?"playbackDevice":"captureDevice",{}).toString();
        const auto direction=juce::String::fromUTF8(output?"Mixer channels → output ports":"Input ports → mixer channels");
        auto title=name.isNotEmpty()?direction+juce::String::fromUTF8(" · ")+name:direction;
        if(paged)title+=juce::String::fromUTF8(" · ")+juce::String(int(page*pageSize+1))+juce::String::fromUTF8("–")+
                         juce::String(int(std::min(total,(page+1)*pageSize)))+" / "+juce::String(int(total));
        const auto status=bank.physicalRoutingStatus();
        if(title!=headerTitle||status!=lastStatus){headerTitle=std::move(title);lastStatus=status;repaint();}
    }
    void resized()override{
        auto a=getLocalBounds();auto t=a.removeFromTop(36);
        prev.setBounds(t.removeFromLeft(36).withSizeKeepingCentre(28,28));next.setBounds(t.removeFromLeft(36).withSizeKeepingCentre(28,28));
        outputSide.setBounds(t.removeFromRight(104).reduced(2,4));
        inputSide.setBounds(t.removeFromRight(97).reduced(2,4));toolbarText=t.reduced(6,0);
        footer=a.removeFromBottom(28).reduced(8,0);
        body=a;
        const auto action=body.withSizeKeepingCentre(156,30).translated(0,54);
        openAudioIo.setBounds(action);table.setBounds(body);fitTableColumns(table,headers.size(),158,65);
        const auto capacity=std::size_t(std::clamp((getWidth()-178)/75,1,8));
        if(capacity!=pageSize){page=page*pageSize/capacity;pageSize=capacity;refresh();}
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawUtilityMetal(g,getLocalBounds(),true);g.setColour(juce::Colour(0xffc5d8e5));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        g.drawFittedText(headerTitle,toolbarText,juce::Justification::centredLeft,1,.85f);
        if(total==0){
            g.setColour(juce::Colour(0xff1b2226));g.fillRoundedRectangle(body.toFloat().reduced(1.f),5.f);
            auto detail=body.withSizeKeepingCentre(std::max(0,body.getWidth()-46),66);
            g.setColour(juce::Colour(0xffe4edf3));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(17.f,true));
            g.drawFittedText(output?"No active output ports":"No active input ports",detail.removeFromTop(26),juce::Justification::centred,1,.9f);
            g.setColour(juce::Colour(0xff9fb8c7));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
            g.drawFittedText("Select your audio device and enable the ports in Audio I/O.",detail,juce::Justification::centred,2,.86f);
            return;
        }
        const auto help=lastStatus.isNotEmpty()?lastStatus:juce::String::fromUTF8(
            output?"+ Select port    L / R Patched    — Unavailable    Amber Pending":
                   "+ Assign mono port    M / L / R Patched (click to remove)");
        g.drawFittedText(help,footer,juce::Justification::centredLeft,1,.88f);
    }
private:
    NativeMixerBank& bank;std::size_t page=0,total=0,pageSize=8;bool output=false,sideChanged=true;
    void selectSide(bool nextOutput){
        if(output==nextOutput)return;
        output=nextOutput;page=0;panelTab(inputSide,!output);panelTab(outputSide,output);refresh();repaint();
    }
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;
    std::vector<int> pins;juce::StringArray headers;std::vector<PinRow> rows;juce::String lastStatus,headerTitle;
    juce::Rectangle<int> toolbarText,body,footer;
    NativePanelLook look;
    PopupGlyphButton prev{PopupGlyph::previous,"Previous pins"},next{PopupGlyph::next,"Next pins"};
    juce::TextButton inputSide{"Input patch"},outputSide{"Output patch"},openAudioIo{"Open Audio I/O"};PatchAxisFocus axes;juce::TableListBox table;
    class PinPatchKey final:public PatchAxisKey {
        void paintButton(juce::Graphics& g,bool over,bool down)override{
            juce::TextButton::paintButton(g,over,down);paintAxes(g);
        }
    };
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{g.setColour(juce::Colour(axes.rowLit(row)?0xff29464e:selected?0xff34464c:row%2?0xff272c30:0xff2d3236));g.fillRect(0,0,width,height);}
    void paintCell(juce::Graphics& g,int row,int column,int width,int height,bool)override{
        if(column!=1||row<0||std::size_t(row)>=rows.size())return;
        const auto& item=rows[std::size_t(row)];
        g.setColour(juce::Colour(item.accent));g.fillRoundedRectangle(7.f,8.f,3.f,float(std::max(0,height-16)),1.5f);
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        g.drawFittedText(item.name,17,0,std::max(0,width-23),height,juce::Justification::centredLeft,1,.86f);
    }
    juce::Component* refreshComponentForCell(int row,int column,bool,juce::Component* existing)override{
        if(column<2||row<0||std::size_t(row)>=rows.size()||std::size_t(column-2)>=pins.size()){delete existing;return nullptr;}
        const auto& v=rows[std::size_t(row)];const auto i=std::size_t(column-2);
        if(i>=v.cells.size()){delete existing;return nullptr;}
        auto* b=static_cast<PinPatchKey*>(existing);if(!b){b=new PinPatchKey();b->setWantsKeyboardFocus(true);}
        b->bindAxis(axes,row,column);
        const auto& c=v.cells[i];panelLcd(*b);b->setButtonText(c.face.isEmpty()?(c.enabled?"+":juce::String::fromUTF8("—")):c.face);
        b->setColour(juce::TextButton::buttonColourId,juce::Colour(c.face.containsIgnoreCase("PENDING")?0xff503c20:c.face.isEmpty()?0xff111b25:output?0xff284d5c:0xff393256));b->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        b->setEnabled(c.enabled);b->setTitle(v.name+" / "+headers[int(i)]);
        b->setTooltip(b->getTitle()+(c.face.isNotEmpty()?juce::String::fromUTF8(" · ")+c.face:c.enabled?(output?" - Select this port":" - Assign this mono input"):" - Unavailable"));
        b->onClick=[safe=juce::Component::SafePointer<NativePhysicalPinMatrix>(this),anchor=juce::Component::SafePointer<juce::Component>(b),id=v.id,bus=v.bus,out=output,pin=pins[i],ep=epoch,w=workspace,r=revision,rr=roster]{
            if(safe&&safe->isShowing()&&anchor)safe->bank.openPinCrosspoint(id,out,pin,bus,*anchor,ep,w,r,rr);
        };return b;
    }
};
}
