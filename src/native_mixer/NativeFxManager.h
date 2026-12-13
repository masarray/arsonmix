// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeFxCatalogPicker.h"
#include "MixerHardwareArtwork.h"

namespace armix::native_mixer {
// The modeless library reads the same accepted catalogue as Add FX. It
// only sends a selected key back to the mixer owner; it never owns scanning or DSP.
class NativeFxManager final:public juce::Component,private juce::ListBoxModel,private juce::Timer,private juce::FocusChangeListener {
public:
    explicit NativeFxManager(const HardwareArtwork& artwork):art(artwork){
        setLookAndFeel(&look);setOpaque(true);
        for(auto* b:{&importFx,&scan,&addFolder,&updateFolder,&listed,&favorite,&reload,&loadFx}){
            panelRibbonGlass(*b);
            b->getProperties().set("armixGlassPill",true);
            b->getProperties().set("armixDesktopV6",true);
            addAndMakeVisible(*b);
        }
        for(auto* c:std::array<juce::Component*,6>{&search,&category,&view,&paths,&status,&list})addAndMakeVisible(*c);
        panelUtilityAction(loadFx);panelUtilityHue(loadFx,UtilityHue::green);
        search.setComponentID("fx.manager.search");
        loadFx.setComponentID("fx.manager.load");
        loadFx.setTitle("Load selected FX into the displayed insert");
        loadFx.onClick=[this]{loadSelected();};
        loadFx.setVisible(false);
        list.setComponentID("fx.manager.inventory");
        scan.setComponentID("fx.manager.scan");
        favorite.setComponentID("fx.manager.favorite");
        listed.setComponentID("fx.manager.listing");
        updateFolder.setComponentID("fx.manager.folderAction");
        paths.setComponentID("fx.manager.folders");
        panelCenteredSearch(search);
        search.setName("Find effects");search.setInputRestrictions(120);
        search.setTextToShowWhenEmpty("Search effects or vendor...",juce::Colour(0xffa6bcc5));
        search.onTextChange=[this]{filter();};
        view.addItem("Available",1);view.addItem("Favorites",2);view.addItem("Built-in",3);view.addItem("VST3",4);view.addItem("Removed",5);
        view.setSelectedId(1,juce::dontSendNotification);
        updateCategories();
        category.onChange=view.onChange=[this]{filter();};
        paths.setName("VST3 scan folders");paths.onChange=[this]{syncButtons();};
        status.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));status.setColour(juce::Label::textColourId,juce::Colour(0xffa7bdc6));
        list.setName("Effect inventory");list.setRowHeight(36);list.setModel(this);
        list.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
        importFx.onClick=[this]{
            auto menu=makeMixerSvgMenu();menu.addItem(1,"Copy VST3 file into Studio...");menu.addItem(2,"Copy VST3 bundle into Studio...");
            menu.addItem(3,"Reference VST3 file in place...");menu.addItem(4,"Reference VST3 bundle in place...");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&importFx),[safe=juce::Component::SafePointer<NativeFxManager>(this)](int choice){
                if(!safe||!safe->isShowing()||choice<1||choice>4)return;
                static constexpr const char* actions[]{"importVst3","importVst3Bundle","importVst3InPlace","importVst3BundleInPlace"};
                safe->run(actions[choice-1]);
            });
        };
        scan.onClick=[this]{run("scanVst3");};
        addFolder.onClick=[this]{run("addScanFolder");};
        updateFolder.onClick=[this]{
            const auto* p=selectedFolder();if(!p)return;
            if(p->custom)run("removeScanFolder","path",p->path);
            else run("setSystemScanFolderEnabled","path",p->path,"enabled",!p->enabled);
        };
        listed.onClick=[this]{if(const auto* row=selected())applyRowAction(row->id,true);};
        favorite.onClick=[this]{if(const auto* row=selected())applyRowAction(row->id,false);};
        reload.onClick=[this]{refresh();};
        setSize(1080,544);
    }
    ~NativeFxManager()override{reset();list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<juce::var()> read;
    std::function<void(juce::var)> dispatch;
    std::function<void()> onShortcut;
    void setLoadHandler(std::function<void(juce::String)> load){
        requestLoad=std::move(load);resized();syncButtons();
    }
    bool setInsertTarget(juce::String caption,bool admitted,juce::String detail={}){
        const bool captionChanged=insertCaption!=caption;
        if(captionChanged||insertAvailable!=admitted||insertDetail!=detail){
            insertCaption=std::move(caption);insertAvailable=admitted;insertDetail=std::move(detail);
            syncButtons();syncStatus();
        }
        return captionChanged;
    }
    void reset(){
        stopTimer();++focusTicket;inside=false;
        if(listening){juce::Desktop::getInstance().removeFocusChangeListener(this);listening=false;}
    }
    void visibilityChanged()override{
        if(isShowing()&&!listening){juce::Desktop::getInstance().addFocusChangeListener(this);listening=true;}
        else if(!isShowing())reset();
    }
    void focusSearch(){
        search.grabKeyboardFocus();
        // The manager's first paint uses the lightweight inventory; complete
        // the folder page after presentation, with the same focus ticket.
        scheduleFocusRefresh();
    }
    void refresh(){if(read)accept(read());}
    void accept(const juce::var& snapshot){
        // Invalid readback must not masquerade as an empty verified catalogue.
        if(!snapshot.isObject()){
            if(ready){ready=false;list.updateContent();}
            syncButtons();syncStatus();return;
        }
        const bool availabilityChanged=!ready||busy!=bool(snapshot.getProperty("scanning",false));
        ready=true;busy=bool(snapshot.getProperty("scanning",false));
        auto nextRows=readFxChoices(snapshot,false);
        auto nextFolders=readFolders(snapshot.getProperty("scanPaths",{}));
        if(nextRows!=rows){
            const auto id=selected()?selected()->id:juce::String{};
            rows=std::move(nextRows);visible.clear();updateCategories();filter(id);
        }
        if(snapshot.getProperty("scanPaths",{}).isArray()&&nextFolders!=folders){
            const auto path=selectedFolder()?selectedFolder()->path:juce::String{};
            folders=std::move(nextFolders);paths.clear(juce::dontSendNotification);
            int selectedId=0;
            juce::StringArray displayNames;
            for(std::size_t i=0;i<folders.size();++i){
                const auto& f=folders[i];const int id=int(i+1);
                auto name=folderName(f);
                const auto stem=name;
                for(int suffix=2;displayNames.contains(name);++suffix)name=stem+" · "+juce::String(suffix);
                displayNames.add(name);paths.addItem(name,id);
                if(f.path==path)selectedId=id;
            }
            if(!selectedId&&!folders.empty())selectedId=1;
            paths.setSelectedId(selectedId,juce::dontSendNotification);
        }
        if(availabilityChanged)list.updateContent();
        message=snapshot.getProperty("message",{}).toString();
        syncStatus();
        if(busy&&isShowing()){if(!isTimerRunning())startTimer(1250);}else stopTimer();
        syncButtons();
    }
    void resized() override{
        // Approved assembled WebView has a fixed-width brushed action rail
        // and one full-height recessed catalogue, not a top command toolbar.
        auto area=getLocalBounds().reduced(1,0);
        library=area.removeFromLeft(juce::jlimit(164,246,getWidth()/4));
        inventory=area;area=area.reduced(9,0).withTrimmedTop(8);
        auto side=library.reduced(14,0).withTrimmedTop(34);
        auto row=side.removeFromTop(UtilityMetrics::field);
        importFx.setBounds(row.removeFromLeft((row.getWidth()-8)/2));row.removeFromLeft(8);scan.setBounds(row);
        side.removeFromTop(35);
        paths.setBounds(side.removeFromTop(UtilityMetrics::field));
        side.removeFromTop(4);folderDetail=side.removeFromTop(20).reduced(4,0);
        side.removeFromTop(8);updateFolder.setBounds(side.removeFromTop(UtilityMetrics::field));
        side.removeFromTop(8);addFolder.setBounds(side.removeFromTop(UtilityMetrics::field));
        auto filters=area.removeFromTop(UtilityMetrics::field);
        view.setBounds(filters.removeFromRight(juce::jmin(139,filters.getWidth()/3)));
        filters.removeFromRight(7);category.setBounds(filters.removeFromRight(juce::jmin(126,filters.getWidth()/3)));
        filters.removeFromRight(7);search.setBounds(filters);
        area.removeFromTop(8);heading=area.removeFromTop(26);
        auto foot=area.removeFromBottom(UtilityMetrics::field+8).reduced(0,4);
        loadFx.setVisible(bool(requestLoad));
        const bool tight=inventory.getWidth()<620;
        const auto footerKey=[&](juce::TextButton& key,int width){key.setBounds(foot.removeFromRight(width));foot.removeFromRight(8);};
        if(loadFx.isVisible())footerKey(loadFx,tight?77:89);
        footerKey(reload,tight?74:89);
        footerKey(favorite,tight?84:110);
        footerKey(listed,tight?98:120);
        status.setBounds(foot.reduced(1,2));list.setBounds(area.withTrimmedBottom(1));
    }
    void paint(juce::Graphics& g) override{
        art.drawUtilityMetal(g,getLocalBounds());
        art.drawUtilityMetal(g,inventory,true);
        NativePanelLook::lcd(g,heading.getUnion(list.getBounds()).expanded(1).toFloat(),
            juce::Colour(0xff162128),juce::Colour(0xff222b31),juce::Colour(0xff414d53));
        g.setColour(juce::Colour(0x66000000));g.drawVerticalLine(inventory.getX()-1,0.f,float(getHeight()));
        g.setColour(juce::Colour(0x545f6b70));g.drawVerticalLine(inventory.getX(),0.f,float(getHeight()));
        NativePanelLook::paintUtilityPlate(g,heading);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));g.setColour(juce::Colour(0xffb4cdd4));
        g.drawText("LIBRARY ACTIONS",library.reduced(14,0).withTrimmedTop(7).withHeight(20),juce::Justification::centredLeft);
        g.drawText("VST3 SCAN FOLDERS",library.reduced(14,0).withTrimmedTop(76).withHeight(20),juce::Justification::centredLeft);
        paintFolderDetail(g);
        g.setColour(juce::Colour(0xff8babb8));
        const int rowWidth=list.getVisibleRowWidth();
        columns(rowWidth>0?heading.withWidth(juce::jmin(heading.getWidth(),rowWidth)):heading,[&](int i,juce::Rectangle<int> r){
            static constexpr const char* labels[]{"Name","Vendor","Category","Format","Status"};
            g.drawText(labels[i],r,juce::Justification::centredLeft,true);
        });
        const auto flags=flagColumn(heading.withWidth(rowWidth>0?juce::jmin(heading.getWidth(),rowWidth):heading.getWidth()));
        paintPopupGlyph(g,PopupGlyph::star,flags.withWidth(flagWidth).toFloat(),juce::Colour(0xffa5c9d8));
        paintPopupGlyph(g,PopupGlyph::ban,flags.withTrimmedLeft(flagWidth).toFloat(),juce::Colour(0xffa5c9d8));
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::F8Key&&!key.getModifiers().isAnyModifierKeyDown()
            &&!dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent())&&onShortcut){onShortcut();return true;}
        return false;
    }
