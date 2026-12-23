// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MixerHardwareArtwork.h"
#include "NativePanelLook.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <vector>

namespace armix::native_mixer {
struct RemoteFxSlot {
    std::uint32_t slot=0;
    juce::String instance,name,catalog;
    std::optional<bool> bypassed;
    bool canPower=false,canRemove=false,canMove=false,canParams=false;
};
struct RemoteRouteEdge {
    std::uint64_t id=0,to=0;
    juce::String target,tap;
    float gainDb=-60;
    bool primary=false,enabled=false,canRemove=false,canTap=false,canGain=false,canEnable=false;
};
struct RemoteRouteTarget {
    std::uint64_t id=0;
    juce::String name,role;
    bool canPrimary=false,canSend=false;
};
struct RemoteFxCatalogEntry {juce::String id,name;};
struct RemoteMixerDetail {
    std::uint64_t session=0,revision=0,channel=0;
    bool live=false;
    juce::String name,role;
    std::optional<bool> rackBypassed;
    bool canRackPower=false,canAddFx=false,canRoutePrimary=false,canAddSend=false;
    std::vector<RemoteFxSlot> fx;
    std::vector<RemoteRouteEdge> edges;
    std::vector<RemoteRouteTarget> targets;
    std::vector<RemoteFxCatalogEntry> catalog;
};
struct RemoteMixerDetailCommand {
    enum Kind {rackPower,slotPower,addFx,removeFx,moveFx,routePrimary,addSend,removeSend,sendTap,sendGain,sendEnabled};
    Kind kind=rackPower;
    std::uint64_t channel=0,edge=0,destination=0;
    std::uint32_t slot=0,toSlot=0;
    juce::String instance,catalog;
    bool enabled=false,pre=false;
    float gainDb=-60;
};

// Modeless, message-thread view only. Every edit is an ID-scoped request
// and every enabled face is based on a host capability and real readback.
class NativeRemoteMixerDetail final:public juce::Component,private juce::ListBoxModel {
    using Command=RemoteMixerDetailCommand;
    using Kind=Command::Kind;
    struct Target {
        std::uint64_t channel=0,edge=0;
        juce::String instance;
        unsigned group=0;
        friend bool operator==(const Target&,const Target&)=default;
    };
    static Target target(const Command& c){
        Target t;t.channel=c.channel;
        switch(c.kind){
            case Kind::rackPower:t.group=1;break;
            case Kind::addFx:t.group=2;break;
            case Kind::slotPower:case Kind::removeFx:case Kind::moveFx:t.group=3;t.instance=c.instance;break;
            case Kind::routePrimary:t.group=4;break;
            case Kind::addSend:t.group=5;break;
            case Kind::removeSend:case Kind::sendTap:case Kind::sendGain:case Kind::sendEnabled:
                t.group=6;t.edge=c.edge;break;
        }return t;
    }
    struct Pending {Target key;std::uint64_t ticket=0,minimum=0;bool acknowledged=false;};
    // Exact canonical SVGs (original optical cap and glyph) parsed once.
    class Power final:public juce::Button {
        struct Art {
            static std::unique_ptr<juce::Drawable> read(const char* b,int n){
                auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(b,n));
                return xml?juce::Drawable::createFromSVG(*xml):nullptr;
            }
            std::unique_ptr<juce::Drawable> lit=read(NativeMixerArtworkBinary::rack_power_on_svg,NativeMixerArtworkBinary::rack_power_on_svgSize);
            std::unique_ptr<juce::Drawable> idle=read(NativeMixerArtworkBinary::rack_power_off_svg,NativeMixerArtworkBinary::rack_power_off_svgSize);
            std::unique_ptr<juce::Drawable> litCap=read(NativeMixerArtworkBinary::rack_face_on_svg,NativeMixerArtworkBinary::rack_face_on_svgSize);
            std::unique_ptr<juce::Drawable> idleCap=read(NativeMixerArtworkBinary::rack_face_off_svg,NativeMixerArtworkBinary::rack_face_off_svgSize);
        };
        static void draw(juce::Graphics& g,const std::unique_ptr<juce::Drawable>& a,juce::Rectangle<float> b,float side,float alpha){
            if(a)a->draw(g,alpha,juce::AffineTransform::scale(b.getWidth()/side).translated(b.getX(),b.getY()));
        }
    public:
        Power():juce::Button("Power"){setWantsKeyboardFocus(true);}
        void setFace(std::optional<bool> on){if(on!=face){face=on;repaint();}}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            static const Art art;
            auto b=getLocalBounds().toFloat().withSizeKeepingCentre(24,24);
            const bool on=face.value_or(false);
            const auto alpha=isEnabled()?1.f:.55f;
            draw(g,on?art.litCap:art.idleCap,b.reduced(1),100,alpha);
            draw(g,on?art.lit:art.idle,b,24,alpha);
            if(isEnabled()&&(hover||pressed||hasKeyboardFocus(false))){
                g.setColour(juce::Colour(pressed?0x35000000:0x24bdf8fe));g.fillEllipse(b.reduced(2));
            }
        }
        std::optional<bool> face;
    };
    class ParameterAccess final:public juce::Button {
    public:
        ParameterAccess():juce::Button("Edit FX parameters"){setWantsKeyboardFocus(true);}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool pressed)override{
            if(isEnabled()&&(hover||pressed||hasKeyboardFocus(false))){
                g.setColour(juce::Colour(pressed?0x35000000:0x2467d8ed));g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.f),3.f);
            }
        }
    };
    class Row final:public juce::Component {
    public:
        Row(NativeRemoteMixerDetail& owner):detail(owner){
            for(auto* b:{&up,&down,&remove,&tap}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
            panelDanger(remove);addAndMakeVisible(power);addAndMakeVisible(level);addAndMakeVisible(parameterAccess);
            parameterAccess.onClick=[this]{if(fxMode&&detail.state.live&&channel==detail.state.channel&&fx.canParams&&detail.onOpenParameters)detail.onOpenParameters(channel,fx.instance,fx.catalog);};
            level.setSliderStyle(juce::Slider::LinearHorizontal);
            level.setTextBoxStyle(juce::Slider::TextBoxRight,false,72,25);
            level.setRange(-60.,6.,.1);level.setTextValueSuffix(" dB");
            level.setScrollWheelEnabled(false);
            level.onDragStart=[this]{dragging=true;};
            level.onDragEnd=[this]{if(dragging){dragging=false;sendGain();}};
            level.onValueChange=[this]{if(!dragging)sendGain();};
            power.onClick=[this]{
                if(fxMode){if(fx.bypassed){auto c=fxCommand(Kind::slotPower);c.enabled=*fx.bypassed;detail.send(c);}}
                else{auto c=edgeCommand(Kind::sendEnabled);c.enabled=!edge.enabled;detail.send(c);}
            };
            remove.onClick=[this]{detail.send(fxMode?fxCommand(Kind::removeFx):edgeCommand(Kind::removeSend));};
            up.onClick=[this]{if(fx.slot>0){auto c=fxCommand(Kind::moveFx);c.toSlot=fx.slot-1;detail.send(c);}};
            down.onClick=[this]{auto c=fxCommand(Kind::moveFx);c.toSlot=fx.slot+1;detail.send(c);};
            tap.onClick=[this]{auto c=edgeCommand(Kind::sendTap);c.pre=edge.tap!="PRE_FADER";detail.send(c);};
            power.setTitle("Effect / send power");remove.setTitle("Remove");
            up.setTitle("Move up");down.setTitle("Move down");tap.setTitle("Pre / post fader");
            level.setTitle("Send gain");
        }
        void bind(const RemoteFxSlot& f){
            const bool changed=!fxMode||f.instance!=fx.instance||channel!=detail.state.channel;
            if(changed)cancel();
            fx=f;fxMode=true;channel=detail.state.channel;
            const bool enabled=detail.usable(fxCommand(Kind::slotPower));
            power.setFace(f.bypassed?std::optional<bool>(!*f.bypassed):std::nullopt);
            power.setEnabled(enabled&&f.canPower&&f.bypassed.has_value());
            remove.setEnabled(enabled&&f.canRemove);
            up.setEnabled(enabled&&f.canMove&&f.slot>0);
            down.setEnabled(enabled&&f.canMove&&f.slot+1<detail.state.fx.size());
            tap.setVisible(false);level.setVisible(false);
            power.setVisible(true);remove.setVisible(true);up.setVisible(true);down.setVisible(true);
            parameterAccess.setVisible(f.canParams);parameterAccess.setEnabled(detail.state.live&&f.canParams);
            parameterAccess.setTitle("Edit parameters: "+f.name);
            pending=detail.pendingFor(fxCommand(Kind::slotPower));resized();repaint();
        }
        void bind(const RemoteRouteEdge& e){
            const bool changed=fxMode||edge.id!=e.id||channel!=detail.state.channel;
            if(changed)cancel();
            edge=e;fxMode=false;channel=detail.state.channel;
            const bool enabled=detail.usable(edgeCommand(Kind::sendGain));
            pending=detail.pendingFor(edgeCommand(Kind::sendGain));
            if(!dragging&&!pending)level.setValue(edge.gainDb,juce::dontSendNotification);
            power.setFace(e.enabled);power.setEnabled(enabled&&e.canEnable&&!e.primary);
            remove.setEnabled(enabled&&e.canRemove&&!e.primary);
            tap.setEnabled(enabled&&e.canTap&&!e.primary);
            tap.setButtonText(e.tap=="PRE_FADER"?"PRE":"POST");
            level.setEnabled(enabled&&e.canGain&&!e.primary);
            up.setVisible(false);down.setVisible(false);parameterAccess.setVisible(false);
            power.setVisible(!e.primary);remove.setVisible(!e.primary);
            tap.setVisible(!e.primary);level.setVisible(!e.primary);
            resized();repaint();
        }
        void cancel(){dragging=false;if(!fxMode)level.setValue(edge.gainDb,juce::dontSendNotification);}
        void paint(juce::Graphics& g)override{
            auto r=getLocalBounds().reduced(2,2);
            detail.art.drawRackSlot(g,r,fxMode?fx.bypassed.has_value()&&!*fx.bypassed:edge.enabled);
            auto name=r.withTrimmedLeft(fxMode?36:edge.primary?8:36);
            if(fxMode)name.removeFromRight(96);
            else if(!edge.primary){name.removeFromRight(82);name=name.removeFromTop(30);}
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true));
            g.setColour(juce::Colour(0xffe0e8ec));
            auto label=fxMode?fx.name+(fx.canParams?"  >":""):edge.primary?juce::String("OUT  >  ")+edge.target:edge.target;
            g.drawFittedText(label,name,juce::Justification::centredLeft,1);
            if(pending){g.setColour(juce::Colour(0xffeec17d));g.fillEllipse(float(r.getRight()-7),float(r.getY()+4),4,4);}
        }
        void resized()override{
            auto r=getLocalBounds().reduced(4,3);
            if(fxMode){
                power.setBounds(r.removeFromLeft(30));remove.setBounds(r.removeFromRight(30));
                down.setBounds(r.removeFromRight(30));up.setBounds(r.removeFromRight(30));
                parameterAccess.setBounds(r);
            }else if(!edge.primary){
                auto top=r.removeFromTop(32);
                power.setBounds(top.removeFromLeft(30));remove.setBounds(top.removeFromRight(30));
                tap.setBounds(top.removeFromRight(52).reduced(1,3));
                level.setBounds(r.withTrimmedLeft(32).withTrimmedRight(5));
            }
        }
    private:
        Command fxCommand(Kind kind)const{
            Command c;c.kind=kind;c.channel=channel;c.slot=fx.slot;c.instance=fx.instance;return c;
        }
        Command edgeCommand(Kind kind)const{
            Command c;c.kind=kind;c.channel=channel;c.edge=edge.id;c.destination=edge.to;return c;
        }
        void sendGain(){
            if(fxMode)return;
            auto c=edgeCommand(Kind::sendGain);c.gainDb=float(level.getValue());
            if(!detail.send(c))level.setValue(edge.gainDb,juce::dontSendNotification);
        }
        NativeRemoteMixerDetail& detail;
        RemoteFxSlot fx;RemoteRouteEdge edge;
        Power power;
        ParameterAccess parameterAccess;
        juce::TextButton up{"^"},down{"v"},remove{"X"},tap{"POST"};
        juce::Slider level;
        std::uint64_t channel=0;
        bool fxMode=true,dragging=false,pending=false;
    };
