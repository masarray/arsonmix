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
                          bool scanning,std::function<void(juce::String)> choose,std::function<void()> manage={},
                          std::function<juce::String()> unavailable={})
        : choices(std::move(rows)),onChoose(std::move(choose)),unavailableReason(std::move(unavailable)),list("FX catalog",this){
        // The approved Fast Picker sorts favorites, then names across formats.
        std::stable_sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){
            return a.favorite!=b.favorite?a.favorite>b.favorite:a.name.compareIgnoreCase(b.name)<0;
        });
        heading.setText(std::move(title),juce::dontSendNotification);
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f).boldened());
        heading.setColour(juce::Label::textColourId,juce::Colour(0xffd9edf1));
        search.setName("Find effect");search.setComponentID("fx.picker.search");
        search.setTextToShowWhenEmpty(juce::String::fromUTF8("Find effect\xE2\x80\xA6 type to filter"),juce::Colour(0xff91aab8));
        search.setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff061820));
        search.setColour(juce::TextEditor::textColourId,juce::Colour(0xffe1ebee));
        search.setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff547486));
        search.setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff547486));
        search.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));search.setMultiLine(false);
        search.setIndents(8,3);
        setLookAndFeel(&actionLook);
        list.setComponentID("fx.picker.list");
        list.setRowHeight(31);list.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
        list.setMultipleSelectionEnabled(false);
        status.setComponentID("fx.picker.status");status.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f));
        status.setColour(juce::Label::textColourId,juce::Colour(0xff9dbac8));
        for(auto* c:std::array<juce::Component*,5>{&heading,&search,&list,&status,&captionClose})addAndMakeVisible(*c);
        addChildComponent(managerButton);managerButton.setVisible(bool(manage));
        panelRibbonGlass(managerButton);managerButton.getProperties().set("armixGlassPill",true);
        managerButton.onClick=[this,go=std::move(manage)]{if(go){close();juce::MessageManager::callAsync(go);}};
        captionClose.onClick=[this]{close();};
        scanningNow=scanning;
        search.onTextChange=[this]{refresh();};search.onReturnKey=[this]{commit(list.getSelectedRow());};
        setSize(302,334);refresh();
    }
    ~NativeFxCatalogPicker() override {list.setModel(nullptr);setLookAndFeel(nullptr);}
    void resized() override {
        auto area=getLocalBounds();
        auto title=area.removeFromTop(34).reduced(8,4);
        captionClose.setBounds(title.removeFromRight(25));heading.setBounds(title.withTrimmedRight(4));
        auto filters=area.removeFromTop(44).reduced(7,7);search.setBounds(filters);
        auto bottom=area.removeFromBottom(38).reduced(8,5);
        if(managerButton.isVisible())managerButton.setBounds(bottom.removeFromRight(104));
        status.setBounds(bottom);list.setBounds(area.reduced(5,1));
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff172a34));
        g.setColour(juce::Colour(0xff203944));g.fillRect(getLocalBounds().withHeight(34));
        g.setColour(juce::Colour(0xff395e6b));g.drawHorizontalLine(33,0.f,float(getWidth()));
        g.setColour(juce::Colour(0xff355363));g.drawHorizontalLine(getHeight()-38,0.f,float(getWidth()));
        if(filtered.empty()){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));g.setColour(juce::Colour(0xff9eafb7));
            g.drawText("No matching effects",list.getBounds().withHeight(40).reduced(11,0),
                juce::Justification::centredLeft);
        }
    }
#if defined(ARMIX_MULTIBAND_FIELD_SMOKE) && !JUCE_WEB_BROWSER
    // Used only by the no-device packaged FIELD startup. Exercise the real
    // rendered search/rows, without clicking a row or creating an insert.
    bool verifyBuiltinSearch(const juce::String& id,const juce::String& label,
                             const juce::StringArray& queries){
        for(const auto& query:queries){
            search.setText(query,false);refresh();
            int matched=-1;
            for(int i=0;i<int(filtered.size());++i){
                const auto& row=choices[filtered[std::size_t(i)]];
                if(row.id!=id)continue;
                if(matched>=0||!row.builtin||row.name!=label)return false;
                matched=i;
            }
            if(matched<0)return false;
            list.scrollToEnsureRowIsOnscreen(matched);
            if(auto* row=list.getComponentForRowNumber(matched);
               !row||!row->isVisible()||row->getWidth()<=0||row->getTitle()!=label)return false;
        }
        return true;
    }
