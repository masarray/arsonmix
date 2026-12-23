// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryWindow.h"
#include "NativePanelLook.h"
#include "RemoteHelpFacePolicy.h"
#include "../remote/LanTransport.h"
#include "NativeMixerArtworkBinary.h"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

namespace armix::native_mixer {

struct RemoteHelpViewData final {
    // Controller-owned accepted presentation fields. No helper-supplied
    // identity is called verified. Credentials are kept out of the toolbar.
    juce::String peerLabel, verificationPhrase, inviteCode, detail;
    bool fullScopeReady=false, inviteReady=false, saveAccepted=false,
         restoreReady=false, mirrorReady=false;
    juce::String invitationLink;
    juce::Image invitationQr;
    juce::String supportId,supportPassword;
    bool phoneAvailable=false,phoneSession=false;
    juce::Image phoneQr;
    bool supportEditReady=false,supportRotationPending=false,peerAuthenticated=false;
};

struct RemoteHelpPorts final {
    // All methods are message-thread assignments to the local controller.
    // The owner validates session/revision and local consent. The UI never
    // creates a credential, grants a role or opens a network connection.
    std::function<void()> onStartInvite,onStartPhone,onRegeneratePassword;
    std::function<void(juce::String)> onEditPassword;
    std::function<void(juce::String,juce::String)> onJoin;
    std::function<void(armix::remote::HelpScope,std::uint64_t,std::uint64_t)> onApprove;
    std::function<void(std::uint64_t,std::uint64_t)> onDecline,onOpenMirror,onRestore;
    std::function<bool(armix::remote::StopTicket)> onStop;
    std::function<void(std::uint64_t,std::uint64_t,bool)> onCopy;
};

namespace remote_help {
inline juce::String loc(bool id,const char* en,const char* in){return juce::String::fromUTF8(id?in:en);}
inline juce::String boundedText(const juce::String& s,int limit){
    // Plain text only. Trim line breaks and controls from self-asserted
    // helper labels or local controller summaries, never interpret markup.
    return s.substring(0,limit).replaceCharacters("\r\n\t","   ").trim();
}
inline juce::Colour toneColour(Tone t){
    switch(t){
        case Tone::mint:return juce::Colour(0xff90f2d9);
        case Tone::amber:return juce::Colour(0xffffc178);
        case Tone::red:return juce::Colour(0xffff9a9e);
        case Tone::neutral:return juce::Colour(0xffbad0db);
    }
    return juce::Colour(0xffbad0db);
}
inline juce::String scopeName(bool id,HelpScope s){
    switch(s){
        case HelpScope::fullMixer:return loc(id,"Full mixer control","Kendali penuh mixer");
        case HelpScope::limitedTest:return loc(id,"Limited test controls","Kontrol uji terbatas");
        case HelpScope::view:return loc(id,"View only","Lihat saja");
        case HelpScope::none:return {};
    }
    return {};
}
inline juce::String phaseName(bool id,HelpPhase s){
    switch(s){
        case HelpPhase::idle:return loc(id,"Remote help","Bantuan mixer");
        case HelpPhase::inviting:return loc(id,"Waiting for a friend","Menunggu teman");
        case HelpPhase::awaitingApproval:return loc(id,"Waiting for permission","Menunggu izin");
        case HelpPhase::connecting:return loc(id,"Connecting","Menyambungkan");
        case HelpPhase::active:return loc(id,"Connected","Tersambung");
        case HelpPhase::disconnected:return loc(id,"Connection lost","Sambungan terputus");
        case HelpPhase::reconnecting:return loc(id,"Reconnecting","Menyambung kembali");
        case HelpPhase::ending:return loc(id,"Ending help","Mengakhiri bantuan");
        case HelpPhase::ended:return loc(id,"Help ended","Bantuan selesai");
        case HelpPhase::declined:return loc(id,"Permission declined","Izin ditolak");
        case HelpPhase::expired:return loc(id,"Invitation expired","Undangan kedaluwarsa");
        case HelpPhase::failed:return loc(id,"Unable to connect","Tidak dapat terhubung");
    }
    return {};
}
inline Inputs inputs(const armix::remote::HelpPresentation& p,const RemoteHelpViewData& d,Side side,bool joinForm=false){
    Inputs s{};s.phase=p.face().phase;s.scope=p.face().scope;s.side=side;
    s.fullScopeReady=d.fullScopeReady;s.inviteReady=d.inviteReady;s.codeReady=d.inviteCode.isNotEmpty();
    s.saveAccepted=d.saveAccepted;s.restoreReady=d.restoreReady;
    s.stopPending=p.stopPending();s.mirrorReady=d.mirrorReady;s.joinForm=joinForm;
    // The handshake receipt is host-owned; a self-asserted label or old UI phrase alone is not proof.
    s.hasPeerIdentity=p.face().peerLabelRevision!=0&&d.peerLabel.isNotEmpty()&&d.peerAuthenticated;
    return s;
}
}

// Stable, compact owner/helper status. Its Stop is reachable without ever
// reopening the modeless help panel. The parent reserves the toolbar bounds.
class NativeRemoteHelpToolbar final:public juce::Component{
public:
    NativeRemoteHelpToolbar(){
        setLookAndFeel(&look);setOpaque(false);
        panelRibbonGlass(open);panelRibbonGlass(stop);panelDanger(stop);
        open.setComponentID("arsonlink.toolbar.open");
        stop.setComponentID("arsonlink.toolbar.stop");
        panelRibbonGlass(helpMode);panelRibbonGlass(phoneMode);
        helpMode.setComponentID("arsonlink.mode.help");phoneMode.setComponentID("arsonlink.mode.phone");
        helpMode.setButtonText("Bantuan teman");phoneMode.setButtonText("Remote HP");
        helpMode.setToggleable(true);phoneMode.setToggleable(true);
        helpMode.onClick=[this]{if(onMode)onMode(false);};
        phoneMode.onClick=[this]{if(onMode)onMode(true);};
        addAndMakeVisible(helpMode);addAndMakeVisible(phoneMode);
        addAndMakeVisible(open);addChildComponent(stop);
        setPhoneMode(false);
        open.onClick=[this]{if(onOpen)onOpen();};
        stop.onClick=[this]{if(onStop)onStop();};
        open.setButtonText("ArSonLink");
    }
    ~NativeRemoteHelpToolbar()override{setLookAndFeel(nullptr);}
    std::function<void()> onOpen,onStop;
    std::function<void(bool)> onMode;
    void setPhoneMode(bool enabled){
        phoneSelected_=enabled;
        helpMode.setToggleState(!enabled,juce::dontSendNotification);
        phoneMode.setToggleState(enabled,juce::dontSendNotification);
        repaint();
    }
    void refresh(bool available,bool id,const armix::remote::HelpPresentation& p,
                 const RemoteHelpViewData& d,remote_help::Side side){
        using namespace remote_help;
        const auto in=inputs(p,d,side);
        const auto f=makeFace(in);
        auto status=phaseName(id,in.phase);
        if(in.phase==HelpPhase::idle)status=loc(id,"Not connected","Belum terhubung");
        if(in.phase==HelpPhase::active){
            // Compact header remains legible beside the immediate Stop key.
            // Full peer/scope is retained in the owned panel and tooltip.
            status=side==Side::owner?loc(id,"Help active","Dibantu"):loc(id,"Mixer linked","Terhubung");
        }
        if(p.stopPending())status=loc(id,"Ending help...","Mengakhiri bantuan...");
        auto description=status;
        if(in.phase==HelpPhase::active){
            const auto peer=boundedText(d.peerLabel,30);
            if(peer.isNotEmpty())description+=" | "+peer;
            description+=" | "+scopeName(id,in.scope);
        }
        if(d.phoneSession){
            if(in.phase==HelpPhase::inviting)description=loc(id,"Waiting for phone","Menunggu HP");
            else if(in.phase==HelpPhase::awaitingApproval)description=loc(id,"Approve phone","Izin perangkat HP");
            else if(in.phase==HelpPhase::active)description=loc(id,"Phone connected","HP terhubung");
        }
        const auto shown=phoneSelected_?(d.phoneSession?description:
            (d.phoneAvailable?loc(id,"Wi-Fi local","Wi-Fi lokal"):loc(id,"Phone control not available","Remote HP belum tersedia"))):
            (description+" | "+loc(id,"Local network","Jaringan lokal"));
        if(open.getButtonText()!=shown)open.setButtonText(shown);
        open.setTitle(description+" | "+loc(id,"Open help","Buka bantuan"));
        open.setTooltip(description);
        open.setEnabled(available||p.session()!=0);
        stop.setButtonText(loc(id,"End","Akhiri"));
        stop.setTitle(loc(id,"End remote help access","Akhiri akses bantuan"));
        stop.setEnabled(f.stopEnabled&&bool(onStop));
        if(stop.isVisible()!=f.stopVisible){stop.setVisible(f.stopVisible);resized();}
        if(tone!=f.tone){tone=f.tone;repaint();}
    }
    void resized()override{
        auto r=getLocalBounds().reduced(2);
        if(stop.isVisible()){stop.setBounds(r.removeFromRight(juce::jmin(86,r.getWidth()/3)));r.removeFromRight(3);}
        r.removeFromLeft(104);
        helpMode.setBounds(r.removeFromLeft(144));r.removeFromLeft(6);
        phoneMode.setBounds(r.removeFromLeft(118));r.removeFromLeft(8);
        open.setBounds(r);
    }
    void paint(juce::Graphics& g)override{
        if(getLocalBounds().isEmpty())return;
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));g.setColour(juce::Colour(0xffe2eef2));
        g.drawText("ArSonLink",getLocalBounds().withWidth(102).withTrimmedLeft(4),juce::Justification::centredLeft,true);
        // Each workflow has independent status; no status pill in common mixer header.
    }
