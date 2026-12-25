// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../remote/NativeRemoteHelpHost.h"
#include "../remote/NativeRemoteHelper.h"
#include "NativeRemoteHelpPanel.h"
#include "NativeRemoteInviteQr.h"
#include "NativeRemoteFullMixerWindow.h"
#include "NativeRemoteMixerDetail.h"
#include "NativeRemoteFxParameters.h"
#include "NativeRemoteDevicePanel.h"
#include "NativeRemoteRosterPanel.h"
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
    using DeckWindow=NativeRemoteFullMixerWindow;
    using DetailWindow=NativeAuxiliaryWindow<NativeRemoteMixerDetail>;
    using ParamWindow=NativeAuxiliaryWindow<NativeRemoteFxParameters>;
    using DeviceWindow=NativeAuxiliaryWindow<NativeRemoteDevicePanel>;
    using RosterWindow=NativeAuxiliaryWindow<NativeRemoteRosterPanel>;
public:
    NativeRemoteHelpCoordinator(juce::Component& mixer,const HardwareArtwork& art,
        armix::remote::NativeRemoteHelpHost::Snapshot snapshot,
        armix::remote::NativeRemoteHelpHost::Dispatch dispatch,
        armix::remote::NativeRemoteHelpHost::LocalOwns owns={},
        armix::remote::NativeRemoteEditGateway::Catalog catalog={},
        armix::remote::NativeRemoteEditGateway::LocalOwns detailOwns={},
        armix::remote::NativeRemoteParamGateway::Read paramRead={},armix::remote::NativeRemoteParamGateway::Write paramWrite={},
        armix::remote::NativeRemoteRosterGateway::LocalOwns rosterOwns={},
        armix::remote::NativeRemoteDeviceGateway::Inventory deviceInventory={},armix::remote::NativeRemoteDeviceGateway::Build deviceBuild={},
        armix::remote::NativeRemoteDeviceGateway::Apply deviceApply={},armix::remote::NativeRemoteDeviceGateway::Cancel deviceCancel={},
        armix::remote::NativeRemoteDeviceGateway::LocalOwns deviceOwns={}):
        mixer_(mixer),art_(art),host_(std::move(snapshot),std::move(dispatch),std::move(owns),std::move(catalog),std::move(detailOwns),std::move(paramRead),std::move(paramWrite),std::move(rosterOwns),std::move(deviceInventory),std::move(deviceBuild),std::move(deviceApply),std::move(deviceCancel),std::move(deviceOwns)),ui_(mixer,art,true){
        ui_.ports.onStartInvite=[this]{start();};
        ui_.ports.onEditPassword=[this](juce::String password){editPassword(std::move(password));};
        ui_.ports.onRegeneratePassword=[this]{editPassword({});};
        ui_.ports.onStartPhone=[this]{startPhone();};
        ui_.onPhoneContext=[this]{
            refreshPhoneAvailability();
            if(unusedSupportInvitation()&&host_.stopIfUnused()){pendingAction_=PendingAction::none;pendingPassword_.clear();pendingPort_=0;stopForPending();}
            else if(pendingAction_==PendingAction::rotateSupport||pendingAction_==PendingAction::startSupport){pendingAction_=PendingAction::none;pendingPassword_.clear();pendingPort_=0;}
        };
        ui_.onHelpContext=[this]{ensureSupportInvitation();};
        ui_.ports.onJoin=[this](juce::String id,juce::String password){join(id,password);};
        ui_.ports.onApprove=[this](Scope scope,std::uint64_t session,std::uint64_t revision){
            if(side_!=Side::owner||scope!=Scope::limitedTest||!current(session,revision)||face_.phase!=Phase::awaitingApproval)return;
            if(host_.approve(true)){face_.phase=Phase::connecting;face_.scope=Scope::limitedTest;publish();}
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
            if(phoneSession_||pendingAction_!=PendingAction::none||side_!=Side::owner||!link||!current(session,revision)||face_.phase!=Phase::inviting)return;
            armix::remote::LanInvite invite;
            if(host_.invite(invite)){
                const auto id=juce::String(invite.sessionId()),password=juce::String(invite.password());
                if(id.isEmpty()||password.isEmpty())return;
                juce::SystemClipboard::copyTextToClipboard("ID: "+id+"\nPassword: "+password);
                detail_="ID dan password disalin. Kirim ke teman tepercaya.";publish();
            }
        };
        ui_.ports.onOpenMirror=[this](std::uint64_t s,std::uint64_t r){
            if(current(s,r)&&side_==Side::helper&&face_.phase==Phase::active&&mirrorReady_)openDeck();
        };
        ui_.onCloseWorkspace=[this]{if(onCloseWorkspace)onCloseWorkspace();};
        ui_.setAvailable(true);
    }
    ~NativeRemoteHelpCoordinator(){host_.stop();if(client_)client_->stop();deviceWindow_.reset();rosterWindow_.reset();paramWindow_.reset();detailWindow_.reset();deck_.reset();}
    void setPluginScan(std::function<bool()> start){host_.setPluginScan(std::move(start));}
    auto& toolbar()noexcept{return ui_.toolbar();}
    juce::Component& workspace()noexcept{return ui_;}
    std::function<void()> onCloseWorkspace;
    std::function<void(bool)> onSessionActivity;
    void open(){ui_.open();refreshPhoneAvailability();if(!ui_.phoneMode())ensureSupportInvitation();}
    void close(){ui_.close();}
    void refreshOppositeSkin(){if(deck_)deck_->useOppositeSkin(art_);}
    bool ack(const juce::var& a){return host_.acceptAck(a);}
    void setBrowserTransport(armix::remote::NativeRemoteBrowserTransport::Read read,armix::remote::NativeRemoteBrowserTransport::Start start){
        host_.setBrowserTransport(std::move(read),std::move(start));
    }
    void localIntent(const juce::var& q){host_.noteLocalIntent(q);}
    void setDlmsControl(armix::remote::DlmsGateway::Read read,armix::remote::DlmsGateway::Write write){
        host_.setDlmsControl(std::move(read),std::move(write));
    }
    void setPlayerTransport(armix::remote::PlayerTransportGateway::Read read,armix::remote::PlayerTransportGateway::Dispatch dispatch){
        host_.setPlayerTransport(std::move(read),std::move(dispatch));
    }
    void localPlayerIntent(){host_.noteLocalPlayerIntent();}
    void setRecordTransport(armix::remote::RecordGateway::Read read,armix::remote::RecordGateway::Dispatch dispatch,armix::remote::RecordGateway::Cancel cancel){
        host_.setRecordTransport(std::move(read),std::move(dispatch),std::move(cancel));
    }
    void setSceneTransport(armix::remote::NativeRemoteSceneGateway::Read read,armix::remote::NativeRemoteSceneGateway::Dispatch dispatch){
        host_.setSceneTransport(std::move(read),std::move(dispatch));
    }
    void localSceneIntent(){host_.noteLocalSceneIntent();}
    bool acceptSceneReceipt(const juce::String& event,const juce::var& ack){return host_.acceptSceneReceipt(event,ack);}

    bool ownsDeviceRequest(const juce::String& id)const{return host_.ownsDeviceRequest(id);}
    bool ownsBusRequest(const juce::String& id)const{return host_.ownsBusRequest(id);}
    void localDeviceIntent(const juce::String& id){host_.localDeviceIntent(id);}
    void service(bool controlDispatch){
        // Presentation and helper networking do not depend on the local
        // audio device. Only the owner mutation pass follows local recovery.
        if(controlDispatch){
            if(side_==Side::owner&&face_.phase==Phase::active)host_.pump();
            return;
        }
        if(!session_||armix::remote::terminal(face_.phase)){
            servicePending();return;
        }
        if(face_.phase==Phase::ending){
            if(side_==Side::owner?host_.done():!client_||client_->done()){
                face_.phase=ending_;publish();servicePending();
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
                    if(phoneSession_){
                        phoneQr_=makeRemoteInviteQr(juce::String(invite.phoneLink()));
                        if(!phoneQr_.isValid()){stop();return;}
                        detail_="Pindai QR dengan ArSon remote di HP.";
                    }else{
                        supportId_=juce::String(invite.sessionId());
                        supportPassword_=juce::String(invite.password());
                        detail_="Kirim ID dan password ke teman pada jaringan yang sama.";
                    }
                    phrase_.clear();
                    publish();
                }
                break;
            }
            case LanPhase::awaitingConsent:
                if(face_.phase==Phase::inviting){
                    peer_=juce::String(host_.helperLabel());if(peer_.isEmpty())peer_="Teman";
                    face_.phase=Phase::awaitingApproval;face_.peerLabelRevision=1;
                    inviteReady_=false;supportId_.clear();supportPassword_.clear();phoneQr_={};detail_.clear();publish();
                }
                break;
            case LanPhase::active:
                if(face_.phase==Phase::connecting){face_.phase=Phase::active;publish();}
                break;
            case LanPhase::ended:
            case LanPhase::failed:
                // Unused invitations refresh only while the Help workspace
                // is actually open; explicit Stop and active sessions do not.
                if(host_.phase()==LanPhase::ended&&face_.phase==Phase::inviting&&!phoneSession_&&
                   ui_.isShowing()&&!ui_.phoneMode()&&pendingAction_==PendingAction::none){
                    if(auto old=armix::remote::LanInvite::parseShortSupportCredentials(supportId_.toStdString(),supportPassword_.toStdString()))
                        pendingPort_=old->port;
                    pendingAction_=PendingAction::startSupport;
                }
                face_.phase=host_.phase()==LanPhase::ended?Phase::ended:Phase::failed;
                face_.scope=Scope::none;inviteReady_=false;supportId_.clear();supportPassword_.clear();phoneQr_={};
                detail_="Akses bantuan sudah berhenti.";publish();break;
        }
    }