public:
    explicit NativeRemoteMixerDetail(const HardwareArtwork& a):art(a),list("Mixer details",this){
        setOpaque(true);setLookAndFeel(&look);
        for(auto* b:{&fxTab,&routeTab,&add,&primary}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
        panelPrimary(add);
        fxTab.onClick=[this]{showFx(true);};routeTab.onClick=[this]{showFx(false);};
        add.onClick=[this]{openPicker(fxShown?Kind::addFx:Kind::addSend);};
        primary.onClick=[this]{openPicker(Kind::routePrimary);};
        rackPower.onClick=[this]{if(state.rackBypassed){Command c;c.channel=state.channel;c.kind=Kind::rackPower;c.enabled=*state.rackBypassed;send(c);}};
        addAndMakeVisible(rackPower);addAndMakeVisible(list);
        list.setColour(juce::ListBox::backgroundColourId,juce::Colour(0xff10191e));
        list.setRowHeight(41);list.setMultipleSelectionEnabled(false);
        empty.setJustificationType(juce::Justification::centred);
        empty.setColour(juce::Label::textColourId,juce::Colour(0xffa3bac4));
        empty.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f));
        empty.setInterceptsMouseClicks(false,false);addAndMakeVisible(empty);
        setSize(448,548);showFx(true);
    }
    ~NativeRemoteMixerDetail()override{list.setModel(nullptr);setLookAndFeel(nullptr);}
    std::function<std::uint64_t(const Command&)> onControl;
    std::function<void(std::uint64_t,const juce::String&,const juce::String&)> onOpenParameters;
    void selectChannel(std::uint64_t session,std::uint64_t channel){
        if(!session||!channel)return;
        if(state.session==session&&state.channel==channel)return;
        if(session<state.session)return;
        if(session!=state.session){pending.clear();lastTicket=0;lastRevision=0;}
        reset();
        state={};state.session=session;state.channel=channel;notice="Loading mixer details";
        update(true);
    }
    void observe(RemoteMixerDetail incoming){
        if(!incoming.session||!incoming.revision||incoming.session!=state.session||
           incoming.channel!=state.channel||incoming.revision<=lastRevision)return;
        lastRevision=incoming.revision;
        if(!incoming.live){
            state.live=false;pending.clear();notice="Disconnected / Terputus";reset();update(false);return;
        }
        if(!valid(incoming)){state.live=false;notice="Waiting for valid mixer state";update(false);return;}
        const bool structural=structureChanged(incoming);
        state=std::move(incoming);
        pending.erase(std::remove_if(pending.begin(),pending.end(),[this](const auto& p){
            return p.acknowledged&&p.minimum<=lastRevision;
        }),pending.end());
        if(pending.empty())notice.clear();
        update(structural);
    }
    void ack(std::uint64_t ticket,bool accepted,std::uint64_t minimum=0){
        auto p=std::find_if(pending.begin(),pending.end(),[ticket](const auto& x){return x.ticket==ticket;});
        if(p==pending.end()||p->acknowledged)return;
        p->acknowledged=true;p->minimum=minimum?minimum:lastRevision+1;
        if(!accepted)notice="Change not accepted; updating";
        if(p->minimum<=lastRevision)pending.erase(p);
        update(false);
    }
    void reset(){
        for(int i=0;i<getNumRows();++i)
            if(auto* row=dynamic_cast<Row*>(list.getComponentForRowNumber(i)))row->cancel();
    }
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds());
        auto header=getLocalBounds().removeFromTop(48);
        art.drawRackPlate(g,header);
        g.setColour(juce::Colour(0xffeef5f8));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));
        g.drawFittedText(state.name.isNotEmpty()?state.name:"Mixer details",header.withTrimmedLeft(12).withTrimmedRight(44),juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xffa3bac4));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f));
        auto footer=getLocalBounds().removeFromBottom(31).reduced(9,0);
        const auto status=notice.isNotEmpty()?notice:pending.empty()?
            juce::String("LAN preview - existing controls only"):juce::String("Waiting for mixer confirmation");
        g.drawFittedText(status,footer,juce::Justification::centred,1);
    }
    void resized()override{
        auto r=getLocalBounds().reduced(8,0);
        auto header=r.removeFromTop(48);
        rackPower.setBounds(header.removeFromRight(36).reduced(0,5));
        auto tabs=r.removeFromTop(34);
        fxTab.setBounds(tabs.removeFromLeft(tabs.getWidth()/2).reduced(1,2));
        routeTab.setBounds(tabs.reduced(1,2));
        auto actions=r.removeFromTop(39);
        if(!fxShown)primary.setBounds(actions.removeFromLeft(actions.getWidth()/2).reduced(1,4));
        add.setBounds(actions.reduced(1,4));
        r.removeFromBottom(31);list.setBounds(r);empty.setBounds(r);
    }
