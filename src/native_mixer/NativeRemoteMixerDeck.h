// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeFaderPanel.h"
#include "NativePanelLook.h"
#include "RemoteDeckReadback.h"
#include <memory>
#include <set>
#include <variant>
#include <vector>

namespace armix::native_mixer {
struct RemoteMixerRow {
    std::uint64_t channel=0;
    juce::String name,role;
    float faderDb=-60,pan=0;
    bool mute=false,solo=false,known=false;
    bool canFader=false,canPan=false,canMute=false,canSolo=false;
    std::optional<float> peakL,peakR;
    bool stereo=false,clip=false;
};
struct RemoteMixerSnapshot {
    std::uint64_t revision=0;
    bool live=false;
    std::vector<RemoteMixerRow> rows;
    std::uint64_t session=0;
};
using RemoteDeckValue=std::variant<double,bool>;

// Read-only instrument artwork and original native fader/key assets, not a
// second local mixer. The controller owns all networking and host fences.
class NativeRemoteMixerDeck final:public juce::Component,private juce::Timer {
    using Operation=armix::remote::Operation;
    using Readback=remote_deck::Readback;
    using Receipt=remote_deck::Receipt;
    class PanLook final:public juce::LookAndFeel_V4 {
    public:
        explicit PanLook(const HardwareArtwork& a):art(a){}
        juce::Slider::SliderLayout getSliderLayout(juce::Slider& s)override{
            return {s.getLocalBounds().reduced(11,0),{}};
        }
        void drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float,float,
                              juce::Slider::SliderStyle,juce::Slider& s)override{
            const float cy=y+h*.5f;
            g.setColour(juce::Colour(0xff071318));
            g.fillRoundedRectangle(float(x),cy-3,float(w),6.f,3.f);
            g.setColour(juce::Colour(0x507fa2af));
            g.fillRect(float(x)+w*.5f-.5f,cy-9.f,1.f,18.f);
            g.setOpacity(s.isEnabled()?1.f:.58f);
            HardwareArtwork::drawImage(g,art.panCap(),{pos-9,cy-20,18.f,40.f});
            g.setOpacity(1.f);
        }
    private:const HardwareArtwork& art;
    };
    class Strip final:public juce::Component {
    public:
        explicit Strip(const HardwareArtwork& a):art(a),fader(a),panLook(a),
            mute(a,KeyKind::mute,"MUTE"),solo(a,KeyKind::solo,"SOLO"){
            addAndMakeVisible(fader);
            addAndMakeVisible(pan);
            addAndMakeVisible(mute);addAndMakeVisible(solo);
            panelRibbonGlass(details);details.setTitle("FX and routing details");addAndMakeVisible(details);
            details.onClick=[this]{if(onSelect&&row.channel)onSelect(row.channel);};
            addAndMakeVisible(meterNote);
            meterNote.setJustificationType(juce::Justification::centred);
            meterNote.setColour(juce::Label::textColourId,juce::Colour(0xffa0b3bc));
            meterNote.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f));
            pan.setTitle("PAN");
            pan.setLookAndFeel(&panLook);
            pan.setSliderStyle(juce::Slider::LinearHorizontal);
            pan.setTextBoxStyle(juce::Slider::NoTextBox,true,0,0);
            pan.setRange(-1.,1.,.01);pan.setSliderSnapsToMousePosition(false);
            pan.setScrollWheelEnabled(false);pan.setDoubleClickReturnValue(true,0.);
            pan.onDragStart=[this]{dragging=true;};
            pan.onDragEnd=[this]{if(!dragging)return;dragging=false;sendPan();};
            pan.onValueChange=[this]{if(!dragging)sendPan();};
            fader.onIntent=[this](FaderIntent i){
                if(!i.final)return;
                if(!submit||i.channel!=row.channel||
                   !submit(row.channel,Operation::faderDb,std::clamp(double(i.db),-60.,row.role=="GROUP"||row.role=="FX_RETURN"?12.:10.)))fader.cancelGesture();
            };
            mute.onClick=[this]{if(submit)submit(row.channel,Operation::mute,!row.mute);};
            solo.onClick=[this]{if(submit)submit(row.channel,Operation::solo,!row.solo);};
        }
        ~Strip()override{pan.setLookAndFeel(nullptr);}
        void cancelPreview(){
            dragging=false;fader.cancelGesture();pan.setValue(row.pan,juce::dontSendNotification);
        }
        void cancelPreviewFor(std::uint64_t id,Operation op){
            if(row.channel!=id)return;
            if(op==Operation::faderDb)fader.cancelGesture();
            else if(op==Operation::pan){dragging=false;pan.setValue(row.pan,juce::dontSendNotification);}
        }
        void bind(const RemoteMixerRow& next,const remote_deck::ReadbackGate& gate,
                  unsigned ordinal,bool online){
            const bool changedId=next.channel!=row.channel||session!=gate.session();
            if(changedId||!online)cancelPreview();
            const bool identity=changedId||next.name!=row.name||next.role!=row.role||ordinal!=index;
            row=next;session=gate.session();index=ordinal;
            const bool main=row.role=="MAIN";
            const bool ready=online&&row.known;
            details.setEnabled(ready);
            const bool panPending=gate.pendingFor(row.channel,Operation::pan);
            const bool faderPending=gate.pendingFor(row.channel,Operation::faderDb);
            const auto accent=channelIdentityFace(row.name,"",row.role,"",index).accent;
            FaderProjection p;
            p.channel=row.channel;p.db=row.faderDb;p.main=main;p.available=ready&&row.canFader&&gate.canWriteFor(row.channel,Operation::faderDb);
            p.authorized=online&&row.known&&row.canFader;p.inFlight=faderPending;
            p.readable=row.known;p.accent=accent;p.meterEpoch=online?session:0;
            const bool meter=online&&row.peakL.has_value()&&(!row.stereo||row.peakR.has_value());
            p.meterLeft=meter?*row.peakL:-60.f;
            p.meterRight=meter&&row.peakR?*row.peakR:-60.f;
            p.stereo=row.stereo;p.clip=meter&&row.clip;
            fader.setAccepted(p);
            if(!dragging&&!panPending)pan.setValue(row.pan,juce::dontSendNotification);
            pan.setEnabled(ready&&row.canPan&&!main&&gate.canWriteFor(row.channel,Operation::pan));
            mute.setAcceptedFace(row.mute?KeyFace::on:KeyFace::off);
            solo.setAcceptedFace(row.solo?KeyFace::on:KeyFace::off);
            mute.setIntentAvailable(ready&&row.canMute&&gate.canWriteFor(row.channel,Operation::mute));
            solo.setIntentAvailable(ready&&row.canSolo&&!main&&gate.canWriteFor(row.channel,Operation::solo));
            const auto note=gate.pendingForChannel(row.channel)?juce::String("Waiting / Menunggu"):
                !meter?juce::String("Meter unavailable"):juce::String("LEVEL");
            if(meterNote.getText()!=note)meterNote.setText(note,juce::dontSendNotification);
            if(identity)repaint();
        }
        void paint(juce::Graphics& g)override{
            art.drawConsoleChassis(g,getLocalBounds());
            const auto face=channelIdentityFace(row.name,"",row.role,"",index);
            paintChannelIdentityHeader(g,getLocalBounds().withHeight(27),face);
            paintChannelIdentityFooter(g,getLocalBounds().removeFromBottom(31),face,true);
            g.setColour(juce::Colour(0xffa9bdc5));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(10.f,true));
            g.drawText(row.role=="MAIN"?"MASTER":"PAN",6,30,getWidth()-12,15,juce::Justification::centred);
            art.drawSwitchSocket(g,{4,85,getWidth()-8,35});
        }
        void resized()override{
            auto r=getLocalBounds().reduced(4,0);
            r.removeFromTop(45);pan.setBounds(r.removeFromTop(40).reduced(12,0));
            auto keys=r.removeFromTop(35).reduced(5,0);
            mute.setBounds(keys.removeFromLeft(keys.getWidth()/2).reduced(2,0));
            solo.setBounds(keys.reduced(2,0));
            details.setBounds(r.removeFromTop(30).reduced(4,2));
            r.removeFromBottom(31);
            meterNote.setBounds(r.removeFromBottom(20));
            fader.setBounds(r);
        }
        std::function<bool(std::uint64_t,Operation,RemoteDeckValue)> submit;
        std::function<void(std::uint64_t)> onSelect;
    private:
        void sendPan(){
            if(!submit||!submit(row.channel,Operation::pan,pan.getValue()))
                pan.setValue(row.pan,juce::dontSendNotification);
        }
        const HardwareArtwork& art;
        NativeFaderPanel fader;
        PanLook panLook;
        juce::Slider pan;
        HardwareKey mute,solo;
        juce::TextButton details{"FX / Routing"};
        juce::Label meterNote;
        RemoteMixerRow row;
        std::uint64_t session=0;
        unsigned index=0;
        bool dragging=false;
    };
