// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ArSonFloatingCloseButton.h"
#include "NativePanelLook.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <functional>
#include <unordered_set>
#include <vector>

namespace armix::native_mixer {
struct FxCatalogChoice {
    juce::String id,name,vendor,category;
    bool builtin=false,favorite=false,hidden=false,managed=false;
    bool operator==(const FxCatalogChoice&)const=default;
};
inline std::vector<FxCatalogChoice> readFxChoices(const juce::var& catalog,bool selectionOnly=true){
    std::vector<FxCatalogChoice> result;
    std::unordered_set<std::string> ids;
    const auto add=[&](const juce::var& rows,bool builtin){
        if(!rows.isArray())return;
        for(const auto& row:*rows.getArray()){
            if(builtin&&row.getProperty("showInPicker",{})!=juce::var(true))continue;
            const bool hidden=!builtin&&row.getProperty("hidden",{})==juce::var(true);
            if(selectionOnly&&hidden)continue;
            const auto key=row.getProperty("id",{}).toString();
            const auto name=row.getProperty("name",{}).toString();
            if(key.isEmpty()||key.getNumBytesAsUTF8()>256||name.isEmpty()||result.size()>=4096||
               !ids.insert(key.toStdString()).second)continue;
            result.push_back({key,name,row.getProperty("vendor",{}).toString(),
                row.getProperty("category",{}).toString(),builtin,row.getProperty("favorite",{})==juce::var(true),hidden,
                row.getProperty("source",{}).toString()=="factory"});
        }
    };
    add(catalog.getProperty("builtIns",{}),true);
    if(!selectionOnly||catalog.getProperty("scanning",{})!=juce::var(true))add(catalog.getProperty("items",{}),false);
    std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){
        if(a.favorite!=b.favorite)return a.favorite>b.favorite;
        if(a.builtin!=b.builtin)return a.builtin>b.builtin;
        const int order=a.name.compareIgnoreCase(b.name);
        return order!=0?order<0:a.id.compare(b.id)<0;
    });
    return result;
}
// Filter indexes, not copies of vendor metadata; no polling or RT work.
inline std::vector<std::size_t> filterFxChoices(const std::vector<FxCatalogChoice>& rows,
                                                const juce::String& query,int mode){
    juce::StringArray terms;terms.addTokens(query.trim()," \t","");terms.removeEmptyStrings();
    std::vector<std::size_t> result;
    for(std::size_t i=0;i<rows.size();++i){
        const auto& row=rows[i];
        if((mode==5)!=row.hidden)continue;
        if((mode==2&&!row.builtin)||(mode==3&&row.builtin)||(mode==4&&!row.favorite))continue;
        const auto hay=row.name+" "+row.vendor+" "+row.category;
        bool match=true;for(const auto& term:terms)if(!hay.containsIgnoreCase(term)){match=false;break;}
        if(match)result.push_back(i);
    }
    return result;
}
class NativeFxCatalogPicker final:public juce::Component,private juce::ListBoxModel {
public:
    NativeFxCatalogPicker(juce::String title,std::vector<FxCatalogChoice> rows,
                          bool scanning,std::function<void(juce::String)> choose,std::function<void()> manage={})
        : choices(std::move(rows)),onChoose(std::move(choose)),list("FX catalog",this){
        heading.setText(std::move(title),juce::dontSendNotification);
        heading.setFont(juce::FontOptions(12.f,juce::Font::bold));
        heading.setColour(juce::Label::textColourId,juce::Colour(0xffd2e1e6));
        search.setName("Search FX");search.setTextToShowWhenEmpty("Search name, vendor or category",juce::Colour(0xff889ca5));
        search.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff0d1b22));
        search.setColour(juce::TextEditor::textColourId,juce::Colour(0xffe1ebee));
        search.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff40535b));
        search.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xffcfbf92));
        search.setFont(juce::FontOptions(12.f));search.setMultiLine(false);
        kind.addItem("All FX",1);kind.addItem("Built-in",2);kind.addItem("VST3",3);kind.addItem("Favorites",4);
        kind.setSelectedId(1,juce::dontSendNotification);
        setLookAndFeel(&actionLook);
        managerButton.setVisible(bool(manage));addChildComponent(managerButton);
        managerButton.onClick=[this,go=std::move(manage)]{if(go){close();juce::MessageManager::callAsync(go);}};
        list.setRowHeight(26);list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff101e25));
        list.setColour(juce::ListBox::outlineColourId,juce::Colour(0xff3b4c54));list.setOutlineThickness(1);
        list.setMultipleSelectionEnabled(false);
        status.setFont(juce::FontOptions(11.f));status.setColour(juce::Label::textColourId,juce::Colour(0xff9cabb2));
        scanningNow=scanning;
        for(auto* c:std::array<juce::Component*,7>{&heading,&search,&kind,&list,&status,&add,&cancel})addAndMakeVisible(*c);
        for(auto* b:{&add,&cancel}){panelSilicone(*b);b->setLookAndFeel(&actionLook);}
        addAndMakeVisible(captionClose);captionClose.onClick=[this]{close();};
        search.onTextChange=[this]{refresh();};kind.onChange=[this]{refresh();};
        search.onReturnKey=[this]{commit(list.getSelectedRow());};
        add.onClick=[this]{commit(list.getSelectedRow());};
        cancel.onClick=[this]{close();};
        setSize(390,340);refresh();
    }
    ~NativeFxCatalogPicker() override {list.setModel(nullptr);add.setLookAndFeel(nullptr);cancel.setLookAndFeel(nullptr);setLookAndFeel(nullptr);}
    void resized() override {
        auto area=getLocalBounds().reduced(8);
        auto title=area.removeFromTop(24);captionClose.setBounds(title.removeFromRight(24));
        heading.setBounds(title.withTrimmedRight(8));area.removeFromTop(1);
        auto filters=area.removeFromTop(26);kind.setBounds(filters.removeFromRight(104));filters.removeFromRight(5);search.setBounds(filters);
        area.removeFromTop(5);auto bottom=area.removeFromBottom(27);area.removeFromBottom(4);
        cancel.setBounds(bottom.removeFromRight(64));bottom.removeFromRight(4);add.setBounds(bottom.removeFromRight(64));
        if(managerButton.isVisible()){bottom.removeFromRight(4);managerButton.setBounds(bottom.removeFromRight(99));}
        status.setBounds(bottom);list.setBounds(area);
    }
    void paint(juce::Graphics& g) override {g.fillAll(juce::Colour(0xff222d33));}
    void focusSearch(){search.grabKeyboardFocus();}
