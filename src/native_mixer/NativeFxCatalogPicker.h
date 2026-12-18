// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ArSonFloatingCloseButton.h"
#include "../NativeTitaniumFxControls.h"
#include "NativeAnchoredCalloutLook.h"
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
            const bool hidden=row.getProperty("hidden",{})==juce::var(true);
            if(selectionOnly&&hidden)continue;
            const auto key=row.getProperty("id",{}).toString();
            const auto name=row.getProperty("name",{}).toString();
            if(key.isEmpty()||key.getNumBytesAsUTF8()>4096||name.isEmpty()||result.size()>=4096||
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
// Prefer the clicked slot's bottom edge. Constrain JUCE's allowed
// placement, not the final HWND/component bounds, so arrow and hit region agree.
inline juce::Rectangle<int> fxPickerFitArea(juce::Rectangle<int> clip,juce::Rectangle<int> slot) {
    auto safe=clip.reduced(5);
    const auto below=safe.withTop(juce::jlimit(safe.getY(),safe.getBottom(),slot.getBottom()-6));
    // In a very short view allow the nearest visible side rather than clipping
    // the search or every result. Normally it opens underneath the slot.
    return below.getHeight()>=165?below:safe;
}

class NativeFxCatalogPicker final:public juce::Component,private juce::ListBoxModel {
public:
    static constexpr int preferredWidth=320,preferredHeight=294,calloutBorder=15;
    NativeFxCatalogPicker(juce::String title,std::vector<FxCatalogChoice> rows,
                          bool scanning,std::function<void(juce::String)> choose,std::function<void()> manage={},
                          std::function<juce::String()> unavailable={})
        : choices(std::move(rows)),onChoose(std::move(choose)),unavailableReason(std::move(unavailable)),list("FX catalog",this){
        // The approved Fast Picker sorts favorites, then names across formats.
        std::stable_sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){
            return a.favorite!=b.favorite?a.favorite>b.favorite:a.name.compareIgnoreCase(b.name)<0;
        });
        const auto prepareLabel=[](juce::Label& l,float size,bool bold,juce::uint32 colour){
            l.setBorderSize(juce::BorderSize<int>{});l.setJustificationType(juce::Justification::centredLeft);
            l.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,bold));
            l.setColour(juce::Label::textColourId,juce::Colour(colour));
        };
        prepareLabel(heading,15.f,true,0xffeef4f6);heading.setText("Add FX",juce::dontSendNotification);
        prepareLabel(target,10.f,false,0xffadbec6);target.setText(std::move(title),juce::dontSendNotification);
        search.setName("Search effects");search.setComponentID("fx.picker.search");
        search.setTextToShowWhenEmpty("Search effects",juce::Colour(0xffabbac1));
        search.setColour(juce::TextEditor::textColourId,juce::Colour(0xffeef4f6));
        search.setColour(juce::TextEditor::highlightColourId,juce::Colour(0xff355563));
        panelCenteredSearch(search);
        search.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        search.setIndents(10,0);
        setLookAndFeel(&actionLook);
        list.setComponentID("fx.picker.list");
        list.setRowHeight(32);list.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
        list.setMultipleSelectionEnabled(false);
        auto& scrollbar=list.getVerticalScrollBar();
        scrollbar.setComponentID("fx.picker.scrollbar");
        scrollbar.getProperties().set("armixRackScroll",true);
        list.getViewport()->setScrollBarsShown(true,false);
        list.getViewport()->setScrollBarThickness(11);
        status.setComponentID("fx.picker.status");prepareLabel(status,10.f,false,0xffabbcc3);
        favoriteHeading.setComponentID("fx.picker.favorites");
        prepareLabel(favoriteHeading,10.f,true,0xffe9c771);
        favoriteHeading.setText("Favorites",juce::dontSendNotification);
        for(auto* c:std::array<juce::Component*,6>{&heading,&target,&search,&list,&status,&captionClose})addAndMakeVisible(*c);
        addChildComponent(favoriteHeading);
        addChildComponent(managerButton);managerButton.setVisible(bool(manage));
        managerButton.setComponentID("fx.picker.manage");
        managerButton.onClick=[this,go=std::move(manage)]{if(go){close();juce::MessageManager::callAsync(go);}};
        captionClose.onClick=[this]{close();};
        scanningNow=scanning;
        search.onTextChange=[this]{refresh();};search.onReturnKey=[this]{commit(list.getSelectedRow());};
        setSize(preferredWidth,preferredHeight);refresh();
    }
    ~NativeFxCatalogPicker() override {list.setModel(nullptr);setLookAndFeel(nullptr);}
    void resized() override {
        auto area=getLocalBounds().reduced(3,3);
        const bool tight=getHeight()<173;
        auto title=area.removeFromTop(tight?25:38);
        captionClose.setBounds(title.removeFromRight(24).withHeight(24));
        heading.setBounds(title.withTrimmedRight(8).removeFromTop(22));
        target.setVisible(!tight);
        target.setBounds(title.withTrimmedRight(8).withTrimmedTop(22));
        area.removeFromTop(tight?2:4);search.setBounds(area.removeFromTop(tight?24:31));
        area.removeFromTop(tight?3:6);
        auto footer=area.removeFromBottom(29);
        footerRuleY=footer.getY()-3;
        if(managerButton.isVisible())managerButton.setBounds(footer.removeFromRight(std::min(128,footer.getWidth())).withHeight(28));
        area.removeFromBottom(5);
        // In an exceptionally narrow callout show real status above the list
        // instead of jamming it against the fixed action. Idle guidance stays hidden.
        const bool narrow=status.getText().isNotEmpty()&&footer.getWidth()<89;
        const bool headerStatus=narrow&&area.getHeight()<55;
        if(headerStatus){
            target.setVisible(false);
            status.setBounds(title.withTrimmedRight(5).withTrimmedTop(13));
            heading.setBounds(title.withHeight(14));
        }else if(narrow)status.setBounds(area.removeFromTop(14).withTrimmedLeft(5));
        else status.setBounds(footer.withTrimmedRight(6).withTrimmedLeft(3));
        favoriteHeading.setVisible(hasFavorites&&area.getHeight()>=82);
        if(favoriteHeading.isVisible())favoriteHeading.setBounds(area.removeFromTop(17).withTrimmedLeft(9));
        // Start with whole rows, with at most a few pixels of pitch adjustment.
        // Wheel/drag still scroll the virtual list smoothly afterwards.
        const int preferredPitch=tight?24:32;
        const int rows=std::max(1,(area.getHeight()+preferredPitch/3)/preferredPitch);
        const int pitch=std::clamp(area.getHeight()/rows,tight?21:26,preferredPitch);
        list.setRowHeight(pitch);
        list.setBounds(area.withHeight(std::min(area.getHeight(),rows*pitch)));
    }
    void paint(juce::Graphics& g) override {
        // The shared callout owns the body fill and rim, including the arrow.
        g.setColour(juce::Colour(0xff39474e));
        g.drawHorizontalLine(footerRuleY,3.f,float(getWidth()-3));
        if(filtered.empty()){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));g.setColour(juce::Colour(0xff9eafb7));
            g.drawText("No matching effects",list.getBounds().withHeight(40).reduced(11,0),
                juce::Justification::centredLeft);
        }
    }