private:
    static bool valid(const RemoteMixerDetail& s){
        if(s.fx.size()>128||s.edges.size()>2048||s.targets.size()>1024||s.catalog.size()>4096)return false;
        std::set<juce::String> fxIds;std::set<std::uint64_t> edges;
        for(std::size_t i=0;i<s.fx.size();++i){const auto& f=s.fx[i];
            if(f.slot!=i||f.instance.isEmpty()||!fxIds.insert(f.instance).second)return false;}
        for(const auto& e:s.edges)if(!e.id||!edges.insert(e.id).second||!std::isfinite(e.gainDb)||e.gainDb< -60.01f||e.gainDb>12.01f)return false;
        return true;
    }
    bool structureChanged(const RemoteMixerDetail& s)const{
        if(s.fx.size()!=state.fx.size()||s.edges.size()!=state.edges.size())return true;
        for(std::size_t i=0;i<s.fx.size();++i)if(s.fx[i].instance!=state.fx[i].instance)return true;
        for(std::size_t i=0;i<s.edges.size();++i)if(s.edges[i].id!=state.edges[i].id)return true;
        return false;
    }
    bool pendingFor(const Command& c)const{
        const auto k=target(c);
        return std::any_of(pending.begin(),pending.end(),[&k](const auto& p){return p.key==k;});
    }
    bool usable(const Command& c)const{
        return state.live&&state.channel&&c.channel==state.channel&&pending.size()<16&&!pendingFor(c);
    }
    bool permitted(const Command& c)const{
        if(!usable(c))return false;
        const auto f=std::find_if(state.fx.begin(),state.fx.end(),[&c](const auto& x){return x.instance==c.instance&&x.slot==c.slot;});
        const auto e=std::find_if(state.edges.begin(),state.edges.end(),[&c](const auto& x){return x.id==c.edge&&!x.primary;});
        const auto t=std::find_if(state.targets.begin(),state.targets.end(),[&c](const auto& x){return x.id==c.destination;});
        switch(c.kind){
            case Kind::rackPower:return state.canRackPower&&state.rackBypassed&&c.enabled==*state.rackBypassed;
            case Kind::slotPower:return f!=state.fx.end()&&f->canPower&&f->bypassed&&c.enabled==*f->bypassed;
            case Kind::addFx:return state.canAddFx&&std::any_of(state.catalog.begin(),state.catalog.end(),[&c](const auto& x){return x.id==c.catalog;});
            case Kind::removeFx:return f!=state.fx.end()&&f->canRemove;
            case Kind::moveFx:return f!=state.fx.end()&&f->canMove&&c.toSlot<state.fx.size()&&c.toSlot!=c.slot;
            case Kind::routePrimary:return state.canRoutePrimary&&t!=state.targets.end()&&t->canPrimary;
            case Kind::addSend:return state.canAddSend&&t!=state.targets.end()&&t->canSend;
            case Kind::removeSend:return e!=state.edges.end()&&e->canRemove;
            case Kind::sendTap:return e!=state.edges.end()&&e->canTap&&c.pre!=(e->tap=="PRE_FADER");
            case Kind::sendGain:return e!=state.edges.end()&&e->canGain&&std::isfinite(c.gainDb)&&c.gainDb>=-60&&c.gainDb<=6&&std::abs(c.gainDb-e->gainDb)>.01f;
            case Kind::sendEnabled:return e!=state.edges.end()&&e->canEnable&&c.enabled!=e->enabled;
        }return false;
    }
    bool send(const Command& c){
        if(!permitted(c)||!onControl)return false;
        const auto ticket=onControl(c); // asynchronous ACK; no inline callbacks
        if(!ticket||ticket<=lastTicket)return false;
        lastTicket=ticket;pending.push_back({target(c),ticket,0,false});notice.clear();update(false);return true;
    }
    void openPicker(Kind kind){
        Command c;c.kind=kind;c.channel=state.channel;
        if(!usable(c))return;
        juce::PopupMenu m;std::vector<Command> options;
        if(kind==Kind::addFx){
            if(!state.canAddFx)return;
            for(const auto& f:state.catalog){
                auto next=c;next.catalog=f.id;options.push_back(next);m.addItem(int(options.size()),f.name);
            }
        }else{
            for(const auto& t:state.targets)if(kind==Kind::addSend?t.canSend:t.canPrimary){
                auto next=c;next.destination=t.id;options.push_back(next);m.addItem(int(options.size()),t.name);
            }
        }
        if(options.empty())return;
        const auto session=state.session;
        juce::Component::SafePointer<NativeRemoteMixerDetail> safe(this);
        static NativePanelLook popupLook;
        m.setLookAndFeel(&popupLook);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(kind==Kind::routePrimary?&primary:&add),
            [safe,session,options=std::move(options)](int selected){
                if(safe&&session==safe->state.session&&selected>0&&std::size_t(selected)<=options.size())
                    safe->send(options[std::size_t(selected-1)]);
            });
    }
    void showFx(bool fx){
        reset();fxShown=fx;list.setRowHeight(fx?41:66);
        panelTab(fxTab,fx);panelTab(routeTab,!fx);primary.setVisible(!fx);
        update(true);resized();
    }
    void update(bool structure){
        auto c=Command{};c.channel=state.channel;c.kind=Kind::rackPower;
        rackPower.setVisible(fxShown);
        rackPower.setFace(state.rackBypassed?std::optional<bool>(!*state.rackBypassed):std::nullopt);
        rackPower.setEnabled(state.canRackPower&&state.rackBypassed&&usable(c));
        add.setButtonText(fxShown?"+ FX":"+ Send");
        c.kind=fxShown?Kind::addFx:Kind::addSend;
        const bool sendTargets=std::any_of(state.targets.begin(),state.targets.end(),[](auto& t){return t.canSend;});
        add.setEnabled(usable(c)&&(fxShown?state.canAddFx&&!state.catalog.empty():state.canAddSend&&sendTargets));
        c.kind=Kind::routePrimary;
        primary.setEnabled(usable(c)&&state.canRoutePrimary&&std::any_of(state.targets.begin(),state.targets.end(),[](auto& t){return t.canPrimary;}));
        if(structure)list.updateContent();
        for(int i=0;i<getNumRows();++i)if(auto* row=dynamic_cast<Row*>(list.getComponentForRowNumber(i))){
            if(fxShown)row->bind(state.fx[std::size_t(i)]);else row->bind(state.edges[std::size_t(i)]);
        }
        empty.setText(!state.live?"Waiting for mixer":fxShown?"No FX installed":"No routes available",juce::dontSendNotification);
        empty.setVisible(getNumRows()==0);repaint();
    }
    int getNumRows()override{return int(fxShown?state.fx.size():state.edges.size());}
    void paintListBoxItem(int,juce::Graphics&,int,int,bool)override{}
    juce::Component* refreshComponentForRow(int row,bool,juce::Component* old)override{
        if(row<0||row>=getNumRows()){delete old;return nullptr;}
        auto* view=static_cast<Row*>(old);
        if(!view)view=new Row(*this);
        if(fxShown)view->bind(state.fx[std::size_t(row)]);else view->bind(state.edges[std::size_t(row)]);
        return view;
    }
    const HardwareArtwork& art;
    NativePanelLook look;
    RemoteMixerDetail state;
    std::vector<Pending> pending;
    std::uint64_t lastRevision=0,lastTicket=0;
    juce::TextButton fxTab{"FX Rack"},routeTab{"Routing"},add{"+ FX"},primary{"Output"};
    Power rackPower;
    juce::ListBox list;
    juce::Label empty;
    juce::String notice;
    bool fxShown=true;
};
} // namespace armix::native_mixer
