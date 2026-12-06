// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include <utility>

namespace armix::native_mixer {
struct RoutingNavigatorScope {
    std::uint64_t epoch{},workspace{};
    juce::String workspaceToken;
    bool operator==(const RoutingNavigatorScope&)const=default;
};
struct RoutingNavigatorRow {
    std::uint64_t id{};
    juce::String name,role,ordinal,bank;
    bool operator==(const RoutingNavigatorRow&)const=default;
};
struct RoutingNavigatorView {
    RoutingNavigatorScope scope;
    std::vector<RoutingNavigatorRow> rows;
    bool operator==(const RoutingNavigatorView&)const=default;
};
inline std::vector<std::size_t> filterRoutingNavigator(const RoutingNavigatorView& view,const juce::String& query){
    juce::StringArray words;words.addTokens(query.trim()," \t","");words.removeEmptyStrings();
    std::vector<std::size_t> shown;
    shown.reserve(view.rows.size());
    for(std::size_t i=0;i<view.rows.size();++i){
        const auto& row=view.rows[i];
        const auto text=row.ordinal+" "+row.name+" "+row.role+" "+juce::String(std::to_string(row.id))+
            (row.role=="GROUP"?" BUS AUX":row.role=="FX_RETURN"?" FX RETURN":"");
        if(std::all_of(words.begin(),words.end(),[&](const auto& term){return text.containsIgnoreCase(term);}))
            shown.push_back(i);
    }
    return shown;
}

// Read-only Find mode in the existing owned-window chrome. Actions are
// view navigation or open Matrix; no route/PCM command exists in this panel.
class NativeRoutingNavigator final:public juce::Component,private juce::TableListBoxModel {
public:
    static constexpr int auxiliaryTitleHeight=46;
    static constexpr const char* auxiliaryCaptionSubtitle="Find and jump · routing stays unchanged";
    explicit NativeRoutingNavigator(const HardwareArtwork& a):art(a){
        setOpaque(true);setLookAndFeel(&look);
        addAndMakeVisible(search);addAndMakeVisible(matrix);addAndMakeVisible(table);
        search.setComponentID("routes.search");search.setTitle("Search mixer channels");
        search.setInputRestrictions(96);
        search.setTextToShowWhenEmpty("Search CH, name, BUS, FX...",juce::Colour(0xffabc0cb));
        search.onTextChange=[this]{feedback.clear();refilter();};
        search.onReturnKey=[this]{jump(table.getSelectedRow()<0?0:table.getSelectedRow());};
        search.onEscapeKey=[this]{if(onClose)onClose();};
        matrix.setComponentID("routes.matrix");panelSilicone(matrix);
        matrix.onClick=[this]{if(onMatrix)onMatrix();};
        table.setComponentID("routes.results");table.setName("Matching channels");
        table.setModel(this);table.setRowHeight(29);table.setHeaderHeight(0);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
        auto& header=table.getHeader();
        header.addColumn("Channel",1,280,10,2048);
        header.addColumn("Bank",2,75,10,2048);
        header.addColumn("Jump",3,65,10,2048);
        setSize(470,220);
    }
    ~NativeRoutingNavigator()override{table.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<bool(const RoutingNavigatorScope&,std::uint64_t)> onJump;
    std::function<void()> onClose,onMatrix;
    void accept(RoutingNavigatorView next){
        if(next==view)return;
        const auto selected=rowAt(table.getSelectedRow());
        const auto keep=selected&&next.scope==view.scope?selected->id:0;
        view=std::move(next);refilter(keep);
    }
    void focusSearch(){search.grabKeyboardFocus();}
    void reset(){feedback.clear();search.setText({},false);table.deselectAllRows();view={};refilter();}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey&&onClose){onClose();return true;}
        return false;
    }
    void resized()override{
        auto r=getLocalBounds().reduced(13,8);
        auto commands=r.removeFromTop(28);matrix.setBounds(commands.removeFromRight(108));
        commands.removeFromRight(8);search.setBounds(commands);
        r.removeFromTop(8);r.removeFromBottom(31);table.setBounds(r);
        auto& h=table.getHeader();h.setColumnWidth(3,68);h.setColumnWidth(2,84);
        h.setColumnWidth(1,std::max(30,table.getWidth()-169));
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        NativePanelLook::lcd(g,table.getBounds().expanded(2).toFloat(),juce::Colour(0xff0d171d),
            juce::Colour(0xff1c272f),juce::Colour(0xff33434d));
        g.setColour(juce::Colour(0xffb8ccd5));g.setFont(juce::FontOptions(11.f));
        if(visible.empty())g.drawFittedText(search.isEmpty()?"No channels available":"No channels match",
            table.getBounds().reduced(8),juce::Justification::centred,1);
        const auto text=feedback.isNotEmpty()?feedback:juce::String(visible.size())+" matching channels · Enter jumps to bank";
        g.drawFittedText(text,getLocalBounds().removeFromBottom(31).reduced(13,0),juce::Justification::centredLeft,1);
    }
private:
    const HardwareArtwork& art;
    NativePanelLook look;
    juce::TextEditor search;
    juce::TextButton matrix{"Matrix"};
    juce::TableListBox table;
    RoutingNavigatorView view;
    std::vector<std::size_t> visible;
    juce::String feedback;
    const RoutingNavigatorRow* rowAt(int n)const{
        return n>=0&&std::size_t(n)<visible.size()?&view.rows[visible[std::size_t(n)]]:nullptr;
    }
    void refilter(std::uint64_t keep=0){
        visible=filterRoutingNavigator(view,search.getText());
        table.updateContent();table.deselectAllRows();
        if(keep)for(std::size_t i=0;i<visible.size();++i)if(view.rows[visible[i]].id==keep){table.selectRow(int(i));break;}
        table.repaint();repaint();
    }
    void jump(int n){if(const auto* row=rowAt(n))jumpTarget(view.scope,row->id);}
    void jumpTarget(const RoutingNavigatorScope& scope,std::uint64_t target){
        if(!onJump||scope!=view.scope)return;
        const auto it=std::find_if(view.rows.begin(),view.rows.end(),[&](const auto& row){return row.id==target;});
        if(it==view.rows.end())return;
        const auto name=it->name;
        feedback=onJump(scope,target)?"Showing "+name+" · routing unchanged":"Channel changed · find it again";
        repaint();
    }
    void returnKeyPressed(int n)override{jump(n);}
    void cellDoubleClicked(int n,int column,const juce::MouseEvent&)override{if(column!=3)jump(n);}
    int getNumRows()override{return int(visible.size());}
    void paintRowBackground(juce::Graphics& g,int row,int w,int h,bool selected)override{
        g.setColour(juce::Colour(selected?0xff244552:row%2?0xff19262d:0xff122027));g.fillRoundedRectangle(0.f,1.f,float(w),float(h-2),3.f);
    }
    void paintCell(juce::Graphics& g,int n,int column,int w,int h,bool)override{
        const auto* row=rowAt(n);if(!row||column==3)return;
        g.setColour(juce::Colour(column==1?0xffdce7ed:0xffafc5ce));g.setFont(juce::FontOptions(11.f));
        g.drawFittedText(column==1?row->ordinal+" · "+row->name+" · "+row->role:row->bank,
            {7,0,std::max(0,w-10),h},juce::Justification::centredLeft,1);
    }
    juce::Component* refreshComponentForCell(int n,int column,bool,juce::Component* previous)override{
        const auto* row=rowAt(n);
        if(column!=3||!row){delete previous;return nullptr;}
        auto* button=static_cast<juce::TextButton*>(previous);
        if(!button){button=new juce::TextButton("Jump");panelSilicone(*button);}
        button->setTitle("Jump to "+row->name);
        button->onClick=[safe=juce::Component::SafePointer<NativeRoutingNavigator>(this),scope=view.scope,id=row->id]{
            if(safe)safe->jumpTarget(scope,id);
        };
        return button;
    }
};
}