private:
    class StatusButton final:public juce::TextButton{
        void paintButton(juce::Graphics& g,bool hover,bool down) override{
            g.setColour(juce::Colour(hover||down?0xffe6f4f8:0xffb4c6cf));
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,false));
            g.drawFittedText(getButtonText(),getLocalBounds().reduced(3,0),juce::Justification::centredLeft,1,.88f);
        }
    };
    NativePanelLook look;
    StatusButton open;juce::TextButton stop,helpMode,phoneMode;
    bool phoneSelected_=false;
    remote_help::Tone tone=remote_help::Tone::neutral;
};

// One retained view tree, using the existing satin-metal utility chrome and
// original robot/interface assets. Native controls own keyboard interaction
// and accessibility; the localized text and layouts follow the approved
// ArSonLink design concept, adapted to explicit limited/full capabilities.
class NativeRemoteHelpPanel final:public juce::Component{
    using Side=remote_help::Side;
    using Action=remote_help::Action;
    using Phase=armix::remote::HelpPhase;
public:
    static constexpr bool utilityCaption=true;
    static constexpr int auxiliaryMinimumWidth=420,auxiliaryMinimumHeight=432;
    static constexpr int auxiliaryTitleHeight=32;
    explicit NativeRemoteHelpPanel(const HardwareArtwork& a):art(a){
        setLookAndFeel(&look);setOpaque(true);
        for(auto* l:{&eyebrow,&rightEyebrow,&ownIdLabel,&ownPassLabel,&targetIdLabel,&targetPassLabel})setupLabel(*l,12.f,true,0xffb0c2c9);
        eyebrow.setColour(juce::Label::textColourId,juce::Colour(0xff81edd3));rightEyebrow.setColour(juce::Label::textColourId,juce::Colour(0xff81edd3));
        setupLabel(heading,28.f,true,0xffeff9fc);setupLabel(rightTitle,27.f,true,0xffeff9fc);
        for(auto* l:{&summary,&rightSummary,&detail})setupLabel(*l,15.f,false,0xffb0c2c9);
        for(auto* l:{&note,&rightNote})setupLabel(*l,12.f,false,0xffb0c2c9);
        setupLabel(status,18.f,true,0xff81edd3);
        for(auto* l:labels())addChildComponent(*l);
        for(auto* btn:buttons()){addChildComponent(*btn);panelRibbonGlass(*btn);}
        for(auto* btn:{&request,&approve,&copyLink,&openMixer,&close,&startPhone}){
            btn->getProperties().remove("armixRibbonGlass");panelPrimary(*btn);
        }
        startPhone.setComponentID("arsonlink.phone.start");regeneratePassword.setComponentID("arsonlink.regeneratePassword");request.setComponentID("arsonlink.join");pasteCredentials.setComponentID("arsonlink.pasteCredentials");
        approve.setComponentID("arsonlink.approve");decline.setComponentID("arsonlink.decline");
        stop.setComponentID("arsonlink.stop");copyLink.setComponentID("arsonlink.copyLink");
        openMixer.setComponentID("arsonlink.openMixer");restore.setComponentID("arsonlink.restore");
        close.setComponentID("arsonlink.close");
        for(auto* e:editors()){
            addChildComponent(*e);e->setMultiLine(false);e->setSelectAllWhenFocused(true);
            e->setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff080e11));
            e->setColour(juce::TextEditor::textColourId,juce::Colour(0xffeff9fc));
            e->setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff28343b));
            e->setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff61b9c0));
            e->setInputRestrictions(4096);e->setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,false));
        }
        supportId.setComponentID("arsonlink.supportId");supportPassword.setComponentID("arsonlink.supportPassword");
        targetId.setComponentID("arsonlink.targetId");targetPassword.setComponentID("arsonlink.targetPassword");
        for(auto* owned:{&supportId,&supportPassword}){
            owned->setReadOnly(true);
            owned->setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(20.f,true));
            owned->setColour(juce::TextEditor::textColourId,juce::Colour(0xff81edd3));
        }
        // Incoming passwords are private. Owner-generated credentials are
        // intentionally visible and selectable, as in the approved design.
        targetPassword.setPasswordCharacter('*');
        targetId.onTextChange=targetPassword.onTextChange=[this]{if(pasteFeedback!=0){pasteFeedback=0;setLabel(rightNote,joinNote());}syncJoinEnabled();};
        pasteCredentials.onClick=[this]{pasteSupportCredentials();};
        startPhone.onClick=[this]{if(phoneMode&&mayStartPhone()&&startPhone.isEnabled()&&onStartPhone)onStartPhone();};
        supportPassword.setInputRestrictions(8,"0123456789");
        targetPassword.setInputRestrictions(8,"0123456789");
        supportPassword.onTextChange=[this]{if(!updatingPassword){syncPasswordControls();setLabel(note,passwordNote());}};
        supportPassword.onReturnKey=[this]{commitPasswordEdit();};
        supportPassword.onFocusLost=[this]{commitPasswordEdit();};
        regeneratePassword.onClick=[this]{beginPasswordRotation();};
        request.onClick=[this]{
            if(!mayJoin()||!request.isEnabled()||!onJoinCredentials)return;
            const auto id=targetId.getText().trim(),password=targetPassword.getText();
            const auto parsed=armix::remote::LanInvite::parseShortSupportCredentials(id.toStdString(),password.toStdString());
            if(!parsed){pasteFeedback=-2;setLabel(rightNote,joinNote());return;}
            if(!acceptedSupportId.isEmpty()&&juce::String(parsed->sessionId())==acceptedSupportId){
                pasteFeedback=-3;setLabel(rightNote,joinNote());return;
            }
            onJoinCredentials(id,password);
        };
        copyLink.onClick=[this]{if(credentialsReady())send(Action::copyLink);};
        approve.onClick=[this]{send(phoneMode?Action::approveLimited:(face.approveFull?Action::approveFull:Action::approveLimited));};
        decline.onClick=[this]{send(Action::decline);};stop.onClick=[this]{send(Action::stop);};
        openMixer.onClick=[this]{send(Action::openMixer);};restore.onClick=[this]{send(Action::restore);};
        close.onClick=[this]{send(Action::closePanel);};
    }
    ~NativeRemoteHelpPanel()override{setLookAndFeel(nullptr);}
    std::function<void(Action)> onAction;
    std::function<bool(Action)> onCanAction;
    std::function<void(Side)> onSide;
    // Retained source compatibility for the existing presentation. No
    // legacy invitation URI field is displayed or accepted by this UI.
    std::function<void(juce::String,juce::String)> onJoin;
    std::function<void(juce::String,juce::String)> onJoinCredentials;
    std::function<void()> onStartPhone;
    std::function<void(juce::String)> onEditPassword;
    std::function<void()> onRegeneratePassword;
    void reset(){pasteFeedback=0;targetId.clear();targetPassword.clear();}
    void setEmbedded(bool value=true){if(embedded!=value){embedded=value;updateLayoutAndButtons();repaint();}}
    void setPhoneMode(bool value){
        if(phoneMode==value)return;
        phoneMode=value;reset();if(phoneMode)restoreAcceptedPassword();updateLayoutAndButtons();repaint();
    }
    bool isPhoneMode()const noexcept{return phoneMode;}
    juce::Rectangle<int> phoneQrBounds()const noexcept{return phoneQrBox;}
    // Strict owner-copy envelope, with CRLF support. Do not accept partial
    // credentials or mutate output fields on failure. Clipboard text is
    // bounded before parsing and never logged.
    static bool parseSupportClipboard(juce::String text,juce::String& id,juce::String& password){
        if(text.length()>8210)return false;
        text=text.replace("\r\n","\n");
        if(text.indexOfChar('\r')>=0)return false;
        if(text.endsWithChar('\n'))text=text.dropLastCharacters(1);
        const int split=text.indexOfChar('\n');
        if(split<0)return false;
        const auto first=text.substring(0,split),second=text.substring(split+1);
        if(!first.startsWith("ID: ")||!second.startsWith("Password: ")||second.indexOfChar('\n')>=0)return false;
        const auto foundId=first.substring(4),foundPassword=second.substring(10);
        if(foundId.trim().isEmpty()||foundPassword.trim().isEmpty()||foundId.length()>4096||foundPassword.length()>4096)return false;
        id=foundId;password=foundPassword;return true;
    }
    void refresh(bool available,bool id,const armix::remote::HelpPresentation& p,
                 const RemoteHelpViewData& d,Side where,bool joinForm){
        const auto next=remote_help::inputs(p,d,where,joinForm);
        const auto previous=phase;
        phase=next.phase;side=where;indonesian=id;enabled=available;
        face=remote_help::makeFace(next);
        phoneAvailable=d.phoneAvailable;phoneSession=d.phoneSession;
        phoneQr=(phoneSession&&where==Side::owner&&phase==Phase::inviting&&!next.stopPending)?d.phoneQr:juce::Image();
        phonePeerLabel=remote_help::boundedText(d.peerLabel,64);
        if((previous==Phase::idle||armix::remote::terminal(previous))&&phase!=previous)reset();
        const bool showCredentials=!phoneSession&&where==Side::owner&&phase==Phase::inviting&&d.inviteReady&&
            d.supportId.isNotEmpty()&&d.supportPassword.isNotEmpty()&&!next.stopPending;
        // The field is an editable draft only. Accepted credentials remain
        // separate from it; keep a draft across unrelated readbacks only
        // while the same actual invitation still admits edits.
        const auto incomingId=showCredentials?d.supportId:juce::String();
        const auto incomingPassword=showCredentials&&!d.supportRotationPending?d.supportPassword:juce::String();
        const bool preserveDraft=!phoneMode&&d.supportEditReady&&!d.supportRotationPending&&!localRotationPending&&
            incomingId==acceptedSupportId&&incomingPassword==acceptedSupportPassword&&incomingPassword.isNotEmpty()&&
            supportPassword.hasKeyboardFocus(true)&&passwordDirty();
        supportEditReady=d.supportEditReady&&showCredentials&&!d.supportRotationPending;
        supportRotationPending=d.supportRotationPending;
        // This is an authoritative host snapshot. Pending work remains
        // disabled by the host flag until the next accepted/rejected receipt.
        localRotationPending=false;
        acceptedSupportId=incomingId;acceptedSupportPassword=incomingPassword;
        {
            juce::ScopedValueSetter<bool> guard(updatingPassword,true);
            setEditorValue(supportId,acceptedSupportId);
            if(!preserveDraft)setEditorValue(supportPassword,acceptedSupportPassword);
        }
        syncPasswordControls();
        auto peer=remote_help::boundedText(d.peerLabel,64);
        auto phrase=remote_help::boundedText(d.verificationPhrase,64);
        auto description=remote_help::boundedText(d.detail,180);
        status.setColour(juce::Label::textColourId,remote_help::toneColour(face.tone));

        auto title=remote_help::phaseName(id,phase),sub=juce::String{},message=description,state=title;
        if(phase==Phase::awaitingApproval){
            title=where==Side::owner?L("Allow your friend to help?","Izinkan teman membantu?"):L("Waiting for owner","Menunggu pemilik");
            state=peer+(phrase.isNotEmpty()?" | "+phrase:juce::String{});
            sub=where==Side::owner?L("Match the friend's identity before granting access.","Pastikan teman yang menerima ID dan password sedang meminta akses."):
                L("Your friend must approve on their device.","Teman harus memberi izin di perangkatnya.");
            if(where==Side::owner)message=next.fullScopeReady?
                L("Full mixer control: Audio I/O, routing, channels and FX.","Kendali penuh mixer: Audio I/O, routing, channel dan FX."):
                L("Limited development test: only supported mixer controls.","Uji pengembangan terbatas: hanya kontrol mixer yang didukung.");
        }else if(phase==Phase::active){
            title=where==Side::owner?L("Your friend is helping","Teman sedang membantu"):L("Your friend's mixer","Mixer temanmu");
            state=peer+" | "+remote_help::scopeName(id,next.scope);
            sub=L("The audio stays on the local mixer.","Audio tetap berjalan di mixer lokal.");
            if(where==Side::helper&&!face.openMixer)message=L("Mixer controls are not available yet.","Kontrol mixer belum tersedia.");
        }else if(phase==Phase::inviting&&where==Side::helper){
            title=L("Request sent","Permintaan dikirim");sub=L("Your friend must approve before control begins.","Teman harus memberi izin sebelum mixer dapat diatur.");
        }else if(phase==Phase::disconnected||phase==Phase::reconnecting){
            sub=L("Local audio keeps running. Remote control is paused.","Audio lokal tetap berjalan. Kendali jarak jauh dijeda.");
        }else if(phase==Phase::ending||p.stopPending()){
            sub=L("Revoking access locally. Audio is unaffected.","Mencabut akses lokal. Audio mixer tetap berjalan.");
        }else if(armix::remote::terminal(phase)){
            sub=phase==Phase::ended?L("Access revoked. Mixer settings remain.","Akses dicabut. Setting mixer dipertahankan."):
                L("No remote access. Local audio keeps running.","Tidak ada akses jarak jauh. Audio lokal tetap berjalan.");
            if(face.showSaved)message=L("Latest settings saved.","Setting terakhir tersimpan.");
        }
        if(p.stopPending())state=L("Ending help...","Mengakhiri bantuan...");
        // Refresh lifecycle text once. Layout switches presentation without
        // modifying the canonical accepted role or transport state.
        sessionTitle=title;sessionSummary=sub;sessionStatus=state;sessionDetail=message;
        fullScope=next.fullScopeReady;
        updateLayoutAndButtons();repaint();
    }
    void resized()override{updateLayoutAndButtons();}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){if(onAction&&wired(Action::closePanel))onAction(Action::closePanel);return true;}return false;
    }
    void paint(juce::Graphics& g)override{
        if(embedded){
            g.fillAll(juce::Colour(0xff0b1418));
            if(!card.isEmpty()){
                juce::DropShadow(juce::Colour(0x78000000),10,{0,4}).drawForRectangle(g,card);
                juce::Graphics::ScopedSaveState clip(g);juce::Path shape;shape.addRoundedRectangle(card.toFloat(),6.f);
                g.reduceClipRegion(shape);art.drawUtilityMetal(g,card);
            }
        }else art.drawUtilityMetal(g,getLocalBounds());
        if(!statusBox.isEmpty())NativePanelLook::lcd(g,statusBox.toFloat(),juce::Colour(0xff080e11),
            juce::Colour(0xff111d21),juce::Colour(0xff344950));
        // Actual host-side phone invitation only. Keep each QR module at an
        // exact integer pixel size, including the encoded quiet zone.
        if(phoneMode&&phoneSession&&phase==Phase::inviting&&phoneQr.isValid()&&!phoneQrBox.isEmpty()){
            const int factor=juce::jmin(phoneQrBox.getWidth()/phoneQr.getWidth(),phoneQrBox.getHeight()/phoneQr.getHeight());
            if(factor>0){
                juce::Graphics::ScopedSaveState state(g);g.setOpacity(1.f);
                const auto moduleArea=phoneQrBox.withSizeKeepingCentre(phoneQr.getWidth()*factor,phoneQr.getHeight()*factor);
                g.setColour(juce::Colours::white);g.fillRect(phoneQrBox);
                g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
                g.drawImage(phoneQr,moduleArea.toFloat(),juce::RectanglePlacement::stretchToFit);
            }
        }
    }