public:
    explicit NativeRemoteMixerDeck(const HardwareArtwork& a):art(a){
        setOpaque(true);setLookAndFeel(&look);
        for(auto* b:{&previous,&next,&end,&device,&roster}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
        panelDanger(end);
        device.onClick=[this]{if(onOpenDevice)onOpenDevice();};
        roster.onClick=[this]{if(onOpenRoster)onOpenRoster();};
        device.setTitle("Remote Audio I/O");roster.setTitle("Remote channel roster");
        previous.onClick=[this]{bank=bank>=capacity?bank-capacity:0;layoutBank();};
        next.onClick=[this]{if(bank+capacity<rows.size()){bank+=capacity;layoutBank();}};
        end.onClick=[this]{
            gate.retire();sessionActive=false;stopTimer();refresh();if(onStop)onStop();
        };
        setSize(940,590);
    }
    ~NativeRemoteMixerDeck()override{stopTimer();setLookAndFeel(nullptr);}
    // Window hide cancels previews, not the authenticated session.
    void reset(){for(auto& strip:strips)strip->cancelPreview();}
    void observe(RemoteMixerSnapshot snapshot){
        auto result=gate.observe(snapshot.session,snapshot.revision,snapshot.live);
        if(result==Readback::ignored)return;
        if(result==Readback::newSession){rows.clear();bank=0;reset();layoutBank();}
        if(!snapshot.live){stopTimer();notice="Disconnected / Terputus";refresh();return;}
        if(!valid(snapshot.rows)){
            gate.invalidate();stopTimer();notice="Waiting for valid mixer state";refresh();return;
        }
        std::uint64_t anchor=bank<rows.size()?rows[bank].channel:0;
        rows=std::move(snapshot.rows);
        bool vanished=false;
        for(const auto& pending:gate.entries())if(pending.ticket&&find(pending.channel)==rows.end()){
            auto id=pending.channel;gate.forgetMissingTarget(id);vanished=true;
        }
        if(vanished)notice="Channel changed; waiting for update";
        else if(!gate.waitingForReadback())notice.clear();
        if(!gate.pendingCount())stopTimer();
        auto at=find(anchor);
        bank=remote_deck::bankStart(at==rows.end()?bank:std::size_t(at-rows.begin()),rows.size(),capacity);
        layoutBank();
    }
    void ack(std::uint64_t ticket,bool accepted,std::uint64_t minimum=0){
        std::optional<remote_deck::Pending> target;
        for(const auto& p:gate.entries())if(p.ticket==ticket){target=p;break;}
        const auto receipt=gate.ack(ticket,accepted,minimum);
        if(receipt==Receipt::ignored)return;
        if(receipt==Receipt::rejected){notice="Change not accepted; updating";if(target)for(auto& strip:strips)strip->cancelPreviewFor(target->channel,target->operation);}
        if(!gate.pendingCount())stopTimer();
        refresh();
    }
    std::function<std::uint64_t(std::uint64_t,Operation,RemoteDeckValue)> onControl;
    std::function<void()> onStop,onOpenDevice,onOpenRoster;
    void setSessionActions(bool canDevice,bool canRoster){deviceAvailable=canDevice;rosterAvailable=canRoster;refresh();}
    void setSessionActive(bool active){sessionActive=active;if(!active){gate.retire();stopTimer();}refresh();}
    bool connectedSession()const{return sessionActive.value_or(gate.live());}
    std::function<void(std::uint64_t)> onSelectChannel;
    void paint(juce::Graphics& g)override{
        art.drawConsoleChassis(g,getLocalBounds());
        auto r=getLocalBounds();
        auto header=r.removeFromTop(44);
        g.setColour(juce::Colour(0xff0c171c));g.fillRect(header);
        g.setColour(connectedSession()?juce::Colour(0xff68e7aa):juce::Colour(0xffb7c0c4));
        g.fillEllipse(13.f,16.f,10.f,10.f);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));
        g.setColour(juce::Colour(0xffedf7fa));
        g.drawFittedText(connectedSession()?(gate.live()?"ArSonLink - Connected":"ArSonLink - Audio offline"):"ArSonLink - Offline",
                         30,0,std::max(0,getWidth()-316),44,juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true));
        g.setColour(juce::Colour(0xffbfced5));
        const auto bankText=rows.empty()?juce::String("No channels"):juce::String(int(bank+1))+"-"+
            juce::String(int(std::min(bank+capacity,rows.size())))+" / "+juce::String(int(rows.size()));
        g.drawText(bankText,48,44,std::max(0,getWidth()-96),32,juce::Justification::centred);
        auto footer=getLocalBounds().removeFromBottom(39).reduced(12,0);
        const auto message=notice.isNotEmpty()?notice:gate.pendingCount()?
            juce::String("Waiting for mixer confirmation / Menunggu mixer"):gate.waitingForReadback()&&gate.live()?
            juce::String("Updating mixer state / Memperbarui status"):juce::String("LAN preview - Mixer / FX / Routing");
        g.setColour(juce::Colour(gate.pendingCount()?0xfff6bf70:0xffbacbd4));
        g.drawFittedText(message,footer,juce::Justification::centred,2);
    }
    void resized()override{
        const auto oldCapacity=capacity;
        capacity=remote_deck::channelsPerBank(std::max(0,getWidth()-16));
        if(oldCapacity!=capacity)bank=remote_deck::bankStart(bank,rows.size(),capacity);
        end.setBounds(getWidth()-114,6,106,32);
        device.setBounds(getWidth()-202,6,82,32);
        roster.setBounds(getWidth()-290,6,82,32);
        previous.setBounds(8,45,36,30);next.setBounds(getWidth()-44,45,36,30);
        layoutBank();
    }
