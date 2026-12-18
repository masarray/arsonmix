// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include <utility>
#include <cmath>
#include <optional>
#include <vector>
#include <algorithm>

namespace armix::native_mixer {
struct RoutingNavigatorScope {
    std::uint64_t epoch{},workspace{};
    juce::String workspaceToken;
    bool operator==(const RoutingNavigatorScope&)const=default;
};
enum class NavigatorLink { unavailable,feedback,linked,send,choice };
struct RoutingNavigatorRow {
    std::uint64_t id{};
    juce::String name,role,ordinal,bank;
    bool sourceAllowed=false;
    NavigatorLink link=NavigatorLink::unavailable;
    bool operator==(const RoutingNavigatorRow&)const=default;
};
enum class NavigatorRouteEdit { level,tap,power,remove };
struct NavigatorRouteRow {
    std::uint64_t edge{},source{},destination{};
    juce::String from,to,tap;
    double gain{};
    bool primary=false,on=false,levelEditable=false,tapEditable=false,powerEditable=false;
    bool operator==(const NavigatorRouteRow&)const=default;
    bool sameRoute(const NavigatorRouteRow& r)const{
        return edge==r.edge&&source==r.source&&destination==r.destination&&primary==r.primary;
    }
    double levelDb()const{return gain>0?juce::jlimit(-60.,6.,20.*std::log10(gain)):-60.;}
};
struct RoutingNavigatorView {
    RoutingNavigatorScope scope;
    std::vector<RoutingNavigatorRow> rows;
    std::vector<NavigatorRouteRow> routes;
    std::uint64_t revision{},roster{},connectionSource{},connectionBus{};
    bool ready=false;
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

// Find keeps source selection local. Only deliberate Connect and inspector
// gestures reach the mixer owner; graph state always comes from readback.
class NativeRoutingNavigator final:public juce::Component,private juce::TableListBoxModel {
public:
    static constexpr int auxiliaryTitleHeight=46;
    static constexpr const char* auxiliaryCaptionSubtitle="Find channels, inspect routes, or mix to a Bus";
    explicit NativeRoutingNavigator(const HardwareArtwork& a):art(a){
        setOpaque(true);setLookAndFeel(&look);
        addAndMakeVisible(search);addAndMakeVisible(matrix);addAndMakeVisible(mode);addAndMakeVisible(table);
        addAndMakeVisible(from);panelUtilityAction(from);
        for(auto* b:{&find,&busModeButton,&busPick}){panelUtilityAction(*b);addAndMakeVisible(*b);}
        find.setComponentID("routes.find");find.onClick=[this]{selectMode(false,false);};
        busModeButton.setComponentID("routes.toBus");busModeButton.onClick=[this]{selectMode(false,true);};
        busPick.setComponentID("routes.busPick");busPick.onClick=[this]{showBuses();};
        busPick.setTitle("Choose destination Bus without changing mixer selection");
        syncTabs();
        from.setComponentID("routes.from");from.onClick=[this]{showSources();};
        for(auto* b:{&via,&parallel,&cancelLink}){panelUtilityAction(*b);addChildComponent(*b);}
        via.setComponentID("routes.via");parallel.setComponentID("routes.parallel");cancelLink.setComponentID("routes.cancelLink");
        via.onClick=[this]{commitLink(true);};parallel.onClick=[this]{commitLink(false);};
        cancelLink.onClick=[this]{draft.reset();feedback.clear();refilter();};
        for(auto* b:{&tap,&power,&remove}){panelUtilityAction(*b);addChildComponent(*b);}
        addChildComponent(level);
        level.setSliderStyle(juce::Slider::LinearHorizontal);
        level.setRange(-60.,6.,1.);level.setTextBoxStyle(juce::Slider::TextBoxRight,false,70,23);
        level.setTextValueSuffix(" dB");level.setLookAndFeel(&levelLook);
        level.setComponentID("routes.level");level.setTitle("Accepted WIRE send level");
        level.onDragStart=[this]{if(const auto* r=selectedRoute())levelDrag=LevelAnchor{view.scope,view.revision,view.roster,*r};};
        level.onValueChange=[this]{if(!levelDrag)request(NavigatorRouteEdit::level,level.getValue());};
        level.onDragEnd=[this]{
            const auto anchored=std::exchange(levelDrag,std::nullopt);
            const double db=level.getValue();
            const auto* r=selectedRoute();
            if(anchored&&r&&r->sameRoute(anchored->route)&&std::abs(anchored->route.levelDb()-db)>=.01)
                offer(*anchored,NavigatorRouteEdit::level,db);
            if(const auto* current=selectedRoute())level.setValue(current->levelDb(),juce::dontSendNotification);
        };
        tap.setComponentID("routes.tap");power.setComponentID("routes.power");remove.setComponentID("routes.remove");
        tap.onClick=[this]{request(NavigatorRouteEdit::tap);};
        power.onClick=[this]{request(NavigatorRouteEdit::power);};
        remove.onClick=[this]{
            const auto* r=selectedRoute();if(!r||!view.ready||!r->tapEditable)return;
            if(confirmEdge==r->edge){confirmEdge=0;request(NavigatorRouteEdit::remove);}
            else{confirmEdge=r->edge;syncInspector();}
        };
        mode.setComponentID("routes.mode");panelUtilityAction(mode);
        mode.onClick=[this]{selectMode(true,false);};
        search.setComponentID("routes.search");search.setTitle("Search mixer channels");
        panelCenteredSearch(search);
        search.setInputRestrictions(96);
        search.setTextToShowWhenEmpty("Search CH, name, BUS, FX...",juce::Colour(0xffabc0cb));
        search.onTextChange=[this]{feedback.clear();refilter();};
        search.onReturnKey=[this]{activate(table.getSelectedRow()<0?0:table.getSelectedRow());};
        search.onEscapeKey=[this]{if(!cancelPendingLink()&&onClose)onClose();};
        matrix.setComponentID("routes.matrix");panelUtilityAction(matrix);
        matrix.onClick=[this]{if(onMatrix)onMatrix();};
        table.setComponentID("routes.results");table.setName("Matching channels");
        table.setModel(this);table.setRowHeight(UtilityMetrics::dense+2);table.setHeaderHeight(0);
        table.setColour(juce::ListBox::backgroundColourId,juce::Colours::transparentBlack);
        auto& header=table.getHeader();
        header.addColumn("Channel",1,280,10,2048);
        header.addColumn("Bank",2,75,10,2048);
        header.addColumn("Connect",4,80,10,2048);header.addColumn("Jump",3,65,10,2048);
        setSize(470,220);
    }
    ~NativeRoutingNavigator()override{table.setModel(nullptr);level.setLookAndFeel(nullptr);setLookAndFeel(nullptr);}
    std::function<bool(const RoutingNavigatorScope&,std::uint64_t)> onJump;
    std::function<void()> onClose,onMatrix,onModeChange;
    std::function<bool(const RoutingNavigatorScope&,std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t,bool)> onConnect;
    std::uint64_t fromChannel()const noexcept{return sourceId;}
    std::uint64_t toBus()const noexcept{return busMode?busId:0;}
    bool chooseBus(const RoutingNavigatorScope& scope,std::uint64_t id){
        if(scope!=view.scope||!busMode)return false;
        if(id){const auto* r=channel(id);if(!r||r->role!="GROUP")return false;}
        if(id==busId)return true;
        busId=id;draft.reset();inspected=confirmEdge=0;feedback.clear();
        updateSource();refilter();syncInspector();
        if(onModeChange)onModeChange();
        return true;
    }
    bool chooseBusSource(const RoutingNavigatorScope& scope,std::uint64_t id){
        if(scope!=view.scope||!busMode||!busId||busId!=view.connectionBus||!view.ready)return false;
        const auto* r=channel(id);
        if(!r||r->link!=NavigatorLink::choice)return false;
        inspected=confirmEdge=0;feedback.clear();
        draft=ConnectDraft{view.scope,view.revision,view.roster,id,busId};
        refilter(id);syncInspector();
        return true;
    }
    bool inspectBusSource(const RoutingNavigatorScope& scope,std::uint64_t id){
        if(scope!=view.scope||!busMode||!busId||busId!=view.connectionBus)return false;
        const auto it=std::find_if(view.routes.begin(),view.routes.end(),[&](const auto& r){return r.source==id&&r.destination==busId;});
        if(it==view.routes.end())return false;
        const auto edge=it->edge;
        draft.reset();refilter(id);inspect(scope,edge);
        return true;
    }
    bool chooseSource(const RoutingNavigatorScope& scope,std::uint64_t id){
        if(scope!=view.scope||routesMode||busMode)return false;
        if(id){const auto* row=channel(id);if(!row||!row->sourceAllowed)return false;}
        sourceId=id;draft.reset();feedback.clear();updateSource();
        if(onModeChange)onModeChange();
        return true;
    }
    bool chooseConnectTarget(const RoutingNavigatorScope& scope,std::uint64_t id){
        if(scope!=view.scope||routesMode||busMode||!sourceId||view.connectionSource!=sourceId||!view.ready)return false;
        const auto* row=channel(id);if(!row)return false;
        if(row->link!=NavigatorLink::send&&row->link!=NavigatorLink::choice)return false;
        draft=ConnectDraft{view.scope,view.revision,view.roster,sourceId,id};
        feedback.clear();
        if(row->link==NavigatorLink::send)commitLink(false);
        else refilter(id);
        return true;
    }
    std::function<bool(const RoutingNavigatorScope&,std::uint64_t,std::uint64_t,const NavigatorRouteRow&,NavigatorRouteEdit,double)> onEdit;
    bool showingRoutes()const noexcept{return routesMode;}
    void accept(RoutingNavigatorView next){
        if(next==view)return;
        const auto selected=rowAt(table.getSelectedRow());
        const auto selectedEdge=routeAt(table.getSelectedRow());
        const auto keep=next.scope==view.scope?(selectedEdge?selectedEdge->edge:selected?selected->id:0):0;
        const auto old=selectedRoute();
        if(next.scope!=view.scope){inspected=0;sourceId=busId=0;draft.reset();feedback.clear();}
        else if(inspected&&old){
            const auto current=std::find_if(next.routes.begin(),next.routes.end(),[&](const auto& r){return r.sameRoute(*old);});
            if(current==next.routes.end()){inspected=0;feedback="Route no longer available";}
        }
        if(next.scope!=view.scope||next.revision!=view.revision||next.roster!=view.roster||!next.ready)confirmEdge=0;
        if(draft&&(draft->scope!=next.scope||draft->revision!=next.revision||draft->roster!=next.roster||!next.ready)){
            draft.reset();feedback="Routing changed · choose the destination again";
        }
        view=std::move(next);
        if(view.ready&&feedback==routingRequestPending)feedback.clear();
        if(sourceId){const auto* row=channel(sourceId);if(!row||!row->sourceAllowed){sourceId=0;draft.reset();}}
        if(busId){const auto* r=channel(busId);if(!r||r->role!="GROUP"){busId=0;draft.reset();inspected=0;}}
        updateSource();refilter(keep);syncInspector();
    }
    void focusSearch(){search.grabKeyboardFocus();}
    void reset(){
        feedback.clear();inspected=confirmEdge=sourceId=busId=0;draft.reset();routesMode=busMode=false;syncTabs();
        search.setText({},false);table.deselectAllRows();view={};updateSource();refilter();syncInspector();
    }
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){
            if(cancelPendingLink())return true;
            if(onClose){onClose();return true;}
        }
        return false;
    }
    void resized()override{
        auto r=getLocalBounds().reduced(13,8);
        auto commands=r.removeFromTop(UtilityMetrics::action);
        find.setBounds(commands.removeFromLeft(46));commands.removeFromLeft(4);
        mode.setBounds(commands.removeFromLeft(62));commands.removeFromLeft(4);
        busModeButton.setBounds(commands.removeFromLeft(62));commands.removeFromLeft(4);
        matrix.setBounds(commands.removeFromLeft(64));
        r.removeFromTop(7);r.removeFromBottom(28);
        auto pickers=r.removeFromTop(UtilityMetrics::field);
        from.setVisible(!routesMode);busPick.setVisible(busMode);
        if(!routesMode){
            from.setBounds(pickers.removeFromLeft(145));
            pickers.removeFromLeft(6);
            if(busMode){busPick.setBounds(pickers.removeFromRight(140));pickers.removeFromRight(6);}
        }
        search.setBounds(pickers);
        r.removeFromTop(7);
        const bool choosing=!routesMode&&draft.has_value();
        for(auto* b:{&via,&parallel,&cancelLink})b->setVisible(choosing);
        if(choosing){
            chooserArea=r.removeFromBottom(76);
            auto keys=chooserArea.withTrimmedTop(37).withHeight(UtilityMetrics::action);
            via.setBounds(keys.removeFromLeft(132));keys.removeFromLeft(6);
            parallel.setBounds(keys.removeFromLeft(143));keys.removeFromLeft(6);cancelLink.setBounds(keys);
        }
        if(routesMode||(busMode&&inspected&&!draft)){
            auto bottom=r.removeFromBottom(98);inspectorArea=bottom;
            bottom.removeFromTop(27);level.setBounds(bottom.removeFromTop(29));
            auto keys=bottom.removeFromTop(UtilityMetrics::action);
            tap.setBounds(keys.removeFromLeft(117));keys.removeFromLeft(6);
            power.setBounds(keys.removeFromLeft(96));keys.removeFromLeft(6);remove.setBounds(keys);
        }
        table.setBounds(r);
        auto& h=table.getHeader();h.setColumnWidth(3,68);
        h.setColumnWidth(2,routesMode?84:65);h.setColumnVisible(4,!routesMode);
        if(!routesMode)h.setColumnWidth(4,88);
        h.setColumnWidth(1,std::max(30,table.getWidth()-(routesMode?169:235)));
    }
    void paint(juce::Graphics& g)override{
        art.drawUtilityMetal(g,getLocalBounds());
        NativePanelLook::lcd(g,table.getBounds().expanded(2).toFloat(),juce::Colour(0xff0d171d),
            juce::Colour(0xff1c272f),juce::Colour(0xff33434d));
        g.setColour(juce::Colour(0xffb8ccd5));g.setFont(juce::FontOptions(11.f));
        if(visible.empty())g.drawFittedText(routesMode?"No matching accepted routes":busMode&&!busId?
            "Choose a destination Bus to build its send mix.":search.isEmpty()?"No channels available":"No channels match",
            table.getBounds().reduced(8),juce::Justification::centred,1);
        if(routesMode||(busMode&&inspected&&!draft)){
            const auto* r=selectedRoute();
            const auto title=r?r->from+" → "+r->to+(r->primary?" · PRIMARY":" · WIRE"):juce::String("Select an accepted route to inspect");
            g.drawFittedText(title,inspectorArea.withHeight(27).reduced(2,0),juce::Justification::centredLeft,1);
            if(r&&r->primary)g.drawFittedText("Primary routing is managed by channel OUT.",
                inspectorArea.withTrimmedTop(29).withHeight(28),juce::Justification::centredLeft,1);
        }
        if(!routesMode&&draft){
            const auto* src=channel(draft->from);const auto* dst=channel(draft->to);
            if(src&&dst)g.drawFittedText(src->name+" → "+dst->name,chooserArea.withHeight(23),juce::Justification::centredLeft,1);
            g.drawFittedText("Via Bus replaces OUT. Parallel keeps it.",
                chooserArea.withTrimmedTop(20).withHeight(17),juce::Justification::centredLeft,1);
        }
        const auto* bus=busMode?channel(busId):nullptr;
        const auto text=feedback.isNotEmpty()?feedback:bus? "MIX TO "+bus->name+" · choose sources across banks":routesMode?
            juce::String(visible.size())+" accepted routes"+(view.ready?"":" · read-only or awaiting readback"):
            juce::String(visible.size())+" matching channels · Enter jumps to bank";
        g.drawFittedText(text,getLocalBounds().removeFromBottom(31).reduced(13,0),juce::Justification::centredLeft,1);
    }
private:
    const HardwareArtwork& art;
    NativePanelLook look;
    class LevelLook final:public NativePanelLook {
        int getSliderThumbRadius(juce::Slider&)override{return 6;}
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                              juce::Slider::SliderStyle,juce::Slider& s)override{
            const float cy=y+h*.5f, left=float(x),right=std::max(left,float(x+w));
            const float thumb=juce::jlimit(left,right,pos);
            g.setColour(juce::Colour(0xff435a65));g.fillRoundedRectangle({left,cy-2.f,right-left,4.f},2.f);
            g.setColour(juce::Colour(s.isEnabled()?0xff83c8d4:0xff5b7782));
            g.fillRoundedRectangle({left,cy-2.f,thumb-left,4.f},2.f);
            g.fillEllipse(thumb-5.5f,cy-5.5f,11.f,11.f);
        }
    } levelLook;
    struct LevelAnchor {RoutingNavigatorScope scope;std::uint64_t revision{},roster{};NavigatorRouteRow route;};
    std::optional<LevelAnchor> levelDrag;
    juce::TextEditor search;
    juce::TextButton matrix{"Matrix"},mode{"Routes"},tap{"POST"},power{"Send ON"},remove{"Disconnect"},
        from{"FROM · Select OUT…"},via{"Via Bus Only"},parallel{"Parallel Send"},cancelLink{"Cancel"},
        find{"Find"},busModeButton{"TO BUS"},busPick{"Choose BUS…"};
    juce::Slider level;
    juce::TableListBox table;
    juce::Rectangle<int> inspectorArea,chooserArea;
    struct ConnectDraft {RoutingNavigatorScope scope;std::uint64_t revision{},roster{},from{},to{};};
    std::optional<ConnectDraft> draft;
    std::uint64_t sourceId=0,busId=0;
    const RoutingNavigatorRow* channel(std::uint64_t id)const{
        const auto it=std::find_if(view.rows.begin(),view.rows.end(),[&](const auto& r){return r.id==id;});
        return it==view.rows.end()?nullptr:&*it;
    }
    void updateSource(){
        const auto* r=channel(sourceId);
        from.setButtonText(r?juce::String::fromUTF8("FROM · ")+r->name:juce::String::fromUTF8("FROM · Select OUT…"));
        from.setTitle("Choose WIRE source without changing mixer selection");
        from.setEnabled(!busMode);
        const auto* dest=channel(busId);
        busPick.setButtonText(dest?dest->ordinal+" · "+dest->name:"Choose BUS…");
        busPick.setEnabled(std::any_of(view.rows.begin(),view.rows.end(),[](const auto& r){return r.role=="GROUP";}));
    }
    void syncTabs(){
        find.setToggleState(!routesMode&&!busMode,juce::dontSendNotification);
        mode.setToggleState(routesMode,juce::dontSendNotification);
        busModeButton.setToggleState(busMode,juce::dontSendNotification);
    }
    void selectMode(bool routes,bool buses){
        if(routes==routesMode&&buses==busMode)return;
        routesMode=routes;busMode=buses;inspected=confirmEdge=0;draft.reset();feedback.clear();
        syncTabs();search.setText({},false);
        if(onModeChange)onModeChange();
        updateSource();refilter();syncInspector();
        if(search.getPeer())search.grabKeyboardFocus();
    }
    void showBuses(){
        if(!busMode)return;
        auto menu=makeMixerSvgMenu();
        std::vector<std::uint64_t> ids;
        for(const auto& r:view.rows)if(r.role=="GROUP"){
            ids.push_back(r.id);
            menu.addItem(int(ids.size()),r.ordinal+" · "+r.name,true,r.id==busId);
        }
        if(ids.empty())return;
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&busPick),
            [safe=juce::Component::SafePointer<NativeRoutingNavigator>(this),scope=view.scope,ids=std::move(ids)](int n){
                if(safe&&safe->isShowing()&&n>0&&std::size_t(n)<=ids.size())safe->chooseBus(scope,ids[std::size_t(n-1)]);
            });
    }
    void showSources(){
        auto menu=makeMixerSvgMenu();
        std::vector<std::uint64_t> ids{0};
        menu.addItem(1,"Clear source",sourceId!=0);
        for(const auto& r:view.rows)if(r.sourceAllowed){
            ids.push_back(r.id);
            menu.addItem(int(ids.size()),r.ordinal+" · "+r.name,true,r.id==sourceId);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&from),
            [safe=juce::Component::SafePointer<NativeRoutingNavigator>(this),scope=view.scope,ids=std::move(ids)](int n){
                if(safe&&safe->isShowing()&&n>0&&std::size_t(n)<=ids.size())safe->chooseSource(scope,ids[std::size_t(n-1)]);
            });
    }
    bool cancelPendingLink(){if(!draft)return false;draft.reset();feedback.clear();refilter();return true;}
    void commitLink(bool primary){
        const auto choice=std::exchange(draft,std::nullopt);
        if(!choice)return;
        const bool ok=onConnect&&onConnect(choice->scope,choice->revision,choice->roster,choice->from,choice->to,primary);
        feedback=ok?(view.ready?juce::String{}:juce::String(routingRequestPending)):
            juce::String("Cannot connect this route · verify current routing");
        refilter(busMode?choice->from:choice->to);
    }
    static constexpr const char* routingRequestPending="Routing request sent · waiting for accepted mixer";
    RoutingNavigatorView view;
    std::vector<std::size_t> visible;
    juce::String feedback;
    bool routesMode=false,busMode=false;
    std::uint64_t inspected=0,confirmEdge=0;
    const NavigatorRouteRow* routeAt(int n)const{
        return routesMode&&n>=0&&std::size_t(n)<visible.size()?&view.routes[visible[std::size_t(n)]]:nullptr;
    }
    const NavigatorRouteRow* selectedRoute()const{
        if((!routesMode&&!busMode)||!inspected)return nullptr;
        const auto it=std::find_if(view.routes.begin(),view.routes.end(),[&](const auto& row){return row.edge==inspected;});
        return it==view.routes.end()?nullptr:&*it;
    }
    const RoutingNavigatorRow* rowAt(int n)const{
        return !routesMode&&n>=0&&std::size_t(n)<visible.size()?&view.rows[visible[std::size_t(n)]]:nullptr;
    }
    void refilter(std::uint64_t keep=0){
        if(routesMode){
            const auto q=search.getText().trim();visible.clear();
            for(std::size_t i=0;i<view.routes.size();++i){
                const auto& r=view.routes[i];
                if(q.isEmpty()||(r.from+" "+r.to+(r.primary?" PRIMARY":" WIRE")+" "+juce::String(std::to_string(r.edge))).containsIgnoreCase(q))visible.push_back(i);
            }
        }else{
            visible=filterRoutingNavigator(view,search.getText());
            if(busMode){
                if(!busId||busId!=view.connectionBus)visible.clear();
                else std::erase_if(visible,[this](auto i){const auto& r=view.rows[i];return r.id==busId||
                    (r.role!="INPUT"&&r.role!="GROUP"&&r.role!="FX_RETURN");});
            }
        }
        table.updateContent();table.deselectAllRows();
        if(keep)for(std::size_t i=0;i<visible.size();++i){
            if((routesMode?view.routes[visible[i]].edge:view.rows[visible[i]].id)==keep){table.selectRow(int(i));break;}
        }
        resized();table.repaint();repaint();
    }
    void activate(int n){
        if(const auto* row=rowAt(n)){jumpTarget(view.scope,row->id);return;}
        if(const auto* r=routeAt(n))inspect(view.scope,r->edge);
    }
    void inspect(const RoutingNavigatorScope& scope,std::uint64_t edge){
        if(scope!=view.scope||(!routesMode&&!busMode))return;
        inspected=edge;confirmEdge=0;feedback.clear();resized();syncInspector();
    }
    void syncInspector(){
        const auto* r=selectedRoute();
        const bool send=r&&!r->primary;
        level.setVisible(send);tap.setVisible(send);power.setVisible(send);remove.setVisible(send);
        if(send){
            level.setEnabled(view.ready&&r->levelEditable);
            if(!level.isMouseButtonDown())level.setValue(r->levelDb(),juce::dontSendNotification);
            tap.setButtonText(r->tap=="PRE_FADER"?"PRE":"POST");tap.setEnabled(view.ready&&r->tapEditable);
            power.setButtonText(r->on?"Send ON":"Send OFF");power.setEnabled(view.ready&&r->powerEditable);
            remove.setButtonText(confirmEdge==r->edge?"Confirm remove":"Disconnect");remove.setEnabled(view.ready&&r->tapEditable);
        }
        repaint();
    }
    void request(NavigatorRouteEdit action,double db=0.){
        const auto* r=selectedRoute();
        if(!r||r->primary||!view.ready||!onEdit)return;
        if(action==NavigatorRouteEdit::level&&std::abs(r->levelDb()-db)<.01)return;
        offer(LevelAnchor{view.scope,view.revision,view.roster,*r},action,db);
    }
    void offer(const LevelAnchor& a,NavigatorRouteEdit action,double db){
        if(!onEdit||!onEdit(a.scope,a.revision,a.roster,a.route,action,db))feedback="Route changed or not available · verify readback";
        else feedback.clear();
        syncInspector();
    }
    void jumpTarget(const RoutingNavigatorScope& scope,std::uint64_t target){
        if(!onJump||scope!=view.scope)return;
        const auto it=std::find_if(view.rows.begin(),view.rows.end(),[&](const auto& row){return row.id==target;});
        if(it==view.rows.end())return;
        const auto name=it->name;
        feedback=onJump(scope,target)?"Showing "+name+" · routing unchanged":"Channel changed · find it again";
        repaint();
    }
    void returnKeyPressed(int n)override{activate(n);}
    void cellDoubleClicked(int n,int column,const juce::MouseEvent&)override{if(column!=3)activate(n);}
    int getNumRows()override{return int(visible.size());}
    void paintRowBackground(juce::Graphics& g,int row,int w,int h,bool selected)override{
        g.setColour(juce::Colour(selected?0xff244552:row%2?0xff19262d:0xff122027));g.fillRoundedRectangle(0.f,1.f,float(w),float(h-2),3.f);
    }
    void paintCell(juce::Graphics& g,int n,int column,int w,int h,bool)override{
        const auto* row=rowAt(n);const auto* route=routeAt(n);if((!row&&!route)||column>=3)return;
        g.setColour(juce::Colour(column==1?0xffdce7ed:0xffafc5ce));g.setFont(juce::FontOptions(11.f));
        const auto label=route?(column==1?route->from+" → "+route->to:juce::String(route->primary?"PRIMARY":"WIRE")):
            column==1?row->ordinal+" · "+row->name+" · "+row->role:row->bank;
        g.drawFittedText(label,
            {7,0,std::max(0,w-10),h},juce::Justification::centredLeft,1);
    }
    juce::Component* refreshComponentForCell(int n,int column,bool,juce::Component* previous)override{
        const auto* row=rowAt(n);const auto* route=routeAt(n);
        const bool connectCell=column==4&&row;
        if((!connectCell&&column!=3)||(!row&&!route)){delete previous;return nullptr;}
        auto* button=static_cast<juce::TextButton*>(previous);
        if(!button){button=new juce::TextButton();panelUtilityAction(*button);}
        if(connectCell){
            const bool offered=row->link==NavigatorLink::send||row->link==NavigatorLink::choice;
            const auto linked=row->link==NavigatorLink::linked;
            const bool inspectable=busMode&&linked&&std::any_of(view.routes.begin(),view.routes.end(),
                [id=row->id,to=busId](const auto& r){return r.source==id&&r.destination==to;});
            button->setButtonText(linked?(inspectable?"Inspect":"Linked"):row->link==NavigatorLink::feedback?"Feedback":busMode?"Send":"Connect");
            button->setTitle(busMode?(inspectable?"Inspect route from ":"Route from ")+row->name:"Connect selected OUT to "+row->name);
            button->setEnabled(busMode?(busId&&view.connectionBus==busId&&(inspectable||(offered&&view.ready))):
                (offered&&view.ready&&sourceId&&sourceId==view.connectionSource));
            button->onClick=[safe=juce::Component::SafePointer<NativeRoutingNavigator>(this),scope=view.scope,id=row->id,
                             to=busMode?busId:0,rev=view.revision,roster=view.roster,inspectable]{
                if(!safe)return;
                if(!to){safe->chooseConnectTarget(scope,id);return;}
                if(safe->toBus()!=to||safe->view.revision!=rev||safe->view.roster!=roster)return;
                if(inspectable)safe->inspectBusSource(scope,id);
                else safe->chooseBusSource(scope,id);
            };
            return button;
        }
        button->setEnabled(true);button->setButtonText(route?"Inspect":"Jump");
        button->setTitle(route?"Inspect "+route->from+" to "+route->to:"Jump to "+row->name);
        button->onClick=[safe=juce::Component::SafePointer<NativeRoutingNavigator>(this),scope=view.scope,id=route?route->edge:row->id,isRoute=bool(route)]{
            if(safe&&safe->routesMode==isRoute){if(isRoute)safe->inspect(scope,id);else safe->jumpTarget(scope,id);}
        };
        return button;
    }
};
}