private:
    enum class PendingAction { none, startSupport, rotateSupport, joinSupport };
    bool unusedSupportInvitation()const noexcept{
        return !phoneSession_&&side_==Side::owner&&face_.phase==Phase::inviting&&
            (host_.phase()==LanPhase::starting||host_.phase()==LanPhase::inviting);
    }
    bool unusedPhoneInvitation()const noexcept{
        return phoneSession_&&side_==Side::owner&&face_.phase==Phase::inviting&&
            (host_.phase()==LanPhase::starting||host_.phase()==LanPhase::inviting);
    }
    void ensureSupportInvitation(){
        if(canStart()){start();return;}
        if(unusedPhoneInvitation()){
            if(!host_.stopIfUnused())return;
            pendingAction_=PendingAction::startSupport;stopForPending();
        }else if(face_.phase==Phase::ending&&side_==Side::owner&&pendingAction_==PendingAction::none){
            pendingAction_=PendingAction::startSupport;
        }
    }
    void stopForPending(){
        ending_=Phase::ended;transitionEnding();
    }
    void servicePending(){
        if(pendingAction_==PendingAction::none||!canStart())return;
        const auto action=std::exchange(pendingAction_,PendingAction::none);
        if(action==PendingAction::joinSupport){
            auto invite=std::exchange(pendingJoin_,std::nullopt);
            if(invite)joinResolved(std::move(*invite));
        }else{
            auto password=std::exchange(pendingPassword_,juce::String{});
            const auto port=std::exchange(pendingPort_,std::uint16_t{});
            startWithPassword(std::move(password),port);
        }
    }
    void editPassword(juce::String password){
        if(!unusedSupportInvitation()||!inviteReady_||pendingAction_!=PendingAction::none)return;
        if(password.isNotEmpty()&&!armix::remote::LanInvite::validShortPassword(password.toStdString())){detail_="Password harus berisi 6 sampai 8 angka.";publish();return;}
        armix::remote::LanInvite old;
        if(!host_.invite(old)||!host_.stopIfUnused()){publish();return;}
        pendingPort_=old.port;
        pendingPassword_=std::move(password);pendingAction_=PendingAction::rotateSupport;
        stopForPending();
    }
    bool current(std::uint64_t s,std::uint64_t r)const noexcept{return s==session_&&r==revision_;}
    bool canStart()const noexcept{
        return session_!=UINT64_MAX&&(!session_||armix::remote::terminal(face_.phase))&&host_.done()&&(!client_||client_->done());
    }
    void prepare(Side side,bool phone=false){
        // New session is the only point a prior deck/command counter is retired.
        deviceWindow_.reset();rosterWindow_.reset();lastDeviceRevision_=lastRosterRevision_=0;
        paramWindow_.reset();selectedParam_={};lastParamRevision_=0;
        detailWindow_.reset();selectedDetail_=lastDetailRevision_=0;ui_.showDeck(nullptr);deck_.reset();client_.reset();side_=side;++session_;revision_=1;
        phoneSession_=phone;
        face_={Phase::inviting,Scope::none,0,1};peer_.clear();remoteIdentity_.clear();phrase_.clear();detail_.clear();
        inviteReady_=mirrorReady_=mirrorLive_=mirrorDataAvailable_=false;supportId_.clear();supportPassword_.clear();phoneQr_={};ending_=Phase::ended;
    }
    void transitionEnding(){
        face_.phase=Phase::ending;face_.scope=Scope::none;inviteReady_=mirrorReady_=false;
        supportId_.clear();supportPassword_.clear();phoneQr_={};ui_.showDeck(nullptr);
        if(deck_)deck_->setSessionActive(false);
        disableDetail();disableParam();disableAux();
        publish();
    }
    void stop(){
        pendingAction_=PendingAction::none;pendingPassword_.clear();pendingJoin_.reset();pendingPort_=0;
        if(side_==Side::owner)host_.stop();else if(client_)client_->stop();
        ending_=Phase::ended;transitionEnding();
    }
    static std::string phoneAddress(){
        auto address=juce::IPAddress::getLocalAddress(false).toString().toStdString();
        if(!armix::remote::privateIpv4(address)||address.starts_with("127."))return {};
        return address;
    }
    void refreshPhoneAvailability(){
        phoneAvailable_=!phoneAddress().empty();
        ui_.setPhoneAvailable(phoneAvailable_);
    }
    void startPhone(){
        if(!canStart())return;
        auto address=phoneAddress();
        phoneAvailable_=!address.empty();ui_.setPhoneAvailable(phoneAvailable_);
        if(!phoneAvailable_||!host_.beginPhone(std::move(address)))return;
        prepare(Side::owner,true);
        detail_="Menyiapkan pairing HP pada Wi-Fi lokal.";
        ui_.begin({session_,revision_,face_},data(),side_);
    }
    void start(){startWithPassword({});}
    void startWithPassword(juce::String password,std::uint16_t preferredPort=0){
        if(!canStart())return;
        auto address=juce::IPAddress::getLocalAddress(false).toString().toStdString();
        if(!armix::remote::privateIpv4(address))address="127.0.0.1";
        if(!host_.beginShortSupport(address,password.toStdString(),preferredPort))return;
        prepare(Side::owner);
        detail_=address.starts_with("127.")?"Uji pada komputer ini saja.":"Menyiapkan undangan jaringan lokal.";
        ui_.begin({session_,revision_,face_},data(),side_);
    }
    void join(const juce::String& id,const juce::String& password){
        const auto invite=armix::remote::LanInvite::parseShortSupportCredentials(id.toStdString(),password.toStdString());
        if(!invite){detail_="Periksa ID dan password teman.";publish();return;}
        if(canStart()){joinResolved(*invite);return;}
        if(unusedSupportInvitation()){
            if(!host_.stopIfUnused())return;
            pendingJoin_=*invite;pendingAction_=PendingAction::joinSupport;stopForPending();
        }
    }
    void joinResolved(armix::remote::LanInvite invite){
        if(!canStart())return;
        prepare(Side::helper);
        remoteIdentity_=juce::String(invite.sessionId());
        peer_="Pemilik mixer";face_.peerLabelRevision=1;
        detail_="Menyambungkan ke mixer teman.";
        client_=armix::remote::NativeRemoteHelper::start(std::move(invite),"Teman ArSonMix");
        ui_.begin({session_,revision_,face_},data(),side_);
        if(!client_){face_.phase=Phase::failed;detail_="Undangan tidak valid. Periksa ID dan password.";publish();}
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
                client_->selectNativeSnapshot(true);
                const auto view=client_->nativeSnapshot();
                const bool ready=true; // authenticated support, independent of audio readiness
                const bool live=view&&view->live;
                const bool hasData=view&&view->data.isObject();
                if(face_.phase!=Phase::active||mirrorReady_!=ready||mirrorLive_!=live||mirrorDataAvailable_!=hasData){
                    face_.phase=Phase::active;face_.scope=Scope::limitedTest;mirrorReady_=ready;mirrorLive_=live;mirrorDataAvailable_=hasData;
                    detail_=live?"Mixer teman tersedia.":view&&view->data.isObject()?"Mixer tersedia. Audio dapat disiapkan dari Audio I/O.":"Mengambil pengaturan mixer teman.";publish();
                }
                // Open once when the authenticated session starts. Later
                // snapshots never steal focus or reopen a window the helper hid.
                if(!deck_)openDeck();
                // ACK precedes later accepted readback; bounded drain, never
                // redraw per network heartbeat or call a GUI from the worker.
                armix::remote::HelperAck a;
                for(unsigned i=0;i<32&&client_->takeAck(a);++i)if(deck_)deck_->acceptScalarAck(a);
                if(deck_){deck_->setSessionActive(true,client_->deviceAvailable(),client_->rosterAvailable());deck_->observe(view);}
                armix::remote::HelperDetailAck detailAck;
                for(unsigned i=0;i<16&&client_->takeDetailAck(detailAck);++i){
                    if(deck_)deck_->acceptDetailAck(detailAck);
                    if(detailWindow_)detailWindow_->panel.ack(detailAck.ticket,detailAck.accepted,detailAck.minReadbackRevision);
                }
                if(detailWindow_&&detailWindow_->ready()){
                    if(const auto d=client_->detail();d&&d->channel==selectedDetail_&&d->revision!=lastDetailRevision_)publishDetail(*d);
                }
                armix::remote::HelperDetailAck paramAck;
                for(unsigned i=0;i<16&&client_->takeParamAck(paramAck);++i)
                    if(paramWindow_)paramWindow_->panel.ack(paramAck.ticket,paramAck.accepted,paramAck.minReadbackRevision);
                if(paramWindow_&&paramWindow_->ready()){
                    if(const auto v=client_->paramView();v&&armix::remote::sameParameterSelection(v->selection,selectedParam_)&&
                       v->revision!=lastParamRevision_)publishParam(*v);
                }
                armix::remote::HelperDetailAck auxAck;
                for(unsigned i=0;i<16&&client_->takeRosterAck(auxAck);++i){
                    if(deck_)deck_->acceptRosterAck(auxAck);
                    if(rosterWindow_)rosterWindow_->panel.ack(auxAck.ticket,auxAck.accepted,auxAck.minReadbackRevision);
                }
                for(unsigned i=0;i<16&&client_->takeDeviceAck(auxAck);++i)
                    if(deviceWindow_)deviceWindow_->panel.ack(auxAck.ticket,auxAck.accepted,auxAck.minReadbackRevision);
                if(rosterWindow_&&rosterWindow_->ready())if(auto v=client_->rosterView();v&&v->revision!=lastRosterRevision_)publishRoster(*v);
                if(deviceWindow_&&deviceWindow_->ready())if(auto v=client_->deviceView();v&&v->revision!=lastDeviceRevision_)publishDevice(*v);
                if(deck_)deck_->service();
                return;
            }
            case HelperPhase::ended:
            case HelperPhase::failed:
                face_.phase=client_->phase()==HelperPhase::ended?Phase::ended:Phase::failed;
                face_.scope=Scope::none;mirrorReady_=false;
                detail_=client_->incompatible()?"Gunakan versi ArSonMix yang sama di kedua perangkat.":"Koneksi berakhir. Minta undangan baru untuk menyambung lagi.";
                if(deck_)deck_->setSessionActive(false);
                disableDetail();disableParam();disableAux();publish();return;
        }
    }
    void openDeck(){
        if(!client_||face_.phase!=Phase::active)return;
        if(!deck_){
            deck_=std::make_unique<DeckWindow>(client_,remoteIdentity_.isNotEmpty()?remoteIdentity_:peer_,!art_.silverSkin());
            deck_->onStop()=[this]{if(side_==Side::helper&&face_.phase==Phase::active)stop();};
            deck_->onOpenDevice()=[this]{openDevice();};
            deck_->onOpenRoster()=[this]{openRoster();};
            deck_->onOpenFx()=[this](auto channel,auto instance,auto catalog){
                openParam(channel,instance,catalog);
                return paramWindow_&&paramWindow_->ready()&&selectedParam_.valid();
            };
        }
        deck_->setSessionActive(true,client_->deviceAvailable(),client_->rosterAvailable());
        deck_->observe(client_->nativeSnapshot());deck_->present();
    }
    void openDetail(std::uint64_t channel){
        if(!client_||side_!=Side::helper||face_.phase!=Phase::active||!channel)return;
        auto* parent=deck_&&deck_->isShowing()?static_cast<juce::Component*>(deck_.get()):mixer_.getTopLevelComponent();if(!parent||!parent->getPeer())return;
        if(!detailWindow_){
            detailWindow_=std::make_unique<DetailWindow>(*parent,"ArSonLink FX & Routing",448,548,art_);
            detailWindow_->panel.onControl=[this](const RemoteMixerDetailCommand& command){
                if(!client_||face_.phase!=Phase::active||command.channel!=selectedDetail_)return std::uint64_t(0);
                using K=armix::remote::DetailKind;
                using U=RemoteMixerDetailCommand;
                armix::remote::DetailIntent q;q.channel=command.channel;
                switch(command.kind){
                    case U::rackPower:q.kind=K::rackPower;q.enabled=command.enabled;break;
                    case U::slotPower:q.kind=K::slotPower;q.slot=command.slot;q.enabled=command.enabled;if(!q.instance.assign(command.instance.toStdString()))return std::uint64_t(0);break;
                    case U::addFx:q.kind=K::addFx;q.slot=command.slot;if(!q.catalog.assign(command.catalog.toStdString()))return std::uint64_t(0);break;
                    case U::removeFx:q.kind=K::removeFx;q.slot=command.slot;if(!q.instance.assign(command.instance.toStdString()))return std::uint64_t(0);break;
                    case U::moveFx:q.kind=K::moveFx;q.slot=command.slot;q.toSlot=command.toSlot;if(!q.instance.assign(command.instance.toStdString()))return std::uint64_t(0);break;
                    case U::routePrimary:q.kind=K::routePrimary;q.destination=command.destination;break;
                    case U::addSend:q.kind=K::addSend;q.destination=command.destination;break;
                    case U::removeSend:q.kind=K::removeSend;q.edge=command.edge;break;
                    case U::sendTap:q.kind=K::sendTap;q.edge=command.edge;q.pre=command.pre;break;
                    case U::sendGain:q.kind=K::sendGain;q.edge=command.edge;q.gainDb=command.gainDb;break;
                    case U::sendEnabled:q.kind=K::sendEnabled;q.edge=command.edge;q.enabled=command.enabled;break;
                    default:return std::uint64_t(0);
                }
                return client_->submitDetail(q);
            };
            detailWindow_->panel.onOpenParameters=[this](auto channel,const auto& instance,const auto& catalog){openParam(channel,instance,catalog);};
            detailWindow_->onHidden=[this]{selectedDetail_=0;if(client_)client_->selectDetail(0);};
        }
        selectedDetail_=channel;lastDetailRevision_=0;
        detailWindow_->panel.selectChannel(session_,channel);
        client_->selectDetail(channel);
        if(const auto view=client_->detail();view&&view->channel==channel)publishDetail(*view);
        (void)detailWindow_->present();
    }
    void publishDetail(const armix::remote::HelperDetailReadback& view){
        if(!detailWindow_||view.channel!=selectedDetail_)return;
        RemoteMixerDetail d;d.session=session_;d.channel=view.channel;d.revision=view.revision;
        d.live=view.live&&face_.phase==Phase::active;d.name=view.name;d.role=view.role;d.rackBypassed=view.rackBypassed;
        d.canRackPower=view.canRackPower;d.canAddFx=view.canAddFx;d.canRoutePrimary=view.canRoutePrimary;d.canAddSend=view.canAddSend;
        for(const auto& in:view.fx)d.fx.push_back({in.slot,in.instance,in.name,in.catalog,in.bypassed,in.canPower,in.canRemove,in.canMove,in.canParams});
        for(const auto& in:view.edges)d.edges.push_back({in.id,in.to,in.target,in.tap,in.gainDb,in.primary,in.enabled,in.canRemove,in.canTap,in.canGain,in.canEnable});
        for(const auto& in:view.targets)d.targets.push_back({in.id,in.name,in.role,in.canPrimary,in.canSend});
        for(const auto& in:view.catalog)d.catalog.push_back({in.id,in.name});
        detailWindow_->panel.observe(std::move(d));lastDetailRevision_=view.revision;
    }
    void openParam(std::uint64_t channel,const juce::String& instance,const juce::String& catalog){
        if(!client_||side_!=Side::helper||face_.phase!=Phase::active||!channel)return;
        armix::remote::ParamSelection selected;selected.channel=channel;
        if(!selected.instance.assign(instance.toStdString())||!selected.catalog.assign(catalog.toStdString())||!selected.valid())return;
        auto* parent=deck_&&deck_->isShowing()?static_cast<juce::Component*>(deck_.get()):mixer_.getTopLevelComponent();if(!parent||!parent->getPeer())return;
        if(!paramWindow_){
            paramWindow_=std::make_unique<ParamWindow>(*parent,"ArSonLink FX Parameters",448,548,art_);
            paramWindow_->panel.onControl=[this](std::uint64_t id,const juce::String& instance,const juce::String& catalog,
                const juce::String& param,float normalized){
                armix::remote::ParamIntent q;q.selection.channel=id;q.normalized=normalized;
                if(!client_||face_.phase!=Phase::active||!q.selection.instance.assign(instance.toStdString())||
                   !q.selection.catalog.assign(catalog.toStdString())||!q.parameter.assign(param.toStdString())||
                   !armix::remote::sameParameterSelection(q.selection,selectedParam_))return std::uint64_t(0);
                return client_->submitParam(q);
            };
            paramWindow_->onHidden=[this]{selectedParam_={};if(client_)client_->selectParam({});};
        }
        selectedParam_=selected;lastParamRevision_=0;paramWindow_->panel.select(session_,channel,instance);
        client_->selectParam(selected);
        if(const auto v=client_->paramView();v&&armix::remote::sameParameterSelection(v->selection,selected))publishParam(*v);
        (void)paramWindow_->present();
    }
    void publishParam(const armix::remote::HelperParamView& v){
        if(!paramWindow_||!armix::remote::sameParameterSelection(v.selection,selectedParam_))return;
        RemoteFxParameterView model;model.session=session_;model.channel=v.selection.channel;model.revision=v.revision;
        model.instance=armix::remote::NativeRemoteParamGateway::jstr(v.selection.instance);
        model.catalog=armix::remote::NativeRemoteParamGateway::jstr(v.selection.catalog);
        model.name="FX";if(const auto d=client_->detail();d&&d->channel==model.channel)
            for(const auto& row:d->fx)if(row.instance==model.instance)model.name=row.name;
        model.live=v.live&&face_.phase==Phase::active;
        for(const auto& r:v.rows)model.rows.push_back({r.id,r.name,r.normalized,r.steps,r.toggle,r.canWrite});
        paramWindow_->panel.observe(std::move(model));lastParamRevision_=v.revision;
    }
    void disableParam(){
        if(paramWindow_&&selectedParam_.valid()){
            RemoteFxParameterView v;v.session=session_;v.channel=selectedParam_.channel;v.revision=lastParamRevision_+1;
            v.instance=armix::remote::NativeRemoteParamGateway::jstr(selectedParam_.instance);
            v.catalog=armix::remote::NativeRemoteParamGateway::jstr(selectedParam_.catalog);
            v.live=false;paramWindow_->panel.observe(std::move(v));
        }
    }
    void openDevice(){
        if(!client_||!client_->deviceAvailable()||face_.phase!=Phase::active)return;
        auto* parent=deck_&&deck_->isShowing()?static_cast<juce::Component*>(deck_.get()):mixer_.getTopLevelComponent();if(!parent||!parent->getPeer())return;
        if(!deviceWindow_){
            deviceWindow_=std::make_unique<DeviceWindow>(*parent,"ArSonLink Audio I/O",520,650,art_);
            deviceWindow_->panel.onApply=[this](auto b,auto in,auto out){
                return client_&&face_.phase==Phase::active?client_->submitDevice({b,in,out}):0;
            };
            deviceWindow_->panel.onApplyAdvanced=[this](auto q){return client_&&face_.phase==Phase::active?client_->submitDevice(q):0;};
            deviceWindow_->onHidden=[this]{if(client_)client_->selectDevice(false);};
        }
        client_->selectDevice(true);if(auto v=client_->deviceView())publishDevice(*v);
        (void)deviceWindow_->present();
    }
    void publishDevice(const armix::remote::HelperAuxView& v){
        if(!deviceWindow_)return;
        RemoteDeviceView d;d.session=session_;d.revision=v.revision;
        const auto& j=v.data;using armix::native_mixer::decimalId;
        d.live=v.live&&face_.phase==Phase::active;d.canSelect=j.getProperty("canSelect",{})==juce::var(true);
        d.busy=j.getProperty("busy",{})==juce::var(true);
        d.workspace=decimalId(j.getProperty("workspace",{}),true).value_or(0);
        d.fence=decimalId(j.getProperty("revision",{})).value_or(0);
        d.backend=j.getProperty("backend",{}).toString();d.capture=j.getProperty("capture",{}).toString();d.playback=j.getProperty("playback",{}).toString();
        const auto status=j.getProperty("result",{}).toString();
        if(d.busy)d.status="Menyiapkan perangkat audio...";
        else if(j.getProperty("driverReadbackStale",{})==juce::var(true))d.status="Perangkat belum bisa dibaca. Coba lagi.";
        else if(status=="ACCEPTED_LIVE")d.status="Perangkat dipilih. Mixer aktif.";
        else if(status=="ACCEPTED_MUTED")d.status="Perangkat dipilih. Output masih mute.";
        else if(status=="RESTORED_LIVE"||status=="RESTORED_MUTED")d.status="Perangkat sebelumnya dipulihkan.";
        else if(status=="NEEDS_REMAP"||status=="RECOVERY_REQUIRED")d.status="Perangkat perlu pengaturan tambahan.";
        else if(status=="REJECTED"||status=="SUPERSEDED"||status=="OUTCOME_UNKNOWN")d.status="Perubahan belum diterapkan.";
        else d.status=j.getProperty("open",{})==juce::var(true)?"Perangkat aktif":"Pilih perangkat untuk memulai.";
        const auto rows=j.getProperty("choices",{});
        if(rows.isArray())for(const auto& row:*rows.getArray()){
            DeviceBackend b;b.token=decimalId(row.getProperty("token",{})).value_or(0);b.name=row.getProperty("name",{}).toString();
            b.separate=row.getProperty("separate",{})==juce::var(true);
            auto read=[&](const char* key,std::vector<DeviceEndpoint>& list){const auto a=row.getProperty(key,{});
                if(a.isArray())for(const auto& x:*a.getArray())if(auto id=decimalId(x.getProperty("token",{})))list.push_back({*id,x.getProperty("name",{}).toString()});};
            read("capture",b.inputs);read("playback",b.outputs);if(b.token)d.backends.push_back(std::move(b));
        }
        const auto hardware=j.getProperty("hardware",{});
        d.hardwareKnown=hardware.isObject();
        if(d.hardwareKnown){
            d.rate=double(j.getProperty("rate",{}));d.buffer=int(j.getProperty("buffer",{}));
            d.canFormat=hardware.getProperty("canFormat",{})==juce::var(true);
            d.canPins=hardware.getProperty("canPins",{})==juce::var(true);
            const auto rates=hardware.getProperty("rates",{}),buffers=hardware.getProperty("buffers",{});
            if(rates.isArray())for(const auto& x:*rates.getArray())d.rates.push_back(double(x));
            if(buffers.isArray())for(const auto& x:*buffers.getArray())d.buffers.push_back(int(double(x)));
            for(std::size_t side=0;side<2;++side){
                const auto names=hardware.getProperty(side?"outputNames":"inputNames",{}),pins=hardware.getProperty(side?"enabledOutputs":"enabledInputs",{});
                if(!names.isArray()||names.size()>64){d.hardwareKnown=false;break;}
                for(const auto& n:*names.getArray())d.pinNames[side].add(n.toString());
                const auto mask=AudioPinDraft::parseMask(pins,d.pinNames[side].size());
                if(!mask){d.hardwareKnown=false;break;}d.masks[side]=mask->to_ullong();
            }
        }
        deviceWindow_->panel.observe(std::move(d));lastDeviceRevision_=v.revision;
    }
    void openRoster(){
        if(!client_||!client_->rosterAvailable()||face_.phase!=Phase::active)return;
        auto* parent=deck_&&deck_->isShowing()?static_cast<juce::Component*>(deck_.get()):mixer_.getTopLevelComponent();if(!parent||!parent->getPeer())return;
        if(!rosterWindow_){
            rosterWindow_=std::make_unique<RosterWindow>(*parent,"ArSonLink Channels",580,480,art_);
            rosterWindow_->panel.onControl=[this](const RemoteRosterCommand& cmd){
                if(!client_||face_.phase!=Phase::active)return std::uint64_t(0);
                using K=armix::remote::RosterKind;armix::remote::RosterIntent q;q.channel=cmd.channel;
                switch(cmd.kind){
                    case RemoteRosterCommand::createChannel:
                        q.kind=cmd.role=="INPUT"?K::createInput:cmd.role=="AUX"?K::createAux:cmd.role=="FX_RETURN"?K::createFx:K::createGroup;break;
                    case RemoteRosterCommand::renameChannel:q.kind=K::renameStrip;if(!q.name.assign(cmd.name.toStdString()))return std::uint64_t(0);break;
                    case RemoteRosterCommand::deleteChannel:q.kind=K::deleteStrip;break;
                    case RemoteRosterCommand::inputGain:q.kind=K::setInputGain;q.value=cmd.gainDb;break;
                    case RemoteRosterCommand::polarity:q.kind=K::setPolarity;q.enabled=cmd.reversed;break;
                    case RemoteRosterCommand::setStereo:q.kind=K::setStereo;q.enabled=cmd.stereo;break;
                    default:return std::uint64_t(0);
                }
                return client_->submitRoster(q);
            };
            rosterWindow_->onHidden=[this]{if(client_)client_->selectRoster(false);};
        }
        client_->selectRoster(true);if(auto v=client_->rosterView())publishRoster(*v);
        (void)rosterWindow_->present();
    }
    void publishRoster(const armix::remote::HelperAuxView& v){
        if(!rosterWindow_)return;
        RemoteRosterView d;d.session=session_;d.revision=v.revision;d.live=v.live&&face_.phase==Phase::active;
        const auto& j=v.data;d.fence=armix::native_mixer::decimalId(j.getProperty("fence",{})).value_or(0);
        for(auto [key,role]:{std::pair{"canCreateInput","INPUT"},std::pair{"canCreateAux","AUX"},std::pair{"canCreateFx","FX_RETURN"},std::pair{"canCreateGroup","GROUP"}})
            if(j.getProperty(key,{})==juce::var(true))d.createRoles.emplace_back(role);
        d.canCreate=!d.createRoles.empty();const auto rows=j.getProperty("rows",{});
        if(rows.isArray())for(const auto& x:*rows.getArray()){
            RemoteRosterRow r;r.channel=armix::native_mixer::decimalId(x.getProperty("channel",{})).value_or(0);
            r.name=x.getProperty("name",{}).toString();r.role=x.getProperty("role",{}).toString();
            r.stereo=x.getProperty("stereo",{})==juce::var(true);r.inputGain=float(x.getProperty("inputGainDb",0.));
            r.polarity=x.getProperty("polarityInverted",{})==juce::var(true);r.canRename=x.getProperty("canRename",{})==juce::var(true);
            r.canDelete=x.getProperty("canDelete",{})==juce::var(true);r.canGain=x.getProperty("canInputGain",{})==juce::var(true);
            r.canPolarity=x.getProperty("canPolarity",{})==juce::var(true);r.canStereo=x.getProperty("canStereo",{})==juce::var(true);
            if(r.channel)d.rows.push_back(std::move(r));
        }
        rosterWindow_->panel.observe(std::move(d));lastRosterRevision_=v.revision;
    }
    void disableAux(){
        if(deviceWindow_){RemoteDeviceView d;d.session=session_;d.revision=lastDeviceRevision_+1;deviceWindow_->panel.observe(std::move(d));}
        if(rosterWindow_){RemoteRosterView d;d.session=session_;d.revision=lastRosterRevision_+1;rosterWindow_->panel.observe(std::move(d));}
    }
    void disableDetail(){
        if(deck_)deck_->setSessionActive(false);
        if(detailWindow_&&selectedDetail_){
            RemoteMixerDetail d;d.session=session_;d.channel=selectedDetail_;d.revision=lastDetailRevision_+1;d.live=false;
            detailWindow_->panel.observe(std::move(d));
        }
    }
    RemoteHelpViewData data()const{
        RemoteHelpViewData d;d.peerLabel=peer_;d.verificationPhrase=phrase_;d.detail=detail_;
        d.inviteReady=inviteReady_;d.mirrorReady=mirrorReady_;
        d.phoneAvailable=phoneAvailable_;d.phoneSession=phoneSession_;
        d.peerAuthenticated=side_==Side::owner&&(host_.phase()==LanPhase::awaitingConsent||host_.phase()==LanPhase::active);
        d.supportEditReady=unusedSupportInvitation()&&inviteReady_&&pendingAction_==PendingAction::none;
        d.supportRotationPending=pendingAction_==PendingAction::rotateSupport;
        if(inviteReady_){
            if(phoneSession_)d.phoneQr=phoneQr_;
            else{d.supportId=supportId_;d.supportPassword=supportPassword_;}
        }
        return d;
    }
    void publish(){
        ++face_.detailRevision;++revision_;ui_.observe({session_,revision_,face_},data());
        if(onSessionActivity)onSessionActivity(face_.phase==Phase::active||face_.phase==Phase::awaitingApproval||face_.phase==Phase::ending);
    }
    juce::Component& mixer_;const HardwareArtwork& art_;
    armix::remote::NativeRemoteHelpHost host_;
    NativeRemoteHelpPresentation ui_;
    std::shared_ptr<armix::remote::NativeRemoteHelper> client_;
    std::unique_ptr<DeckWindow> deck_;
    std::unique_ptr<DeviceWindow> deviceWindow_;std::unique_ptr<RosterWindow> rosterWindow_;
    std::uint64_t lastDeviceRevision_=0,lastRosterRevision_=0;
    std::unique_ptr<ParamWindow> paramWindow_;armix::remote::ParamSelection selectedParam_{};std::uint64_t lastParamRevision_=0;
    std::unique_ptr<DetailWindow> detailWindow_;std::uint64_t selectedDetail_=0,lastDetailRevision_=0;
    armix::remote::HelpFace face_{};
    std::uint64_t session_=0,revision_=0;
    Side side_=Side::owner;
    Phase ending_=Phase::ended;
    juce::String peer_,phrase_,detail_,supportId_,supportPassword_,remoteIdentity_;
    juce::Image phoneQr_;
    bool phoneAvailable_=false,phoneSession_=false;
    PendingAction pendingAction_=PendingAction::none;
    juce::String pendingPassword_;
    std::uint16_t pendingPort_=0;
    std::optional<armix::remote::LanInvite> pendingJoin_;
    bool inviteReady_=false,mirrorReady_=false,mirrorLive_=false,mirrorDataAvailable_=false;
};
} // namespace armix::native_mixer
