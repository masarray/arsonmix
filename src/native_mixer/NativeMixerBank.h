// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "CanonicalMixerProjection.h"
#include "NativeFaderPanel.h"
#include "NativeWireLayer.h"
#include <memory>

namespace armix::native_mixer {
class NativeMixerStrip final:public juce::Component {
public:
    using Submit=std::function<void(std::uint64_t,const juce::String&,juce::var,std::uint64_t)>;
    NativeMixerStrip(const HardwareArtwork& a,Submit fn,std::function<void(std::uint64_t)> select):
        art(a),submit(std::move(fn)),selectChannel(std::move(select)),fader(a),
        mute(a,KeyKind::mute,"Mute"),solo(a,KeyKind::solo,"Solo"),pfl(a,KeyKind::pfl,"PFL"){
        for(auto* c:std::array<juce::Component*,4>{&fader,&mute,&solo,&pfl})addAndMakeVisible(*c);
        fader.onIntent=[this](FaderIntent i){if(i.final)submit(i.channel,i.edge?"SET_WIRE_GAIN":"SET_FADER",double(i.db),i.edge);};
        mute.onClick=[this]{submit(channel.id,"SET_MUTE",!channel.mute,0);};
        solo.onClick=[this]{submit(channel.id,"SET_SOLO",!channel.solo,0);};
        pfl.onClick=[this]{submit(channel.id,"SET_PFL",!pflRequested,0);};
        pfl.setIntentAvailable(false);
        setOpaque(true);
    }
    void bind(const MixerProjection& p,const ChannelView& c,bool busy,bool selected,std::uint64_t sof){
        const auto* out=p.find(c.out);
        juce::String nextOut=out?out->name:"None";
        const bool nextPan=!busy&&p.allows(c,"SET_PAN");
        const bool nextGain=!busy&&p.allows(c,"SET_INPUT_GAIN")&&c.inputGain.has_value();
        const bool nextWireGain=!busy&&p.allows(c,"SET_WIRE_SUM_GAIN")&&c.wireGain.has_value();
        if(channel.id!=c.id||panEnabled!=nextPan||gainEnabled!=nextGain||wireGainEnabled!=nextWireGain)drag=Drag::none;
        const bool changed=channel.id!=c.id||channel.name!=c.name||channel.source!=c.source||channel.effects!=c.effects||
            channel.pan!=c.pan||channel.inputGain!=c.inputGain||channel.wireGain!=c.wireGain||channel.role!=c.role||channel.color!=c.color||
            channel.stereo!=c.stereo||outName!=nextOut||chosen!=selected;
        channel=c;outName=nextOut;chosen=selected;panEnabled=nextPan;gainEnabled=nextGain;wireGainEnabled=nextWireGain;
        FaderProjection v;v.channel=c.id;v.main=c.role=="MAIN";v.stereo=c.stereo;v.db=c.db;v.readable=c.known;
        v.available=!busy&&p.allows(c,"SET_FADER")&&c.db<=10;v.meterLeft=c.peakL;v.meterRight=c.peakR;
        v.accent=accent();
        if(sof&&!v.main){
            v.available=false;v.readable=false;v.edge=0;
            for(const auto& e:p.edges)if(e.id==sof&&e.from==c.id&&e.enabled&&!e.primary){
                v.edge=e.id;v.db=e.gain>0?float(std::max(-60.,20*std::log10(e.gain))):-60.f;
                v.available=!busy&&p.allows(c,"SET_WIRE_GAIN")&&v.db<=6;v.readable=true;
            }
        }
        fader.setAccepted(v);
        mute.setAcceptedFace(c.mute?KeyFace::on:KeyFace::off);solo.setAcceptedFace(c.solo?KeyFace::on:KeyFace::off);
        mute.setIntentAvailable(!busy&&p.allows(c,"SET_MUTE"));solo.setIntentAvailable(!busy&&p.allows(c,"SET_SOLO"));
        pflRequested=p.pflAvailable&&p.pflRequested==c.id;
        pfl.setAcceptedFace(p.pflAvailable&&p.pflApplied==c.id?KeyFace::on:KeyFace::off);
        pfl.setIntentAvailable(!busy&&p.allows(c,"SET_PFL"));
        if(changed)repaint();
    }
    std::function<void(std::uint64_t)> onWireMenu;
    std::uint64_t identity()const noexcept{return channel.id;}
    juce::Colour accent()const {
        if(channel.color.isNotEmpty())return juce::Colour::fromString("ff"+channel.color.substring(1));
        return channel.role=="MAIN"?juce::Colour(0xff9c6276):juce::Colour(0xff50a7bb);
    }
    void setLayout(Layout l,FoldState s){
        if(layout.heights==l.heights&&fold==s)return;
        layout=l;fold=s;resized();repaint();
    }
    juce::Rectangle<int> row(Row r)const{return {0,int(std::round(layout.top(r))),getWidth(),int(std::round(layout.top(static_cast<Row>(std::size_t(r)+1))))-int(std::round(layout.top(r)))};}
    void resized()override{
        auto r=row(Row::keys).reduced(4,5);
        auto w=r.getWidth()/3;
        mute.setBounds(r.removeFromLeft(w));solo.setBounds(r.removeFromLeft(w));pfl.setBounds(r);
        fader.setBounds(row(Row::fader));
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff272a2d));g.setFont(juce::FontOptions(11.f));
        for(auto r:{Row::identity,Row::route,Row::effects,Row::wire,Row::pan,Row::keys,Row::footer}){
            auto b=row(r);if(b.isEmpty())continue;
            art.drawFaderMetal(g,b);g.setColour(juce::Colour(0xff101719));g.drawRect(b,1);
        }
        auto header=row(Row::identity);g.setColour(accent().darker(.5f));g.fillRect(header.reduced(1));
        g.setColour(juce::Colour(0xffd8edf4));g.drawText(channel.name,header.reduced(5),juce::Justification::centredLeft,true);
        auto route=row(Row::route).reduced(4,3);
        if(fold.route){
            textField(g,route.removeFromTop(25),"IN",channel.role=="MAIN"?"SUM BUS":channel.source.isEmpty()?"Unknown":channel.source);
            textField(g,route.removeFromTop(25),"OUT",outName);
            textField(g,route.removeFromTop(25),"EXT","Read-only");
        }else g.drawText("I/O",route,juce::Justification::centredLeft);
        auto fx=row(Row::effects).reduced(4,3);
        g.setColour(juce::Colour(0xffc0cbd1));g.drawText(fold.view==ProcessingView::gain?"GAIN":"FX RACK",fx.removeFromTop(20),juce::Justification::centredLeft);
        if(fold.effects&&fx.getHeight()>0){
            juce::Graphics::ScopedSaveState clipped(g);
            g.reduceClipRegion(fx);
            if(fold.view==ProcessingView::effects){
                g.setColour(juce::Colour(0xff111719));g.fillRect(fx);
                for(auto& name:channel.effects){if(fx.getHeight()<29)break;auto r=fx.removeFromTop(29).reduced(1);g.setColour(juce::Colour(0xff283238));g.fillRect(r);g.setColour(juce::Colour(0xffc1d2d9));g.drawText(name,r.reduced(4),juce::Justification::centredLeft,true);}
            }else{
                auto val=channel.inputGain?channel.inputGain:channel.wireGain;
                auto dial=gainBounds();g.setOpacity(1);art.drawImage(g,art.gainKnob(),dial.toFloat());
                g.setColour(juce::Colour(0xff0b1915));g.fillRoundedRectangle(gainLcd().toFloat(),3);
                g.setColour(juce::Colour(0xff9ada9c));g.drawText(val?juce::String(drag==Drag::gain?draft:*val,1)+" dB":"-- dB",gainLcd(),juce::Justification::centred);
            }
        }
        auto wire=row(Row::wire);
        for(bool outJack:{false,true}){auto pt=jack(outJack);g.setColour(juce::Colour(0xff0a2029));g.fillEllipse(pt.x-5,pt.y-5,10,10);g.setColour(accent());g.drawEllipse(pt.x-5,pt.y-5,10,10,1);}
        auto pan=row(Row::pan);auto pb=panBounds();g.setColour(juce::Colour(0xff09161c));g.fillRoundedRectangle(pb.toFloat().withSizeKeepingCentre(float(pb.getWidth()),5),2);
        float value=drag==Drag::pan?draft:channel.pan;float x=pb.getX()+(value+1)*.5f*pb.getWidth();
        g.setOpacity(1);art.drawImage(g,art.panCap(),{x-9,float(pan.getCentreY()-18),18,36});
        g.setColour(juce::Colour(0xffc7d4d9));g.drawText("PAN",pan.removeFromLeft(29),juce::Justification::centred);
        auto foot=row(Row::footer);g.setColour(accent().darker(.55f));g.fillRect(foot.reduced(1,4));g.setColour(juce::Colour(0xffdce9ed));g.drawText(channel.name,foot.reduced(4),juce::Justification::centred,true);
        if(chosen){g.setColour(accent().withAlpha(.9f));g.drawRect(getLocalBounds(),1);}
    }
    juce::Point<float> jack(bool out)const {auto b=row(Row::wire);return {float(getWidth()/2+(out?9:-9)),float(b.getY()+15)};}
    void mouseDown(const juce::MouseEvent& e)override{
        if(e.mods.isPopupMenu()&&fold.wire&&row(Row::wire).contains(e.getPosition())){
            if(onWireMenu)onWireMenu(channel.id);return;
        }
        if(!e.mods.isLeftButtonDown())return;
        selectChannel(channel.id);
        if(panEnabled&&row(Row::pan).contains(e.getPosition())){drag=Drag::pan;draft=channel.pan;}
        else if(fold.effects&&fold.view==ProcessingView::gain&&(gainEnabled||wireGainEnabled)&&gainBounds().contains(e.getPosition())){
            drag=Drag::gain;draft=float(gainEnabled?channel.inputGain.value_or(0):channel.wireGain.value_or(0));
        }
        start=draft;origin=e.position;latched=false;armed=false;
    }
    void mouseDrag(const juce::MouseEvent& e)override{
        if(drag==Drag::none)return;
        if(!armed&&e.position.getDistanceFrom(origin)<6)return;armed=true;
        if(drag==Drag::pan)draft=std::clamp(start+(e.position.x-origin.x)*2/std::max(1,panBounds().getWidth()),-1.f,1.f);
        else {
            auto val=std::clamp(start+(origin.y-e.position.y)*.25f,gainEnabled?-24.f:-60.f,gainEnabled?24.f:6.f);
            if(!e.mods.isAltDown()&&std::abs(val)<=(latched?3.2f:1.6f)){latched=true;val=0;}else latched=false;
            draft=std::round(val*10)/10;
        }
        repaint(drag==Drag::pan?row(Row::pan):row(Row::effects));
    }
    void mouseUp(const juce::MouseEvent&)override{
        const auto type=drag;drag=Drag::none;repaint();
        if(!armed||type==Drag::none)return;
        submit(channel.id,type==Drag::pan?"SET_PAN":gainEnabled?"SET_INPUT_GAIN":"SET_WIRE_SUM_GAIN",double(draft),0);
    }
    void visibilityChanged()override{if(!isShowing())drag=Drag::none;}
