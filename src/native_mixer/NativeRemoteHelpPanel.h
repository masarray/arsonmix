// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeAuxiliaryWindow.h"
#include "NativePanelLook.h"
#include "RemoteHelpFacePolicy.h"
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
};

struct RemoteHelpPorts final {
    // All methods are message-thread assignments to the local controller.
    // The owner validates session/revision and local consent. The UI never
    // creates a credential, grants a role or opens a network connection.
    std::function<void()> onStartInvite;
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
    s.hasPeerIdentity=p.face().peerLabelRevision!=0&&d.peerLabel.isNotEmpty()&&d.verificationPhrase.isNotEmpty();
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
        addAndMakeVisible(open);addChildComponent(stop);
        open.onClick=[this]{if(onOpen)onOpen();};
        stop.onClick=[this]{if(onStop)onStop();};
        open.setButtonText("ArSonLink");
    }
    ~NativeRemoteHelpToolbar()override{setLookAndFeel(nullptr);}
    std::function<void()> onOpen,onStop;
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
        if(open.getButtonText()!=description)open.setButtonText(description);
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
        open.setBounds(r.withTrimmedLeft(114));
    }
    void paint(juce::Graphics& g)override{
        if(getLocalBounds().isEmpty())return;
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));g.setColour(juce::Colour(0xffe2eef2));
        g.drawText("ArSonLink",getLocalBounds().withWidth(102).withTrimmedLeft(4),juce::Justification::centredLeft,true);
        g.setColour(remote_help::toneColour(tone));g.fillEllipse(105.f,float(getHeight())*.5f-3.5f,7.f,7.f);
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
    StatusButton open;juce::TextButton stop;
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
        robot=juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::smart_io_robo_pet_png,NativeMixerArtworkBinary::smart_io_robo_pet_pngSize);
        interfaceArt=juce::ImageCache::getFromMemory(NativeMixerArtworkBinary::smart_io_audio_interface_png,NativeMixerArtworkBinary::smart_io_audio_interface_pngSize);
        setupLabel(heading,23.f,true);setupLabel(summary,14.f,false);
        setupLabel(eyebrow,11.f,true);eyebrow.setColour(juce::Label::textColourId,juce::Colour(0xff81edd3));
        setupLabel(safetyNote,12.f,false);safetyNote.setColour(juce::Label::textColourId,juce::Colour(0xffb0c2c9));
        setupLabel(qrTitle,15.f,true);qrTitle.setJustificationType(juce::Justification::centred);
        setupLabel(qrSubtitle,12.f,false);qrSubtitle.setJustificationType(juce::Justification::centred);
        qrSubtitle.setColour(juce::Label::textColourId,juce::Colour(0xffb0c2c9));
        summary.setColour(juce::Label::textColourId,juce::Colour(0xffb0c2c9));
        setupLabel(status,14.f,true);setupLabel(detail,13.f,false);
        setupLabel(code,28.f,true);code.setColour(juce::Label::textColourId,juce::Colour(0xff81edd3));code.setJustificationType(juce::Justification::centred);
        setupLabel(codeCaption,12.f,true);codeCaption.setJustificationType(juce::Justification::centred);
        setupLabel(codeNote,12.f,false);codeNote.setJustificationType(juce::Justification::centred);
        for(auto* label:{&heading,&summary,&status,&detail,&code,&codeCaption,&codeNote,&eyebrow,&safetyNote,&qrTitle,&qrSubtitle})addChildComponent(*label);
        for(auto* b:buttons()){addChildComponent(*b);panelRibbonGlass(*b);}
        // Use shared action and danger optics; no custom glow or SVG variant.
        for(auto* b:{&ask,&request,&approve,&copyLink,&openMixer,&close}) {
            b->getProperties().remove("armixRibbonGlass");panelPrimary(*b);
        }
        panelDanger(stop);
        ask.setComponentID("arsonlink.ask");help.setComponentID("arsonlink.help");
        request.setComponentID("arsonlink.join");approve.setComponentID("arsonlink.approve");
        decline.setComponentID("arsonlink.decline");stop.setComponentID("arsonlink.stop");
        copyLink.setComponentID("arsonlink.copyLink");copyCode.setComponentID("arsonlink.copyCode");
        openMixer.setComponentID("arsonlink.openMixer");restore.setComponentID("arsonlink.restore");
        back.setComponentID("arsonlink.back");close.setComponentID("arsonlink.close");
        for(auto* e:{&invitation,&name,&shareLink}){
            addChildComponent(*e);e->setMultiLine(false);e->setSelectAllWhenFocused(true);
            e->setColour(juce::TextEditor::backgroundColourId,juce::Colour(0xff0a1318));
            e->setColour(juce::TextEditor::textColourId,juce::Colour(0xffe5f0f2));
            e->setColour(juce::TextEditor::outlineColourId,juce::Colour(0xff334951));
            e->setColour(juce::TextEditor::focusedOutlineColourId,juce::Colour(0xff61b9c0));
        }
        invitation.setComponentID("arsonlink.invitation");invitation.setInputRestrictions(2048);
        name.setComponentID("arsonlink.name");name.setInputRestrictions(64);
        shareLink.setReadOnly(true);shareLink.setComponentID("arsonlink.shareLink");
        shareLink.setTitle("Private invitation link");
        shareLink.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,true));
        shareLink.setColour(juce::TextEditor::textColourId,juce::Colour(0xff81edd3));
        invitation.onTextChange=name.onTextChange=[this]{syncJoinEnabled();};
        ask.onClick=[this]{send(Action::invite);};
        help.onClick=[this]{if(onSide)onSide(Side::helper);};
        request.onClick=[this]{if(onJoin&&face.showJoin&&request.isEnabled())onJoin(invitation.getText().trim(), name.getText().trim());};
        copyLink.onClick=[this]{send(Action::copyLink);};copyCode.onClick=[this]{send(Action::copyCode);};
        approve.onClick=[this]{send(face.approveFull?Action::approveFull:Action::approveLimited);};
        decline.onClick=[this]{send(Action::decline);};stop.onClick=[this]{send(Action::stop);};
        openMixer.onClick=[this]{send(Action::openMixer);};restore.onClick=[this]{send(Action::restore);};
        back.onClick=[this]{if(onSide)onSide(Side::owner);};
        close.onClick=[this]{send(Action::closePanel);};
    }
    ~NativeRemoteHelpPanel()override{setLookAndFeel(nullptr);}
    std::function<void(Action)> onAction;
    std::function<bool(Action)> onCanAction;
    std::function<void(Side)> onSide;
    std::function<void(juce::String,juce::String)> onJoin;
    // NativeAuxiliaryWindow::hide() calls reset. Only ephemeral text inputs
    // are cleared; the accepted grant, presentation reducer and peer survive.
    void reset(){invitation.clear();name.clear();}
    void setEmbedded(bool value=true){if(embedded!=value){embedded=value;updateLayoutAndButtons();repaint();}}
    void refresh(bool available,bool id,const armix::remote::HelpPresentation& p,
                 const RemoteHelpViewData& d,Side where,bool joinForm){
        const auto next=remote_help::inputs(p,d,where,joinForm);
        const auto previous=phase;
        phase=next.phase;side=where;indonesian=id;enabled=available;
        face=remote_help::makeFace(next);
        qr=(where==Side::owner&&phase==Phase::inviting&&d.inviteReady)?d.invitationQr:juce::Image();
        auto actualLink=(where==Side::owner&&phase==Phase::inviting&&d.inviteReady)?d.invitationLink:juce::String{};
        if(shareLink.getText()!=actualLink){shareLink.setText(actualLink,false);shareLink.setCaretPosition(0);}
        auto peer=remote_help::boundedText(d.peerLabel,64);
        auto phrase=remote_help::boundedText(d.verificationPhrase,64);
        auto description=remote_help::boundedText(d.detail,180);
        if(previous==Phase::idle&&phase!=Phase::idle)reset();
        auto L=[this](const char* en,const char* in){return remote_help::loc(indonesian,en,in);};
        auto title=remote_help::phaseName(id,phase), sub=juce::String{}, message=juce::String{}, state=title;
        if(phase==Phase::idle||face.showJoin){
            title=where==Side::helper?L("Help a friend","Bantu teman"):L("Mixer help","Bantuan mixer");
            sub=where==Side::helper?L("Enter the invitation sent by your friend.","Masukkan undangan dari temanmu."):
                L("Ask a trusted friend to set up your mixer.","Minta teman tepercaya membantu mengatur mixer.");
            if(!available)message=L("Remote help is not available in this build.","Bantuan jarak jauh belum tersedia pada build ini.");
        }else if(phase==Phase::inviting){
            title=where==Side::owner?L("Send invitation","Kirim undangan"):L("Request sent","Permintaan dikirim");
            sub=where==Side::owner?L("Share privately with someone you trust.","Bagikan undangan secara pribadi kepada teman tepercaya."):
                L("Your friend must approve before you can control the mixer.","Temanmu harus memberi izin sebelum kamu bisa mengatur mixer.");
            if(!d.inviteReady&&where==Side::owner)message=L("Preparing invitation...","Menyiapkan undangan...");
        }else if(phase==Phase::awaitingApproval){
            title=where==Side::owner?L("Allow your friend to help?","Izinkan temanmu membantu?"):L("Waiting for owner","Menunggu pemilik");
            state=peer+(phrase.isNotEmpty()?" | "+phrase:juce::String{});
            sub=where==Side::owner?L("Match the name and verification phrase in your private chat.","Cocokkan nama dan frasa verifikasi lewat chat pribadi."):
                L("The owner must approve on their device.","Pemilik harus memberi izin di perangkatnya.");
            if(where==Side::owner){
                message=next.fullScopeReady?
                    L("Full mixer control: Audio I/O, routing, channels and FX. No access to desktop or personal files. End help at any time.",
                      "Kendali penuh mixer: Audio I/O, routing, channel dan FX. Tidak membuka desktop atau file pribadi. Akhiri kapan saja."):
                    L("Limited development test: only the supported mixer controls. No full mixer access or computer access.",
                      "Uji pengembangan terbatas: hanya kontrol mixer yang didukung. Bukan kendali penuh atau akses komputer.");
            }
        }else if(phase==Phase::active){
            title=where==Side::owner?L("Your friend is helping","Temanmu sedang membantu"):L("Your friend's mixer","Mixer temanmu");
            state=peer+" | "+remote_help::scopeName(id,next.scope);
            sub=where==Side::owner?L("You can relax. Your friend is setting up the mixer.","Kamu boleh santai. Temanmu yang mengatur mixer."):
                L("Control the mixer within the accepted permission.","Atur mixer sesuai izin yang diberikan.");
            message=description;
            if(where==Side::helper&&!face.openMixer)
                message=L("Mixer controls are not available yet.","Kontrol mixer belum tersedia.");
        }else if(phase==Phase::disconnected||phase==Phase::reconnecting){
            sub=L("Local audio keeps running. Remote control is paused.","Audio lokal tetap berjalan. Kendali jarak jauh dijeda.");
            message=L("Reconnect only while the session remains valid.","Sambung kembali hanya selama sesi masih sah.");
        }else if(phase==Phase::ending||p.stopPending()){
            sub=L("Waiting for local access revocation. Mixer audio is unaffected.",
                  "Menunggu pencabutan akses lokal. Audio mixer tetap berjalan.");
        }else if(armix::remote::terminal(phase)){
            sub=phase==Phase::ended?L("Access revoked. The current mixer settings remain.","Akses dicabut. Setting mixer saat ini dipertahankan."):
                L("No remote access. Local audio keeps running.","Tidak ada akses jarak jauh. Audio lokal tetap berjalan.");
            message=face.showSaved?L("Latest settings saved.","Setting terakhir tersimpan."):description;
        }else{
            sub=L("The mixer stays under local control.","Mixer tetap bisa dikendalikan secara lokal.");
        }
        if(p.stopPending()){state=L("Ending help...","Mengakhiri bantuan...");}
        setLabel(heading,title);setLabel(summary,sub);setLabel(status,state);setLabel(detail,message);
        setLabel(eyebrow,L("ARSONLINK / LOCAL NETWORK","ARSONLINK / JARINGAN LOKAL"));
        setLabel(safetyNote,L("One permission. Local audio keeps running.","Satu persetujuan. Audio lokal tetap berjalan."));
        setLabel(qrTitle,L("Scan or copy the link","Pindai atau salin tautan"));
        setLabel(qrSubtitle,L("Use ArSonMix on your friend's device.","Gunakan ArSonMix di perangkat teman."));
        stop.getProperties().set("armixDanger",phase!=Phase::inviting);
        status.setColour(juce::Label::textColourId,remote_help::toneColour(face.tone));
        setLabel(code,face.copyCode?remote_help::boundedText(d.inviteCode,64):
            face.copyLink?L("Connection link","Tautan koneksi"):juce::String{});
        setLabel(codeCaption,face.copyCode?L("HELP CODE","KODE BANTUAN"):L("SCAN QR OR COPY LINK","PINDAI QR ATAU SALIN TAUTAN"));
        setLabel(codeNote,L("Single use | time limited","Sekali pakai | terbatas waktu"));
        caption(ask,armix::remote::terminal(phase)?L("Request help again","Minta bantuan lagi"):L("Request help","Minta bantuan"));
        caption(help,L("Help a friend","Bantu teman"));
        caption(request,L("Request access","Minta akses"));
        caption(copyLink,L("Copy invitation link","Salin tautan undangan"));
        caption(copyCode,L("Copy code","Salin kode"));
        caption(approve,face.approveFull?L("Allow full mixer control","Izinkan kendali penuh"):
            L("Allow limited test controls","Izinkan kontrol uji terbatas"));
        caption(decline,L("Decline","Tolak"));
        caption(stop,phase==Phase::inviting?L("Cancel invitation","Batalkan undangan"):L("End help","Akhiri bantuan"));
        caption(openMixer,L("Open mixer","Buka mixer"));
        caption(restore,L("Restore checkpoint","Pulihkan setting awal"));
        caption(back,L("Back","Kembali"));
        caption(close,L("Back to mixer","Kembali ke mixer"));
        invitation.setTextToShowWhenEmpty(L("Private invitation link","Tautan undangan pribadi"),juce::Colour(0xff829ca5));
        invitation.setTitle(L("Invitation link or code","Tautan undangan atau kode"));
        name.setTextToShowWhenEmpty(L("Your name","Nama kamu"),juce::Colour(0xff829ca5));
        name.setTitle(L("Your name","Nama kamu"));
        updateLayoutAndButtons();
        repaint();
    }
    void resized()override{updateLayoutAndButtons();}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key.getKeyCode()==juce::KeyPress::escapeKey){send(Action::closePanel);return true;}
        return false;
    }
    void paint(juce::Graphics& g)override{
        if(embedded){
            g.fillAll(juce::Colour(0xff0b1418));
            if(!card.isEmpty()){
                juce::DropShadow(juce::Colour(0x78000000),10,{0,4}).drawForRectangle(g,card);
                juce::Graphics::ScopedSaveState clip(g);
                juce::Path shape;shape.addRoundedRectangle(card.toFloat(),6.f);
                g.reduceClipRegion(shape);art.drawUtilityMetal(g,card);
            }
        }else art.drawUtilityMetal(g,getLocalBounds());
        if(!statusBox.isEmpty()){
            NativePanelLook::lcd(g,statusBox.toFloat(),juce::Colour(0xff0a1519),
                juce::Colour(0xff152529),juce::Colour(0xff32474e));
            g.setColour(remote_help::toneColour(face.tone));
            g.fillEllipse(float(statusBox.getX()+10),float(statusBox.getCentreY()-4),8.f,8.f);
        }
        if(!codeBox.isEmpty())NativePanelLook::lcd(g,codeBox.toFloat(),juce::Colour(0xff070f12),
            juce::Colour(0xff111d21),juce::Colour(0xff344950));
        if(qr.isValid()&&!qrBox.isEmpty()){
            // Exact integer-scale modules; no interpolation, no fabricated QR.
            juce::Graphics::ScopedSaveState state(g);
            g.setOpacity(1.f);g.setColour(juce::Colours::white);
            g.fillRect(qrBox);
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            const int factor=juce::jmin(qrBox.getWidth()/qr.getWidth(),qrBox.getHeight()/qr.getHeight());
            if(factor>0){
                const auto modules=qrBox.withSizeKeepingCentre(qr.getWidth()*factor,qr.getHeight()*factor);
                g.drawImage(qr,modules.toFloat(),juce::RectanglePlacement::stretchToFit);
            }
        }
        if(!greeting.isEmpty())paintGreeting(g);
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
    juce::Image robot,interfaceArt,qr;
    juce::Label heading,summary,status,detail,code,codeCaption,codeNote,eyebrow,safetyNote,qrTitle,qrSubtitle;
    juce::TextButton ask,help,request,copyLink,copyCode,approve,decline,stop,openMixer,restore,back,close;
    juce::TextEditor invitation,name,shareLink;
    remote_help::Face face{};
    Side side=Side::owner;
    Phase phase=Phase::idle;
    bool indonesian=true,enabled=false,embedded=false,heroGreeting=false;
    juce::Rectangle<int> statusBox,codeBox,greeting,card,qrBox;
    std::array<juce::TextButton*,12> buttons(){return {&ask,&help,&request,&copyLink,&copyCode,&approve,&decline,&stop,&openMixer,&restore,&back,&close};}
    static void setupLabel(juce::Label& l,float size,bool bold) {
        l.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(size,bold));
        l.setColour(juce::Label::textColourId,juce::Colour(0xffdce9ee));
        l.setJustificationType(juce::Justification::centredLeft);
        l.setBorderSize(juce::BorderSize<int>(0));
        l.setMinimumHorizontalScale(.9f);
        l.setInterceptsMouseClicks(false,false);
    }
    static void setLabel(juce::Label& l,const juce::String& s){
        if(l.getText()!=s){l.setText(s,juce::dontSendNotification);l.setTitle(s);}
    }
    static void caption(juce::TextButton& b,const juce::String& s){
        if(b.getButtonText()!=s){b.setButtonText(s);b.setTitle(s);}
    }
    void syncJoinEnabled(){
        request.setEnabled(enabled&&face.showJoin&&bool(onJoin)&&wired(Action::join)&&
            invitation.getText().trim().isNotEmpty()&&name.getText().trim().isNotEmpty());
    }
    bool wired(Action a)const{return onCanAction&&onCanAction(a);}
    void send(Action a){if(remote_help::permits(face,a)&&wired(a)&&onAction)onAction(a);}
    // Figma R5 1325:1147/1325:1231. One wide satin chassis,
    // retained native controls on the left, approved robot / actual QR on
    // the right. The whole-link editor remains selectable and can scroll;
    // the QR is never used as a substitute for the invitation link.
    void layoutHero(bool idle,bool showLink,bool showQr,bool showCode){
        const auto whole=getLocalBounds();
        const int width=juce::jmin(930,juce::jmax(0,whole.getWidth()-24));
        const bool split=width>=630;
        const int height=juce::jmin(split?480:(idle?530:640),juce::jmax(0,whole.getHeight()-20));
        const int top=juce::jmax(0,juce::jmin(100,(whole.getHeight()-height)/2));
        card={whole.getCentreX()-width/2,top,width,height};
        const int padding=split?(width>=850?34:22):14;
        const auto inner=card.reduced(padding,split?34:14);
        juce::Rectangle<int> left=inner,right;
        if(split){
            const int gutter=width>=850?30:20;
            left.setWidth((inner.getWidth()-gutter)/2);
            right=inner.withTrimmedLeft(left.getWidth()+gutter);
        }else{
            // Preserve all actions even at compact window size. Shrink the
            // illustration / QR before reducing action hit areas.
            const int leftHeight=juce::jmin(inner.getHeight(),
                idle?juce::jmin(240,inner.getHeight()*62/100):
                     juce::jmin(showCode?330:278,inner.getHeight()*65/100));
            left.setHeight(leftHeight);
            right=inner.withTrimmedTop(leftHeight+juce::jmin(10,juce::jmax(0,inner.getHeight()-leftHeight)));
        }
        heroGreeting=idle;
        statusBox={};codeBox={};greeting={};qrBox={};
        const bool extra=detail.getText().isNotEmpty();
        // Figma uses 32 px heading, 15 body, 44 px optical actions and
        // 12 px rhythm. A narrow card uses font-size/spacing reduction only.
        const int headingH=split?42:34, summaryH=split?40:34;
        const int normalKey=44;
        const int introNatural=15+headingH+summaryH+24;
        int contentHeight=introNatural+(idle?2*(normalKey+8)+32:
            15+4+54+8+2*(normalKey+8)+21+(showCode?32+normalKey+8:0));
        if(extra)contentHeight+=38;
        const float scale=juce::jmin(1.f,float(juce::jmax(0,left.getHeight()))/float(juce::jmax(1,contentHeight)));
        auto scaled=[&](int n){return juce::jmax(0,int(float(n)*scale));};
        const int actionH=scaled(normalKey),gap=scaled(8);
        auto r=left.withSizeKeepingCentre(left.getWidth(),juce::jmin(left.getHeight(),scaled(contentHeight)));
        auto take=[&](int h){auto box=r.removeFromTop(juce::jmin(r.getHeight(),scaled(h)));return box;};
        auto space=[&](int h){r.removeFromTop(juce::jmin(r.getHeight(),scaled(h)));};
        auto vis=[](juce::Component& c,bool v){if(c.isVisible()!=v)c.setVisible(v);};
        auto place=[&](juce::Component& c,bool v,int h){if(v)c.setBounds(take(h));vis(c,v);};
        auto key=[&](juce::TextButton& btn,bool v,bool e){
            if(v){btn.setBounds(r.removeFromTop(juce::jmin(r.getHeight(),actionH)));r.removeFromTop(juce::jmin(gap,r.getHeight()));}
            vis(btn,v);btn.setEnabled(e);
        };
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(split?32.f:26.f,true));
        summary.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(15.f,false));
        codeCaption.setJustificationType(juce::Justification::centredLeft);
        codeNote.setJustificationType(juce::Justification::centredLeft);
        place(eyebrow,true,15);space(7);
        place(heading,true,headingH);space(5);
        place(summary,summary.getText().isNotEmpty(),summaryH);space(12);
        if(extra){place(detail,true,30);space(8);}else vis(detail,false);
        if(idle){
            vis(codeCaption,false);vis(code,false);vis(codeNote,false);vis(shareLink,false);
            key(ask,face.showChoices,enabled&&wired(Action::invite));
            key(help,true,enabled&&wired(Action::join));
            space(9);place(safetyNote,true,23);
            if(!right.isEmpty())greeting=right;
        }else{
            vis(ask,false);vis(help,false);vis(safetyNote,false);
            setLabel(codeCaption,face.copyCode?
                remote_help::loc(indonesian,"HELP CODE / CONNECTION LINK","KODE BANTUAN / TAUTAN KONEKSI"):
                remote_help::loc(indonesian,"CONNECTION LINK","TAUTAN KONEKSI"));
            place(codeCaption,true,15);space(4);
            place(code,showCode,32);
            place(shareLink,showLink,54);if(!showLink)space(54);space(8);
            key(copyLink,face.copyLink,enabled&&wired(Action::copyLink));if(!face.copyLink)space(normalKey+8);
            key(copyCode,face.copyCode,enabled&&wired(Action::copyCode));
            key(stop,face.stopVisible,face.stopEnabled&&wired(Action::stop));
            place(codeNote,true,21);
            // Actual QR only. Fit whole modules; if the window cannot show
            // even one pixel per module, keep the real selectable link usable.
            const int available=juce::jmin(228,juce::jmin(right.getWidth()-12,right.getHeight()-54));
            if(showQr&&available>=qr.getWidth()&&available>=qr.getHeight()){
                const auto qrLane=right.withSizeKeepingCentre(right.getWidth(),available+48);
                qrBox={qrLane.getCentreX()-available/2,qrLane.getY(),available,available};
                qrTitle.setBounds(qrLane.withTop(qrBox.getBottom()+8).withHeight(20));
                qrSubtitle.setBounds(qrLane.withTop(qrBox.getBottom()+29).withHeight(19));
            }
        }
        vis(qrTitle,!qrBox.isEmpty());vis(qrSubtitle,!qrBox.isEmpty());
        vis(status,false);vis(invitation,false);vis(name,false);
        for(auto* btn:{&request,&approve,&decline,&openMixer,&restore,&back,&close})vis(*btn,false);
        if(idle){vis(copyLink,false);vis(copyCode,false);vis(stop,false);}
    }
    void updateLayoutAndButtons(){
        // Build a single retained form. All geometry comes from visible slots;
        // no fixed-height popup blank area and no control reconstruction.
        const bool terminal=armix::remote::terminal(phase);
        const bool greetingVisible=phase==Phase::idle&&side==Side::owner;
        const bool statusVisible=phase!=Phase::idle&&phase!=Phase::inviting&&!face.showJoin;
        const bool codeVisible=side==Side::owner&&phase==Phase::inviting&&face.copyLink;
        const bool showQr=codeVisible&&qr.isValid();
        if(embedded&&(greetingVisible||(side==Side::owner&&phase==Phase::inviting))){
            layoutHero(greetingVisible,codeVisible&&shareLink.getText().isNotEmpty(),showQr,codeVisible&&face.copyCode);
            return;
        }
        heroGreeting=false;
        for(auto* label:{&eyebrow,&safetyNote,&qrTitle,&qrSubtitle})if(label->isVisible())label->setVisible(false);
        heading.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(23.f,true));
        summary.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,false));
        codeCaption.setJustificationType(juce::Justification::centred);
        codeNote.setJustificationType(juce::Justification::centred);
        const bool showLink=codeVisible&&shareLink.getText().isNotEmpty();
        const bool inviteAgain=terminal&&face.showChoices&&!face.showJoin;
        const bool joinAgain=terminal&&!face.showJoin;
        const bool normalStop=face.stopVisible&&!(phase==Phase::awaitingApproval&&side==Side::owner);
        const bool showAsk=!terminal&&face.showChoices;
        const bool showHelp=!terminal&&phase==Phase::idle&&side==Side::owner;
        const bool showOpen=phase==Phase::active&&side==Side::helper;
        const int gap=8,keyHeight=44;
        int natural=40;
        auto measure=[&](bool visible,int h){if(visible)natural+=h+gap;};
        measure(true,30);measure(summary.getText().isNotEmpty(),32);
        measure(greetingVisible,78);measure(statusVisible,44);
        measure(codeVisible,showQr?180:(showLink?124:96));
        measure(detail.getText().isNotEmpty(),phase==Phase::awaitingApproval?64:34);
        measure(showAsk,keyHeight);measure(showHelp,keyHeight);
        measure(face.showJoin,50);measure(face.showJoin,46);measure(face.showJoin,keyHeight);
        measure(face.copyLink,keyHeight);measure(face.copyCode,keyHeight);
        measure(face.approveFull||face.approveLimited,keyHeight);measure(face.decline,keyHeight);
        measure(showOpen,keyHeight);measure(normalStop,keyHeight);
        measure(face.showJoin,keyHeight);measure(terminal&&!face.showJoin,keyHeight);
        measure(face.restore&&!face.showJoin,keyHeight);measure(inviteAgain||joinAgain,keyHeight);
        natural-=gap;
        const auto whole=getLocalBounds();
        if(embedded){
            const auto margin=whole.reduced(12,10);
            const int width=juce::jmin(560,margin.getWidth());
            const int height=juce::jmin(natural,margin.getHeight());
            card={margin.getCentreX()-width/2,margin.getY()+juce::jmin(24,juce::jmax(0,margin.getHeight()-height)),width,height};
        }else card=whole;
        auto r=card.reduced(20,18);
        // Smaller workspaces reduce row spacing and vertical padding before
        // touching control height. Every visible child remains inside the card.
        const int totalNatural=juce::jmax(1,natural-40);
        const float scale=juce::jmin(1.f,float(juce::jmax(0,r.getHeight()))/float(totalNatural));
        const int actualGap=juce::jmax(2,int(gap*scale));
        auto space=[&](int h){
            auto result=r.removeFromTop(juce::jmin(r.getHeight(),juce::jmax(0,int(h*scale))));
            r.removeFromTop(juce::jmin(actualGap,r.getHeight()));return result;
        };
        auto place=[&](juce::Component& c,bool visible,int h){
            if(visible)c.setBounds(space(h));
            if(c.isVisible()!=visible)c.setVisible(visible);
        };
        auto key=[&](juce::TextButton& b,bool v,bool e){place(b,v,keyHeight);b.setEnabled(e);};
        statusBox={};codeBox={};greeting={};qrBox={};
        place(heading,true,30);
        place(summary,summary.getText().isNotEmpty(),32);
        if(greetingVisible)greeting=space(78);
        if(statusVisible){statusBox=space(44);status.setBounds(statusBox.withTrimmedLeft(25).withTrimmedRight(8));}
        status.setVisible(statusVisible);
        if(codeVisible){
            codeBox=space(showQr?180:(showLink?124:96));
            auto box=codeBox.reduced(10,7);
            if(showQr){
                const int sideSize=juce::jmin(box.getHeight(),juce::jmin(160,box.getWidth()/2));
                auto lane=box.removeFromLeft(sideSize);
                qrBox=lane.withSizeKeepingCentre(sideSize,sideSize);
                box.removeFromLeft(juce::jmin(10,box.getWidth()));
            }
            codeCaption.setBounds(box.removeFromTop(juce::jmin(20,box.getHeight())));
            code.setBounds(box.removeFromTop(juce::jmin(showLink?32:42,box.getHeight())));
            if(showLink)shareLink.setBounds(box.removeFromTop(juce::jmin(44,box.getHeight())));
            codeNote.setBounds(box);
        }
        code.setVisible(codeVisible);codeCaption.setVisible(codeVisible);codeNote.setVisible(codeVisible);
        shareLink.setVisible(showLink);
        place(detail,detail.getText().isNotEmpty(),phase==Phase::awaitingApproval?64:34);
        if(!terminal)key(ask,showAsk,enabled&&wired(Action::invite));
        if(!terminal)key(help,showHelp,enabled&&wired(Action::join));
        place(invitation,face.showJoin,50);place(name,face.showJoin,46);key(request,face.showJoin,false);syncJoinEnabled();
        key(copyLink,face.copyLink,enabled&&wired(Action::copyLink));key(copyCode,face.copyCode,enabled&&wired(Action::copyCode));
        key(approve,face.approveFull||face.approveLimited,enabled&&wired(face.approveFull?Action::approveFull:Action::approveLimited));
        key(decline,face.decline,enabled&&wired(Action::decline));
        key(openMixer,showOpen,face.openMixer&&wired(Action::openMixer));
        key(stop,normalStop,face.stopEnabled&&wired(Action::stop));
        key(back,face.showJoin,true);
        key(close,terminal&&!face.showJoin,true);
        key(restore,face.restore&&!face.showJoin,enabled&&wired(Action::restore));
        if(terminal){
            if(inviteAgain||joinAgain){
                auto row=space(keyHeight);
                if(inviteAgain&&joinAgain){ask.setBounds(row.removeFromLeft((row.getWidth()-actualGap)/2));row.removeFromLeft(actualGap);help.setBounds(row);}
                else if(inviteAgain)ask.setBounds(row);else help.setBounds(row);
            }
            ask.setVisible(inviteAgain);help.setVisible(joinAgain);
            ask.setEnabled(enabled&&wired(Action::invite));help.setEnabled(enabled&&wired(Action::join));
        }
    }
    void paintGreeting(juce::Graphics& g){
        juce::Graphics::ScopedSaveState state(g);
        g.setOpacity(1.f);
        auto r=greeting.toFloat();
        if(heroGreeting){
            // Figma original scene 116.48 x 54.6 at 2.6x. Keep the approved
            // transparent sprite proportions independent of chassis aspect.
            const float sceneW=juce::jmax(0.f,juce::jmin(303.f,r.getWidth()-16.f));
            const float sceneH=sceneW*(54.6f/116.48f);
            const float bubbleW=juce::jmax(0.f,juce::jmin(276.f,r.getWidth()-16.f));
            const float bubbleH=bubbleW*(58.f/184.f);
            const float total=sceneH+bubbleH+18.f;
            const float k=juce::jmin(1.f,r.getHeight()/juce::jmax(1.f,total));
            const float sw=sceneW*k,sh=sceneH*k,bw=bubbleW*k,bh=bubbleH*k;
            const auto scene=juce::Rectangle<float>(r.getCentreX()-sw*.5f,
                r.getCentreY()-(sh+bh+18.f*k)*.5f,sw,sh);
            const auto robo=scene.withTrimmedLeft(sw*.625f).withTrimmedRight(sw*.024f).withTrimmedBottom(sh*.03f);
            if(robot.isValid())g.drawImage(robot,robo,juce::RectanglePlacement::centred);
            auto device=scene.withWidth(sw*.702f).removeFromBottom(sh*.38f);
            if(interfaceArt.isValid())g.drawImage(interfaceArt,device,juce::RectanglePlacement::centred);
            const auto bubble=juce::Rectangle<float>(r.getCentreX()-bw*.5f,scene.getBottom()+18.f*k,bw,bh);
            if(!bubble.isEmpty()){
                juce::Path shell;shell.addRoundedRectangle(bubble,11.f);
                shell.addTriangle(bubble.getX()+10.f,bubble.getBottom()-10.f,bubble.getX()+1.f,bubble.getBottom()+4.f,bubble.getX()+25.f,bubble.getBottom()-1.f);
                g.setColour(juce::Colour(0x78000000));g.fillPath(shell,juce::AffineTransform::translation(0.f,3.f));
                g.setGradientFill(juce::ColourGradient(juce::Colour(0xff15282a),0,bubble.getY(),juce::Colour(0xff080e11),0,bubble.getBottom(),false));g.fillPath(shell);
                g.setColour(juce::Colour(0xff4d8f82));g.strokePath(shell,juce::PathStrokeType(.9f));
                g.setColour(juce::Colour(0xffeff9fc));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(juce::jmax(12.f,19.f*k),true));
                g.drawFittedText(remote_help::loc(indonesian,"Relax, I'm here with you.","Tenang, saya temani."),bubble.toNearestInt().reduced(9,2),juce::Justification::centred,2);
            }
            return;
        }
        const float sceneWidth=juce::jmin(158.f,r.getWidth()*.36f);
        auto slot=r.removeFromLeft(sceneWidth);
        // Full pet PNG includes body and feet. The similarly named front PNG
        // is a helmet sprite only; drawing it as the complete robot was wrong.
        const auto robo=slot.withTrimmedLeft(sceneWidth*.52f).withTrimmedBottom(3.f);
        if(robot.isValid())g.drawImage(robot,robo,juce::RectanglePlacement::centred);
        auto device=slot.withTrimmedRight(sceneWidth*.28f).removeFromBottom(slot.getHeight()*.56f);
        if(interfaceArt.isValid())g.drawImage(interfaceArt,device,juce::RectanglePlacement::centred);
        const auto b=r.reduced(9.f,9.f).withWidth(juce::jmax(0.f,juce::jmin(230.f,r.getWidth()-18.f)));
        if(b.isEmpty())return;
        const float cy=b.getY()+b.getHeight()*.67f;
        juce::Path shell;
        shell.addRoundedRectangle(b,11.f);
        shell.addTriangle(b.getX()+7.f,cy-5.f,b.getX()-9.f,cy+9.f,b.getX()+7.f,cy+9.f);
        g.setColour(juce::Colour(0x78000000));g.fillPath(shell,juce::AffineTransform::translation(0.f,2.f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff15272b),0,b.getY(),juce::Colour(0xff080e11),0,b.getBottom(),false));
        g.fillPath(shell);
        g.setColour(juce::Colour(0xff416863));g.strokePath(shell,juce::PathStrokeType(.8f));
        g.setColour(juce::Colour(0xffe8f0f2));g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,true));
        g.drawFittedText(remote_help::loc(indonesian,"Relax, I'm here with you.","Tenang, saya temani."),b.toNearestInt().reduced(8,2),juce::Justification::centred,2);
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
        panel_.onJoin=[this](juce::String invitation,juce::String label){
            if(available_&&joinForm_&&side_==Side::helper&&(presentation_.face().phase==armix::remote::HelpPhase::idle||armix::remote::terminal(presentation_.face().phase))&&ports.onJoin)
                ports.onJoin(std::move(invitation),std::move(label));
        };
        toolbar_.onOpen=[this]{showDeck(nullptr);open();};
        toolbar_.onStop=[this]{stop();};
        refreshToolbar();
    }
    ~NativeRemoteHelpPresentation()override{stopTimer();}
    std::function<void()> onCloseWorkspace;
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
        auto view=data_;view.inviteReady=view.inviteReady&&bool(ports.onCopy);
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
