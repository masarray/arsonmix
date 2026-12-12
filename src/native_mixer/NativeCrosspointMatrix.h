// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMixerBank.h"
#include "NativePanelLook.h"
#include "NativePatchAxisHighlight.h"
#include <tuple>
namespace armix::native_mixer {
enum class CrosspointFace { unavailable,empty,primary,sendOn,sendOff,blocked,feedback };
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
        setLookAndFeel(&look);
        for(auto* button:std::array<juce::TextButton*,4>{&prev,&next,&route,&sendMode}){
            panelUtilityAction(*button);addAndMakeVisible(*button);
        }
        panelUtilityHue(route,UtilityHue::green);panelUtilityHue(sendMode,UtilityHue::cyan);
        prev.onClick=[this]{if(page>0){--page;refresh();}};
        next.onClick=[this]{if((page+1)*pageSize<total){++page;refresh();}};
        route.onClick=[this]{changeMode(true);};sendMode.onClick=[this]{changeMode(false);};
        panelTab(route,true);
        axes.repaint=[this]{table.repaint();table.getHeader().repaint();};
        addAndMakeVisible(table);table.setModel(this);table.setRowHeight(34);table.setHeaderHeight(32);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff1d2022));
    }
    ~NativeCrosspointMatrix()override{axes.repaint={};table.setModel(nullptr);setLookAndFeel(nullptr);}
    void paintOverChildren(juce::Graphics& g)override{drawPatchAxisHeader(g,*this,table,axes);}
    void visibilityChanged()override{if(!isShowing())axes.clear();}
    void refresh(){
        if(!isShowing())return;
        const auto& p=bank.routingProjection();const bool can=bank.routingReady();
        std::vector<std::uint64_t> all;
        if(p.main&&p.find(p.main))all.push_back(p.main);
        for(const auto& c:p.channels)if(c.id!=p.main&&c.role!="MONITOR")all.push_back(c.id);
        total=all.size();if(page*pageSize>=total)page=0;
        const auto first=std::min(total,page*pageSize),last=std::min(total,first+pageSize);
        std::vector<std::uint64_t> ids(all.begin()+first,all.begin()+last);
        juce::StringArray names;for(auto id:ids)names.add(p.find(id)->name);
        const bool columnsChanged=ids!=destinations||names!=headers;
        if(columnsChanged){
            axes.clear();
            destinations=std::move(ids);headers=names;
            table.getHeader().removeAllColumns();table.getHeader().addColumn("FROM / TO",1,158,100,250);
            for(int i=0;i<headers.size();++i)table.getHeader().addColumn(headers[i],i+2,82,65,200);
            fitTableColumns(table,headers.size(),158,65);
        }
        const bool contextChanged=epoch!=p.epoch||workspace!=p.workspace||revision!=p.revision||roster!=p.roster||ready!=can;
        epoch=p.epoch;workspace=p.workspace;revision=p.revision;roster=p.roster;ready=can;
        // Reuse the WIRE navigator's feedback analysis on graph change only.
        // The 4 Hz UI refresh must never rebuild reachability on meter ticks.
        const bool namesChanged=std::any_of(rows.begin(),rows.end(),[&p](const auto& row){
            const auto* c=p.find(row.id);return c&&c->name!=row.name;
        });
        if(columnsChanged||contextChanged||namesChanged||rows.empty()){
            auto current=crosspointRows(p,destinations,ready);
            if(ready)for(auto& row:current){
                const auto links=bank.navigatorLinks(row.id);
                const auto* source=p.find(row.id);
                for(std::size_t i=0;i<destinations.size();++i)if(row.cells[i]==CrosspointFace::empty){
                    if(source&&source->out==destinations[i]){row.cells[i]=CrosspointFace::blocked;continue;}
                    if(const auto link=links.find(destinations[i]);link!=links.end()&&link->second==NavigatorLink::feedback)
                        row.cells[i]=CrosspointFace::feedback;
                }
            }
            rows=std::move(current);table.updateContent();table.repaint();
        }
        const bool paged=total>pageSize;
        prev.setVisible(paged);next.setVisible(paged);
        prev.setEnabled(page>0);next.setEnabled(last<total);
    }
    void resized()override{
        auto area=getLocalBounds();auto toolbar=area.removeFromTop(36);
        prev.setBounds(toolbar.removeFromLeft(36).withSizeKeepingCentre(28,28));next.setBounds(toolbar.removeFromLeft(36).withSizeKeepingCentre(28,28));
        sendMode.setBounds(toolbar.removeFromRight(114).reduced(2,4));
        route.setBounds(toolbar.removeFromRight(105).reduced(2,4));
        legend=area.removeFromBottom(28).reduced(6,0);
        table.setBounds(area);fitTableColumns(table,headers.size(),158,65);
        const auto capacity=std::size_t(std::clamp((getWidth()-178)/75,1,8));
        if(capacity!=pageSize){page=page*pageSize/capacity;pageSize=capacity;refresh();}
    }
    void paint(juce::Graphics& g)override{
        bank.routingArtwork().drawUtilityMetal(g,getLocalBounds(),true);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));g.setColour(juce::Colour(0xffc5d8e5));
        const auto from=total?int(page*pageSize+1):0;
        const auto range="Destinations "+juce::String(from)+"-"+juce::String(int(std::min(total,(page+1)*pageSize)));
        if(total>pageSize)g.drawFittedText(range,79,0,std::max(0,getWidth()-307),36,juce::Justification::centredLeft,1,.88f);
        auto a=legend;
        for(const auto [face,label,w]:std::array<std::tuple<CrosspointFace,const char*,int>,4>{{
           {CrosspointFace::primary,"Primary out",106},{CrosspointFace::sendOn,"Parallel send",108},
           {CrosspointFace::sendOff,"Send off",79},{CrosspointFace::feedback,"Blocked",78}}}){
            auto item=a.removeFromLeft(std::min(w,a.getWidth()));
            if(item.getWidth()<55)break;
            g.setColour(ink(face));g.fillRoundedRectangle(item.removeFromLeft(10).toFloat().reduced(1,9),2.f);
            g.setColour(juce::Colour(0xffc5d8e5));g.drawFittedText(label,item.reduced(3,0),juce::Justification::centredLeft,1,.9f);
        }
    }