private:
    enum class Drag{none,pan,gain};Drag drag=Drag::none;
    const HardwareArtwork& art;Submit submit;std::function<void(std::uint64_t)> selectChannel;
    NativeFaderPanel fader;HardwareKey mute,solo,pfl;
    ChannelView channel;juce::String outName;Layout layout;FoldState fold;
    bool pflRequested=false;
    bool chosen=false,panEnabled=false,gainEnabled=false,wireGainEnabled=false,armed=false,latched=false;
    juce::Point<float> origin;float start=0,draft=0;
    juce::Rectangle<int> panBounds()const{return row(Row::pan).reduced(32,5);}
    juce::Rectangle<int> gainBounds()const{return row(Row::effects).withTrimmedTop(25).withSizeKeepingCentre(58,58);}
    juce::Rectangle<int> gainLcd()const{auto b=gainBounds();return {getWidth()/2-42,b.getBottom()+5,84,25};}
    static void textField(juce::Graphics& g,juce::Rectangle<int> b,const juce::String& label,const juce::String& value){
        g.setColour(juce::Colour(0xffb4c3ca));g.drawText(label,b.removeFromLeft(27),juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff0e171c));g.fillRect(b.reduced(0,2));g.setColour(juce::Colour(0xffc6d8e1));g.drawText(value,b.reduced(4),juce::Justification::centredLeft,true);
    }
};

