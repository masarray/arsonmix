// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"
namespace armix::native_mixer {
enum class CrosspointFace { unavailable,empty,primary,sendOn,sendOff,blocked };
struct CrosspointRow {
    std::uint64_t id=0;juce::String name;
    std::vector<CrosspointFace> cells;
    bool operator==(const CrosspointRow&)const=default;
};
inline std::vector<CrosspointRow> crosspointRows(const MixerProjection& p,const std::vector<std::uint64_t>& destinations,bool ready){
    std::vector<CrosspointRow> rows;rows.reserve(p.channels.size());
    std::map<std::uint64_t,std::size_t> columns;
    for(std::size_t i=0;i<destinations.size();++i)columns.emplace(destinations[i],i);
    std::map<std::uint64_t,std::size_t> sources;
    for(const auto& c:p.channels){
        if(c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN")continue;
        CrosspointRow row{c.id,c.name,std::vector<CrosspointFace>(destinations.size(),CrosspointFace::unavailable)};
        if(ready&&p.allows(c,"APPLY_WIRE_TRANSACTION"))for(std::size_t i=0;i<destinations.size();++i)
            if(destinations[i]!=c.id)row.cells[i]=CrosspointFace::empty;
        sources.emplace(c.id,rows.size());rows.push_back(std::move(row));
    }
    for(const auto& e:p.edges){
        const auto a=sources.find(e.from),b=columns.find(e.to);
        if(a==sources.end()||b==columns.end())continue;
        auto& cell=rows[a->second].cells[b->second];
        const auto face=!e.enabled?CrosspointFace::blocked:e.primary?CrosspointFace::primary:e.sendEnabled?CrosspointFace::sendOn:CrosspointFace::sendOff;
        if(cell==CrosspointFace::empty||cell==CrosspointFace::unavailable)cell=face;
        else cell=CrosspointFace::blocked; // ambiguity is read-only
    }
    return rows;
}
// Bounded horizontal pages + virtualised vertical rows; no N*N widgets.
class NativeCrosspointMatrix final:public juce::Component,private juce::TableListBoxModel{
public:
    explicit NativeCrosspointMatrix(NativeMixerBank& b):bank(b){
        for(auto* button:{&prev,&next,&mode}){
            panelSilicone(*button);addAndMakeVisible(*button);button->setColour(juce::TextButton::buttonColourId,juce::Colour(0xff26343a));button->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));
        }
        prev.onClick=[this]{if(page>0){--page;refresh();}};
        next.onClick=[this]{if((page+1)*pageSize<total){++page;refresh();}};
        panelPrimary(mode);mode.onClick=[this]{primary=!primary;mode.setButtonText(primary?"PRIMARY MODE":"SEND MODE");table.updateContent();table.repaint();};
        addAndMakeVisible(table);table.setModel(this);table.setRowHeight(27);table.setHeaderHeight(26);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff303539));
    }
    ~NativeCrosspointMatrix()override{table.setModel(nullptr);}
    void refresh(){
        if(!isShowing())return;
        const auto& p=bank.routingProjection();const bool can=bank.routingReady();
        std::vector<std::uint64_t> all;
        for(const auto& c:p.channels)if(c.role!="MONITOR")all.push_back(c.id);
        total=all.size();if(page*pageSize>=total)page=0;
        const auto first=std::min(total,page*pageSize),last=std::min(total,first+pageSize);
        std::vector<std::uint64_t> ids(all.begin()+first,all.begin()+last);
        juce::StringArray names;for(auto id:ids)names.add(p.find(id)->name);
        const bool columnsChanged=ids!=destinations||names!=headers;
        if(columnsChanged){
            destinations=std::move(ids);headers=names;
            table.getHeader().removeAllColumns();table.getHeader().addColumn("SOURCE",1,130,100,250);
            for(int i=0;i<headers.size();++i)table.getHeader().addColumn(headers[i],i+2,80,55,200);
            fitTableColumns(table,headers.size(),176,55);
        }
        const bool contextChanged=epoch!=p.epoch||workspace!=p.workspace||revision!=p.revision||roster!=p.roster||ready!=can;
        epoch=p.epoch;workspace=p.workspace;revision=p.revision;roster=p.roster;ready=can;
        auto current=crosspointRows(p,destinations,ready);
        if(columnsChanged||contextChanged||current!=rows){rows=std::move(current);table.updateContent();table.repaint();}
        prev.setEnabled(page>0);next.setEnabled(last<total);
    }
    void resized()override{
        auto area=getLocalBounds();auto toolbar=area.removeFromTop(28);prev.setBounds(toolbar.removeFromLeft(38).reduced(2));next.setBounds(toolbar.removeFromLeft(38).reduced(2));mode.setBounds(toolbar.removeFromRight(130).reduced(2));table.setBounds(area);fitTableColumns(table,headers.size(),176,55);
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawUtilityMetal(g,getLocalBounds(),true);g.setColour(juce::Colour(0xffadc0c8));g.setFont(juce::FontOptions(11.f));
        g.drawText("DESTINATIONS "+juce::String(int(page*pageSize+1))+"-"+juce::String(int(std::min(total,(page+1)*pageSize))),80,0,std::max(0,getWidth()-215),28,juce::Justification::centredLeft,true);
    }