private:
    static bool valid(std::vector<RemoteMixerRow>& incoming){
        if(incoming.size()>1024)return false;
        std::set<std::uint64_t> ids;
        for(auto& row:incoming){
            if(!row.channel||!ids.insert(row.channel).second||!std::isfinite(row.faderDb)||
               row.faderDb<-60.f||row.faderDb>12.f||!std::isfinite(row.pan)||std::abs(row.pan)>1.f)return false;
            row.name=row.name.replaceCharacters("\r\n","  ").substring(0,64);
            row.role=row.role.replaceCharacters("\r\n","  ").substring(0,24);
            if(row.peakL&&!std::isfinite(*row.peakL))row.peakL.reset();
            if(row.peakR&&!std::isfinite(*row.peakR))row.peakR.reset();
        }
        return true;
    }
    std::vector<RemoteMixerRow>::iterator find(std::uint64_t id){return std::find_if(rows.begin(),rows.end(),[id](const auto& r){return r.channel==id;});}
    bool send(std::uint64_t id,Operation op,RemoteDeckValue value){
        if(!gate.canWriteFor(id,op)||!onControl)return false;
        auto row=find(id);
        if(row==rows.end()||!row->known)return false;
        const auto number=std::get_if<double>(&value);const auto flag=std::get_if<bool>(&value);
        const bool main=row->role=="MAIN";
        switch(op){
            case Operation::faderDb:if(!row->canFader||!number||!std::isfinite(*number)||*number< -60||*number>(row->role=="GROUP"||row->role=="FX_RETURN"?12.:10.)||std::abs(*number-row->faderDb)<.001)return false;break;
            case Operation::pan:if(main||!row->canPan||!number||!std::isfinite(*number)||std::abs(*number)>1||std::abs(*number-row->pan)<.001)return false;break;
            case Operation::mute:if(!row->canMute||!flag||*flag==row->mute)return false;break;
            case Operation::solo:if(main||!row->canSolo||!flag||*flag==row->solo)return false;break;
            default:return false;
        }
        const auto ticket=onControl(id,op,value); // asynchronous; ACK cannot arrive inline
        if(!gate.begin(ticket,id,op,std::uint64_t(juce::Time::getMillisecondCounterHiRes()))){
            notice="Mixer busy; try again";refresh();return false;
        }
        notice.clear();if(!isTimerRunning())startTimer(250);refresh();return true;
    }
    void timerCallback()override{
        const auto now=std::uint64_t(juce::Time::getMillisecondCounterHiRes());
        bool changed=false;
        for(const auto& p:gate.entries())if(p.ticket&&!p.acknowledged&&now-p.startedMs>=5000){
            auto target=p;if(gate.timeout(target.ticket)){
                for(auto& strip:strips)strip->cancelPreviewFor(target.channel,target.operation);changed=true;
            }
        }
        if(changed){notice="Waiting for mixer update; not retried";refresh();}
        if(!gate.pendingCount())stopTimer();
    }
    void layoutBank(){
        auto area=getLocalBounds().withTrimmedTop(78).withTrimmedBottom(39).reduced(8,0);
        const auto n=std::min(capacity,rows.size()-std::min(bank,rows.size()));
        while(strips.size()<n){
            auto s=std::make_unique<Strip>(art);
            s->submit=[this](auto id,auto op,auto value){return send(id,op,value);};
            s->onSelect=[this](auto id){if(gate.live()&&onSelectChannel)onSelectChannel(id);};
            addAndMakeVisible(*s);strips.push_back(std::move(s));
        }
        const int width=std::clamp(area.getWidth()/int(std::max<std::size_t>(1,capacity)),1,186);
        for(std::size_t i=0;i<strips.size();++i){
            if(i<n){strips[i]->setVisible(true);strips[i]->setBounds(area.getX()+int(i)*width,area.getY(),std::max(1,width-2),area.getHeight());}
            else{strips[i]->cancelPreview();strips[i]->setVisible(false);}
        }
        refresh();
    }
    void refresh(){
        for(std::size_t i=0;i<strips.size()&&bank+i<rows.size()&&i<capacity;++i)
            strips[i]->bind(rows[bank+i],gate,unsigned(bank+i+1),gate.live());
        previous.setEnabled(bank>0);
        next.setEnabled(bank+capacity<rows.size());
        end.setEnabled(connectedSession());
        device.setEnabled(connectedSession()&&deviceAvailable&&bool(onOpenDevice));
        roster.setEnabled(connectedSession()&&rosterAvailable&&bool(onOpenRoster));
        repaint(0,0,getWidth(),78);repaint(0,std::max(0,getHeight()-39),getWidth(),39);
    }
    const HardwareArtwork& art;
    NativePanelLook look;
    juce::TextButton previous{"<"},next{">"},end{"End / Stop"},device{"Audio I/O"},roster{"Channels"};
    std::optional<bool> sessionActive;
    bool deviceAvailable=false,rosterAvailable=false;
    remote_deck::ReadbackGate gate;
    std::vector<RemoteMixerRow> rows;
    std::vector<std::unique_ptr<Strip>> strips;
    std::size_t bank=0,capacity=1;
    juce::String notice;
};
} // namespace armix::native_mixer