private:
    const HardwareArtwork& art;
    // Figma ArSonLink 1290:62 card-specific optical roles; reuse shared
    // native text, focus and accessibility, without restyling the mixer.
    class LinkLook final: public NativePanelLook {
    public:
        void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool hover,bool down) override{
            auto r=b.getLocalBounds().toFloat().reduced(0.5f);
            if(r.isEmpty())return;
            const bool primary=NativePanelLook::accent(b),red=NativePanelLook::danger(b);
            auto top=juce::Colour(red?0xff6f3438:primary?0xffb7fbe8:0xff415159);
            auto bottom=juce::Colour(red?0xff482528:primary?0xff53c8b2:0xff202a2f);
            if(!b.isEnabled()){top=top.interpolatedWith(juce::Colour(0xff343c40),.55f);bottom=bottom.interpolatedWith(juce::Colour(0xff293237),.55f);}
            else if(down){top=top.darker(.14f);bottom=bottom.darker(.14f);}
            else if(hover){top=top.brighter(.07f);bottom=bottom.brighter(.07f);}
            g.setColour(juce::Colour(0x58000000));g.fillRoundedRectangle(r.translated(0,1),5.f);
            g.setGradientFill(juce::ColourGradient(top,0,r.getY(),bottom,0,r.getBottom(),false));
            g.fillRoundedRectangle(r,5.f);
            if(b.isEnabled()&&b.hasKeyboardFocus(false))NativePanelLook::paintFocusGlow(g,r);
        }
        juce::Font getTextButtonFont(juce::TextButton&,int)override{return armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,true);}
        void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool,bool down) override{
            g.setFont(getTextButtonFont(b,b.getHeight()));g.setColour(juce::Colour(!b.isEnabled()?0xff98a9b0:NativePanelLook::accent(b)?0xff102820:0xffeff9fc));
            g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(6,2).translated(0,down?1:0),juce::Justification::centred,1,.85f);
        }
    };

    LinkLook look;
    juce::Label eyebrow,heading,summary,detail,status,note,rightEyebrow,rightTitle,rightSummary,rightNote,
        ownIdLabel,ownPassLabel,targetIdLabel,targetPassLabel;
    juce::TextButton request,pasteCredentials,copyLink,approve,decline,stop,openMixer,restore,close,startPhone,regeneratePassword;
    juce::TextEditor supportId,supportPassword,targetId,targetPassword;
    juce::String sessionTitle,sessionSummary,sessionStatus,sessionDetail,phonePeerLabel;
    juce::String acceptedSupportId,acceptedSupportPassword;
    juce::Image phoneQr;
    remote_help::Face face{};
    Side side=Side::owner;
    Phase phase=Phase::idle;
    bool indonesian=true,enabled=false,embedded=false,phoneMode=false,fullScope=false,phoneAvailable=false,phoneSession=false;
    bool supportEditReady=false,supportRotationPending=false,localRotationPending=false,updatingPassword=false;
    juce::Rectangle<int> statusBox,card,phoneQrBox;
    int pasteFeedback=0;

    std::array<juce::Label*,14> labels(){return {&eyebrow,&heading,&summary,&detail,&status,&note,&rightEyebrow,&rightTitle,&rightSummary,&rightNote,&ownIdLabel,&ownPassLabel,&targetIdLabel,&targetPassLabel};}
    std::array<juce::TextButton*,11> buttons(){return {&request,&pasteCredentials,&copyLink,&approve,&decline,&stop,&openMixer,&restore,&close,&startPhone,&regeneratePassword};}
    std::array<juce::TextEditor*,4> editors(){return {&supportId,&supportPassword,&targetId,&targetPassword};}
    juce::String L(const char* en,const char* in)const{return remote_help::loc(indonesian,en,in);}
    bool sessionBusy()const noexcept{return phase!=Phase::idle&&!armix::remote::terminal(phase);}
    bool mayJoin()const{return enabled&&!phoneMode&&!phoneSession&&(!sessionBusy()||(phase==Phase::inviting&&side==Side::owner));}
    bool mayStartPhone()const{return enabled&&phoneAvailable&&!sessionBusy();}
    bool rotationPending()const{return supportRotationPending||localRotationPending;}
    bool passwordDirty()const{return supportPassword.getText()!=acceptedSupportPassword;}
    bool acceptedCredentialsReady()const{return !phoneSession&&side==Side::owner&&phase==Phase::inviting&&
        acceptedSupportId.isNotEmpty()&&acceptedSupportPassword.isNotEmpty()&&!rotationPending();}
    bool credentialsReady()const{return acceptedCredentialsReady()&&face.copyLink&&!passwordDirty();}
    bool canEditPassword()const{return !phoneMode&&enabled&&supportEditReady&&acceptedCredentialsReady()&&bool(onEditPassword);}
    bool canRegeneratePassword()const{return !phoneMode&&enabled&&supportEditReady&&acceptedCredentialsReady()&&bool(onRegeneratePassword)&&!passwordDirty();}
    static void setEditorValue(juce::TextEditor& editor,const juce::String& value){
        if(editor.getText()!=value){editor.setText(value,false);editor.setCaretPosition(0);}
    }
    void restoreAcceptedPassword(){
        juce::ScopedValueSetter<bool> guard(updatingPassword,true);
        setEditorValue(supportPassword,rotationPending()?juce::String{}:acceptedSupportPassword);
    }
    void setPasswordEditingEnabled(bool value){
        juce::ScopedValueSetter<bool> guard(updatingPassword,true);
        if(supportPassword.isReadOnly()==value)supportPassword.setReadOnly(!value);
    }
    void syncPasswordControls(){
        setPasswordEditingEnabled(canEditPassword());
        copyLink.setEnabled(!phoneMode&&enabled&&credentialsReady()&&wired(Action::copyLink));
        regeneratePassword.setEnabled(canRegeneratePassword());
        supportPassword.setTextToShowWhenEmpty(rotationPending()?L("Updating...","Memperbarui..."):juce::String("- - -"),juce::Colour(0xff81edd3));
    }
    juce::String passwordNote()const{
        if(rotationPending())return L("Updating password...","Memperbarui password...");
        if(passwordDirty()&&canEditPassword())return supportPassword.getText().length()<6?L("Use 6 to 8 digits.","Gunakan 6 sampai 8 angka."):L("Press Enter to save, or click away.","Tekan Enter untuk menyimpan, atau klik di luar.");
        if(acceptedCredentialsReady())return L("Generated automatically. You may edit it.","Dibuat otomatis. Password dapat diubah.");
        return enabled?L("Preparing ID and password...","Menyiapkan ID dan password..."):
            L("Friend help is not available in this build.","Bantuan teman belum tersedia.");
    }
    void commitPasswordEdit(){
        if(updatingPassword||rotationPending()||!passwordDirty())return;
        if(!canEditPassword()||supportPassword.getText().length()<6){
            restoreAcceptedPassword();syncPasswordControls();setLabel(note,passwordNote());return;
        }
        const auto proposed=supportPassword.getText();
        localRotationPending=true;
        // Blank the unaccepted draft while rotating. A user can never copy
        // it via the accepted action or mistake it for the live password.
        {juce::ScopedValueSetter<bool> guard(updatingPassword,true);setEditorValue(supportPassword,{});}
        syncPasswordControls();setLabel(note,passwordNote());
        onEditPassword(proposed);
    }
    void beginPasswordRotation(){
        if(!canRegeneratePassword())return;
        localRotationPending=true;
        {juce::ScopedValueSetter<bool> guard(updatingPassword,true);setEditorValue(supportPassword,{});}
        syncPasswordControls();setLabel(note,passwordNote());
        onRegeneratePassword();
    }
    static void setupLabel(juce::Label& l,float size,bool bold,juce::uint32 colour){
        l.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,bold));l.setColour(juce::Label::textColourId,juce::Colour(colour));
        l.setJustificationType(juce::Justification::centredLeft);l.setBorderSize(juce::BorderSize<int>(0));l.setMinimumHorizontalScale(.85f);l.setInterceptsMouseClicks(false,false);
    }
    static void setLabel(juce::Label& l,const juce::String& s){if(l.getText()!=s){l.setText(s,juce::dontSendNotification);l.setTitle(s);}}
    static void caption(juce::TextButton& b,const juce::String& s){if(b.getButtonText()!=s){b.setButtonText(s);b.setTitle(s);}}
    static void visible(juce::Component& c,bool value){if(c.isVisible()!=value)c.setVisible(value);}
    void syncJoinEnabled(){
        const bool canJoin=mayJoin()&&bool(onJoinCredentials);
        request.setEnabled(canJoin&&targetId.getText().trim().isNotEmpty()&&targetPassword.getText().trim().isNotEmpty());
        pasteCredentials.setEnabled(canJoin);
    }
    void pasteSupportCredentials(){
        if(!mayJoin()||!pasteCredentials.isEnabled())return;
        juce::String id,password;
        if(parseSupportClipboard(juce::SystemClipboard::getTextFromClipboard(),id,password)&&
           armix::remote::LanInvite::parseShortSupportCredentials(id.toStdString(),password.toStdString())){
            targetId.setText(id,false);targetPassword.setText(password,false);
            pasteFeedback=1;syncJoinEnabled();
        }else pasteFeedback=-1;
        // A generic result never shows any sensitive clipboard content.
        setLabel(rightNote,joinNote());
    }
    juce::String joinNote()const{
        if(pasteFeedback==1)return L("ID and password pasted.","ID dan password ditempel.");
        if(pasteFeedback==-1)return L("Clipboard does not contain a valid ID and password.","Clipboard tidak berisi pasangan ID dan password.");
        if(pasteFeedback==-2)return L("Check your friend\'s ID and password.","Periksa ID dan password teman.");
        if(pasteFeedback==-3)return L("Enter a friend\'s ID, not your own.","Masukkan ID teman, bukan ID kamu sendiri.");
        if(phase==Phase::inviting&&side==Side::owner&&!phoneSession)return L("Unused invitation closes automatically when you connect.","Hubungkan langsung; undangan yang belum dipakai ditutup otomatis.");
        return L("Your friend grants access before control begins.","Teman memberi izin sebelum mixer dapat diatur.");
    }
    bool wired(Action a)const{return onCanAction&&onCanAction(a);}
    void send(Action a){
        // The current view may never dispatch the other role's actions.
        // The canonical host still validates the accepted lease/scope.
        if(phoneMode){
            if(!phoneSession||(a!=Action::approveLimited&&a!=Action::decline&&a!=Action::stop&&a!=Action::closePanel))return;
        }else if(phoneSession&&sessionBusy())return;
        if(remote_help::permits(face,a)&&wired(a)&&onAction)onAction(a);
    }
    struct Column final{
        juce::Rectangle<int> area;
        float scale=1.f;
        Column(juce::Rectangle<int> b,int natural):scale(juce::jmin(1.f,float(juce::jmax(0,b.getHeight()))/float(juce::jmax(1,natural)))){
            area=b.withSizeKeepingCentre(b.getWidth(),juce::jmin(b.getHeight(),juce::jmax(0,int(natural*scale))));
        }
        juce::Rectangle<int> take(int h){return area.removeFromTop(juce::jmin(area.getHeight(),juce::jmax(0,int(h*scale))));}
        void put(juce::Component& c,int h){c.setBounds(take(h));NativeRemoteHelpPanel::visible(c,true);}
        void gap(int h){(void)take(h);}
    };
    void baseGeometry(juce::Rectangle<int>& left,juce::Rectangle<int>& right,bool& compact){
        const auto whole=getLocalBounds();
        const int w=embedded?juce::jmin(930,juce::jmax(0,whole.getWidth()-24)):whole.getWidth();
        const int h=embedded?juce::jmin(500,juce::jmax(0,whole.getHeight()-20)):whole.getHeight();
        compact=w<630;
        const int y=embedded?juce::jmax(0,juce::jmin(88,(whole.getHeight()-h)/2)):0;
        card={whole.getCentreX()-w/2,y,w,h};
        auto inner=card.reduced(compact?12:(w>=850?34:22),compact?10:32);
        if(!compact){
            const int gap=w>=850?28:18;
            left=inner;left.setWidth((inner.getWidth()-gap)/2);
            right=inner.withTrimmedLeft(left.getWidth()+gap);
        }else{
            left=inner;left.setHeight(juce::jmax(0,(inner.getHeight()-10)/2));
            right=inner.withTrimmedTop(left.getHeight()+10);
        }
    }
    void layoutForms(juce::Rectangle<int> left,juce::Rectangle<int> right,bool compact){
        const bool canJoin=mayJoin();
        const bool terminal=armix::remote::terminal(phase),canRestore=terminal&&face.restore;
        // Owner invitation is automatically issued by the host. Buttons
        // stay in place during rotation, but Copy is disabled until receipt.
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?21.f:28.f,true));
        rightTitle.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?21.f:27.f,true));
        setLabel(eyebrow,L("FRIEND HELP","BANTUAN TEMAN"));
        setLabel(heading,L("Your ID and password","ID dan password Anda"));
        setLabel(summary,L("Share with a trusted friend. The password can be edited.","Berikan kepada teman tepercaya. Password bisa diubah."));
        setLabel(ownIdLabel,L("YOUR ID","ID ANDA"));setLabel(ownPassLabel,L("PASSWORD | CLICK TO EDIT","PASSWORD | KLIK UNTUK EDIT"));
        setLabel(note,passwordNote());
        if(terminal&&sessionDetail.isNotEmpty())setLabel(note,sessionDetail);
        setLabel(rightEyebrow,L("HELP A FRIEND","BANTU TEMAN"));
        setLabel(rightTitle,L("Connect to your friend's mixer","Hubungkan mixer teman"));
        setLabel(rightSummary,L("Enter the ID and password provided by your friend.","Masukkan ID dan password yang teman berikan."));
        setLabel(targetIdLabel,L("FRIEND'S ID","ID TEMAN"));setLabel(targetPassLabel,L("PASSWORD","PASSWORD"));
        setLabel(rightNote,joinNote());
        supportId.setTextToShowWhenEmpty("- - -",juce::Colour(0xff81edd3));supportPassword.setTextToShowWhenEmpty(rotationPending()?L("Updating...","Memperbarui..."):juce::String("- - -"),juce::Colour(0xff81edd3));
        supportId.setTitle(L("Your session ID","ID sesi Anda"));supportPassword.setTitle(L("Your one-time password","Password sekali pakai Anda"));
        targetId.setTextToShowWhenEmpty(L("Enter friend's ID","Masukkan ID teman"),juce::Colour(0xff839ba5));
        targetPassword.setTextToShowWhenEmpty(L("Enter password","Masukkan password"),juce::Colour(0xff839ba5));
        targetId.setTitle(L("Friend's ID","ID teman"));targetPassword.setTitle(L("Friend's password","Password teman"));
        caption(regeneratePassword,L("Generate new","Buat baru"));caption(copyLink,L("Copy ID + password","Salin ID + password"));
        caption(stop,L("Cancel session","Batalkan sesi"));caption(request,L("Connect","Hubungkan"));
        caption(pasteCredentials,L("Paste ID + password","Tempel ID + password"));
        caption(restore,L("Restore checkpoint","Pulihkan setting awal"));caption(close,L("Back to mixer","Kembali ke mixer"));
        stop.getProperties().set("armixDanger",false);

        // Keep the same retained children visible across the invitation
        // lifecycle. Credentials are never replaced by a demo string.
        for(auto* l:{&detail,&status})visible(*l,false);
        for(auto* btn:{&approve,&decline,&openMixer,&startPhone})visible(*btn,false);
        visible(restore,canRestore);restore.setEnabled(canRestore&&enabled&&wired(Action::restore));
        visible(close,terminal);close.setEnabled(true);
        visible(copyLink,true);visible(regeneratePassword,true);visible(stop,false);
        syncPasswordControls();
        targetId.setEnabled(canJoin);targetPassword.setEnabled(canJoin);
        syncJoinEnabled();
        const int gap=compact?5:9,headingH=compact?28:38,summaryH=compact?24:42,
          fieldH=compact?36:48, labelH=compact?13:16,buttonH=compact?34:44;
        const bool summaries=!compact||left.getHeight()>235;
        const int first=15+headingH+2*gap+(summaries?summaryH+gap:0);
        const int fields=2*(labelH+5+fieldH+gap);
        const int footer=summaries?32+gap:0;
        const int actions=buttonH+gap+(canRestore?buttonH+gap:0);
        // Two columns remain independent for the normal 1078 and 760
        // viewports. Very narrow/short windows stack compactly without
        // stealing focus or creating a second native window.
        const bool twoActions=right.getWidth()>=330;
        Column l(left,first+fields+actions+footer),r(right,first+fields+buttonH+gap+footer+(terminal?buttonH+gap:0)+(twoActions?0:buttonH+gap));
        l.put(eyebrow,15);l.gap(gap);l.put(heading,headingH);l.gap(gap);
        visible(summary,summaries);if(summaries){l.put(summary,summaryH);l.gap(gap);}
        l.put(ownIdLabel,labelH);l.gap(5);l.put(supportId,fieldH);l.gap(gap);
        l.put(ownPassLabel,labelH);l.gap(5);
        auto passRow=l.take(fieldH);auto regenBox=passRow.removeFromRight(juce::jmin(120,passRow.getWidth()/3));
        passRow.removeFromRight(juce::jmin(gap,passRow.getWidth()));supportPassword.setBounds(passRow);regeneratePassword.setBounds(regenBox.withSizeKeepingCentre(regenBox.getWidth(),juce::jmin(buttonH,regenBox.getHeight())));
        visible(supportPassword,true);visible(regeneratePassword,true);l.gap(gap);
        l.put(copyLink,buttonH);l.gap(gap);
        if(canRestore){l.put(restore,buttonH);l.gap(gap);}
        visible(note,summaries);if(summaries)l.put(note,32);
        r.put(rightEyebrow,15);r.gap(gap);r.put(rightTitle,headingH);r.gap(gap);
        visible(rightSummary,summaries);if(summaries){r.put(rightSummary,summaryH);r.gap(gap);}
        r.put(targetIdLabel,labelH);r.gap(5);r.put(targetId,fieldH);r.gap(gap);
        r.put(targetPassLabel,labelH);r.gap(5);r.put(targetPassword,fieldH);r.gap(gap);
        if(twoActions){
            auto row=r.take(buttonH);auto lhs=row.removeFromLeft(juce::jmax(0,(row.getWidth()-gap)/2));
            row.removeFromLeft(juce::jmin(gap,row.getWidth()));pasteCredentials.setBounds(lhs);request.setBounds(row);
            visible(pasteCredentials,true);visible(request,true);r.gap(gap);
        }else{r.put(pasteCredentials,buttonH);r.gap(gap);r.put(request,buttonH);r.gap(gap);}
        if(terminal){r.put(close,buttonH);r.gap(gap);}
        visible(rightNote,summaries);if(summaries)r.put(rightNote,32);
    }
    void layoutSession(juce::Rectangle<int> left,juce::Rectangle<int> right,bool compact){
        for(auto* l:{&ownIdLabel,&ownPassLabel,&targetIdLabel,&targetPassLabel,&note,&rightEyebrow})visible(*l,false);
        for(auto* e:editors())visible(*e,false);
        for(auto* btn:{&request,&pasteCredentials,&copyLink,&startPhone,&regeneratePassword})visible(*btn,false);
        const bool consent=phase==Phase::awaitingApproval&&side==Side::owner;
        const bool approveVisible=face.approveFull||face.approveLimited;
        const bool normalStop=face.stopVisible&&(!consent||!face.decline);
        const bool showOpen=phase==Phase::active&&side==Side::helper;
        const bool terminal=armix::remote::terminal(phase);
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?23.f:28.f,true));
        rightTitle.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?21.f:27.f,true));
        setLabel(eyebrow,consent?L("HELP REQUEST","PERMINTAAN BANTUAN"):L("HELP SESSION","SESI BANTUAN"));
        setLabel(heading,sessionTitle);setLabel(summary,sessionSummary);setLabel(status,sessionStatus);setLabel(detail,sessionDetail);
        setLabel(rightTitle,consent?L("Mixer control","Kendali mixer"):L("Access can be revoked","Akses dapat dicabut"));
        setLabel(rightSummary,consent?(fullScope?L("Your friend can control the mixer.","Teman dapat mengatur mixer."):
            L("Your friend can adjust supported mixer controls.","Teman dapat mengatur kontrol mixer yang tersedia.")):
            L("Audio remains on your computer.","Mixer tetap berada di komputer Anda."));
        setLabel(rightNote,L("No desktop or personal file access. You can end help at any time.",
            "Tidak membuka desktop atau file pribadi. Anda bisa mengakhiri akses kapan saja."));
        caption(approve,face.approveFull?L("Allow mixer control","Izinkan kontrol mixer"):L("Allow test mixer controls","Izinkan kontrol uji terbatas"));
        caption(decline,L("Decline","Tolak"));caption(stop,L("End help","Akhiri bantuan"));
        caption(openMixer,L("Open mixer","Buka mixer"));caption(restore,L("Restore checkpoint","Pulihkan setting awal"));caption(close,L("Back to mixer","Kembali ke mixer"));
        stop.getProperties().set("armixDanger",true);
        approve.setEnabled(enabled&&wired(face.approveFull?Action::approveFull:Action::approveLimited));
        decline.setEnabled(enabled&&wired(Action::decline));stop.setEnabled(face.stopEnabled&&wired(Action::stop));
        openMixer.setEnabled(face.openMixer&&wired(Action::openMixer));restore.setEnabled(enabled&&wired(Action::restore));
        const int num=int(approveVisible)+int(face.decline)+int(normalStop)+int(showOpen)+int(face.restore)+int(terminal);
        const bool showDetail=sessionDetail.isNotEmpty();
        Column l(left,15+8+44+8+49+8+48+10+num*52+(showDetail?58:0));
        l.put(eyebrow,15);l.gap(8);l.put(heading,44);l.gap(8);l.put(summary,49);l.gap(8);
        statusBox=l.take(48);status.setBounds(statusBox.reduced(12,2));visible(status,true);l.gap(10);
        visible(detail,showDetail);if(showDetail){l.put(detail,50);l.gap(8);}
        auto key=[&](juce::TextButton& btn,bool v){visible(btn,v);if(v){l.put(btn,44);l.gap(8);}};
        key(approve,approveVisible);key(decline,face.decline);key(stop,normalStop);key(openMixer,showOpen);
        key(restore,face.restore);key(close,terminal);
        Column r(right,44+12+65+12+70);r.put(rightTitle,44);r.gap(12);r.put(rightSummary,65);r.gap(12);r.put(rightNote,70);
    }
    void hideRoleFields(){
        for(auto* label:{&rightEyebrow,&ownIdLabel,&ownPassLabel,&targetIdLabel,&targetPassLabel})visible(*label,false);
        for(auto* editor:editors())visible(*editor,false);
        for(auto* btn:{&request,&pasteCredentials,&copyLink,&openMixer,&restore,&close,&regeneratePassword})visible(*btn,false);
    }
    void layoutOtherSession(juce::Rectangle<int> left,juce::Rectangle<int> right,bool compact){
        // One active session only. Visiting the other context does not
        // expose credentials or change the accepted session authorization.
        hideRoleFields();
        for(auto* l:{&detail,&status})visible(*l,false);
        for(auto* btn:{&startPhone,&approve,&decline,&stop})visible(*btn,false);
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?23.f:29.f,true));
        rightTitle.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?21.f:27.f,true));
        rightTitle.setJustificationType(juce::Justification::centredLeft);
        rightSummary.setJustificationType(juce::Justification::centredLeft);
        rightNote.setJustificationType(juce::Justification::centredLeft);
        setLabel(eyebrow,phoneMode?L("PHONE REMOTE","REMOTE HP"):L("FRIEND HELP","BANTUAN TEMAN"));
        setLabel(heading,phoneMode?L("Friend help is in progress","Bantuan teman sedang berlangsung"):
            L("Phone remote is in progress","Remote HP sedang berlangsung"));
        setLabel(summary,L("Only one session can run at a time.","Hanya satu sesi dapat berjalan dalam satu waktu."));
        setLabel(note,L("Local mixer audio is unaffected.","Audio mixer lokal tetap berjalan."));
        setLabel(rightTitle,L("Manage the current session","Kelola sesi yang sedang berjalan"));
        setLabel(rightSummary,phoneMode?L("Return to Friend Help or end the session from the toolbar.",
            "Kembali ke Bantuan teman atau akhiri sesi dari toolbar."):
            L("Return to Phone Remote or disconnect from the toolbar.","Kembali ke Remote HP atau putuskan sesi dari toolbar."));
        setLabel(rightNote,L("No new credentials or pairing QR are issued.","Tidak ada kredensial atau QR pairing baru."));
        Column l(left,15+8+76+10+64+12+25);l.put(eyebrow,15);l.gap(8);l.put(heading,76);l.gap(10);l.put(summary,64);l.gap(12);l.put(note,25);
        Column r(right,64+12+80+12+46);r.put(rightTitle,64);r.gap(12);r.put(rightSummary,80);r.gap(12);r.put(rightNote,46);
    }
    void layoutPhone(juce::Rectangle<int> left,juce::Rectangle<int> right,bool compact){
        hideRoleFields();
        visible(detail,false);
        const bool pairing=phoneSession&&phase==Phase::inviting&&side==Side::owner;
        const bool consent=phoneSession&&phase==Phase::awaitingApproval&&side==Side::owner;
        const bool active=phoneSession&&phase==Phase::active;
        const bool busy=phoneSession&&sessionBusy();
        // No fake availability. The host advertises this role independently
        // from help, and the callback is required before enabling Start.
        const bool canOffer=!sessionBusy()&&phoneAvailable&&bool(onStartPhone)&&enabled;
        const bool approveVisible=consent&&face.approveLimited;
        const bool cancelVisible=consent&&face.decline;
        const bool stopVisible=busy&&face.stopVisible&&(!consent||!cancelVisible);
        visible(startPhone,canOffer);startPhone.setEnabled(canOffer&&mayStartPhone());
        visible(approve,approveVisible);approve.setEnabled(approveVisible&&enabled&&wired(Action::approveLimited));
        visible(decline,cancelVisible);decline.setEnabled(cancelVisible&&enabled&&wired(Action::decline));
        visible(stop,stopVisible);stop.setEnabled(stopVisible&&face.stopEnabled&&wired(Action::stop));
        stop.getProperties().set("armixDanger",!pairing);
        caption(startPhone,L("Start pairing","Mulai pairing"));caption(approve,L("Allow phone control","Izinkan kontrol HP"));
        caption(decline,L("Decline","Tolak"));caption(stop,pairing?L("Cancel pairing","Batalkan pairing"):L("Disconnect phone","Putuskan HP"));
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?23.f:29.f,true));
        rightTitle.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(compact?21.f:27.f,true));
        rightTitle.setJustificationType(juce::Justification::centredLeft);
        rightSummary.setJustificationType(juce::Justification::centredLeft);
        rightNote.setJustificationType(juce::Justification::centredLeft);
        setLabel(eyebrow,L("PHONE REMOTE","REMOTE HP"));
        setLabel(heading,L("Control the mixer from your phone","Kendalikan mixer dari HP"));
        setLabel(summary,L("Phone and computer use the same local Wi-Fi network.","HP dan komputer berada di jaringan Wi-Fi lokal yang sama."));
        setLabel(note,canOffer?L("Scan the QR from the phone, then approve the device.","Pindai QR dari HP, lalu setujui perangkat."):
            L("Not available for testing yet.","Belum tersedia untuk uji."));
        setLabel(rightTitle,L("PHONE CONTROL PERMISSION","IZIN KONTROL HP"));
        setLabel(rightSummary,L("Fader, pan and mute only.","Hanya fader, pan dan mute."));
        setLabel(rightNote,L("No desktop or file access. Audio stays local.","Tidak membuka desktop atau file. Audio tetap lokal."));
        if(pairing){
            setLabel(heading,phoneQr.isValid()?L("Pair your phone","Sambungkan HP Anda"):L("Preparing pairing...","Menyiapkan pairing..."));
            setLabel(summary,L("Use ArSon remote on the same Wi-Fi network.","Gunakan ArSon remote pada jaringan Wi-Fi yang sama."));
            setLabel(note,phoneQr.isValid()?L("One-use invitation. Approve the device next.","Undangan sekali pakai. Setujui perangkat berikutnya."):
                L("Waiting for the host to issue a pairing QR.","Menunggu host menerbitkan QR pairing."));
            setLabel(rightTitle,phoneQr.isValid()?L("Scan with ArSon remote","Pindai dengan ArSon remote"):L("Waiting for pairing QR","Menunggu QR pairing"));
            setLabel(rightSummary,L("Fader, pan and mute only.","Hanya fader, pan dan mute."));
            setLabel(rightNote,L("QR is for the phone controller only.","QR khusus pengendali HP."));
        }else if(consent){
            setLabel(heading,L("Allow this phone?","Izinkan HP ini?"));
            setLabel(summary,L("Only approve the device you scanned.","Pastikan ini perangkat yang Anda pindai."));
            setLabel(note,L("You can disconnect the phone at any time.","Anda dapat memutuskan HP kapan saja."));
            setLabel(rightTitle,L("Phone control","Kontrol HP"));
            setLabel(rightSummary,L("Allow fader, pan and mute only.","Izinkan fader, pan dan mute saja."));
            setLabel(rightNote,L("Audio continues on the computer.","Audio tetap berjalan di komputer."));
        }else if(active){
            setLabel(heading,L("Phone connected","HP terhubung"));
            setLabel(summary,L("The phone controls the permitted mixer parameters.","HP mengatur parameter mixer yang diizinkan."));
            setLabel(note,L("Disconnect to revoke controller access.","Putuskan HP untuk mencabut akses."));
            setLabel(rightTitle,L("Phone control","Kontrol HP"));
        }else if(busy){
            setLabel(heading,remote_help::phaseName(indonesian,phase));
            setLabel(summary,L("Local audio keeps running.","Audio lokal tetap berjalan."));
            setLabel(note,sessionDetail);
        }
        const bool showStatus=consent||active||(busy&&!pairing);
        setLabel(status,phonePeerLabel.isNotEmpty()?phonePeerLabel:sessionStatus);
        visible(status,showStatus);
        const int actionCount=int(canOffer)+int(approveVisible)+int(cancelVisible)+int(stopVisible);
        Column l(left,15+8+60+10+66+12+(showStatus?58:0)+actionCount*52+38);
        l.put(eyebrow,15);l.gap(8);l.put(heading,60);l.gap(10);l.put(summary,66);l.gap(12);
        if(showStatus){statusBox=l.take(48);status.setBounds(statusBox.reduced(12,2));l.gap(10);}
        auto key=[&](juce::TextButton& btn,bool show){if(show){l.put(btn,44);l.gap(8);}};
        key(startPhone,canOffer);key(approve,approveVisible);key(decline,cancelVisible);key(stop,stopVisible);
        l.put(note,38);
        const int square=juce::jmin(228,juce::jmin(right.getWidth()-12,right.getHeight()-65));
        if(pairing&&phoneQr.isValid()&&square>=phoneQr.getWidth()&&square>=phoneQr.getHeight()){
            const auto lane=right.withSizeKeepingCentre(right.getWidth(),square+62);
            phoneQrBox={lane.getCentreX()-square/2,lane.getY(),square,square};
            rightTitle.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));
            rightTitle.setJustificationType(juce::Justification::centred);
            rightSummary.setJustificationType(juce::Justification::centred);
            rightNote.setJustificationType(juce::Justification::centred);
            rightTitle.setBounds(lane.withTop(phoneQrBox.getBottom()+6).withHeight(20));
            rightSummary.setBounds(lane.withTop(phoneQrBox.getBottom()+26).withHeight(18));
            rightNote.setBounds(lane.withTop(phoneQrBox.getBottom()+44).withHeight(18));
            visible(rightTitle,true);visible(rightSummary,true);visible(rightNote,true);
        }else{
            // Never paint a mock or unscannable QR. At unusually small
            // viewports ask the operator to enlarge the workspace.
            if(pairing&&phoneQr.isValid())setLabel(rightNote,L("Enlarge the window to scan the pairing QR.","Perbesar jendela untuk memindai QR pairing."));
            Column r(right,44+12+72+12+46);r.put(rightTitle,44);r.gap(12);r.put(rightSummary,72);r.gap(12);r.put(rightNote,46);
        }
    }
    void updateLayoutAndButtons(){
        juce::Rectangle<int> left,right;bool compact=false;
        baseGeometry(left,right,compact);statusBox={};phoneQrBox={};
        // Context switching is presentation only; canonical session owner
        // remains whichever role started the authenticated session.
        if(sessionBusy()&&phoneMode!=phoneSession){layoutOtherSession(left,right,compact);return;}
        if(phoneMode){layoutPhone(left,right,compact);return;}
        rightTitle.setJustificationType(juce::Justification::centredLeft);
        rightSummary.setJustificationType(juce::Justification::centredLeft);
        rightNote.setJustificationType(juce::Justification::centredLeft);
        // Idle/terminal owner and helper forms coexist; no role-selection
        // popup. Ctrl/RTC authority remains on the existing coordinator.
        if(rotationPending()||phase==Phase::idle||armix::remote::terminal(phase)||(side==Side::owner&&phase==Phase::inviting)){
            layoutForms(left,right,compact);return;
        }
        layoutSession(left,right,compact);
    }
};

