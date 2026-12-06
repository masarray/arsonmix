// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"
namespace armix::native_mixer {
struct PinCell {juce::String face;bool enabled=false;bool operator==(const PinCell&)const=default;};
struct PinRow {std::uint64_t id=0;juce::String name,bus;std::vector<PinCell> cells;bool operator==(const PinRow&)const=default;};
inline std::vector<PinRow> pinRows(const MixerProjection& p,const juce::var& s,bool output,const std::vector<int>& pins,bool ready){
    std::vector<PinRow> rows;
    const bool admitted=physicalPatchAdmitted(p,s);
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
        PinRow row{c.id,c.name,{},{}};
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
        for(auto* button:{&prev,&next,&side}){panelSilicone(*button);addAndMakeVisible(*button);button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff26343a));button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));}
        prev.onClick=[this]{if(page){--page;refresh();}};
        next.onClick=[this]{if((page+1)*pageSize<total){++page;refresh();}};
        panelPrimary(side);side.onClick=[this]{output=!output;page=0;side.setButtonText(output?"OUTPUT PINS":"INPUT PINS");refresh();repaint();};
        addAndMakeVisible(table);table.setModel(this);table.setRowHeight(27);table.setHeaderHeight(26);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff303539));
    }
    ~NativePhysicalPinMatrix()override{table.setModel(nullptr);}
    void refresh(){
        if(!isShowing())return;
        const auto& p=bank.routingProjection();const auto& s=bank.routingSnapshot();
        const auto inventory=verifiedPhysicalPins(s,output);total=inventory.size();if(page*pageSize>=total)page=0;
        std::vector<int> ids;juce::StringArray names;std::size_t i=0;
        for(const auto& [n,label]:inventory){if(i>=page*pageSize&&i<(page+1)*pageSize){ids.push_back(n);names.add(juce::String(n+1)+" "+label);}++i;}
        const bool changed=ids!=pins||names!=headers||sideChanged!=output;
        if(changed){
            pins=std::move(ids);headers=names;sideChanged=output;
            table.getHeader().removeAllColumns();table.getHeader().addColumn("CHANNEL / BUS",1,145,100,260);
            for(int n=0;n<headers.size();++n)table.getHeader().addColumn(headers[n],n+2,84,58,240);
            fitTableColumns(table,headers.size(),176,58);
        }
        const bool ready=bank.routingReady();
        const bool context=epoch!=p.epoch||workspace!=p.workspace||revision!=p.revision||roster!=p.roster;
        epoch=p.epoch;workspace=p.workspace;revision=p.revision;roster=p.roster;
        auto data=pinRows(p,s,output,pins,ready);
        if(changed||context||data!=rows){rows=std::move(data);table.updateContent();table.repaint();}
        prev.setEnabled(page>0);next.setEnabled((page+1)*pageSize<total);
        auto status=bank.physicalRoutingStatus();if(status!=lastStatus){lastStatus=status;repaint();}
    }
    void resized()override{auto a=getLocalBounds();auto t=a.removeFromTop(28);prev.setBounds(t.removeFromLeft(38).reduced(2));next.setBounds(t.removeFromLeft(38).reduced(2));side.setBounds(t.removeFromRight(128).reduced(2));table.setBounds(a);fitTableColumns(table,headers.size(),176,58);}
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawUtilityMetal(g,getLocalBounds(),true);g.setColour(juce::Colour(0xffadc0c8));g.setFont(juce::FontOptions(11.f));
        g.drawText(lastStatus.isEmpty()?"Verified pins · select a crosspoint":lastStatus,80,0,std::max(0,getWidth()-212),28,juce::Justification::centredLeft,true);
    }
private:
    static constexpr std::size_t pageSize=8;
    NativeMixerBank& bank;std::size_t page=0,total=0;bool output=false,sideChanged=true;
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;
    std::vector<int> pins;juce::StringArray headers;std::vector<PinRow> rows;juce::String lastStatus;
    juce::TextButton prev{"<"},next{">"},side{"INPUT PINS"};juce::TableListBox table;
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{g.setColour(juce::Colour(selected?0xff273a43:row%2?0xff2b3034:0xff30363a));g.fillRect(0,0,width,height);}
    void paintCell(juce::Graphics& g,int row,int column,int width,int height,bool)override{
        if(column!=1||row<0||std::size_t(row)>=rows.size())return;
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(11.f));g.drawText(rows[std::size_t(row)].name,5,0,width-10,height,juce::Justification::centredLeft,true);
    }
    juce::Component* refreshComponentForCell(int row,int column,bool,juce::Component* existing)override{
        if(column<2||row<0||std::size_t(row)>=rows.size()||std::size_t(column-2)>=pins.size()){delete existing;return nullptr;}
        const auto& v=rows[std::size_t(row)];const auto i=std::size_t(column-2);
        if(i>=v.cells.size()){delete existing;return nullptr;}
        auto* b=static_cast<juce::TextButton*>(existing);if(!b){b=new juce::TextButton();b->setWantsKeyboardFocus(true);}
        const auto& c=v.cells[i];panelLcd(*b);b->setButtonText(c.face.isEmpty()?(c.enabled?"+":"—"):c.face);
        b->setColour(juce::TextButton::buttonColourId,juce::Colour(c.face.isEmpty()?0xff11181b:0xff245466));b->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        b->setEnabled(c.enabled);b->setTitle(v.name+" / "+headers[int(i)]);
        b->onClick=[safe=juce::Component::SafePointer<NativePhysicalPinMatrix>(this),anchor=juce::Component::SafePointer<juce::Component>(b),id=v.id,bus=v.bus,out=output,pin=pins[i],ep=epoch,w=workspace,r=revision,rr=roster]{
            if(safe&&safe->isShowing()&&anchor)safe->bank.openPinCrosspoint(id,out,pin,bus,*anchor,ep,w,r,rr);
        };return b;
    }
};
}