private:
    NativeMixerBank& bank;std::size_t page=0,total=0,pageSize=8;
    std::uint64_t epoch=0,workspace=0,revision=0,roster=0;bool ready=false,primary=true;
    std::vector<std::uint64_t> destinations;juce::StringArray headers;std::vector<CrosspointRow> rows;
    NativePanelLook look;
    PopupGlyphButton prev{PopupGlyph::previous,"Previous destinations"},next{PopupGlyph::next,"Next destinations"};
    juce::TextButton route{"Primary out"},sendMode{"Parallel send"};PatchAxisFocus axes;juce::TableListBox table;
    juce::Rectangle<int> legend;
    static juce::Colour ink(CrosspointFace face){
        return juce::Colour(face==CrosspointFace::primary?0xff65efbe:face==CrosspointFace::sendOn?0xff68d9ff:
            face==CrosspointFace::sendOff?0xffffd38a:face==CrosspointFace::feedback?0xffbda6ee:
            face==CrosspointFace::blocked?0xfff0a79c:0xff89a8bf);
    }
    void changeMode(bool nextPrimary){
        if(primary==nextPrimary)return;
        primary=nextPrimary;panelTab(route,primary);panelTab(sendMode,!primary);
        table.updateContent();table.repaint();
    }
    class CrosspointKey final:public PatchAxisKey {
    public:
        CrosspointFace face=CrosspointFace::unavailable;
        void paintButton(juce::Graphics& g,bool over,bool down)override{
            const auto box=getLocalBounds().toFloat().reduced(3.f,3.f);
            const auto tint=ink(face);
            const bool patched=face==CrosspointFace::primary||face==CrosspointFace::sendOn||face==CrosspointFace::sendOff;
            const bool lit=face==CrosspointFace::primary||face==CrosspointFace::sendOn;
            const auto fill=juce::Colour(0xff171d20).interpolatedWith(tint,lit?.35f:patched?.18f:over&&isEnabled()?.14f:.055f);
            if(lit){
                // Paint-only lit key: a single halo stroke, no image, blur or timer.
                g.setColour(tint.withAlpha(.28f));g.drawRoundedRectangle(box.expanded(1.f),5.f,2.f);
            }
            g.setColour(down?fill.brighter(.15f):fill);g.fillRoundedRectangle(box,4.f);
            g.setColour(tint.withAlpha(lit?.96f:patched?.64f:isEnabled()?.32f:.13f));
            g.drawRoundedRectangle(box.reduced(.5f),4.f,1.f);paintAxes(g);
            if(hasKeyboardFocus(false)){
                g.setColour(juce::Colour(0xffebf8ff));g.drawRoundedRectangle(box.reduced(2.f),3.f,1.1f);
            }
            g.setColour(tint.withAlpha(patched||isEnabled()?1.f:.76f));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,patched));
            g.drawFittedText(getButtonText(),box.toNearestInt().reduced(2,0),juce::Justification::centred,1,.9f);
        }
    };
    int getNumRows()override{return int(rows.size());}
    void paintRowBackground(juce::Graphics& g,int row,int width,int height,bool selected)override{
        g.setColour(juce::Colour(axes.rowLit(row)?0xff29464e:selected?0xff34464c:row%2?0xff272c30:0xff2d3236));g.fillRect(0,0,width,height);
    }
    void paintCell(juce::Graphics& g,int row,int column,int width,int height,bool)override{
        if(column!=1||row<0||std::size_t(row)>=rows.size())return;
        const auto& item=rows[std::size_t(row)];
        const auto* source=bank.routingProjection().find(item.id);
        const auto tint=source?channelIdentityFace(source->name,source->icon,source->role,source->color,source->displayOrdinal).accent:
            juce::Colour(0xff8aabc6);
        g.setColour(tint);g.fillRoundedRectangle(6.f,8.f,3.f,float(height-16),1.5f);
        g.setColour(juce::Colour(0xffe3eff7));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
        g.drawFittedText(item.name,14,0,width-20,height,juce::Justification::centredLeft,1,.88f);
    }
    juce::Component* refreshComponentForCell(int row,int column,bool,juce::Component* existing)override{
        if(column<2||row<0||std::size_t(row)>=rows.size()||std::size_t(column-2)>=destinations.size()){delete existing;return nullptr;}
        auto* b=static_cast<CrosspointKey*>(existing);
        if(!b){b=new CrosspointKey();b->setWantsKeyboardFocus(true);}
        const auto& v=rows[std::size_t(row)];if(std::size_t(column-2)>=v.cells.size()){delete b;return nullptr;}const auto to=destinations[std::size_t(column-2)];const auto face=v.cells[std::size_t(column-2)];
        const auto* target=bank.routingProjection().find(to);
        const auto* source=bank.routingProjection().find(v.id);
        const bool allowed=ready&&source&&target&&v.id!=to&&bank.routingProjection().allows(*source,"APPLY_WIRE_TRANSACTION")&&
            (primary?(face==CrosspointFace::empty||face==CrosspointFace::primary):
                (target->role!="MAIN"&&(face==CrosspointFace::empty||face==CrosspointFace::sendOn||face==CrosspointFace::sendOff)));
        b->bindAxis(axes,row,column);b->face=face;
        b->setButtonText(face==CrosspointFace::primary?"P":face==CrosspointFace::sendOn?"SEND":
            face==CrosspointFace::sendOff?"OFF":face==CrosspointFace::feedback?"LOOP":
            face==CrosspointFace::blocked?"CHECK":face==CrosspointFace::empty&&allowed?"+":"-");
        b->setEnabled(allowed);b->repaint();
        const auto label=v.name+" to "+headers[column-2];
        b->setTitle(label+(primary?" | primary out":" | parallel send"));
        b->setTooltip(label+(face==CrosspointFace::feedback?" | would create feedback":
            !allowed?" | read-only in this mode":face==CrosspointFace::empty?" | click to assign":" | click to disconnect"));
        b->onClick=[safe=juce::Component::SafePointer<NativeCrosspointMatrix>(this),from=v.id,to,primary=primary,allowed,ep=epoch,w=workspace,r=revision,rr=roster]{
            if(allowed&&safe&&safe->isShowing()){safe->bank.crosspoint(from,to,primary,ep,w,r,rr);safe->refresh();}
        };
        return b;
    }
};
}