#if defined(ARMIX_NATIVE_MULTIBAND_CANDIDATE) && !JUCE_WEB_BROWSER
    // Used only by the no-device packaged Native startup probe. Exercise the real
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
    juce::Label heading,target,status,favoriteHeading;
    juce::TextEditor search;juce::ListBox list;
    armix::ui::FloatingCloseButton captionClose{"Close FX catalog"};
    NativePanelLook actionLook;
    class ManagerKey final:public juce::TextButton {
    public:
        ManagerKey():juce::TextButton("Plugin Manager"){}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto box=getLocalBounds();
            const auto ink=armix::ui::titanium_fx::paintKey(g,box.toFloat(),juce::Colour(0xff6ee5fd),
                false,isEnabled(),hover,down,hasKeyboardFocus(false));
            g.setColour(ink);g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
            g.drawFittedText(getButtonText(),box.reduced(6,0).translated(0,down?1:0),juce::Justification::centred,1);
        }
    } managerButton;
    bool scanningNow=false,submitted=false,hasFavorites=false;
    int footerRuleY=0;
    int getNumRows() override{return int(filtered.size());}
    // A real native button spans each quick row (single click, accessible
    // focus, accepted-state browse). The list virtualises the buttons.
    class QuickRow final:public juce::Button {
    public:
        QuickRow():juce::Button("FX catalog row"){}
        void assign(const FxCatalogChoice& next,bool selection){
            if(choice.id!=next.id)committed=false;
            choice=next;selected=selection;
            setTitle(next.name);setDescription(next.category);repaint();
        }
        void showCommit(){committed=true;repaint();}
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto r=getLocalBounds().withTrimmedBottom(3).toFloat().reduced(2.f,1.6f);
            const bool lit=down||committed;
            if(lit){
                // Local strokes only, no texture, timer-driven animation or blur per row.
                g.setColour(juce::Colour(0x346ceaff));g.drawRoundedRectangle(r.expanded(.4f),4.4f,2.5f);
            }
            const bool focus=hasKeyboardFocus(false);
            g.setColour(juce::Colour(lit?0xff345b69:hover?0xff2c3c45:selected?0xff2b4855:0xff252e33));
            g.fillRoundedRectangle(r,4.f);
            if(lit||hover||selected||focus){
                g.setColour(juce::Colour(lit?0xffa6f1ff:focus?0xff91dbea:0xff629bab));
                g.drawRoundedRectangle(r,4.f,1.f);
            }
            if(selected){
                g.setColour(juce::Colour(0xff91dbea));
                g.fillRoundedRectangle(r.getX()+1.f,r.getY()+5.f,2.f,r.getHeight()-10.f,1.f);
            }
            auto labels=r.toNearestInt().reduced(9,0);
            if(choice.favorite){
                const auto b=labels.removeFromRight(11).toFloat().withSizeKeepingCentre(9.f,9.f);
                juce::Path star;star.addStar(b.getCentre(),5,2.f,4.5f);
                g.setColour(juce::Colour(0xffe9c771));g.fillPath(star);
            }
            auto kind=labels.removeFromRight(juce::jmin(88,labels.getWidth()/3));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(9.f));g.setColour(juce::Colour(0xffadc2ca));
            g.drawText(choice.category,kind.withTrimmedRight(3),juce::Justification::centredRight,true);
            g.setColour(juce::Colour(selected?0xfff2fbfc:0xffdbe7eb));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,selected));
            g.drawFittedText(choice.name,labels,juce::Justification::centredLeft,1);
        }
    private:
        FxCatalogChoice choice;bool selected=false,committed=false;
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
        const bool favorites=!filtered.empty()&&choices[filtered.front()].favorite;
        hasFavorites=favorites;
        status.setText(scanningNow?juce::String::fromUTF8("VST3 scanning\xE2\x80\xA6"):juce::String{},
                       juce::dontSendNotification);
        resized();
        list.deselectAllRows();list.updateContent();
        if(!filtered.empty()){list.selectRow(0);list.scrollToEnsureRowIsOnscreen(0);}
        repaint();
    }
    void close(){if(auto* box=findParentComponentOfClass<juce::CallOutBox>())box->dismiss();}
    void commit(int row){
        if(submitted||row<0||std::size_t(row)>=filtered.size()||!onChoose)return;
        if(unavailableReason)if(auto reason=unavailableReason();reason.isNotEmpty()){
            status.setText(reason,juce::dontSendNotification);resized();return;
        }
        submitted=true;
        auto choice=choices[filtered[std::size_t(row)]].id;
        auto callback=std::move(onChoose);
        if(auto* key=static_cast<QuickRow*>(list.getComponentForRowNumber(row)))key->showCommit();
        // Send the insert immediately; the short hold only lets the press read
        // visually. A recycled/Dismissed callout is never kept alive by it.
        juce::Timer::callAfterDelay(90,[safe=juce::Component::SafePointer<NativeFxCatalogPicker>(this)]{
            if(safe)safe->close();
        });
        callback(std::move(choice));
    }
};
}
