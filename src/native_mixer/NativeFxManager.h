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
        for(auto* b:{&importFx,&scan,&addFolder,&listed,&favorite,&reload,&loadFx}){
            panelUtilityAction(*b);addAndMakeVisible(*b);
        }
        for(auto* c:std::array<juce::Component*,7>{&search,&category,&view,&folderList,&emptyFolders,&status,&list})addAndMakeVisible(*c);
        panelUtilityHue(loadFx,UtilityHue::green);
        panelUtilityHue(addFolder,UtilityHue::cyan);
        panelUtilityHue(listed,UtilityHue::orange);
        panelUtilityHue(favorite,UtilityHue::yellow);
        search.setComponentID("fx.manager.search");
        loadFx.setComponentID("fx.manager.load");
        loadFx.setTitle("Load selected FX into the displayed insert");
        loadFx.onClick=[this]{loadSelected();};
        loadFx.setVisible(false);
        list.setComponentID("fx.manager.inventory");
        scan.setComponentID("fx.manager.scan");
        favorite.setComponentID("fx.manager.favorite");
        listed.setComponentID("fx.manager.listing");
        addFolder.setComponentID("fx.manager.addFolder");
        addFolder.setTitle("Add VST3 scan folder");
        addFolder.setTooltip("Add VST3 scan folder");
        folderList.setComponentID("fx.manager.folders");
        folderList.setName("VST3 scan folders");
        folderList.setModel(&folderRows);folderList.setRowHeight(40);
        folderList.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff192229));
        emptyFolders.setInterceptsMouseClicks(false,false);
        emptyFolders.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
        emptyFolders.setColour(juce::Label::textColourId,juce::Colour(0xffa5bbc5));
        panelCenteredSearch(search);
        search.setName("Find effects");search.setInputRestrictions(120);
        search.setTextToShowWhenEmpty("Search effects or vendor...",juce::Colour(0xffa6bcc5));
        search.onTextChange=[this]{filter();};
        view.addItem("Available",1);view.addItem("Favorites",2);view.addItem("Built-in",3);view.addItem("VST3",4);view.addItem("Removed",5);
        view.setSelectedId(1,juce::dontSendNotification);
        updateCategories();
        category.onChange=view.onChange=[this]{filter();};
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
        listed.onClick=[this]{if(const auto* row=selected())applyRowAction(row->id,true);};
        favorite.onClick=[this]{if(const auto* row=selected())applyRowAction(row->id,false);};
        reload.onClick=[this]{refresh();};
        for(int i=0;i<int(sortKeys.size());++i){
            auto& key=sortKeys[std::size_t(i)];
            key.setComponentID("fx.manager.sort."+juce::String(i));
            key.setTitle("Sort by "+juce::String(sortNames[i]));
            key.setTooltip(key.getTitle());
            key.onClick=[this,i]{if(sortColumn==i)sortAscending=!sortAscending;
                else{sortColumn=i;sortAscending=i<5;}filter();repaint(heading);};
            addAndMakeVisible(key);
        }
        setSize(1080,544);
    }
    ~NativeFxManager()override{reset();list.setModel(nullptr);folderList.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<juce::var()> read;
    std::function<void(juce::var)> dispatch;
    std::function<void()> onShortcut;
    void setRemoteCatalogueMode(bool active){
        if(remoteCatalogue==active)return;
        remoteCatalogue=active;
        for(auto* b:{&importFx,&addFolder,&listed,&favorite})b->setVisible(!active);
        folderList.setVisible(!active);emptyFolders.setVisible(!active&&folders.empty());
        view.clear(juce::dontSendNotification);
        view.addItem("Available",1);view.addItem("Favorites",2);view.addItem("Built-in",3);view.addItem("VST3",4);
        if(!active)view.addItem("Removed",5);
        view.setSelectedId(1,juce::dontSendNotification);
        resized();syncButtons();list.updateContent();repaint();
    }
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
        if(isShowing()&&!listening){juce::Desktop::getInstance().addFocusChangeListener(this);listening=true;
            if(remoteCatalogue&&!isTimerRunning())startTimer(750);}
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
        if(remoteCatalogue)canRemoteScan=snapshot.getProperty("remoteCanScan",{})==juce::var(true);
        ready=true;busy=bool(snapshot.getProperty("scanning",false));
        auto nextRows=readFxChoices(snapshot,false);
        auto nextFolders=readFolders(snapshot.getProperty("scanPaths",{}));
        if(nextRows!=rows){
            const auto id=selected()?selected()->id:juce::String{};
            rows=std::move(nextRows);visible.clear();updateCategories();filter(id);
        }
        if(snapshot.getProperty("scanPaths",{}).isArray()&&nextFolders!=folders){
            folders=std::move(nextFolders);
            emptyFolders.setVisible(!remoteCatalogue&&folders.empty());
            resized();folderList.updateContent();folderList.repaint();
        }
        if(availabilityChanged)list.updateContent();
        message=snapshot.getProperty("message",{}).toString();
        syncStatus();
        if((busy||remoteCatalogue)&&isShowing()){if(!isTimerRunning())startTimer(remoteCatalogue?750:1250);}else stopTimer();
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
        if(remoteCatalogue)scan.setBounds(row);
        else{importFx.setBounds(row.removeFromLeft((row.getWidth()-8)/2));row.removeFromLeft(8);scan.setBounds(row);}
        side.removeFromTop(10);
        auto scanHeader=side.removeFromTop(28);
        side.removeFromTop(7);
        const int folderHeight=juce::jmax(0,juce::jmin(side.getHeight()-12,juce::jmax(40,int(folders.size())*40)));
        folderList.setBounds(side.withHeight(folderHeight));
        if(int(folders.size())*folderList.getRowHeight()>folderHeight)
            if(auto* viewport=folderList.getViewport())scanHeader.removeFromRight(viewport->getScrollBarThickness());
        addFolder.setBounds(scanHeader.removeFromRight(39).withSizeKeepingCentre(26,26));
        folderHeading=scanHeader.withTrimmedRight(8);
        emptyFolders.setBounds(folderList.getBounds().reduced(6,0).withHeight(38));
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
        if(!remoteCatalogue){footerKey(favorite,tight?84:110);footerKey(listed,tight?123:144);}
        status.setBounds(foot.reduced(1,2));list.setBounds(area.withTrimmedBottom(1));
        layoutSortKeys();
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
        g.drawText(remoteCatalogue?"HOST PLUG-INS":"LIBRARY ACTIONS",library.reduced(14,0).withTrimmedTop(7).withHeight(20),juce::Justification::centredLeft);
        g.drawText(remoteCatalogue?"Registered host folders": "VST3 SCAN FOLDERS",folderHeading,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff8babb8));
        const int rowWidth=list.getVisibleRowWidth();
        columns(rowWidth>0?heading.withWidth(juce::jmin(heading.getWidth(),rowWidth)):heading,[&](int i,juce::Rectangle<int> r){
            g.setColour(juce::Colour(i==sortColumn?0xffc9ecf4:0xff8babb8));
            g.drawText(sortNames[i],i==sortColumn?r.withTrimmedRight(14):r,juce::Justification::centredLeft,true);
        });
        paintSortArrow(g);
        const auto flags=flagColumn(headerForRows());
        g.setColour(juce::Colour(0x77617a86));
        g.drawVerticalLine(flags.getX(),float(flags.getY()+4),float(flags.getBottom()-4));
        paintPopupGlyph(g,PopupGlyph::star,flags.withWidth(flagWidth).toFloat(),juce::Colour(0xffb5cdd4),false,15.f);
        paintPopupGlyph(g,PopupGlyph::ban,flags.withTrimmedLeft(flagWidth).toFloat(),juce::Colour(0xffb5cdd4),false,15.f);
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::F8Key&&!key.getModifiers().isAnyModifierKeyDown()
            &&!dynamic_cast<juce::TextEditor*>(getCurrentlyFocusedComponent())&&onShortcut){onShortcut();return true;}
        return false;
    }