#endif
    void focusSearch(){search.grabKeyboardFocus();}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){close();return true;}
        if(key.getKeyCode()==juce::KeyPress::downKey||key.getKeyCode()==juce::KeyPress::upKey){
            const auto row=list.getSelectedRow()+(key.getKeyCode()==juce::KeyPress::downKey?1:-1);
            if(!filtered.empty())list.selectRow(juce::jlimit(0,int(filtered.size())-1,row));
            return true;
        }
        return false;
    }
private:
    std::vector<FxCatalogChoice> choices;
    std::vector<std::size_t> filtered;
    std::function<void(juce::String)> onChoose;
    std::function<juce::String()> unavailableReason;
    juce::Label heading,status;
    juce::TextEditor search;juce::ListBox list;
    armix::ui::FloatingCloseButton captionClose{"Close FX catalog"};
    NativePanelLook actionLook;
    juce::TextButton managerButton{juce::String::fromUTF8("Manage VST3\xE2\x80\xA6")};
    bool scanningNow=false,submitted=false;
    int getNumRows() override{return int(filtered.size());}
    // A real native button spans each quick row (single click, accessible
    // focus, accepted-state browse). The list virtualises the buttons.
    class QuickRow final:public juce::Button {
    public:
        QuickRow():juce::Button("FX catalog row"){}
        void assign(const FxCatalogChoice& next,bool selection){
            choice=next;selected=selection;
            setTitle(next.name);setDescription(next.category);repaint();
        }
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto r=getLocalBounds().withTrimmedBottom(2);
            g.setColour(juce::Colour(down?0xff456f7c:hover||selected?0xff365d6b:0xff213844));
            g.fillRect(r);g.setColour(juce::Colour(hover||hasKeyboardFocus(false)?0xff83c8d4:0xff305365));
            g.drawRect(r);
            auto labels=r.reduced(7,0);
            if(choice.favorite){
                const auto b=labels.removeFromRight(11).toFloat().withSizeKeepingCentre(9.f,9.f);
                juce::Path star;star.addStar(b.getCentre(),5,2.f,4.5f);
                g.setColour(juce::Colour(0xffe9c771));g.fillPath(star);
            }
            auto kind=labels.removeFromRight(68);
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f));g.setColour(juce::Colour(0xffa5bfc8));
            g.drawText(choice.category,kind.withTrimmedRight(3),juce::Justification::centredRight,true);
            g.setColour(juce::Colour(0xffa8eac5));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
            g.drawFittedText(choice.name,labels,juce::Justification::centredLeft,1);
        }
    private:
        FxCatalogChoice choice;bool selected=false;
    };
    void paintListBoxItem(int,juce::Graphics&,int,int,bool)override{}
    juce::Component* refreshComponentForRow(int row,bool selected,juce::Component* existing)override{
        if(row<0||std::size_t(row)>=filtered.size())return nullptr;
        auto* action=static_cast<QuickRow*>(existing);
        if(!action)action=new QuickRow;
        action->assign(choices[filtered[std::size_t(row)]],selected);
        action->setEnabled(!submitted);
        action->onClick=[safe=juce::Component::SafePointer<NativeFxCatalogPicker>(this),row]{
            if(safe)safe->commit(row);
        };
        return action;
    }
    void returnKeyPressed(int row) override{commit(row);}
    void refresh(){
        filtered=filterFxChoices(choices,search.getText(),1);
        list.deselectAllRows();list.updateContent();
        if(!filtered.empty())list.selectRow(0);
        status.setText(scanningNow?juce::String::fromUTF8("VST3 scanning\xE2\x80\xA6"):
            juce::String::fromUTF8("Enter to insert \xC2\xB7 Esc to close"),
            juce::dontSendNotification);
        repaint();
    }
    void close(){if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();}
    void commit(int row){
        if(submitted||row<0||std::size_t(row)>=filtered.size()||!onChoose)return;
        if(unavailableReason)if(auto reason=unavailableReason();reason.isNotEmpty()){
            status.setText(reason,juce::dontSendNotification);return;
        }
        submitted=true;
        auto choice=choices[filtered[std::size_t(row)]].id;
        auto callback=std::move(onChoose);
        close();callback(std::move(choice));
    }
};
}