private:
    static constexpr std::size_t pageSize=8;
    NativeMixerBank& bank;std::size_t page=0,total=0;
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;bool ready=false,primary=false;
    std::vector<std::uint64_t> destinations;juce::StringArray headers;std::vector<CrosspointRow> rows;
    juce::TextButton prev{"<"},next{">"},mode{"SEND MODE"};juce::TableListBox table;
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{
        g.setColour(juce::Colour(selected?0xff273a43:row%2?0xff2b3034:0xff30363a));g.fillRect(0,0,width,height);
    }
    void paintCell(juce::Graphics& g,int row,int column,int width,int height,bool)override{
        if(column!=1||row<0||std::size_t(row)>=rows.size())return;
        g.setColour(juce::Colour(0xffdce7eb));g.setFont(juce::FontOptions(11.f));g.drawText(rows[std::size_t(row)].name,5,0,width-10,height,juce::Justification::centredLeft,true);
    }
    juce::Component* refreshComponentForCell(int row,int column,bool,juce::Component* existing)override{
        if(column<2||row<0||std::size_t(row)>=rows.size()||std::size_t(column-2)>=destinations.size()){delete existing;return nullptr;}
        auto* b=static_cast<juce::TextButton*>(existing);
        if(!b){b=new juce::TextButton();b->setWantsKeyboardFocus(true);}
        const auto& v=rows[std::size_t(row)];if(std::size_t(column-2)>=v.cells.size()){delete b;return nullptr;}const auto to=destinations[std::size_t(column-2)];const auto face=v.cells[std::size_t(column-2)];
        const auto* target=bank.routingProjection().find(to);
        const auto* source=bank.routingProjection().find(v.id);
        const bool allowed=ready&&source&&target&&v.id!=to&&bank.routingProjection().allows(*source,"APPLY_WIRE_TRANSACTION")&&face!=CrosspointFace::blocked&&face!=CrosspointFace::unavailable&&
            (primary||(target->role!="MAIN"&&face!=CrosspointFace::primary));
        panelLcd(*b);b->setButtonText(face==CrosspointFace::primary?"PRIMARY":face==CrosspointFace::sendOn?"SEND":face==CrosspointFace::sendOff?"OFF":face==CrosspointFace::blocked?"!":face==CrosspointFace::empty&&allowed?"+":"—");
        b->setColour(juce::TextButton::buttonColourId,juce::Colour(face==CrosspointFace::primary?0xff255c49:face==CrosspointFace::sendOn?0xff245466:face==CrosspointFace::sendOff?0xff4c4332:0xff11181b));
        b->setColour(juce::TextButton::textColourOffId,juce::Colour(0xffdce7eb));b->setEnabled(allowed);
        b->setTitle(v.name+" to "+headers[column-2]+(primary?" primary":" send"));
        b->onClick=[safe=juce::Component::SafePointer<NativeCrosspointMatrix>(this),from=v.id,to,primary=primary,ep=epoch,w=workspace,r=revision,rr=roster]{
            if(safe&&safe->isShowing()){safe->bank.crosspoint(from,to,primary,ep,w,r,rr);safe->refresh();}
        };
        return b;
    }
};
}