// Host-facing coordinator. Exactly one retained peer and one toolbar.
// Only accepted snapshots change the view model. Network workers may not
// call these methods directly; marshal onto the message/control owner.
class NativeRemoteHelpPresentation final:public juce::Component,private juce::Timer{
public:
    using Side=remote_help::Side;
    NativeRemoteHelpPresentation(juce::Component& mixer,const HardwareArtwork& art,bool id=true):
        mixer_(mixer),art_(art),id_(id),panel_(art){
        setOpaque(true);setComponentID("arsonlink.workspace");
        panel_.setEmbedded(true);addAndMakeVisible(panel_);
        panel_.onAction=[this](auto a){dispatch(a);};
        panel_.onCanAction=[this](auto a){return wired(a);};
        panel_.onSide=[this](Side where){selectSide(where);};
        panel_.onJoinCredentials=[this](juce::String id,juce::String password){
            if(available_&&!panel_.isPhoneMode()&&ports.onJoin){
                ports.onJoin(std::move(id),std::move(password));
            }
        };
        panel_.onEditPassword=[this](juce::String value){if(ports.onEditPassword)ports.onEditPassword(std::move(value));};
        panel_.onRegeneratePassword=[this]{if(ports.onRegeneratePassword)ports.onRegeneratePassword();};
        panel_.onStartPhone=[this]{if(ports.onStartPhone&&panel_.isPhoneMode()&&data_.phoneAvailable)ports.onStartPhone();};
        toolbar_.onMode=[this](bool phone){
            showDeck(nullptr);panel_.setPhoneMode(phone);toolbar_.setPhoneMode(phone);
            if(phone&&onPhoneContext)onPhoneContext();
            if(!phone&&onHelpContext)onHelpContext();
            refreshToolbar();refreshPanel();
        };
        toolbar_.onOpen=[this]{showDeck(nullptr);open();};
        toolbar_.onStop=[this]{stop();};
        refreshToolbar();
    }
    ~NativeRemoteHelpPresentation()override{stopTimer();}
    std::function<void()> onCloseWorkspace,onPhoneContext,onHelpContext;
    bool phoneMode()const noexcept{return panel_.isPhoneMode();}
    void setPhoneAvailable(bool ready){
        if(data_.phoneAvailable==ready)return;
        data_.phoneAvailable=ready;refreshToolbar();refreshPanel();
    }
    void paint(juce::Graphics& g)override{g.fillAll(juce::Colour(0xff171e22));}
    void resized()override{
        panel_.setBounds(getLocalBounds());
        if(deck_)deck_->setBounds(getLocalBounds());
    }
    void showDeck(juce::Component* component){
        if(deck_.getComponent()==component)return;
        if(auto* old=deck_.getComponent())removeChildComponent(old);
        deck_=component;
        if(component)addAndMakeVisible(component);
        panel_.setVisible(!component);resized();
    }
    NativeRemoteHelpToolbar& toolbar() noexcept{return toolbar_;}
    RemoteHelpPorts ports;
    bool available() const noexcept{return available_;}
    void setAvailable(bool value){
        if(available_==value)return;
        available_=value;refreshToolbar();refreshPanel();
    }
    void setIndonesian(bool id){
        if(id_==id)return;
        id_=id;refreshToolbar();refreshPanel();
    }
    bool begin(const armix::remote::HelpSnapshot& s,RemoteHelpViewData d,Side side){
        if(!ports.onStop||!presentation_.begin(s))return false;
        data_=std::move(d);side_=side;joinForm_=false;schedule();return true;
    }
    bool observe(const armix::remote::HelpSnapshot& s,RemoteHelpViewData d){
        const auto previous=presentation_.face().phase;
        if(!presentation_.observe(s))return false;
        data_=std::move(d);
        if(previous!=s.face.phase&&armix::remote::terminal(s.face.phase))joinForm_=false;
        schedule();return true;
    }
    void open(){
        (void)presentation_.open();refreshPanel();
    }
    void close(){
        (void)presentation_.close();
    }
    void stop(){
        // Authorization withdrawal is locally dispatched before feedback;
        // do not wait for a network acknowledgement or paint first.
        if(!ports.onStop)return;
        const auto ticket=presentation_.requestStop();
        if(!ticket)return;
        if(!ports.onStop(ticket))presentation_.stopNotDispatched(ticket);
        schedule();
    }
private:
    juce::Component& mixer_;
    const HardwareArtwork& art_;
    bool id_=true,available_=false,joinForm_=false;
    Side side_=Side::owner;
    NativeRemoteHelpToolbar toolbar_;
    armix::remote::HelpPresentation presentation_;
    RemoteHelpViewData data_;
    NativeRemoteHelpPanel panel_;
    juce::Component::SafePointer<juce::Component> deck_;
    void schedule(){if(!isTimerRunning())startTimer(50);}
    void timerCallback()override{
        stopTimer();
        const auto now=juce::Time::getMillisecondCounterHiRes();
        const auto invalidation=presentation_.flush(now>0?static_cast<std::uint64_t>(now):0);
        if(invalidation.toolbar)refreshToolbar();
        if(invalidation.panel)refreshPanel();
        // JUCE timers may fire a millisecond early. Preserve the pending
        // coalesced UI update rather than waiting forever for another packet.
        if(presentation_.hasPendingInvalidation())schedule();
    }
    void refreshToolbar(){toolbar_.refresh(available_,id_,presentation_,data_,side_);}
    void refreshPanel(){if(presentation_.visible()){
        auto view=data_;view.inviteReady=view.inviteReady&&bool(ports.onCopy)&&view.supportId.isNotEmpty()&&view.supportPassword.isNotEmpty();
        view.supportEditReady=view.supportEditReady&&bool(ports.onEditPassword)&&bool(ports.onRegeneratePassword);
        view.phoneAvailable=view.phoneAvailable&&bool(ports.onStartPhone);
        view.mirrorReady=view.mirrorReady&&bool(ports.onOpenMirror);
        view.restoreReady=view.restoreReady&&bool(ports.onRestore);
        panel_.refresh(available_,id_,presentation_,view,side_,joinForm_);
    }}
    bool wired(remote_help::Action a)const{
        using remote_help::Action;
        switch(a){
            case Action::invite:return bool(ports.onStartInvite);
            case Action::join:return bool(ports.onJoin);
            case Action::copyLink:case Action::copyCode:return bool(ports.onCopy);
            case Action::approveFull:case Action::approveLimited:return bool(ports.onApprove);
            case Action::decline:return bool(ports.onDecline);
            case Action::stop:return bool(ports.onStop);
            case Action::openMixer:return bool(ports.onOpenMirror);
            case Action::restore:return bool(ports.onRestore);
            case Action::closePanel:return true;
        }
        return false;
    }
    void selectSide(Side side){
        if(presentation_.face().phase!=armix::remote::HelpPhase::idle&&!armix::remote::terminal(presentation_.face().phase))return;
        const bool joinForm=side==Side::helper;
        if(side_==side&&joinForm_==joinForm)return;
        side_=side;joinForm_=joinForm;refreshPanel();
    }
    void dispatch(remote_help::Action a){
        using remote_help::Action;
        const auto f=remote_help::makeFace(remote_help::inputs(presentation_,data_,side_,joinForm_));
        if(!remote_help::permits(f,a)||!wired(a))return;
        const auto session=presentation_.session(),revision=presentation_.revision();
        if(a==Action::stop){stop();return;}
        if(a==Action::closePanel){close();if(onCloseWorkspace)onCloseWorkspace();return;}
        if(!available_)return;
        switch(a){
            case Action::invite:if(ports.onStartInvite)ports.onStartInvite();break;
            case Action::copyLink:case Action::copyCode:if(ports.onCopy)ports.onCopy(session,revision,a==Action::copyLink);break;
            case Action::approveFull:case Action::approveLimited:
                if(ports.onApprove)ports.onApprove(a==Action::approveFull?armix::remote::HelpScope::fullMixer:armix::remote::HelpScope::limitedTest,session,revision);
                break;
            case Action::decline:if(ports.onDecline)ports.onDecline(session,revision);break;
            case Action::openMixer:if(ports.onOpenMirror)ports.onOpenMirror(session,revision);break;
            case Action::restore:if(ports.onRestore)ports.onRestore(session,revision);break;
            case Action::stop:case Action::closePanel:case Action::join:break;
        }
    }
};
} // namespace armix::native_mixer