private:
    std::vector<FxCatalogChoice> choices;
    std::vector<std::size_t> filtered;
    std::function<void(juce::String)> onChoose;
    juce::Label heading,status;
    juce::TextEditor search;juce::ComboBox kind;juce::ListBox list;
    armix::ui::FloatingCloseButton captionClose{"Close FX catalog"};
    NativePanelLook actionLook;
    juce::TextButton add{"Add"},cancel{"Cancel"},managerButton{"Manage VST3..."};
    bool scanningNow=false,submitted=false;
    int getNumRows() override{return int(filtered.size());}
    void paintListBoxItem(int row,juce::Graphics& g,int width,int height,bool selected) override{
        if(row<0||std::size_t(row)>=filtered.size())return;
        const auto& choice=choices[filtered[std::size_t(row)]];
        if(selected){g.setColour(juce::Colour(0xff344b53));g.fillAll();}
        g.setColour(juce::Colour(0xff35464e));g.drawHorizontalLine(height-1,0,float(width));
        auto r=juce::Rectangle<int>(5,0,std::max(0,width-10),height);
        auto type=r.removeFromRight(54);
        g.setFont(juce::FontOptions(10.f));g.setColour(juce::Colour(0xffa1b8bf));
        g.drawText(choice.builtin?"BUILT-IN":"VST3",type,juce::Justification::centredRight,true);
        if(choice.favorite){g.setColour(juce::Colour(0xffe5c980));g.drawText("*",r.removeFromLeft(10),juce::Justification::centred);}
        g.setColour(juce::Colour(0xffd5e3e7));g.setFont(juce::FontOptions(12.f));
        g.drawText(choice.name+(choice.vendor.isNotEmpty()?" / "+choice.vendor:juce::String{}),r,juce::Justification::centredLeft,true);
    }
    void selectedRowsChanged(int row) override {add.setEnabled(!submitted&&row>=0&&std::size_t(row)<filtered.size());}
    void listBoxItemDoubleClicked(int row,const juce::MouseEvent&) override{commit(row);}
    void returnKeyPressed(int row) override{commit(row);}
    void refresh(){
        filtered=filterFxChoices(choices,search.getText(),kind.getSelectedId());
        list.deselectAllRows();list.updateContent();
        if(!filtered.empty())list.selectRow(0);
        add.setEnabled(!filtered.empty()&&!submitted);
        status.setText(juce::String(filtered.size())+" FX"+(scanningNow?" · VST3 scanning":""),juce::dontSendNotification);
    }
    void close(){if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();}
    void commit(int row){
        if(submitted||row<0||std::size_t(row)>=filtered.size()||!onChoose)return;
        submitted=true;add.setEnabled(false);
        auto choice=choices[filtered[std::size_t(row)]].id;
        auto callback=std::move(onChoose);close();
        juce::MessageManager::callAsync([callback=std::move(callback),choice=std::move(choice)]{callback(choice);});
    }
};
}