private:
    struct Folder{juce::String path;bool custom,enabled,available;bool operator==(const Folder&)const=default;};

    enum class KeyGlyph { importFile, scan, folder, folderState, list, star, refresh, load };
    class ManagerKey final:public juce::TextButton{
    public:
        ManagerKey(const char* caption,KeyGlyph image):TextButton(caption),glyph(image){}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            auto& look=getLookAndFeel();
            look.drawButtonBackground(g,*this,findColour(buttonColourId),hover,down);
            auto bounds=getLocalBounds().reduced(6,0);
            const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true);
            const int width=juce::jmin(juce::roundToInt(juce::TextLayout::getStringWidth(font,getButtonText()))+2,
                                       juce::jmax(0,bounds.getWidth()-19));
            auto group=bounds.withSizeKeepingCentre(width+19,bounds.getHeight());
            if(isEnabled()&&down)group.translate(0,1);
            const auto icon=group.removeFromLeft(15).toFloat().withSizeKeepingCentre(15.f,15.f);
            group.removeFromLeft(4);
            const auto ink=juce::Colour(!isEnabled()?0xff82949c:getToggleState()?0xffffde8a:0xffe2edf1);
            drawKeyGlyph(g,icon,ink);
            g.setColour(ink);g.setFont(font);
            g.drawFittedText(getButtonText(),group,juce::Justification::centredLeft,1,.86f);
        }
        void drawKeyGlyph(juce::Graphics& g,juce::Rectangle<float> a,juce::Colour ink)const{
            if(glyph==KeyGlyph::star||glyph==KeyGlyph::list){
                paintPopupGlyph(g,glyph==KeyGlyph::star?PopupGlyph::star:PopupGlyph::ban,a.expanded(2.f),ink,getToggleState());
                return;
            }
            juce::Path p;
            const auto move=[&](float x,float y){p.startNewSubPath(x,y);};
            const auto line=[&](float x,float y){p.lineTo(x,y);};
            if(glyph==KeyGlyph::folder||glyph==KeyGlyph::folderState){
                move(2,19);line(2,5);line(9,5);line(12,8);line(22,8);line(22,19);p.closeSubPath();
                move(9,13.5f);line(15,13.5f);
                if(glyph==KeyGlyph::folder){move(12,10.5f);line(12,16.5f);}
            }else if(glyph==KeyGlyph::scan){
                move(3,8);line(3,3);line(8,3);move(16,3);line(21,3);line(21,8);
                move(21,16);line(21,21);line(16,21);move(8,21);line(3,21);line(3,16);
                move(4,12);line(20,12);
            }else if(glyph==KeyGlyph::refresh){
                move(21,9);p.cubicTo(18,2,7,1,4,9);move(21,3);line(21,9);line(15,9);
                move(3,15);p.cubicTo(6,22,17,23,20,15);move(3,21);line(3,15);line(9,15);
            }else{
                move(4,15);line(4,20);line(20,20);line(20,15);
                move(12,3);line(12,15);move(7,10);line(12,15);line(17,10);
            }
            p.applyTransform(juce::AffineTransform::scale(a.getWidth()/24.f,a.getHeight()/24.f).translated(a.getX(),a.getY()));
            g.setColour(ink);g.strokePath(p,juce::PathStrokeType(1.25f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }
        KeyGlyph glyph;
    };
    class CatalogFlag final:public juce::TextButton{
    public:
        CatalogFlag(PopupGlyph icon,const char* title):TextButton(title),glyph(icon){setTitle(title);setTooltip(title);}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const bool enabled=isEnabled(),active=getToggleState();
            auto face=getLocalBounds().toFloat().reduced(3.f);
            const bool focus=hasKeyboardFocus(false);
            if(active||((hover||down||focus)&&enabled)){
                g.setColour(juce::Colour(active?(glyph==PopupGlyph::star?0x33efbc4b:0x33f47461):down?0x405e8798:0x255e8798));
                g.fillRoundedRectangle(face,4.f);
            }
            if(focus&&enabled){g.setColour(juce::Colour(0x9270cde4));g.drawRoundedRectangle(face,4.f,1.f);}
            const auto ink=active?(glyph==PopupGlyph::star?0xffffd572:0xffff9f90):enabled?(hover||down||focus?0xffd1e4eb:0xff81959e):0xff52636a;
            paintPopupGlyph(g,glyph,getLocalBounds().toFloat().reduced(2.f),juce::Colour(ink),active);
        }
        PopupGlyph glyph;
    };
    const HardwareArtwork& art;NativePanelLook look;
    ManagerKey importFx{"Import…",KeyGlyph::importFile},scan{"Scan VST3",KeyGlyph::scan},addFolder{"Add folder…",KeyGlyph::folder},
        updateFolder{"Folder state",KeyGlyph::folderState},listed{"Remove from list",KeyGlyph::list},favorite{"Favorite",KeyGlyph::star},
        reload{"Refresh",KeyGlyph::refresh},loadFx{"Load FX",KeyGlyph::load};
    juce::TextEditor search;juce::ComboBox category,view,paths;juce::Label status;juce::ListBox list;
    juce::Rectangle<int> library,inventory,heading,folderDetail;
    std::vector<FxCatalogChoice> rows;std::vector<Folder> folders;std::vector<std::size_t> visible;
    juce::String message;bool ready=false,busy=false,listening=false,inside=false;
    std::function<void(juce::String)> requestLoad;
    juce::String insertCaption,insertDetail;bool insertAvailable=false;
    unsigned focusTicket=0;
    void scheduleFocusRefresh(){
        const auto ticket=++focusTicket;
        juce::Timer::callAfterDelay(200,[safe=juce::Component::SafePointer<NativeFxManager>(this),ticket]{
            if(safe&&safe->isShowing()&&safe->focusTicket==ticket)safe->refresh();
        });
    }
    void globalFocusChanged(juce::Component* focused) override{
        const bool now=focused&&(focused==this||isParentOf(focused));
        if(now&&!inside&&!busy)scheduleFocusRefresh();
        if(!now&&inside)++focusTicket;
        inside=now;
    }
    static std::vector<Folder> readFolders(const juce::var& data){
        std::vector<Folder> result;
        if(const auto* values=data.getArray())for(const auto& row:*values){
            const auto path=row.getProperty("path",{}).toString();
            if(path.isNotEmpty()&&result.size()<256)result.push_back({path,bool(row.getProperty("custom",false)),
                bool(row.getProperty("enabled",false)),bool(row.getProperty("available",false))});
        }
        return result;
    }
    static juce::String folderName(const Folder& f){
        const auto path=f.path.replaceCharacter('\\','/').trimCharactersAtEnd("/");
        auto name=path.fromLastOccurrenceOf("/",false,false);
        if(name.isEmpty())name=path;
        if(!f.custom)name=path.containsIgnoreCase("/AppData/")?"User VST3":"System VST3";
        else if(name.length()>24)name=name.substring(0,21)+"…";
        return name+(f.enabled?f.available?"":" · Missing":" · Off");
    }
    void paintFolderDetail(juce::Graphics& g)const{
        const auto* folder=selectedFolder();
        if(!folder){
            g.setColour(juce::Colour(0xff81959e));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
            g.drawText("No folders configured",folderDetail,juce::Justification::centredLeft,true);
            return;
        }
        const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f);
        auto path=folder->path;
        if(juce::TextLayout::getStringWidth(font,path)>float(folderDetail.getWidth())){
            // Show drive and destination on one line; hover shows the full original path.
            const auto root=path.length()>2&&path[1]==':'?path.substring(0,3):juce::String{};
            const auto prefix=root+"…";
            int start=juce::jmax(root.length(),path.length()-96);
            while(start<path.length()&&juce::TextLayout::getStringWidth(font,prefix+path.substring(start))>float(folderDetail.getWidth()))++start;
            path=prefix+path.substring(start);
        }
        g.setFont(font);g.setColour(juce::Colour(0xff9bb1bb));
        g.drawText(path,folderDetail,juce::Justification::centredLeft,true);
    }
    int getNumRows()override{return int(visible.size());}
    const Folder* selectedFolder()const{
        const auto i=paths.getSelectedId()-1;
        return i>=0&&std::size_t(i)<folders.size()?&folders[std::size_t(i)]:nullptr;
    }
    const FxCatalogChoice* item(int i)const{
        return i>=0&&std::size_t(i)<visible.size()&&visible[std::size_t(i)]<rows.size()?&rows[visible[std::size_t(i)]]:nullptr;
    }
    const FxCatalogChoice* selected()const{return item(list.getSelectedRow());}
    void selectedRowsChanged(int)override{syncButtons();}
    void filter(juce::String keep={}){
        if(keep.isEmpty()&&selected())keep=selected()->id;
        const auto selectedCategory=category.getSelectedId()>1?category.getText():juce::String{};
        static constexpr int modes[]{1,1,4,2,3,5};
        const auto candidates=filterFxChoices(rows,search.getText(),modes[juce::jlimit(0,5,view.getSelectedId())]);
        visible.clear();int preserve=-1;
        for(const auto i:candidates)if(selectedCategory.isEmpty()||rows[i].category==selectedCategory){
            if(rows[i].id==keep)preserve=int(visible.size());visible.push_back(i);
        }
        list.updateContent();list.repaint();
        if(preserve>=0)list.selectRow(preserve,false,true);else list.deselectAllRows();
        syncButtons();
    }
    void updateCategories(){
        const auto keep=category.getText();
        juce::StringArray categories;
        for(const auto& row:rows)if(row.category.isNotEmpty())categories.addIfNotAlreadyThere(row.category);
        categories.sort(true);category.clear(juce::dontSendNotification);
        category.addItem("All effects",1);int id=2,selectedId=1;
        for(const auto& value:categories){category.addItem(value,id);if(value==keep)selectedId=id;++id;}
        category.setSelectedId(selectedId,juce::dontSendNotification);
    }
    static constexpr int flagWidth=27;
    static juce::Rectangle<int> flagColumn(juce::Rectangle<int> r){return r.removeFromRight(2*flagWidth);}
    template<class F>static void columns(juce::Rectangle<int> r,F draw){
        r=r.withTrimmedRight(2*flagWidth).reduced(6,0);
        const int width=r.getWidth();
        for(const auto [i,pct]:std::array<std::pair<int,int>,4>{{{0,34},{1,23},{2,16},{3,12}}})
            draw(i,r.removeFromLeft(width*pct/100).withTrimmedRight(4));
        draw(4,r);
    }
    class CatalogFlags final:public juce::Component{
    public:
        CatalogFlags(){
            setInterceptsMouseClicks(false,true);
            addAndMakeVisible(star);addAndMakeVisible(block);
         }
        void resized()override{
            auto keys=flagColumn(getLocalBounds());
            star.setBounds(keys.removeFromLeft(flagWidth).withSizeKeepingCentre(24,24));
            block.setBounds(keys.withSizeKeepingCentre(24,24));
        }
        CatalogFlag star{PopupGlyph::star,"Favorite"},block{PopupGlyph::ban,"Remove from list"};
    };
    juce::Component* refreshComponentForRow(int i,bool,juce::Component* existing)override{
        const auto* fx=item(i);
        if(!fx){delete existing;return nullptr;}
        auto* flags=static_cast<CatalogFlags*>(existing);
        if(!flags)flags=new CatalogFlags;
        // The row controls use the same catalog operations as the footer.
        // Resolve a stable key again after the click, never trust a recycled row index.
        const bool writable=ready&&bool(dispatch)&&(!busy||fx->builtin);
        flags->star.setEnabled(writable&&!fx->hidden);
        flags->block.setEnabled(writable&&!fx->managed);
        flags->star.setToggleState(fx->favorite,juce::dontSendNotification);
        flags->block.setToggleState(fx->hidden,juce::dontSendNotification);
        const auto starLabel=fx->favorite?"Remove favorite":"Add to favorites";
        const auto blockLabel=fx->hidden?"Restore to list":"Remove from list";
        flags->star.setComponentID("fx.manager.rowFavorite");flags->block.setComponentID("fx.manager.rowListing");
        flags->star.setTitle(starLabel);flags->star.setTooltip(starLabel);
        flags->block.setTitle(blockLabel);flags->block.setTooltip(blockLabel);
        const auto invoke=[safe=juce::Component::SafePointer<NativeFxManager>(this),id=fx->id](bool listing){
            juce::MessageManager::callAsync([safe,id,listing]{
                if(!safe||!safe->isShowing())return;
                safe->applyRowAction(id,listing);
            });
        };
        flags->star.onClick=[invoke]{invoke(false);};flags->block.onClick=[invoke]{invoke(true);};
        return flags;
    }
    void paintListBoxItem(int i,juce::Graphics& g,int w,int h,bool selectedRow)override{
        const auto* fx=item(i);if(!fx)return;
        const auto cell=juce::Rectangle<int>{0,0,w,h};
        g.setColour(juce::Colour(selectedRow?0xff304751:i%2?0xff282d30:0xff222729));g.fillRect(cell);
        g.setColour(juce::Colour(0xff343b3f));g.drawHorizontalLine(h-1,0.f,float(w));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));g.setColour(juce::Colour(0xffe0ebef));
        const std::array<juce::String,5> values{fx->name,fx->vendor.isNotEmpty()?fx->vendor:fx->builtin?"ArSonMix":"-",
            fx->category,fx->builtin?"Built-in":"VST3",fx->hidden?"Removed":fx->favorite?"Favorite":busy&&!fx->builtin?"Updating":"Listed"};
        columns(cell,[&](int col,juce::Rectangle<int> r){g.drawText(values[std::size_t(col)],r,juce::Justification::centredLeft,true);});
    }
    void applyRowAction(juce::String id,bool listing){
        const auto row=std::find_if(rows.begin(),rows.end(),[&](const auto& fx){return fx.id==id;});
        if(row==rows.end()||(busy&&!row->builtin))return;
        if(listing&&!row->managed)run("setPluginListed","id",id,"listed",row->hidden,row->builtin);
        if(!listing&&!row->hidden)run("setPluginFavorite","id",id,"value",!row->favorite,row->builtin);
    }
    void loadSelected(){
        if(const auto* row=selected();row&&loadFx.isEnabled()&&requestLoad){
            auto offer=requestLoad;offer(row->id);
        }
    }
    void returnKeyPressed(int row)override{
        if(item(row)==selected())loadSelected();
    }
    void syncStatus(){
        const auto next=!ready?juce::String("Catalogue unavailable"):busy?"Scanning VST3...  "+message:
            insertDetail.isNotEmpty()?insertDetail:message.isNotEmpty()?message:juce::String(visible.size())+" shown / "+juce::String(rows.size())+" listed";
        if(status.getText()!=next)status.setText(next,juce::dontSendNotification);
    }
    void syncButtons(){
        const auto* p=selectedFolder();const auto* row=selected();const bool writable=ready&&bool(dispatch)&&!busy;
        for(auto* b:{&importFx,&scan,&addFolder})b->setEnabled(writable);
        paths.setVisible(!folders.empty());updateFolder.setVisible(!folders.empty());
        updateFolder.setEnabled(writable&&p);
        updateFolder.setButtonText(!p?"Folder state":p->custom?"Remove scan folder":p->enabled?"Disable system folder":"Enable system folder");
        updateFolder.setTooltip(p&&p->custom?"Stop scanning this folder. No plug-in files are deleted.":"Enable or disable scanning the selected system folder.");
        paths.setTooltip(p?p->path:juce::String{});repaint(folderDetail);
        const bool writableRow=ready&&bool(dispatch)&&row&&(!busy||row->builtin);
        listed.setEnabled(writableRow&&!row->managed);
        listed.setButtonText(row&&row->hidden?"Restore to list":"Remove from list");
        favorite.setEnabled(writableRow&&!row->hidden);
        favorite.setButtonText(row&&row->favorite?"Remove favorite":"Favorite");
        favorite.setToggleState(row&&row->favorite,juce::dontSendNotification);
        loadFx.setEnabled(ready&&insertAvailable&&bool(requestLoad)&&row&&!row->hidden&&(!busy||row->builtin));
        const auto loadHelp=insertCaption.isNotEmpty()?"Load into "+insertCaption:juce::String("Load selected FX");
        loadFx.setTooltip(loadHelp);
        loadFx.setTitle(loadHelp);
    }
    void timerCallback()override{if(isShowing())refresh();else stopTimer();}
    void run(const char* action,const char* key=nullptr,const juce::var& value={},
             const char* key2=nullptr,const juce::var& value2={},bool allowWhileScanning=false){
        if(!ready||(busy&&!allowWhileScanning)||!dispatch)return;
        auto payload=std::make_unique<juce::DynamicObject>();payload->setProperty("action",action);
        if(key)payload->setProperty(key,value);
        if(key2)payload->setProperty(key2,value2);
        auto callback=dispatch;juce::Component::SafePointer<NativeFxManager> safe(this);
        callback(juce::var(payload.release()));
        // No optimistic status: read once now, then after focus returns
        // from a chooser, or while the scanner explicitly reports busy.
        if(safe)safe->refresh();
    }
};
}
