// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../remote/NativeRemoteHelpHost.h"
#include "NativeRemoteHelpPanel.h"
namespace armix::native_mixer {
// Actual owner bridge: one message-thread UI, one non-RT transport, one
// accepted mixer dispatcher. Full-mixer support and helper mirror are not
// yet admitted by this LAN development build.
class NativeRemoteHelpCoordinator final {
    using Phase=armix::remote::HelpPhase;
    using Scope=armix::remote::HelpScope;
    using LanPhase=armix::remote::LanPhase;
    using HelpSnapshot=armix::remote::HelpSnapshot;
public:
    NativeRemoteHelpCoordinator(juce::Component& mixer,const HardwareArtwork& art,
        armix::remote::NativeRemoteHelpHost::Snapshot snapshot,
        armix::remote::NativeRemoteHelpHost::Dispatch dispatch):
        host_(std::move(snapshot),std::move(dispatch)),ui_(mixer,art,true){
        ui_.ports.onStartInvite=[this]{start();};
        ui_.ports.onApprove=[this](Scope scope,std::uint64_t session,std::uint64_t revision){
            if(scope!=Scope::limitedTest||!current(session,revision)||face_.phase!=Phase::awaitingApproval)return;
            if(host_.approve()){face_.phase=Phase::connecting;face_.scope=Scope::limitedTest;publish();}
            else{detail_="Mixer belum siap. Coba lagi setelah audio tersambung.";publish();}
        };
        ui_.ports.onDecline=[this](std::uint64_t session,std::uint64_t revision){
            if(!current(session,revision)||face_.phase!=Phase::awaitingApproval)return;
            host_.decline();ending_=Phase::declined;transitionEnding();
        };
        ui_.ports.onStop=[this](auto ticket){
            if(ticket.session!=host_.generation()||armix::remote::terminal(face_.phase))return false;
            host_.stop();ending_=Phase::ended;transitionEnding();return true;
        };
        ui_.ports.onCopy=[this](std::uint64_t session,std::uint64_t revision,bool link){
            if(!link||!current(session,revision)||face_.phase!=Phase::inviting)return;
            armix::remote::LanInvite invite;
            if(host_.invite(invite)){
                juce::SystemClipboard::copyTextToClipboard(juce::String(invite.privateLink()));
                detail_="Undangan disalin. Kirim ke teman tepercaya.";publish();
            }
        };
        ui_.setAvailable(true);
    }
    ~NativeRemoteHelpCoordinator(){host_.stop();}
    auto& toolbar()noexcept{return ui_.toolbar();}
    void open(){ui_.open();}
    bool ack(const juce::var& a){return host_.acceptAck(a);}
    void localIntent(const juce::var& q){host_.noteLocalIntent(q);}
    void service(){
        if(!host_.generation()||armix::remote::terminal(face_.phase))return;
        if(face_.phase==Phase::ending){
            if(host_.done()){face_.phase=ending_;publish();}
            return;
        }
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
                    peer_=juce::String(host_.helperLabel());
                    if(peer_.isEmpty())peer_="Teman";
                    face_.phase=Phase::awaitingApproval;face_.peerLabelRevision=1;
                    inviteReady_=false;detail_.clear();publish();
                }
                break;
            case LanPhase::active:
                if(face_.phase==Phase::connecting){face_.phase=Phase::active;publish();}
                host_.pump();break;
            case LanPhase::ended:
            case LanPhase::failed:
                face_.phase=host_.phase()==LanPhase::ended?Phase::ended:Phase::failed;
                face_.scope=Scope::none;inviteReady_=false;
                detail_="Akses bantuan sudah berhenti.";publish();break;
        }
    }
private:
    bool current(std::uint64_t s,std::uint64_t r)const noexcept{return s==host_.generation()&&r==revision_;}
    void transitionEnding(){face_.phase=Phase::ending;face_.scope=Scope::none;inviteReady_=false;publish();}
    void start(){
        if(!host_.done())return;
        // Explicit local action only, never wildcard bind. Use the OS local
        // IPv4; if absent, permit same-PC loopback for development only.
        auto address=juce::IPAddress::getLocalAddress(false).toString().toStdString();
        if(!armix::remote::privateIpv4(address))address="127.0.0.1";
        if(!host_.begin(address))return;
        face_={Phase::inviting,Scope::none,0,1};revision_=1;
        peer_.clear();phrase_.clear();inviteReady_=false;ending_=Phase::ended;
        detail_=address.starts_with("127.")?"Uji pada komputer ini saja.":"Menyiapkan undangan jaringan lokal.";
        ui_.begin({host_.generation(),revision_,face_},data(),NativeRemoteHelpPresentation::Side::owner);
    }
    RemoteHelpViewData data()const{
        RemoteHelpViewData d;d.peerLabel=peer_;d.verificationPhrase=phrase_;d.detail=detail_;
        d.inviteReady=inviteReady_;return d;
    }
    void publish(){
        ++face_.detailRevision;++revision_;
        ui_.observe({host_.generation(),revision_,face_},data());
    }
    armix::remote::NativeRemoteHelpHost host_;
    NativeRemoteHelpPresentation ui_;
    armix::remote::HelpFace face_{};
    std::uint64_t revision_=0;
    Phase ending_=Phase::ended;
    juce::String peer_,phrase_,detail_;
    bool inviteReady_=false;
};
} // namespace armix::native_mixer
