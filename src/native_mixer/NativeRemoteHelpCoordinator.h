// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../remote/NativeRemoteHelpHost.h"
#include "../remote/NativeRemoteHelper.h"
#include "NativeRemoteHelpPanel.h"
#include "NativeRemoteMixerDeck.h"
namespace armix::native_mixer {
// One message-thread owner coordinator, one authenticated transport per
// session, actual canonical dispatch. Closing any modeless view never ends
// authorization or changes audio; explicit Stop ends access immediately.
class NativeRemoteHelpCoordinator final {
    using Phase=armix::remote::HelpPhase;
    using Scope=armix::remote::HelpScope;
    using LanPhase=armix::remote::LanPhase;
    using HelperPhase=armix::remote::HelperPhase;
    using Side=NativeRemoteHelpPresentation::Side;
    using DeckWindow=NativeAuxiliaryWindow<NativeRemoteMixerDeck>;
public:
    NativeRemoteHelpCoordinator(juce::Component& mixer,const HardwareArtwork& art,
        armix::remote::NativeRemoteHelpHost::Snapshot snapshot,
        armix::remote::NativeRemoteHelpHost::Dispatch dispatch,
        armix::remote::NativeRemoteHelpHost::LocalOwns owns={}):
        mixer_(mixer),art_(art),host_(std::move(snapshot),std::move(dispatch),std::move(owns)),ui_(mixer,art,true){
        ui_.ports.onStartInvite=[this]{start();};
        ui_.ports.onJoin=[this](juce::String invite,juce::String name){join(invite,name);};
        ui_.ports.onApprove=[this](Scope scope,std::uint64_t session,std::uint64_t revision){
            if(side_!=Side::owner||scope!=Scope::limitedTest||!current(session,revision)||face_.phase!=Phase::awaitingApproval)return;
            if(host_.approve()){face_.phase=Phase::connecting;face_.scope=Scope::limitedTest;publish();}
            else{detail_="Mixer belum siap. Coba lagi setelah audio tersambung.";publish();}
        };
        ui_.ports.onDecline=[this](std::uint64_t session,std::uint64_t revision){
            if(side_!=Side::owner||!current(session,revision)||face_.phase!=Phase::awaitingApproval)return;
            host_.decline();ending_=Phase::declined;transitionEnding();
        };
        ui_.ports.onStop=[this](auto ticket){
            if(ticket.session!=session_||armix::remote::terminal(face_.phase))return false;
            stop();return true;
        };
        ui_.ports.onCopy=[this](std::uint64_t session,std::uint64_t revision,bool link){
            if(side_!=Side::owner||!link||!current(session,revision)||face_.phase!=Phase::inviting)return;
            armix::remote::LanInvite invite;
            if(host_.invite(invite)){
                juce::SystemClipboard::copyTextToClipboard(juce::String(invite.privateLink()));
                detail_="Undangan disalin. Kirim ke teman tepercaya.";publish();
            }
        };
        ui_.ports.onOpenMirror=[this](std::uint64_t s,std::uint64_t r){
            if(current(s,r)&&side_==Side::helper&&face_.phase==Phase::active&&mirrorReady_)openDeck();
        };
        ui_.setAvailable(true);
    }
    ~NativeRemoteHelpCoordinator(){host_.stop();if(client_)client_->stop();deck_.reset();}
    auto& toolbar()noexcept{return ui_.toolbar();}
    void open(){ui_.open();}
    bool ack(const juce::var& a){return host_.acceptAck(a);}
    void localIntent(const juce::var& q){host_.noteLocalIntent(q);}
    void service(bool controlDispatch){
        // Presentation and helper networking do not depend on the local
        // audio device. Only the owner mutation pass follows local recovery.
        if(controlDispatch){
            if(side_==Side::owner&&face_.phase==Phase::active)host_.pump();
            return;
        }
        if(!session_||armix::remote::terminal(face_.phase))return;
        if(face_.phase==Phase::ending){
            if(side_==Side::owner?host_.done():!client_||client_->done()){
                face_.phase=ending_;publish();
            }
            return;
        }
        if(side_==Side::helper){serviceHelper();return;}
        // Transport phase changes come from the local worker; visible state
        // revisions change only when data materially changes. No heartbeat repaint.
        switch(host_.phase()){
            case LanPhase::starting:break;
            case LanPhase::inviting:{
                armix::remote::LanInvite invite;
                if(!inviteReady_&&host_.invite(invite)){
                    inviteReady_=true;
                    phrase_=juce::String::fromUTF8(invite.pin.data()+56,8);
                    detail_="Kirim undangan ke perangkat pada jaringan yang sama.";
                    publish();
                }
                break;
            }
            case LanPhase::awaitingConsent:
                if(face_.phase==Phase::inviting){
                    peer_=juce::String(host_.helperLabel());if(peer_.isEmpty())peer_="Teman";
                    face_.phase=Phase::awaitingApproval;face_.peerLabelRevision=1;
                    inviteReady_=false;detail_.clear();publish();
                }
                break;
            case LanPhase::active:
                if(face_.phase==Phase::connecting){face_.phase=Phase::active;publish();}
                break;
            case LanPhase::ended:
            case LanPhase::failed:
                face_.phase=host_.phase()==LanPhase::ended?Phase::ended:Phase::failed;
                face_.scope=Scope::none;inviteReady_=false;
                detail_="Akses bantuan sudah berhenti.";publish();break;
        }
    }
private:
    bool current(std::uint64_t s,std::uint64_t r)const noexcept{return s==session_&&r==revision_;}
    bool canStart()const noexcept{
        return session_!=UINT64_MAX&&(!session_||armix::remote::terminal(face_.phase))&&host_.done()&&(!client_||client_->done());
    }
    void prepare(Side side){
        // New session is the only point a prior deck/command counter is retired.
        deck_.reset();client_.reset();side_=side;++session_;revision_=1;
        face_={Phase::inviting,Scope::none,0,1};peer_.clear();phrase_.clear();detail_.clear();
        inviteReady_=mirrorReady_=mirrorLive_=false;ending_=Phase::ended;lastDeckRevision_=0;
    }
    void transitionEnding(){
        face_.phase=Phase::ending;face_.scope=Scope::none;inviteReady_=mirrorReady_=false;
        if(deck_&&client_)if(const auto v=client_->readback())publishDeck(*v);
        publish();
    }
    void stop(){
        if(side_==Side::owner)host_.stop();else if(client_)client_->stop();
        ending_=Phase::ended;transitionEnding();
    }
    void start(){
        if(!canStart())return;
        auto address=juce::IPAddress::getLocalAddress(false).toString().toStdString();
        if(!armix::remote::privateIpv4(address))address="127.0.0.1";
        if(!host_.begin(address))return;
        prepare(Side::owner);
        detail_=address.starts_with("127.")?"Uji pada komputer ini saja.":"Menyiapkan undangan jaringan lokal.";
        ui_.begin({session_,revision_,face_},data(),side_);
    }
    void join(const juce::String& link,const juce::String& name){
        if(!canStart())return;
        const auto invite=armix::remote::LanInvite::parsePrivateLink(link.toStdString());
        prepare(Side::helper);
        peer_="Pemilik mixer";face_.peerLabelRevision=1;
        detail_="Menyambungkan ke mixer teman.";
        if(invite){
            phrase_=juce::String::fromUTF8(invite->pin.data()+56,8);
            client_=armix::remote::NativeRemoteHelper::start(*invite,name.toStdString());
        }
        ui_.begin({session_,revision_,face_},data(),side_);
        if(!client_){face_.phase=Phase::failed;detail_="Undangan tidak valid. Minta undangan baru.";publish();}
    }
    void serviceHelper(){
        if(!client_)return;
        switch(client_->phase()){
            case HelperPhase::connecting:return;
            case HelperPhase::awaitingApproval:
                if(face_.phase==Phase::inviting){
                    face_.phase=Phase::awaitingApproval;
                    detail_="Tunggu teman menyetujui undangan.";publish();
                }
                return;
            case HelperPhase::active:{
                const auto view=client_->readback();
                const bool ready=view&&!view->rows.empty(); // actual owner rows, may be read-only
                const bool live=view&&view->live;
                if(face_.phase!=Phase::active||mirrorReady_!=ready||mirrorLive_!=live){
                    face_.phase=Phase::active;face_.scope=Scope::limitedTest;mirrorReady_=ready;mirrorLive_=live;
                    detail_=live?"Mixer teman tersedia.":view?"Mixer teman belum siap. Tunggu sebentar.":"Mengambil pengaturan mixer teman.";publish();
                }
                // ACK precedes later accepted readback; bounded drain, never
                // redraw per network heartbeat or call a GUI from the worker.
                armix::remote::HelperAck a;
                for(unsigned i=0;i<32&&client_->takeAck(a);++i)if(deck_)deck_->panel.ack(a.ticket,a.accepted,a.minReadbackRevision);
                if(view&&deck_&&deck_->ready()&&lastDeckRevision_!=view->revision)publishDeck(*view);
                return;
            }
            case HelperPhase::ended:
            case HelperPhase::failed:
                face_.phase=client_->phase()==HelperPhase::ended?Phase::ended:Phase::failed;
                face_.scope=Scope::none;mirrorReady_=false;
                detail_=client_->incompatible()?"Gunakan versi ArSonMix yang sama di kedua perangkat.":"Koneksi berakhir. Minta undangan baru untuk menyambung lagi.";
                if(deck_&&client_)if(const auto v=client_->readback())publishDeck(*v);
                publish();return;
        }
    }
    void openDeck(){
        if(!client_||!client_->readback())return;
        auto* parent=mixer_.getTopLevelComponent();if(!parent||!parent->getPeer())return;
        if(!deck_){
            deck_=std::make_unique<DeckWindow>(*parent,"ArSonLink Mixer",920,620,art_);
            deck_->panel.onControl=[this](std::uint64_t id,armix::remote::Operation op,std::variant<double,bool> value){
                return client_&&face_.phase==Phase::active?client_->submit(id,op,value):0;
            };
            deck_->panel.onStop=[this]{if(side_==Side::helper&&face_.phase==Phase::active)stop();};
        }
        if(const auto v=client_->readback())publishDeck(*v);
        (void)deck_->present();
    }
    void publishDeck(const armix::remote::HelperReadback& view){
        if(!deck_)return;
        RemoteMixerSnapshot s;s.session=session_;
        s.revision=face_.phase==Phase::active?view.revision:std::max(view.revision,lastDeckRevision_)+1;
        s.live=view.live&&face_.phase==Phase::active;
        s.rows.reserve(view.rows.size());
        for(const auto& in:view.rows){
            RemoteMixerRow row;row.channel=in.channel;row.name=in.name;row.role=in.role;
            row.faderDb=in.faderDb;row.pan=in.pan;row.mute=in.mute;row.solo=in.solo;row.known=in.known;
            row.stereo=in.stereo;row.peakL=in.peakL;row.peakR=in.peakR;row.clip=in.clip;
            row.canFader=in.permitted[0];row.canPan=in.permitted[1];row.canMute=in.permitted[2];row.canSolo=in.permitted[3];
            s.rows.push_back(std::move(row));
        }
        deck_->panel.observe(std::move(s));lastDeckRevision_=view.revision;
    }
    RemoteHelpViewData data()const{
        RemoteHelpViewData d;d.peerLabel=peer_;d.verificationPhrase=phrase_;d.detail=detail_;
        d.inviteReady=inviteReady_;d.mirrorReady=mirrorReady_;return d;
    }
    void publish(){++face_.detailRevision;++revision_;ui_.observe({session_,revision_,face_},data());}
    juce::Component& mixer_;const HardwareArtwork& art_;
    armix::remote::NativeRemoteHelpHost host_;
    NativeRemoteHelpPresentation ui_;
    std::shared_ptr<armix::remote::NativeRemoteHelper> client_;
    std::unique_ptr<DeckWindow> deck_;
    armix::remote::HelpFace face_{};
    std::uint64_t session_=0,revision_=0,lastDeckRevision_=0;
    Side side_=Side::owner;
    Phase ending_=Phase::ended;
    juce::String peer_,phrase_,detail_;
    bool inviteReady_=false,mirrorReady_=false,mirrorLive_=false;
};
} // namespace armix::native_mixer