class NativeMixerBank final:public juce::Component,private juce::Timer {
public:
    NativeMixerBank():motion(solveLayout(804,fold)){
        for(auto* b:std::array<juce::TextButton*,7>{&prev,&next,&io,&fx,&gain,&wire,&sofButton})addAndMakeVisible(*b);
        prev.onClick=[this]{if(page){--page;rebind();}};
        next.onClick=[this]{if((page+1)*capacity()<normalCount()){++page;rebind();}};
        io.onClick=[this]{auto s=fold;s.route=!s.route;setFold(s);};
        fx.onClick=[this]{auto s=fold;if(s.view==ProcessingView::effects)s.effects=!s.effects;else{s.view=ProcessingView::effects;s.effects=true;}setFold(s);};
        gain.onClick=[this]{auto s=fold;if(s.view==ProcessingView::gain)s.effects=!s.effects;else{s.view=ProcessingView::gain;s.effects=true;}setFold(s);};
        wire.onClick=[this]{auto s=fold;s.wire=!s.wire;setFold(s);};
        sofButton.onClick=[this]{if(selectedEdge){sof=sof?0:selectedEdge;rebind();}};
        layer.onSelect=[this](std::uint64_t id){
            for(const auto& e:projection.edges)if(e.id==id&&!e.primary){
                selection=e.from;selectedEdge=id;sof=0;rebind();return;
            }
        };
        layer.onMenu=[this](auto edge){showEdgeMenu(edge);};
        addAndMakeVisible(layer);layer.setAlwaysOnTop(true);
        setOpaque(true);
    }
    ~NativeMixerBank()override{stopTimer();}
    std::function<void(juce::var)> onIntent;
    void acceptSnapshot(const juce::var& s){
        auto p=MixerProjection::read(s);
        if(!p){projection={};gate.invalidate();selection=sof=selectedEdge=0;rebind();return;}
        const auto pending=gate.pending;
        const auto removed=pending&&pending->op=="WIRE_REMOVE"?layer.visualFor(pending->edge):std::nullopt;
        if(projection.epoch!=p->epoch||projection.workspace!=p->workspace||(selection&&!p->find(selection))){selection=0;page=0;sof=0;selectedEdge=0;}
        gate.observe(*p,now());
        const bool completed=pending&&!gate.pending&&gate.status=="Accepted";
        projection=std::move(*p);
        if(selectedEdge&&!std::any_of(projection.edges.begin(),projection.edges.end(),[&](const auto& e){return e.id==selectedEdge&&!e.primary;})){selectedEdge=0;sof=0;}
        rebind();
        if(completed&&pending->op=="WIRE_CONNECT"){
            auto to=decimalId(pending->value);
            if(to)for(const auto& e:projection.edges)if(e.from==pending->channel&&e.to==*to&&!e.primary){layer.beginAcceptedImpact(e.id);break;}
        }else if(completed&&removed)layer.beginAcceptedRetraction(*removed,removed->geometry.in);
    }
    bool acceptAck(const juce::var& a){return gate.acceptAck(a);}
    std::size_t visibleStrips()const noexcept{return strips.size();}
    void setFold(FoldState s,bool animate=true){
        fold=s;motion.retarget(solveLayout(std::max(0,getHeight()-62),fold,getHeight()<800),now(),animate);
        applyLayout(motion.at(now()));
        if(animate&&isShowing())startTimerHz(60);else{stopTimer();applyLayout(solveLayout(std::max(0,getHeight()-62),fold,getHeight()<800));}
    }
    void resized()override{
        auto bar=getLocalBounds().removeFromTop(32).reduced(3);
        for(auto* b:std::array<juce::TextButton*,7>{&prev,&next,&io,&fx,&gain,&wire,&sofButton})b->setBounds(bar.removeFromLeft(70).reduced(2));
        motion.retarget(solveLayout(std::max(0,getHeight()-62),fold,getHeight()<800),now(),false);stopTimer();rebind();
    }
    void paint(juce::Graphics& g)override{
        g.fillAll(juce::Colour(0xff171e22));g.setColour(juce::Colour(0xffc5d5df));g.setFont(juce::FontOptions(12.f));
        g.drawText(projection.admitted?"Native mixer qualification - "+gate.status:"No admitted ChannelId graph - read-only",getLocalBounds().removeFromTop(32).withTrimmedLeft(500),juce::Justification::centredLeft,true);
        g.drawText("Qualification only - routing/FX editing and safety controls remain in approved console",getLocalBounds().removeFromBottom(24).reduced(4),juce::Justification::centredLeft,true);
    }
    void visibilityChanged()override{if(!isShowing()){stopTimer();gate.invalidate();}}
private:
    HardwareArtwork art;MixerProjection projection;MixerIntentGate gate;
    std::vector<std::unique_ptr<NativeMixerStrip>> strips;NativeWireLayer layer;
    juce::TextButton prev{"<"},next{">"},io{"I/O"},fx{"FX RACK"},gain{"GAIN"},wire{"WIRE"},sofButton{"SOF"};
    FoldState fold;FoldMotion motion;std::size_t page=0;std::uint64_t selection=0,sof=0,selectedEdge=0;
    static double now(){return juce::Time::getMillisecondCounterHiRes();}
    std::size_t capacity()const{return std::size_t(std::clamp((getWidth()-28)/149-1,1,24));}
    std::size_t normalCount()const{return std::count_if(projection.channels.begin(),projection.channels.end(),[](const auto& c){return c.role!="MAIN";});}
    void send(std::uint64_t id,const juce::String& op,juce::var value,std::uint64_t edge){
        if(!onIntent)return;
        auto request=gate.begin(projection,id,op,std::move(value),now(),edge);
        if(request.isObject()){rebind();auto callback=onIntent;callback(request);}
    }
    struct MenuContext {std::uint64_t epoch,revision,roster,workspace;};
    MenuContext menuContext()const{return {projection.epoch,projection.revision,projection.roster,projection.workspace};}
    bool matches(MenuContext c)const{return isShowing()&&projection.admitted&&!gate.pending&&c.epoch==projection.epoch&&c.revision==projection.revision&&c.roster==projection.roster&&c.workspace==projection.workspace;}
    void showConnectMenu(std::uint64_t id){
        auto* source=projection.find(id);if(!source||gate.pending||!projection.allows(*source,"APPLY_WIRE_TRANSACTION"))return;
        select(id);juce::PopupMenu menu;std::vector<std::uint64_t> targets;
        for(const auto& c:projection.channels){
            if(c.id==id||(c.role!="INPUT"&&c.role!="GROUP"&&c.role!="FX_RETURN"))continue;
            if(std::any_of(projection.edges.begin(),projection.edges.end(),[&](const auto& e){return e.from==id&&e.to==c.id;}))continue;
            targets.push_back(c.id);menu.addItem(int(targets.size()),"Connect to "+c.name);
        }
        if(targets.empty())return;
        auto context=menuContext();juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),[safe,context,id,targets=std::move(targets)](int n){
            if(safe&&safe->matches(context)&&n>0&&std::size_t(n)<=targets.size())safe->send(id,"WIRE_CONNECT",decimalText(targets[std::size_t(n-1)]),0);
        });
    }
    void showEdgeMenu(std::uint64_t id){
        auto it=std::find_if(projection.edges.begin(),projection.edges.end(),[&](const auto& e){return e.id==id&&!e.primary&&e.enabled;});
        if(it==projection.edges.end()||gate.pending)return;
        auto edge=*it;auto* owner=projection.find(edge.from);if(!owner)return;
        selection=edge.from;selectedEdge=id;sof=0;rebind();
        juce::PopupMenu menu;const bool topology=projection.allows(*owner,"APPLY_WIRE_TRANSACTION");
        menu.addItem(1,"Remove WIRE",topology);menu.addItem(2,edge.tap=="PRE_FADER"?"Set POST":"Set PRE",topology);
        menu.addItem(3,edge.sendEnabled?"Send OFF":"Send ON",projection.allows(*owner,"SET_SEND_ENABLED"));
        auto context=menuContext();juce::Component::SafePointer<NativeMixerBank> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),[safe,context,edge](int n){
            if(!safe||!safe->matches(context))return;
            if(n==1)safe->send(edge.from,"WIRE_REMOVE",{},edge.id);
            else if(n==2)safe->send(edge.from,"WIRE_TAP",edge.tap=="PRE_FADER"?"POST_FADER":"PRE_FADER",edge.id);
            else if(n==3)safe->send(edge.from,"SET_SEND_ENABLED",!edge.sendEnabled,edge.id);
        });
    }
    void select(std::uint64_t id){if(selection!=id){selection=id;sof=0;selectedEdge=0;rebind();}}
    void rebind(){
        const auto count=normalCount(),cap=capacity();
        page=std::min(page,count?(count-1)/cap:std::size_t(0));
        std::vector<const ChannelView*> visible;
        std::size_t i=0;
        for(const auto& c:projection.channels)if(c.role!="MAIN"){if(i>=page*cap&&i<(page+1)*cap)visible.push_back(&c);++i;}
        if(auto* main=projection.find(projection.main))visible.push_back(main);
        while(strips.size()>visible.size())strips.pop_back();
        while(strips.size()<visible.size()){
            auto s=std::make_unique<NativeMixerStrip>(art,[this](auto id,const auto& op,auto v,auto edge){send(id,op,v,edge);},[this](auto id){select(id);});
            s->onWireMenu=[this](auto id){showConnectMenu(id);};
            addAndMakeVisible(*s);strips.push_back(std::move(s));
        }
        for(i=0;i<strips.size();++i)strips[i]->bind(projection,*visible[i],gate.pending.has_value(),selection==visible[i]->id,sof);
        sofButton.setEnabled(selectedEdge!=0);sofButton.setButtonText(sof?"SOF ON":"SOF");
        applyLayout(motion.at(now()));repaint(0,0,getWidth(),32);
    }
    void applyLayout(Layout l){
        const int w=std::max(100,(getWidth()-28)/int(std::max<std::size_t>(1,capacity()+1)));
        for(std::size_t i=0;i<strips.size();++i){
            const int x=strips[i]->identity()==projection.main?getWidth()-w:28+int(i)*w;
            strips[i]->setBounds(x,32,w,int(std::ceil(l.extent())));
            strips[i]->setLayout(l,fold);
        }
        const int top=32+int(std::round(l.top(Row::wire))),h=int(std::round(l.height(Row::wire)));
        layer.setBounds(0,top,getWidth(),std::max(0,h));
        std::vector<WireVisual> paths;
        if(fold.wire&&selection){
            for(const auto& e:projection.edges){
                if(!e.enabled||e.to==projection.main||(e.from!=selection&&e.to!=selection))continue;
                NativeMixerStrip *a=nullptr,*b=nullptr;
                for(auto& s:strips){if(s->identity()==e.from)a=s.get();if(s->identity()==e.to)b=s.get();}
                if(!a&&!b)continue;
                const auto p=a?a->jack(true):juce::Point<float>{12,float(l.top(Row::wire)+15)};
                const auto q=b?b->jack(false):juce::Point<float>{float(getWidth()-12),float(l.top(Row::wire)+15)};
                paths.push_back({e.id,e.from,e.to,false,{{double(p.x+(a?a->getX():0)),double(p.y+32-top)},
                    {double(q.x+(b?b->getX():0)),double(q.y+32-top)},double(std::max(18,h-22))},(a?a->accent():juce::Colour(0xff50a7bb)).withMultipliedSaturation(e.sendEnabled?1.f:.25f)});
            }
        }
        layer.setProjection(paths,selection,fold.wire);
    }
    void timerCallback()override{const auto t=now();applyLayout(motion.at(t));if(!motion.active(t)||!isShowing())stopTimer();}
};
}