private:
    struct Folder{juce::String path;bool custom,enabled,available;bool operator==(const Folder&)const=default;};

    enum class KeyGlyph { importFile, scan, folder, trash, power, list, star, refresh, load };
    class ManagerKey final:public juce::TextButton{
    public:
        ManagerKey(const char* caption,KeyGlyph image):TextButton(caption),glyph(image){}
        void setGlyph(KeyGlyph next){if(glyph!=next){glyph=next;repaint();}}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            auto& look=getLookAndFeel();
            look.drawButtonBackground(g,*this,findColour(buttonColourId),hover,down);
            auto bounds=getLocalBounds().reduced(6,0);
            const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true);
            const bool labelled=getButtonText().isNotEmpty();
            const int width=labelled?juce::jmin(juce::roundToInt(juce::TextLayout::getStringWidth(font,getButtonText()))+2,
                                       juce::jmax(0,bounds.getWidth()-19)):0;
            auto group=bounds.withSizeKeepingCentre(labelled?width+19:15,bounds.getHeight());
            if(isEnabled()&&down)group.translate(0,1);
            const auto icon=group.removeFromLeft(15).toFloat().withSizeKeepingCentre(15.f,15.f);
            if(labelled)group.removeFromLeft(4);
            const auto ink=juce::Colour(!isEnabled()?0xff82949c:getToggleState()?0xffffde8a:0xffe2edf1);
            drawKeyGlyph(g,icon,ink);
            g.setColour(ink);g.setFont(font);
            if(labelled)g.drawFittedText(getButtonText(),group,juce::Justification::centredLeft,1,.82f);
        }
        void drawKeyGlyph(juce::Graphics& g,juce::Rectangle<float> a,juce::Colour ink)const{
            if(glyph==KeyGlyph::star||glyph==KeyGlyph::list){
                paintPopupGlyph(g,glyph==KeyGlyph::star?PopupGlyph::star:PopupGlyph::ban,a,ink,getToggleState(),14.f);
                return;
            }
            juce::Path p;
            const auto move=[&](float x,float y){p.startNewSubPath(x,y);};
            const auto line=[&](float x,float y){p.lineTo(x,y);};
            if(glyph==KeyGlyph::folder){
                move(2,19);line(2,5);line(9,5);line(12,8);line(22,8);line(22,19);p.closeSubPath();
                move(9,13.5f);line(15,13.5f);
                move(12,10.5f);line(12,16.5f);
            }else if(glyph==KeyGlyph::trash){
                move(3,6);line(21,6);move(8,6);line(8,3);line(16,3);line(16,6);
                move(5,6);line(6,21);line(18,21);line(19,6);
                move(10,10);line(10,17);move(14,10);line(14,17);
            }else if(glyph==KeyGlyph::power){
                p.addCentredArc(12,12,8,8,0,.73f,5.55f,true);
                move(12,2);line(12,11);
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
    class ScanFolderRow final:public juce::Component,public juce::SettableTooltipClient{
    public:
        ScanFolderRow(){
            panelUtilityAction(action);addAndMakeVisible(action);
            action.setComponentID("fx.manager.folderAction");
            setInterceptsMouseClicks(true,true);
        }
        void bind(const Folder& folder,bool authorized,int index,std::function<void()> changed,std::function<void(juce::Point<int>)> menu){
            contextMenu=std::move(menu);
            title=folderName(folder)+(folder.enabled?(folder.available?"":" | Missing"):" | Off");
            path=folder.path;parity=index%2!=0;
            setTitle(title);setTooltip(path);
            action.setGlyph(folder.custom?KeyGlyph::trash:KeyGlyph::power);
            panelUtilityHue(action,folder.custom?UtilityHue::orange:UtilityHue::cyan);
            const auto name=folder.custom?"Remove scan folder":folder.enabled?"Disable system folder":"Enable system folder";
            action.setTitle(name);action.setTooltip(juce::String(name)+(folder.custom?" (does not delete files)":""));
            action.setEnabled(authorized);action.setToggleState(!folder.custom&&folder.enabled,juce::dontSendNotification);
            action.onClick=std::move(changed);resized();repaint();
        }
        void mouseUp(const juce::MouseEvent& e)override{
            if(e.mods.isPopupMenu()&&contextMenu)contextMenu(e.getScreenPosition());
        }
        void resized()override{
            auto area=getLocalBounds().reduced(7,0);
            action.setBounds(area.removeFromRight(25).withSizeKeepingCentre(25,25));
            textBox=area.withTrimmedRight(6);
            shortPath=compactFolderPath(path,pathFont,textBox.getWidth());
        }
        void paint(juce::Graphics& g)override{
            g.fillAll(juce::Colour(parity?0xff202b32:0xff1c262c));
            g.setColour(juce::Colour(0xff35424a));g.drawHorizontalLine(getHeight()-1,0.f,float(getWidth()));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));g.setColour(juce::Colour(0xffe0edf1));
            g.drawText(title,textBox.withTrimmedTop(4).withHeight(16),juce::Justification::centredLeft,true);
            g.setFont(pathFont);g.setColour(juce::Colour(0xffa5bbc5));
            g.drawText(shortPath,textBox.withTrimmedTop(20).withHeight(16),juce::Justification::centredLeft,true);
        }
    private:
        ManagerKey action{"",KeyGlyph::trash};
        juce::Rectangle<int> textBox;
        juce::Font pathFont=armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f);
        juce::String title,path,shortPath;
        bool parity=false;
        std::function<void(juce::Point<int>)> contextMenu;
    };
    class FolderModel final:public juce::ListBoxModel{
    public:
        explicit FolderModel(NativeFxManager& panel):owner(panel){}
        int getNumRows()override{return int(owner.folders.size());}
        void paintListBoxItem(int,juce::Graphics&,int,int,bool)override{}
        juce::Component* refreshComponentForRow(int i,bool,juce::Component* existing)override{
            if(i<0||std::size_t(i)>=owner.folders.size()){delete existing;return nullptr;}
            auto* row=static_cast<ScanFolderRow*>(existing);
            if(!row)row=new ScanFolderRow;
            const auto& f=owner.folders[std::size_t(i)];
            row->bind(f,owner.folderActionsEnabled,i,[safe=juce::Component::SafePointer<NativeFxManager>(&owner),path=f.path]{
                if(safe&&safe->isShowing())safe->changeScanFolder(path);
            },[safe=juce::Component::SafePointer<NativeFxManager>(&owner),path=f.path](juce::Point<int> at){
                if(safe&&safe->isShowing())safe->openFolderMenu(path,at);
            });
            return row;
        }
    private:
        NativeFxManager& owner;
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
            const auto ink=active?(glyph==PopupGlyph::star?0xffffd572:0xffff9f90):enabled?(hover||down||focus?0xffe6f2f5:0xffabbec7):0xff82949c;
            paintPopupGlyph(g,glyph,getLocalBounds().toFloat(),juce::Colour(ink),active,15.f);
        }
        PopupGlyph glyph;
    };
    const HardwareArtwork& art;NativePanelLook look;
    ManagerKey importFx{"Import...",KeyGlyph::importFile},scan{"Scan VST3",KeyGlyph::scan},addFolder{"",KeyGlyph::folder},
        listed{"Remove from list",KeyGlyph::list},favorite{"Favorite",KeyGlyph::star},
        reload{"Refresh",KeyGlyph::refresh},loadFx{"Load FX",KeyGlyph::load};
    juce::TextEditor search;juce::ComboBox category,view;juce::Label status;juce::ListBox list;
    FolderModel folderRows{*this};
    juce::ListBox folderList;
    juce::Label emptyFolders{"empty scan folders","No scan folders"};
    juce::Rectangle<int> library,inventory,heading,folderHeading;
    bool remoteCatalogue=false,canRemoteScan=false;
    std::vector<FxCatalogChoice> rows;std::vector<Folder> folders;std::vector<std::size_t> visible;
    juce::String message;bool ready=false,busy=false,listening=false,inside=false,folderActionsEnabled=false;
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
        return name;
    }
    static juce::String compactFolderPath(const juce::String& path,const juce::Font& font,int width){
        if(juce::TextLayout::getStringWidth(font,path)<=float(width))return path;
        const auto root=path.length()>2&&path[1]==':'?path.substring(0,3):juce::String{};
        const auto prefix=root+"...";
        int start=juce::jmax(root.length(),path.length()-96);
        while(start<path.length()&&juce::TextLayout::getStringWidth(font,prefix+path.substring(start))>float(width))++start;
        return prefix+path.substring(start);
    }
    void changeScanFolder(juce::String path){
        const auto p=std::find_if(folders.begin(),folders.end(),[&](const Folder& row){return row.path==path;});
        if(p==folders.end())return;
        // Only the configured search location changes; no file-system deletion.
        if(p->custom)run("removeScanFolder","path",p->path);
        else run("setSystemScanFolderEnabled","path",p->path,"enabled",!p->enabled);
    }
    void openFolderMenu(const juce::String& path,juce::Point<int> at){
        if(!folderActionsEnabled)return;
        const auto p=std::find_if(folders.begin(),folders.end(),[&](const Folder& row){return row.path==path;});
        if(p==folders.end())return;
        auto menu=makeMixerSvgMenu();
        menu.addItem(1,p->custom?"Remove folder and unlist plug-ins":
            p->enabled?"Disable folder and unlist plug-ins":"Unlist plug-ins in this folder");
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({at.x,at.y,1,1}),
            [safe=juce::Component::SafePointer<NativeFxManager>(this),path](int n){
            if(!safe||!safe->isShowing()||!safe->folderActionsEnabled||n!=1)return;
            const auto target=std::find_if(safe->folders.begin(),safe->folders.end(),
                [&](const Folder& row){return row.path==path;});
            if(target!=safe->folders.end())safe->run("removeScanFolder","path",path,"unlistPlugins",true);
        });
    }
    class SortKey final:public juce::Button{
    public:
        SortKey():juce::Button("Sort"){}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            if(hover||down||hasKeyboardFocus(false)){
                g.setColour(juce::Colour(down?0x405e8798:0x255e8798));
                g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.f),3.f);
            }
        }
    };
    static constexpr const char* sortNames[]{"Name","Vendor","Category","Format","Status","Favorite","Blocked"};
    std::array<SortKey,7> sortKeys;
    int sortColumn=-1;bool sortAscending=true;
    juce::Rectangle<int> headerForRows()const{
        const int w=list.getVisibleRowWidth();
        return w>0?heading.withWidth(juce::jmin(heading.getWidth(),w)):heading;
    }
    void layoutSortKeys(){
        columns(headerForRows(),[this](int i,juce::Rectangle<int> r){
            sortKeys[std::size_t(i)].setBounds(r);
        });
        auto flags=flagColumn(headerForRows());
        sortKeys[5].setBounds(flags.removeFromLeft(flagWidth));
        sortKeys[6].setBounds(flags);
    }
    void paintSortArrow(juce::Graphics& g)const{
        if(sortColumn<0)return;
        const auto r=sortKeys[std::size_t(sortColumn)].getBounds();
        const float end=float(r.getRight()-6);
        const float x=sortColumn<5?juce::jmin(end,float(r.getX())+
            juce::GlyphArrangement::getStringWidth(g.getCurrentFont(),sortNames[sortColumn])+8.f):end;
        const float y=float(r.getCentreY());
        const float d=sortAscending?-2.5f:2.5f;
        juce::Path p;p.startNewSubPath(x-3.f,y-d);p.lineTo(x,y+d);p.lineTo(x+3.f,y-d);
        g.setColour(juce::Colour(0xff8ee3f4));g.strokePath(p,juce::PathStrokeType(1.25f));
    }
    juce::String rowStatus(const FxCatalogChoice& fx)const{
        return fx.hidden?"Removed":fx.favorite?"Favorite":busy&&!fx.builtin?"Updating":"Listed";
    }
    juce::String sortValue(const FxCatalogChoice& fx)const{
        switch(sortColumn){
        case 0:return fx.name;
        case 1:return fx.vendor.isNotEmpty()?fx.vendor:fx.builtin?"ArSonMix":"-";
        case 2:return fx.category;
        case 3:return fx.builtin?"Built-in":"VST3";
        case 4:return rowStatus(fx);
        case 5:return fx.favorite?"1":"0";
        case 6:return fx.hidden?"1":"0";
        default:return {};
        }
    }
    int getNumRows()override{return int(visible.size());}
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
        visible.clear();
        for(const auto i:candidates)if(selectedCategory.isEmpty()||rows[i].category==selectedCategory)visible.push_back(i);
        if(sortColumn>=0)std::stable_sort(visible.begin(),visible.end(),[this](auto ai,auto bi){
            const int c=sortValue(rows[ai]).compareNatural(sortValue(rows[bi]));
            return sortAscending?c<0:c>0;
        });
        int preserve=-1;
        for(std::size_t i=0;i<visible.size();++i)if(rows[visible[i]].id==keep){preserve=int(i);break;}
        list.updateContent();list.repaint();layoutSortKeys();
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
    static constexpr int flagWidth=32,flagHit=28;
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
            star.setBounds(keys.removeFromLeft(flagWidth).withSizeKeepingCentre(flagHit,flagHit));
            block.setBounds(keys.withSizeKeepingCentre(flagHit,flagHit));
        }
        CatalogFlag star{PopupGlyph::star,"Favorite"},block{PopupGlyph::ban,"Block from FX list"};
    };
    juce::Component* refreshComponentForRow(int i,bool,juce::Component* existing)override{
        const auto* fx=item(i);
        if(!fx){delete existing;return nullptr;}
        auto* flags=static_cast<CatalogFlags*>(existing);
        if(!flags)flags=new CatalogFlags;
        // The row controls use the same catalog operations as the footer.
        // Resolve a stable key again after the click, never trust a recycled row index.
        const bool writable=!remoteCatalogue&&ready&&bool(dispatch)&&(!busy||fx->builtin);
        flags->star.setEnabled(writable&&!fx->hidden);
        flags->block.setEnabled(writable&&!fx->managed);
        flags->star.setToggleState(fx->favorite,juce::dontSendNotification);
        flags->block.setToggleState(fx->hidden,juce::dontSendNotification);
        const auto starLabel=fx->favorite?"Remove favorite":"Add to favorites";
        const auto blockLabel=fx->hidden?"Unblock in FX list":"Block from FX list";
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
        g.setColour(juce::Colour(0x55617a86));
        g.drawVerticalLine(flagColumn(cell).getX(),2.f,float(h-2));
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));g.setColour(juce::Colour(0xffe0ebef));
        const std::array<juce::String,5> values{fx->name,fx->vendor.isNotEmpty()?fx->vendor:fx->builtin?"ArSonMix":"-",
            fx->category,fx->builtin?"Built-in":"VST3",rowStatus(*fx)};
        columns(cell,[&](int col,juce::Rectangle<int> r){g.drawText(values[std::size_t(col)],r,juce::Justification::centredLeft,true);});
    }
    void applyRowAction(juce::String id,bool listing){
        const auto row=std::find_if(rows.begin(),rows.end(),[&](const auto& fx){return fx.id==id;});
        if(remoteCatalogue||row==rows.end()||(busy&&!row->builtin))return;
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
            (remoteCatalogue&&message.isNotEmpty())?message:insertDetail.isNotEmpty()?insertDetail:message.isNotEmpty()?message:juce::String(visible.size())+" shown / "+juce::String(rows.size())+" listed";
        if(status.getText()!=next)status.setText(next,juce::dontSendNotification);
    }
    void syncButtons(){
        const auto* row=selected();const bool writable=ready&&bool(dispatch)&&!busy;
        for(auto* b:{&importFx,&addFolder})b->setEnabled(writable&&!remoteCatalogue);
        scan.setEnabled(writable&&(!remoteCatalogue||canRemoteScan));
        if(folderActionsEnabled!=writable){folderActionsEnabled=writable;folderList.updateContent();}
        const bool writableRow=!remoteCatalogue&&ready&&bool(dispatch)&&row&&(!busy||row->builtin);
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
        if(!ready||(busy&&!allowWhileScanning)||!dispatch||
           (remoteCatalogue&&(juce::String(action)!="scanVst3"||!canRemoteScan)))return;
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
