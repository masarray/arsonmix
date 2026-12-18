// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include "../NativeTitaniumFxControls.h"
#include "../NativeFxWin32Owner.h"
#include "../NativePopupPlacement.h"
#include "NativeMixerArtworkBinary.h"
#include "SmartIoRobotMotion.h"
#include "SmartIoBubbleMotion.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include <optional>

namespace armix::native_mixer {
// Presentation only. The caller supplies the lifecycle receipt; the timer
// never advances Preparing to Ready and never touches the audio engine.
class NativeSmartIoToast final : public juce::Component, private juce::Timer {
public:
    static constexpr int minimumWidth=168,preferredWidth=334,preferredHeight=84,recoveryHeight=114;
    enum class Stage { standby, detected, inputPreparing, preparing, deviceReady, routeReady, recovery, vocalPreparing, vocalReady, advice, sessionRestored, speech };
    static constexpr juce::uint32 idleDelayMs=1800,idleFadeMs=220;
    static constexpr float idleSurfaceAlpha(juce::uint32 idleMs) noexcept{
        if(idleMs<=idleDelayMs)return 1.f;
        const auto easing=idleMs>=idleDelayMs+idleFadeMs?1.f:float(idleMs-idleDelayMs)/float(idleFadeMs);
        return 1.f-.64f*easing;
    }
    static bool useIndonesian(juce::String language,juce::String region){
        language=language.trim().toLowerCase().replaceCharacter('_','-');
        region=region.trim().toUpperCase();
        return language=="id"||language=="in"||language.startsWith("id-")||
            language=="indonesian"||region=="ID"||region=="INDONESIA";
    }
    juce::String local(const char* en,const char* id)const {
        return juce::String::fromUTF8(indonesian?id:en);
    }
    NativeSmartIoToast() {
        // The painted body is the drag target; buttons sit above it.
        // Transparent corners and the shadow still pass input through.
        setInterceptsMouseClicks(false,true);
        setWantsKeyboardFocus(false);
        grip.onDoubleClick=[this]{if(!languagePending&&onDeviceShortcut)onDeviceShortcut();};
        addAndMakeVisible(grip);
        addAndMakeVisible(close);
        addAndMakeVisible(audioActions);
        audioActions.setInterceptsMouseClicks(false,true);
        audioActions.addChildComponent(useDevice);audioActions.addChildComponent(manual);
        addChildComponent(languageId);addChildComponent(languageEn);
        languageId.setComponentID("mixer.smartIo.languageId");
        languageEn.setComponentID("mixer.smartIo.languageEn");
        languageId.onClick=[this]{chooseLanguage(true);};
        languageEn.onClick=[this]{chooseLanguage(false);};
        useDevice.setComponentID("mixer.smartIo.useDevice");manual.setComponentID("mixer.smartIo.manual");
        useDevice.onClick=[this]{if(phase==Stage::standby&&inputOffer){if(onConnectInput)onConnectInput();}
            else if(phase==Stage::standby&&quietMicOffer){if(onQuietMicGain)onQuietMicGain(true);}
            else if(phase==Stage::standby&&soundPadOffer){if(onStarterSoundPad)onStarterSoundPad(true);}
            else if(phase==Stage::standby&&vocalOffer){if(onPrepareVocal)onPrepareVocal(false);}
            else if(phase==Stage::recovery&&onUseDevice)onUseDevice();};
        manual.onClick=[this]{
            if(phase==Stage::standby&&inputOffer){if(onDeferInput)onDeferInput();}
            else if(phase==Stage::standby&&quietMicOffer){if(onQuietMicGain)onQuietMicGain(false);}
            else if(phase==Stage::standby&&soundPadOffer){if(onStarterSoundPad)onStarterSoundPad(false);}
            else if(phase==Stage::standby&&vocalOffer){if(onPrepareVocal)onPrepareVocal(true);}
            else if(phase==Stage::recovery&&onManual)onManual();
        };
#if JUCE_WINDOWS
        grip.desktopPointer=[this](juce::Point<int>& out){
            armix::ui::win32::PopupDragPoint p;
            if(!isOnDesktop()||!armix::ui::win32::getPopupCursorPosition(p))return false;
            out={p.x,p.y};return true;
        };
#endif
        grip.onStart=[this](juce::Point<int> pointer){
            dragHeld=true;dragged=false;dragOrigin=getPosition();
#if JUCE_WINDOWS
            desktopDragValid=false;
            if(auto* peer=getPeer();isOnDesktop()&&peer&&grip.usesDesktopPointer())
                desktopDragValid=armix::ui::win32::beginPopupDrag(peer->getNativeHandle(),
                    {pointer.x,pointer.y},desktopDragAnchor);
#else
            juce::ignoreUnused(pointer);
#endif
            keepSurfaceOpaque(juce::Time::getMillisecondCounter());
        };
        grip.onMove=[this](juce::Point<int> delta,juce::Point<int> pointer){
            if(delta==juce::Point<int>{}&&!dragged)return;
            const auto next=dragOrigin+delta;
#if JUCE_WINDOWS
            if(isOnDesktop()){
                if(auto* peer=getPeer();peer&&desktopDragValid&&grip.usesDesktopPointer())
                    dragged=armix::ui::win32::movePopupDuringDrag(peer->getNativeHandle(),
                        {pointer.x,pointer.y},desktopDragAnchor)||dragged;
                return;
            }
#else
            juce::ignoreUnused(pointer);
#endif

            if(placement.isEmpty())return;
            const int travelX=juce::jmax(0,placement.getWidth()-getWidth());
            const int travelY=juce::jmax(0,placement.getHeight()-getHeight());
            const int x=juce::jlimit(0,travelX,next.x-placement.getX());
            const int y=juce::jlimit(0,travelY,next.y-placement.getY());
            if(travelX>0)relative.x=float(x)/float(travelX);
            if(travelY>0)relative.y=float(y)/float(travelY);
            dragged=true;setTopLeftPosition(placement.getX()+x,placement.getY()+y);
        };
        grip.onEnd=[this]{
            dragHeld=false;
#if JUCE_WINDOWS
            if(isOnDesktop()){
                // The native HWND is the drag owner. Read its actual final pixel
                // position instead of JUCE's potentially stale drag-start bounds.
                if(dragged)if(const auto position=readDesktopPosition()){
                    desktopPosition=*position;
                    layoutDesktop();
                    if(desktopPosition&&desktopPositionFile!=juce::File{}&&
                       desktopPositionFile.getParentDirectory().createDirectory().wasOk())
                        static_cast<void>(desktopPositionFile.replaceWithText(
                            juce::String(desktopPosition->x)+","+juce::String(desktopPosition->y)));
                }
                desktopDragValid=false;dragged=false;
                return;
            }
#endif
            if(dragged)relayoutPlacement();
            if(dragged&&positionFile!=juce::File{}&&positionFile.getParentDirectory().createDirectory().wasOk()){
                // Store once on release, never on resize, animation or audio readback.
                static_cast<void>(positionFile.replaceWithText(juce::String(relative.x,6)+","+juce::String(relative.y,6)));
            }
            dragged=false;
        };
        close.setComponentID("mixer.smartIo.dismiss");
        close.setTitle("Hide Audio Asistant");
        close.setDescription("Hides the assistant without changing audio");
        close.setTooltip("Hide Audio Asistant");
        close.onClick=[this]{dismissed=true;pendingRestoreDetail.clear();clearStatus();syncVisibility();};
        setVisible(false);
    }
    ~NativeSmartIoToast() override {
#if JUCE_WINDOWS
        // Native hit testing refers to our controls. Retire the peer before
        // members are destroyed (the hook removes itself on WM_NCDESTROY).
        armix::ui::win32::removePopupOwnerMoveObserver(desktopOwner,this);
        if(isOnDesktop())removeFromDesktop();
#endif
    }
    void setPositionFile(juce::File file){
        positionFile=std::move(file);
        languageFile=positionFile.getSiblingFile("audio-assistant-language-v1.txt");
        const auto saved=languageFile.existsAsFile()&&languageFile.getSize()<=8?
            languageFile.loadFileAsString().trim():juce::String{};
        languagePending=saved!="id"&&saved!="en";
        if(!languagePending)indonesian=saved=="id";
        syncLanguageControls();
#if JUCE_WINDOWS
        desktopPositionFile=positionFile.getSiblingFile("audio-assistant-desktop-v1.txt");
        if(desktopPositionFile.existsAsFile()&&desktopPositionFile.getSize()<=48){
            const auto parts=juce::StringArray::fromTokens(desktopPositionFile.loadFileAsString().trim(),",","");
            const auto coord=[](const juce::String& value)->std::optional<int>{
                const auto digits=value.startsWithChar('-')?value.substring(1):value;
                if(digits.isEmpty()||digits.length()>6||!digits.containsOnly("0123456789"))return {};
                return value.getIntValue();
            };
            if(parts.size()==2){
                const auto x=coord(parts[0]),y=coord(parts[1]);
                if(x&&y)desktopPosition=juce::Point<int>{*x,*y};
            }
        }
#endif
        if(!positionFile.existsAsFile()||positionFile.getSize()>80)return;
        const auto fields=juce::StringArray::fromTokens(positionFile.loadFileAsString().trim(),",","");
        if(fields.size()!=2)return;
        // Persist only finite ratios; reject malformed or foreign settings.
        const auto parse=[](const juce::String& s)->std::optional<float>{
            if(s.isEmpty()||!s.containsOnly("0123456789.")||s.containsOnly(".")||
               s.indexOfChar('.')!=s.lastIndexOfChar('.'))return {};
            const auto n=s.getFloatValue();
            if(!std::isfinite(n)||n<0.f||n>1.f)return {};
            return n;
        };
        const auto x=parse(fields[0]),y=parse(fields[1]);
        if(x&&y)relative={*x,*y};
    }
    bool tryOwnedDesktop(juce::Component& owner,juce::Rectangle<int> safeScreenArea) {
#if JUCE_WINDOWS
        auto* peer=owner.getPeer();
        if(!peer||!owner.isShowing()||safeScreenArea.isEmpty())return false;
        auto* handle=peer->getNativeHandle();
        if(!handle||handle==desktopFailedOwner)return false;
        const auto nextOwner=owner.getScreenBounds();
        if(isOnDesktop()&&desktopOwner==handle){
            if(desktopOwnerBounds!=nextOwner){
                desktopOwnerBounds=nextOwner;
                layoutDesktop();
            }
            return true;
        }
        desktopOwnerBounds=nextOwner;
        auto* parent=getParentComponent();
        const bool wasVisible=isVisible();
        setVisible(false);
        armix::ui::win32::removePopupOwnerMoveObserver(desktopOwner,this);
        desktopOwnerMoving=false;
        if(isOnDesktop())removeFromDesktop();
        else if(parent){
            fallbackParent=parent;
            parent->removeChildComponent(this);
        }
        setAlwaysOnTop(false);
        setName("ArSonMix Audio Asistant");
        layoutDesktop();
        addToDesktop(juce::ComponentPeer::windowIsTemporary|
                     juce::ComponentPeer::windowIgnoresKeyPresses);
        auto* popup=getPeer();
        const auto applyHit=[](void* context,double nx,double ny) noexcept{
            auto& toast=*static_cast<NativeSmartIoToast*>(context);
            const juce::Point<int> p{int(nx*toast.getWidth()),int(ny*toast.getHeight())};
            if(nx<0||ny<0||nx>=1||ny>=1)return false;
            if(toast.grip.isVisible()&&toast.grip.hitTest(p.x,p.y))return true;
            if(toast.close.isVisible()&&toast.close.getBounds().contains(p)&&
               toast.close.hitTest(p.x-toast.close.getX(),p.y-toast.close.getY()))return true;
            return (toast.useDevice.isVisible()&&toast.useDevice.getBounds().contains(p))||
                   (toast.manual.isVisible()&&toast.manual.getBounds().contains(p));
        };
        const auto ownerMove=[](void* context,bool moving){
            static_cast<NativeSmartIoToast*>(context)->ownerMoveChanged(moving);
        };
        if(!popup||!armix::ui::win32::attachOwnedPopup(popup->getNativeHandle(),handle)||
           !armix::ui::win32::installPassivePopupInput(popup->getNativeHandle(),this,applyHit)||
           !armix::ui::win32::installPopupOwnerMoveObserver(handle,this,ownerMove)){
            desktopOwner=nullptr;desktopFailedOwner=handle;
            removeFromDesktop();
            setAlwaysOnTop(true);
            if(fallbackParent)fallbackParent->addChildComponent(*this);
            setVisible(wasVisible);
            return false;
        }
        desktopOwner=handle;
        desktopOwnerComponent=&owner;
        setVisible(wasVisible);
        return true;
#else
        juce::ignoreUnused(owner,safeScreenArea);
        return false;
#endif
    }
    void placeIn(juce::Rectangle<int> area,int width){
#if JUCE_WINDOWS
        if(isOnDesktop()){layoutDesktop();return;}
#endif
        placement=area;
        if(dragHeld)return;
        const int height=std::min(area.getHeight(),hasActions()?recoveryHeight:preferredHeight);
        setBounds(area.getX()+juce::roundToInt(juce::jmax(0,area.getWidth()-width)*relative.x),
                  area.getY()+juce::roundToInt(juce::jmax(0,area.getHeight()-height)*relative.y),width,height);
    }
    std::function<void()> onUseDevice,onManual,onConnectInput,onDeferInput,onDeviceShortcut;
    std::function<void(bool)> onPrepareVocal,onStarterSoundPad,onQuietMicGain;
    void offerDeviceSwitch(){
        offerRecovery({},local("Choose another input and output.","Pilih perangkat masuk dan keluar yang baru."));
        if(!recoveryShowing())return;
        switchPrompt=true;needsManualHelp=false;
        useDevice.setButtonText(local("Yes","Ya"));
        manual.setButtonText(local("No","Tidak"));
        useDevice.setVisible(true);manual.setVisible(true);
        setTitle(caption());resized();repaint();
    }
    void setStarterSoundPadOffer(bool available,bool hasStarterEffects=false){
        hasStarterEffects=available&&hasStarterEffects;
        if(soundPadOffer==available&&soundPadHasStarterEffects==hasStarterEffects)return;
        soundPadOffer=available;
        soundPadHasStarterEffects=hasStarterEffects;
        if(available)keepSurfaceOpaque(juce::Time::getMillisecondCounter());
        if(phase==Stage::standby)refreshIdle();
    }
    bool canOfferContextHelp() const noexcept {
        return isVisible()&&!dismissed&&!languagePending&&phase==Stage::standby&&!inputOffer&&!quietMicOffer&&!soundPadOffer;
    }
    bool showQuietMicOffer(){
        if(!isVisible()||dismissed||languagePending||phase!=Stage::standby||inputOffer||soundPadOffer||quietMicOffer)return false;
        setQuietMicOffer(true);
        keepSurfaceOpaque(juce::Time::getMillisecondCounter());
        return true;
    }
    void setQuietMicOffer(bool active){
        if(quietMicOffer==active)return;
        quietMicOffer=active;
        if(phase==Stage::standby)refreshIdle();
    }
    void setVocalOffer(bool available){
        if(vocalOffer==available)return;
        vocalOffer=available;
        if(phase==Stage::standby)refreshIdle();
    }
    bool inputRoutingInProgress() const noexcept{return phase==Stage::inputPreparing;}
    bool hasPriorityDevicePrompt() const noexcept {return phase==Stage::recovery||phase==Stage::preparing;}
    bool canNarratePassive() const noexcept {
        return isVisible()&&!dismissed&&!languagePending&&((phase==Stage::standby&&!quietMicOffer&&!soundPadOffer)||phase==Stage::advice);
    }
    void offerRestoredSession(const juce::String& detail){
        pendingRestoreDetail=detail;
        showRestoredSessionIfIdle();
    }
    void setInputOffer(const juce::String& input={}){
        if(inputOfferName==input)return;
        inputOfferName=input;
        inputOffer=input.isNotEmpty();
        if(phase==Stage::standby)refreshIdle();
    }
    juce::Component& choiceAnchor() noexcept {return useDevice;}
    enum class StartupPurpose { output, device };
    void offerStartup(const juce::String& deviceName,bool choices,const juce::String& detail,
                      bool recommended=false,StartupPurpose purpose=StartupPurpose::output){
        offerRecovery(deviceName,detail);
        if(!recoveryShowing())return;
        startupPrompt=true;startupPurpose=purpose;
        recommendedStartup=recommended&&choices&&purpose==StartupPurpose::output;
        needsManualHelp=!choices&&detail!="Looking for your audio device";
        useDevice.setButtonText(startupActionCaption());
        setTitle(caption());
        useDevice.setVisible(choices);
        resized();repaint();
    }
    void setDeviceSwitchCancel(){switchChoosing=true;manual.setButtonText(local("Cancel","Batal"));}
    void offerAsioReturn(const juce::String& device){
        offerRecovery(device,local("ASIO detected. Switch back?","ASIO terdeteksi. Mau saya sambungkan kembali?"));
        if(!recoveryShowing())return;
        useDevice.setButtonText(local("Return to ASIO","Pakai ASIO"));
        manual.setButtonText(local("Not now","Nanti saja"));
    }
    void offerRecovery(const juce::String& suggested,const juce::String& reason={}){
        if(!isVisible()||dismissed)return;
        startupPrompt=false;recommendedStartup=false;switchPrompt=false;switchChoosing=false;standbyConsent=false;
        manual.setButtonText(local("Manual setup","Atur manual"));
        needsManualHelp=suggested.isEmpty()&&reason!="Looking for a replacement output";
        useDevice.setButtonText(local("Use this device","Pakai perangkat ini"));
        // Stay visible during the episode; a timer never accepts a device.
        present(Stage::recovery,suggested.isNotEmpty()?suggested:juce::String("Audio Asistant"),
                reason.isNotEmpty()?reason:suggested.isNotEmpty()?juce::String("Device disconnected"):juce::String("No safe output suggestion"));
        useDevice.setVisible(suggested.isNotEmpty());
        manual.setVisible(true);resized();
    }
    void offerStandbyOutput(const juce::String& endpoint,const juce::String& detail,bool exactOffer=false){
        offerRecovery(endpoint,detail);
        if(!recoveryShowing())return;
        needsManualHelp=false;
        standbyConsent=exactOffer;
        useDevice.setButtonText(exactOffer?local("Use output","Pakai output"):local("Choose output","Pilih output"));
        useDevice.setVisible(true);
        manual.setButtonText(local("Not now","Nanti saja"));
        manual.setVisible(exactOffer);
        setTitle(caption());resized();repaint();
    }
    bool recoveryShowing()const noexcept{return isVisible()&&phase==Stage::recovery;}
    void setPlaybackDeviceName(const juce::String& name){
        const auto next=name.trim().substring(0,160);
        if(next==playbackDevice)return;
        playbackDevice=next;
        if(phase==Stage::standby)refreshIdle();
    }
    void setOverlayAvailable(bool available){
        if(overlayAvailable==available)return;
        overlayAvailable=available;
        if(!available)clearStatus();
        syncVisibility();
    }
    void showAssistant(){
        dismissed=false;
        keepSurfaceOpaque(juce::Time::getMillisecondCounter());
        syncVisibility();
        if(isVisible()&&!isOnDesktop())toFront(false);
#if JUCE_WINDOWS
        if(isVisible()&&isOnDesktop())layoutDesktop(); // unplugged monitor: recover on explicit Show
#endif
    }
    void present(Stage stage,const juce::String& endpoint,const juce::String& detail) {
        if(endpoint.isEmpty()||!isVisible()||dismissed)return;
        phase=stage;
        if(stage!=Stage::recovery){useDevice.setVisible(false);manual.setVisible(false);}
        relayoutPlacement();
        device=endpoint.substring(0,96);
        hint=detail.substring(0,96);
        rebuildNarration();
        setTitle(caption());
        setDescription(device + " - " + hint);
        started=juce::Time::getMillisecondCounter();
        narrationMotionEnabled=systemAllowsNarrationMotion();
        narrationEntranceSettled=!narrationMotionEnabled;
        keepSurfaceOpaque(started);
        life=stage==Stage::recovery?0u:(stage==Stage::preparing||stage==Stage::inputPreparing||stage==Stage::vocalPreparing)?30'000u:stage==Stage::detected?8'000u:6'000u;
        scheduleNextFrame(0u);
        repaint();
    }
    bool deviceSpeechVisible() const noexcept {
        return isShowing()&&phase==Stage::speech&&!narrationBounds.isEmpty();
    }
    void clearStatus(){
        if(dismissed)quietMicOffer=false;
        phase=Stage::standby;
        useDevice.setVisible(false);manual.setVisible(false);
        relayoutPlacement();
        hint.clear();
        life=0u;
        refreshIdle();
        showRestoredSessionIfIdle();
        if(isVisible()){
            scheduleNextFrame(0u);
            repaint();
        }
    }
    void resized() override {
        grip.setBounds(getLocalBounds());
        grip.setSurface(panelBounds());
        rebuildNarration();
        close.setBounds(getWidth()-32,7,24,24);
        audioActions.setBounds(getLocalBounds());
        auto actions=getLocalBounds().reduced(10,0).removeFromBottom(38).withHeight(27);
        if(languagePending){
            auto choices=actions;
            languageId.setBounds(choices.removeFromLeft((choices.getWidth()-6)/2));
            choices.removeFromLeft(6);
            languageEn.setBounds(choices);
        }
        if(useDevice.isVisible()){
            if(manual.isVisible()){
                useDevice.setBounds(actions.removeFromLeft((actions.getWidth()-6)/2));actions.removeFromLeft(6);
            }else useDevice.setBounds(actions);
        }
        manual.setBounds(actions);
    }
    juce::String caption() const {
        if(languagePending)return "Bahasa / Language";
        switch(phase){
            case Stage::standby:return playbackDevice.isEmpty()?local("Here to help","Siap membantu"):local("Playback device","Perangkat output");
            case Stage::vocalPreparing:return local("Setting up vocal FX","Menyiapkan FX vokal");
            case Stage::vocalReady:return local("Vocal FX ready","FX vokal siap");
            case Stage::advice:return local("Setup guidance","Panduan pengaturan");
            case Stage::speech:return local("Audio Assistant","Asisten Audio");
            case Stage::sessionRestored:return local("Previous mixer restored","Mixer sebelumnya dipulihkan");
            case Stage::detected:return local("Interface detected","Perangkat terdeteksi");
            case Stage::inputPreparing:return local("Routing your mic","Menyambungkan mic");
            case Stage::preparing:return local("Setting up audio","Menyiapkan audio");
            case Stage::routeReady:return local("Audio is ready","Audio siap");
            case Stage::deviceReady:return local("Audio interface connected","Perangkat audio tersambung");
            case Stage::recovery:
                if(switchPrompt)return local("Change audio device?","Ganti perangkat audio?");
                if(standbyConsent)return local("Use this output?","Pakai output ini?");
                if(recommendedStartup)return local("Recommended output","Output disarankan");
                return startupPrompt&&startupPurpose==StartupPurpose::device?
                    local("Choose your audio device","Pilih perangkat audio"):local("Choose an output","Pilih output");
        }
        return {};
    }
    void paint(juce::Graphics& g) override {
        paintFrame(g,juce::Time::getMillisecondCounter()-started);
    }
private:
    friend struct NativeSmartIoToastRenderProbe;
    void paintFrame(juce::Graphics& g,juce::uint32 age) {
        if(!narrationBounds.isEmpty()){
            drawCurrentRobot(g);
            if(g.clipRegionIntersects(narrationRepaintBounds())){
                juce::Graphics::ScopedSaveState speechState(g);
                const auto pose=smartIoBubblePose(age,narrationMotionEnabled);
                if(narrationMotionEnabled&&age<speechEntranceMs){
                    // Stretch from the tail beside the helmet, never from the window centre.
                    const auto anchor=narrationBounds.toFloat().getBottomLeft().translated(5.f,-9.f);
                    g.addTransform(juce::AffineTransform::scale(pose.scaleX,pose.scaleY,anchor.x,anchor.y)
                        .translated(pose.dx,pose.dy));
                }
                if(pose.alpha<1.f)g.beginTransparencyLayer(pose.alpha);
                g.setOpacity(1.f);
                drawNarrationSkin(g,narrationBounds,usesThoughtBubble(phase));
                narrationLayout.draw(g,narrationTextBounds.toFloat());
                if(pose.alpha<1.f)g.endTransparencyLayer();
            }
            return; // no card, with pass-through around the robot and bubble
        }
        const auto body=panelBounds();
        // Fade only the shell; robot, device PNG, text, and controls stay sharp.
        g.setColour(juce::Colour(0x69000000).withMultipliedAlpha(surfaceAlpha));
        g.fillRoundedRectangle(body.translated(0.f,3.f).expanded(1.f),13.f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff273139).withAlpha(surfaceAlpha),
            body.getX(),body.getY(),juce::Colour(0xff161c22).withAlpha(surfaceAlpha),body.getX(),body.getBottom(),false));
        g.fillRoundedRectangle(body,13.f);
        const bool helping=phase==Stage::recovery&&!languagePending;
        const auto accent=helping?juce::Colour(0xffffc674):
            (phase!=Stage::deviceReady&&phase!=Stage::routeReady)?juce::Colour(0xff65dde9):juce::Colour(0xff79e1ae);
        g.setColour(accent.withAlpha((helping?.86f:.50f)*surfaceAlpha));
        g.drawRoundedRectangle(body,13.f,1.f);
        // Keep imagery and text in separate centred columns (also when the
        // browser dock leaves only a narrow mixer pane).
        const auto art=artworkBounds();
        drawCurrentRobot(g);
        const bool shortRecovery=hasActions()&&getHeight()<104;
        const int textHeight=languagePending?67:hint.isEmpty()||shortRecovery?39:(inputOffer||quietMicOffer||soundPadOffer)&&phase==Stage::standby?67:55;
        const auto textY=hasActions()?juce::roundToInt(body.withTrimmedBottom(31.f).getCentreY()):juce::roundToInt(body.getCentreY());
        auto text=juce::Rectangle<int>(art.getRight()+12,textY-textHeight/2,
            juce::jmax(0,juce::roundToInt(body.getRight())-art.getRight()-36),textHeight);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(14.f,true));
        g.setColour(juce::Colour(0xfff4fafc));
        g.drawFittedText(languagePending?juce::String("Audio Asistant"):device,text.removeFromTop(20),juce::Justification::centredLeft,1);
        g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
        g.setColour(accent);
        const auto subtitle=!languagePending&&phase==Stage::standby&&playbackDevice.isNotEmpty()?playbackDevice:caption();
        g.drawFittedText(subtitle,text.removeFromTop(17),juce::Justification::centredLeft,1);
        if(languagePending){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(10.5f));
            g.setColour(juce::Colour(0xffd1e0e5));
            g.drawFittedText(indonesian?"Mau ngobrol pakai bahasa apa?":"Which language works for you?",
                text,juce::Justification::centredLeft,2);
        }else if(hint.isNotEmpty()&&!shortRecovery){
            g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(10.5f));
            g.setColour(juce::Colour(0xffa4b6bf));
            g.drawFittedText(hint,text,juce::Justification::centredLeft,phase==Stage::standby&&(inputOffer||quietMicOffer||soundPadOffer)?2:1);
        }
    }
    juce::Rectangle<int> narrationBounds,narrationTextBounds;
    bool narrationEntranceSettled=true,narrationMotionEnabled=true;
    static bool systemAllowsNarrationMotion()noexcept{
#if JUCE_WINDOWS
        BOOL enabled=TRUE;
        if(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0))return enabled!=FALSE;
#endif
        return true;
    }
    juce::Rectangle<int> narrationRepaintBounds()const noexcept{
        // Includes both the inward launch and the single short overshoot.
        return narrationBounds.expanded(19,11).getIntersection(getLocalBounds());
    }
    juce::TextLayout narrationLayout;
    void drawCurrentRobot(juce::Graphics& g) const {
        const auto art=artworkBounds();
        if(!g.clipRegionIntersects(art))return;
        const auto motionAge=juce::Time::getMillisecondCounter()-motionStarted;
        paintArtwork(g,art,phase,motionAge,smartIoRobotPose(motionAge,motionStarted,
            phase==Stage::recovery&&needsManualHelp));
    }
    static bool usesThoughtBubble(Stage stage) noexcept {
        return stage==Stage::inputPreparing||stage==Stage::vocalPreparing;
    }
    void rebuildNarration(){
        narrationBounds={};narrationTextBounds={};
        grip.setSurface(panelBounds());
        const bool thought=usesThoughtBubble(phase);
        if(languagePending||getWidth()<220||
            (!thought&&phase!=Stage::vocalReady&&phase!=Stage::speech&&phase!=Stage::sessionRestored))return;
        const auto art=artworkBounds();
        const auto text=phase==Stage::inputPreparing?local("Routing mic to CH 1…","Rute mic ke CH 1…"):
            phase==Stage::vocalPreparing?local("Setting up vocal FX…","Pasang FX vokal…"):
            phase==Stage::sessionRestored?caption():hint;
        if(text.isEmpty())return;
        const auto font=armix::ui::EmbeddedInterLookAndFeel::cssSize(12.f,true);
        const int x=art.getRight()-7; // align the tail to the robot helmet
        const int maximum=juce::jmin(thought?150:185,getWidth()-x-27);
        if(maximum<78)return;
        const int width=juce::jmin(maximum,juce::jmax(102,juce::GlyphArrangement::getStringWidthInt(font,text)+30));
        juce::AttributedString copy;
        copy.setJustification(juce::Justification::topLeft);
        copy.append(text,font,juce::Colour(0xfff0faff));
        narrationLayout.createLayout(copy,float(width-30));
        const int height=juce::jmax(42,juce::roundToInt(narrationLayout.getHeight())+25);
        if(height>getHeight()-3)return; // retain accessible legacy layout at extreme widths
        const int y=juce::jlimit(1,getHeight()-height-1,art.getY()+37-height);
        narrationBounds={x,y,width,height};
        narrationTextBounds={x+15,y+8,width-30,height-21};
        grip.setSurfaces(art.toFloat(),narrationBounds.toFloat());
    }
    static void drawNarrationSkin(juce::Graphics& g,juce::Rectangle<int> r,bool thought){
        static const auto thoughtPng=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_thought_bubble_png,NativeMixerArtworkBinary::smart_io_thought_bubble_pngSize);
        static const auto chatPng=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_chat_bubble_png,NativeMixerArtworkBinary::smart_io_chat_bubble_pngSize);
        const auto& img=thought?thoughtPng:chatPng;
        if(!img.isValid()){
            auto card=r.toFloat().reduced(2.f);
            juce::Path shell;
            shell.addRoundedRectangle(card,12.f);
            shell.addTriangle(card.getX()+1.f,card.getCentreY()-6.f,card.getX()-5.f,
                              card.getCentreY()+3.f,card.getX()+1.f,card.getCentreY()+9.f);
            g.setColour(juce::Colour(0xee152735));g.fillPath(shell);
            return;
        }
        // Source slices retain the original bevel and thought trail at 2x.
        // Grow only the long edges and panel centre, not the corners/tail.
        const int sx[]{0,54,img.getWidth()-42,img.getWidth()};
        const int sy[]{0,19,img.getHeight()-40,img.getHeight()};
        const int dx[]{r.getX(),r.getX()+27,r.getRight()-21,r.getRight()};
        const int dy[]{r.getY(),r.getY()+10,r.getBottom()-20,r.getBottom()};
        for(int y=0;y<3;++y)for(int x=0;x<3;++x)
            g.drawImage(img,dx[x],dy[y],dx[x+1]-dx[x],dy[y+1]-dy[y],
                sx[x],sy[y],sx[x+1]-sx[x],sy[y+1]-sy[y]);
    }
    void relayoutPlacement(){
#if JUCE_WINDOWS
        if(isOnDesktop()){layoutDesktop();return;}
#endif
        if(!placement.isEmpty())placeIn(placement,getWidth());
    }
#if JUCE_WINDOWS
    std::optional<juce::Point<int>> readDesktopPosition() const {
        auto* peer=getPeer();
        armix::ui::win32::PopupDragPoint p;
        if(!peer||!armix::ui::win32::getPopupWindowPosition(peer->getNativeHandle(),p))return {};
        const auto& displays=juce::Desktop::getInstance().getDisplays();
        const juce::Point<int> physical{p.x,p.y};
        const auto* display=displays.getDisplayForPoint(physical,true);
        if(!display)return {};
        return displays.physicalToLogical(physical,display);
    }
    void ownerMoveChanged(bool moving){
        if(desktopOwnerMoving==moving)return;
        desktopOwnerMoving=moving;
        // Do not move/hide the independent popup with its owner.
        if(moving)return;
        if(auto* owner=desktopOwnerComponent.getComponent()){
            desktopOwnerBounds=owner->getScreenBounds();
            layoutDesktop();
        }
    }
    void layoutDesktop(){
        if(dragHeld||desktopOwnerMoving)return;
        const auto& displays=juce::Desktop::getInstance().getDisplays();
        const auto* display=desktopPosition?displays.getDisplayForPoint(*desktopPosition):nullptr;
        // JUCE returns the *nearest* display for a removed monitor's position.
        // Restore the safe default on the current owner screen in that case.
        if(!display||!desktopPosition||!display->logicalBounds.contains(desktopPosition->toFloat())){
            desktopPosition.reset();
            display=displays.getDisplayForRect(desktopOwnerBounds);
        }
        if(!display)display=displays.getPrimaryDisplay();
        if(!display)return;
        const auto area=display->userBounds;
        const int left=int(std::ceil(area.getX())),top=int(std::ceil(area.getY()));
        const armix::ui::popup::Box work{left,top,int(std::floor(area.getRight()))-left,
                                      int(std::floor(area.getBottom()))-top};
        if(work.w<=0||work.h<=0)return;
        const armix::ui::popup::Size desired{preferredWidth,hasActions()?recoveryHeight:preferredHeight};
        const auto placed=desktopPosition
            ?armix::ui::popup::fit(work,desired,{desktopPosition->x,desktopPosition->y})
            :armix::ui::popup::firstPlacement(work,desired);
        desktopPosition=juce::Point<int>{placed.x,placed.y}; // pin until dragged, even after owner motion
        const juce::Rectangle<int> bounds{placed.x,placed.y,placed.w,placed.h};
        if(bounds!=getBounds())setBounds(bounds);
    }
    juce::File desktopPositionFile;
    std::optional<juce::Point<int>> desktopPosition;
    juce::Rectangle<int> desktopOwnerBounds;
    void* desktopOwner=nullptr;
    bool desktopOwnerMoving=false,desktopDragValid=false;
    armix::ui::win32::PopupDragAnchor desktopDragAnchor;
    juce::Component::SafePointer<juce::Component> desktopOwnerComponent;
    void* desktopFailedOwner=nullptr;
    juce::Component::SafePointer<juce::Component> fallbackParent;
#endif
    void showRestoredSessionIfIdle(){
        if(!isVisible()||dismissed||phase!=Stage::standby||pendingRestoreDetail.isEmpty())return;
        const auto detail=pendingRestoreDetail;
        pendingRestoreDetail.clear();
        present(Stage::sessionRestored,"Previous mixer",detail);
    }
    void syncLanguageControls(){
        audioActions.setVisible(!languagePending);
        languageId.setVisible(languagePending);languageEn.setVisible(languagePending);
    }
    juce::String startupActionCaption() const {
        if(recommendedStartup)return local("See recommended output","Lihat output saran");
        return startupPurpose==StartupPurpose::device?local("Choose device","Pilih perangkat"):
            local("Choose audio output","Pilih output audio");
    }
    void chooseLanguage(bool useId){
        if(!languagePending)return;
        languagePending=false;indonesian=useId;
        if(languageFile!=juce::File{}&&languageFile.getParentDirectory().createDirectory().wasOk())
            static_cast<void>(languageFile.replaceWithText(useId?"id":"en"));
        syncLanguageControls();
        if(phase==Stage::standby)refreshIdle();
        else if(phase==Stage::recovery){
            if(switchPrompt){
                useDevice.setButtonText(local("Yes","Ya"));
                manual.setButtonText(local("No","Tidak"));
            }else{
                useDevice.setButtonText(startupPrompt?startupActionCaption():local("Use this device","Pakai perangkat ini"));
                manual.setButtonText(switchChoosing?local("Cancel","Batal"):local("Manual setup","Atur manual"));
            }
        }
        setTitle(caption());relayoutPlacement();resized();repaint();
    }
    bool hasActions() const noexcept {return languagePending||phase==Stage::recovery||(phase==Stage::standby&&(inputOffer||quietMicOffer||soundPadOffer||vocalOffer));}
    void refreshInputAction(){
        if(inputOffer){
            useDevice.setButtonText(local("OK","Oke"));
            manual.setButtonText(local("Not now","Nanti"));
        }
        else if(quietMicOffer){
            useDevice.setButtonText(local("Add +2 dB","Naikkan +2 dB"));
            manual.setButtonText(local("Not now","Nanti"));
        }
        else if(soundPadOffer){
            useDevice.setButtonText(local("Yes","Mau"));
            manual.setButtonText(local("Not now","Nanti"));
        }
        else if(vocalOffer){
            useDevice.setButtonText(local("Sing","Nyanyi"));
            manual.setButtonText(local("Broadcast","Siaran"));
        }
        useDevice.setVisible(inputOffer||quietMicOffer||soundPadOffer||vocalOffer);
        manual.setVisible(inputOffer||quietMicOffer||soundPadOffer||vocalOffer);
        hint=inputOffer?local("Connect ","Mau saya sambungkan ")+inputOfferName+
            local(" as your mic on CH 1?"," sebagai mic di CH 1?"):
            quietMicOffer?local("Your mic sounds quiet. Turn it up a little?","Mic kamu terdengar pelan. Mau saya naikkan sedikit?"):
            soundPadOffer?(soundPadHasStarterEffects?
                local("I have four sound effects for you. Want to try them?","Saya sudah siapkan empat efek suara. Mau mencobanya?"):
                local("Want me to open SoundPad?","Mau saya bukakan SoundPad?")):vocalOffer?local("How should I set up your mic?","Mau saya siapkan mic untuk apa?"):"";
        relayoutPlacement();
        resized();repaint();
    }
    void refreshIdle(){
        refreshInputAction();
        device="Audio Asistant";
        setTitle("Audio Asistant");
        setDescription(playbackDevice.isEmpty()?juce::String("Audio device setup and recovery"):
            "Playback device: "+playbackDevice+(hint.isNotEmpty()?". "+hint:juce::String{}));
        if(isVisible())repaint();
    }
    class DragGrip final:public juce::Component,public juce::SettableTooltipClient,private juce::Timer{
    public:
        DragGrip(){
            setComponentID("mixer.smartIo.grip");setTitle("Move Audio Asistant");
            setTooltip("Drag to move Audio Asistant");
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        }
        std::function<void(juce::Point<int>)> onStart;
        std::function<void()> onEnd,onDoubleClick;
        std::function<bool(juce::Point<int>&)> desktopPointer;
        bool usesDesktopPointer()const noexcept{return nativePointer;}
        std::function<void(juce::Point<int>,juce::Point<int>)> onMove;
        void setSurface(juce::Rectangle<float> bounds){
            surface.clear();
            surface.addRoundedRectangle(bounds,13.f);
        }
        void setSurfaces(juce::Rectangle<float> art,juce::Rectangle<float> bubble){
            surface.clear();
            surface.addRoundedRectangle(art.reduced(2.f),8.f);
            surface.addRoundedRectangle(bubble.reduced(2.f),6.f);
        }
        bool hitTest(int x,int y)override{return surface.contains(float(x),float(y));}
        void mouseDown(const juce::MouseEvent& e)override{
            if(!armed&&e.mods.isLeftButtonDown()&&onStart){
                armed=true;
                // Save a fixed desktop anchor before the peer starts moving.
                auto point=e.getScreenPosition();
                nativePointer=desktopPointer&&desktopPointer(point);
                pointerDown=lastSample=point;
                onStart(point);
                // A passive HWND does not reliably receive mouse moves or the
                // release outside its bounds. Track a real press in desktop
                // coordinates only until it ends, without activating the peer.
                if(nativePointer)startTimer(16);
            }
        }
        void mouseDrag(const juce::MouseEvent& e)override{
            if(armed&&!nativePointer)sample(e.getScreenPosition());
        }
        void mouseUp(const juce::MouseEvent&)override{
            if(!armed)return;
            if(nativePointer){timerCallback();return;}
            finish();
        }
        void cancel(){
            stopTimer();
            armed=false;moving=false;nativePointer=false;
        }
        void mouseDoubleClick(const juce::MouseEvent& e)override{
            if(!e.mouseWasDraggedSinceMouseDown()&&e.mods.isLeftButtonDown()&&onDoubleClick)onDoubleClick();
        }
        void mouseEnter(const juce::MouseEvent&)override{over=true;repaint();}
        void mouseExit(const juce::MouseEvent&)override{over=false;repaint();}
        void paint(juce::Graphics& g)override{
            g.setColour(juce::Colour(over?0xffa7d0de:0xff647782));
            for(int i=-2;i<=2;++i)g.fillEllipse(float(getWidth()/2)+i*5.f-1.f,8.f,2.f,2.f);
        }
    private:
        void sample(juce::Point<int> point){
            if(point==lastSample)return;
            lastSample=point;
            const auto delta=point-pointerDown;
            if(onMove&&(std::abs(delta.x)>=3||std::abs(delta.y)>=3||moving)){
                moving=true;
                onMove(delta,point);
            }
        }
        void finish(){
            cancel();
            if(onEnd)onEnd();
        }
        void timerCallback()override{
#if JUCE_WINDOWS
            if(armed&&nativePointer){
                if(armix::ui::win32::isPopupPrimaryButtonDown()){
                    juce::Point<int> point;
                    if(desktopPointer&&desktopPointer(point))sample(point);
                }else{
                    finish();
                }
                return;
            }
#endif
            stopTimer();
        }
        juce::Path surface;
        juce::Point<int> pointerDown,lastSample;
        bool over=false,armed=false,moving=false,nativePointer=false;
    } grip;
    class DismissButton final:public juce::Button{
    public:
        DismissButton():juce::Button("Hide Audio Asistant"){setWantsKeyboardFocus(true);}
        bool hitTest(int x,int y) override {
            const auto dx=float(x)-getWidth()*.5f,dy=float(y)-getHeight()*.5f;
            return dx*dx+dy*dy<=144.f;
        }
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto circle=getLocalBounds().toFloat().reduced(2.f);
            g.setColour(juce::Colour(down?0xff915757:hover?0xff43525c:0xff28343d));
            g.fillEllipse(circle);
            g.setColour(juce::Colour(hover||hasKeyboardFocus(false)?0xffbbdce7:0xff576b76));
            g.drawEllipse(circle,1.f);
            g.setColour(juce::Colour(0xfff2f8fc));
            const auto x=circle.getCentreX(),y=circle.getCentreY();
            g.drawLine(x-3.f,y-3.f,x+3.f,y+3.f,1.35f);
            g.drawLine(x+3.f,y-3.f,x-3.f,y+3.f,1.35f);
        }
    };
    void keepSurfaceOpaque(juce::uint32 now){
        lastEngaged=now;
        if(surfaceAlpha!=1.f){surfaceAlpha=1.f;repaint();}
    }
    void syncVisibility(){
        const bool wanted=overlayAvailable&&!dismissed;
        if(isVisible()==wanted)return;
        setVisible(wanted);
        if(!wanted){stopTimer();return;}
        motionStarted=juce::Time::getMillisecondCounter();
        keepSurfaceOpaque(motionStarted);
        if(!isOnDesktop())toFront(false);
        clearStatus();
    }
    juce::Rectangle<float> panelBounds() const noexcept {
        return {4.f,3.f,juce::jmax(0.f,float(getWidth())-8.f),juce::jmax(0.f,float(getHeight())-11.f)};
    }
    juce::Rectangle<int> artworkBounds() const noexcept {
        const auto body=panelBounds();
        const float artWidth=juce::jmin(128.f,body.getWidth()*.405f);
        const auto artArea=hasActions()?body.withTrimmedBottom(31.f):body;
        const auto height=juce::jlimit(1.f,60.f,artArea.getHeight()-5.f);
        return juce::Rectangle<float>(body.getX()+5.f,artArea.getCentreY()-height*.5f,artWidth,height).toNearestInt();
    }
    juce::Rectangle<int> robotRepaintBounds() const noexcept {
        const auto art=artworkBounds();
        return art.withTrimmedLeft(juce::roundToInt(float(art.getWidth())*.615f))
            .expanded(5).getIntersection(getLocalBounds());
    }
    static constexpr juce::uint32 settleEnds=440u,speechEntranceMs=smartIoBubblePopMs;
    static void paintArtwork(juce::Graphics& g,juce::Rectangle<int> art,Stage stage,
                             juce::uint32 motionAge,const SmartIoRobotPose& pose){
        static const auto pet=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_robo_pet_png,NativeMixerArtworkBinary::smart_io_robo_pet_pngSize);
        static const auto product=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_audio_interface_png,NativeMixerArtworkBinary::smart_io_audio_interface_pngSize);
        static const auto front=juce::ImageFileFormat::loadFrom(
            NativeMixerArtworkBinary::smart_io_robo_pet_front_png,NativeMixerArtworkBinary::smart_io_robo_pet_front_pngSize);
        juce::Graphics::ScopedSaveState artworkState(g);
        // JUCE inherits opacity from the last colour (the card border is
        // translucent). The sprites keep only their own PNG alpha.
        g.setOpacity(1.f);
        const auto scene=art.toFloat();
        if(pet.isValid()){
            const float k=float(juce::jmin(motionAge,settleEnds))/float(settleEnds);
            const float bounce=std::sin(k*juce::MathConstants<float>::pi)*1.5f;
            const auto lane=scene.withLeft(scene.getX()+scene.getWidth()*.615f).translated(0.f,-bounce);
            const auto petBox=juce::RectanglePlacement(juce::RectanglePlacement::centred).appliedTo(
                pet.getBounds().toFloat(),lane);
            const float neckY=petBox.getY()+petBox.getHeight()*.628f;
            {
                juce::Graphics::ScopedSaveState body(g);
                g.reduceClipRegion(petBox.withTop(neckY-.85f).toNearestInt());
                g.drawImage(pet,petBox);
            }
            const auto blend=smartIoHelmetBlend(pose.head,front.isValid());
            // Keep the approved front dimensions for every direction. Register
            // each image to the same crown, centre and neck; mirroring changes
            // direction only, with no extra roll or pose-dependent scaling.
            const auto headBox=petBox.reduced(petBox.getWidth()*.025f,0.f).withBottom(neckY+.8f);
            if(blend.front>0.f){
                const bool fade=blend.front<1.f;
                if(fade)g.beginTransparencyLayer(blend.front);
                g.drawImage(front,headBox);
                paintFace(g,headBox,stage,pose,true);
                if(fade)g.endTransparencyLayer();
            }
            if(blend.side>0.f){
                // Reuse the full side raster for its normalized visor locations,
                // but show only the head. Align the two crops before blending.
                juce::Graphics::ScopedSaveState side(g);
                if(blend.mirror) {
                    g.addTransform(juce::AffineTransform::scale(-1.f,1.f)
                        .translated(2.f*headBox.getCentreX(),0.f));
                }
                g.reduceClipRegion(headBox.toNearestInt());
                const auto sideBox=headBox.withHeight(petBox.getHeight());
                const bool fade=blend.side<1.f;
                if(fade)g.beginTransparencyLayer(blend.side);
                g.drawImage(pet,sideBox);
                auto mirroredPose=pose;
                if(blend.mirror)mirroredPose.gaze=-mirroredPose.gaze;
                paintFace(g,sideBox,stage,mirroredPose,false);
                if(fade)g.endTransparencyLayer();
            }
        }
        if(product.isValid()){
            // A wider foreground interface with LEDs facing the viewer. The
            // overlap is at the left of the robot; both of its feet remain visible.
            auto base=scene.withWidth(scene.getWidth()*.735f).removeFromBottom(scene.getHeight()*.50f);
            base.translate(0.f,-1.5f);
            g.setOpacity(1.f);
            g.drawImage(product,base,juce::RectanglePlacement(juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid));
        }
    }
    static void paintFace(juce::Graphics& g,juce::Rectangle<float> box,Stage stage,
                          const SmartIoRobotPose& pose,bool front){
        if(box.isEmpty())return;
        juce::Graphics::ScopedSaveState visorState(g);
        g.addTransform(juce::AffineTransform::scale(box.getWidth(),box.getHeight())
            .translated(box.getX(),box.getY()));
        static const auto sideGlass=[] {
            juce::Path p;p.startNewSubPath(.092f,.365f);
            p.cubicTo(.105f,.241f,.167f,.196f,.251f,.199f);
            p.cubicTo(.370f,.198f,.617f,.218f,.681f,.287f);
            p.cubicTo(.763f,.348f,.737f,.478f,.694f,.516f);
            p.cubicTo(.647f,.583f,.503f,.573f,.400f,.568f);
            p.cubicTo(.267f,.565f,.159f,.529f,.122f,.473f);
            p.cubicTo(.091f,.434f,.078f,.401f,.092f,.365f);
            p.closeSubPath();return p;
        }();
        static const auto frontGlass=[] {
            juce::Path p;p.addRoundedRectangle(.143f,.318f,.702f,.513f,.192f,.216f);return p;
        }();
        g.reduceClipRegion(front?frontGlass:sideGlass);
        if(!front){
            // Blank only the baked side-view eyes, preserving the original
            // shell and inset rim. Front PNG already has unlit glass.
            g.setGradientFill(juce::ColourGradient(juce::Colour(0xff293d55),.11f,.213f,
                                                   juce::Colour(0xff081328),.55f,.556f,false));
            g.fillPath(sideGlass);
        }

        const bool ready=stage==Stage::routeReady;
        const bool thinking=stage==Stage::preparing||stage==Stage::inputPreparing||stage==Stage::vocalPreparing;
        const auto strength=pose.expressionStrength;
        const bool curious=pose.expression==SmartIoRobotExpression::curious&&strength>.53f;
        const bool delighted=pose.expression==SmartIoRobotExpression::delighted&&strength>.5f&&pose.eyelid>.82f;
        const bool focused=pose.expression==SmartIoRobotExpression::focused;
        const bool seeking=pose.expression==SmartIoRobotExpression::seeking;
        const bool bright=pose.expression==SmartIoRobotExpression::bright;
        const auto glow=juce::Colour(ready?0xff63f4ff:0xff3bdeff);
        const float shift=pose.gaze*(seeking?.060f:curious?.049f:.037f);
        for(int i=0;i<2;++i){
            const float eyeX=front?(i==0?.345f:.647f):(i==0?.247f:.545f);
            const float eyeY=front?.547f:(i==0?.359f:.391f);
            const float x=eyeX+shift;
            const float y=eyeY-std::abs(pose.gaze)*(front?.021f:.015f);
            if(delighted){
                const float wy=front?.062f:.047f;
                juce::Path lid;lid.startNewSubPath(x-.064f,y+wy*.32f);
                lid.quadraticTo(x,y-wy,x+.064f,y+wy*.32f);
                g.setColour(glow.withAlpha(.24f));
                g.strokePath(lid,juce::PathStrokeType(.033f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                g.setColour(glow);
                g.strokePath(lid,juce::PathStrokeType(.017f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
                continue;
            }
            // Shared eyelid aperture: expressions never close one eye alone.
            const float w=(front?.175f:.159f)*(bright?1.f+.10f*strength:1.f);
            const float baseH=(front?.270f:.204f)*
                (focused?1.f-.15f*strength:curious?1.10f:thinking?.96f:1.f);
            const float h=juce::jmax(.013f,baseH*pose.eyelid);
            const juce::Rectangle<float> pupil(x-w*.5f,y-h*.5f,w,h);
            g.setColour(glow.withAlpha(bright?.14f+.16f*strength:.14f));
            g.fillEllipse(pupil.expanded(.020f,.012f));
            g.setColour(glow);g.fillEllipse(pupil);
            if(pose.eyelid>.72f){
                g.setColour(juce::Colour(0xffd1fdff));
                g.fillEllipse(x+w*.14f,y-h*.29f,.020f,.016f);
                if(bright&&strength>.5f)g.fillEllipse(x-w*.14f,y+h*.13f,.012f,.010f);
            }
        }
        const float mouthY=(front?.720f:.486f)-(focused?.013f:0.f);
        const float mx=(front?.499f:.381f)+pose.gaze*.018f;
        g.setColour(glow.withAlpha(.92f));
        if(curious){
            g.drawEllipse(mx-.023f,mouthY-.017f,.046f,.050f,.010f);
        }else{
            const float spread=delighted?.060f:bright?.044f+.013f*strength:.044f;
            juce::Path smile;smile.startNewSubPath(mx-spread,mouthY);
            const float bend=delighted?.062f:ready?.050f:focused?.034f-.022f*strength:.034f;
            smile.quadraticTo(mx,mouthY+bend,mx+spread,mouthY+.003f);
            g.strokePath(smile,juce::PathStrokeType(.011f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        }

        // Glass reflections are composited LAST so they pass OVER the LED face.
        const float glassY=front?.340f:.212f;
        const float x=front?.198f:.142f;
        const float depth=front?.148f:.123f;
        juce::Path outer;
        outer.startNewSubPath(x,glassY+depth);
        outer.quadraticTo(x+.052f,glassY-.021f,x+.323f,glassY+.010f);
        outer.lineTo(x+.231f,glassY+depth*.49f);
        outer.quadraticTo(x+.095f,glassY+depth*.53f,x,glassY+depth*1.10f);
        outer.closeSubPath();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0x53a5dbff),x,glassY,
                                               juce::Colour(0x08b8e7ff),x+.151f,glassY+depth,false));
        g.fillPath(outer);
        juce::Path edge;edge.startNewSubPath(front?.427f:.373f,front?.804f:.545f);
        edge.quadraticTo(front?.776f:.645f,front?.829f:.583f,front?.821f:.697f,front?.682f:.500f);
        g.setColour(juce::Colour(0x18d3eeff));
        g.strokePath(edge,juce::PathStrokeType(.008f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    }
    void scheduleNextFrame(juce::uint32 elapsed){
        const auto age=juce::Time::getMillisecondCounter()-motionStarted;
        const auto pose=smartIoRobotPose(age,motionStarted,phase==Stage::recovery&&needsManualHelp);
        const auto remaining=life?life-elapsed:pose.nextFrame;
        const auto frame=age<settleEnds||(!narrationBounds.isEmpty()&&!narrationEntranceSettled&&elapsed<speechEntranceMs+16u)?16u:pose.nextFrame;
        const auto idle=juce::Time::getMillisecondCounter()-lastEngaged;
        const auto interactionFrame=idle>=idleDelayMs&&idle<idleDelayMs+idleFadeMs?24u:120u;
        startTimer(int(juce::jmax(1u,juce::jmin(interactionFrame,juce::jmin(remaining,frame)))));
    }
    bool needsNarrationEntranceRepaint(juce::uint32 elapsed) noexcept {
        if(narrationBounds.isEmpty()||narrationEntranceSettled)return false;
        // JUCE timers can miss the entire entrance while the message thread is
        // busy. Invalidate the final frame once even if that callback is late.
        narrationEntranceSettled=elapsed>=speechEntranceMs;
        return true;
    }
    void timerCallback() override {
        if(!isVisible()){stopTimer();return;}
#if JUCE_WINDOWS
        if(desktopOwnerMoving){startTimer(120);return;}
#endif
        if(!isShowing()){startTimer(500);return;} // parent can be hidden without flipping this child flag
        const auto now=juce::Time::getMillisecondCounter();
        const auto elapsed=now-started;
        if(life&&elapsed>=life){clearStatus();return;} // retain floating assistant, not stale Ready
        // Leave this once-per-session offer readable until it expires or is answered.
        if(recoveryShowing()||hasKeyboardFocus(true)||dragHeld||soundPadOffer||
           (isOnDesktop()?isMouseOver(true):
            getPeer()&&getPeer()->isFocused()&&panelBounds().contains(getMouseXYRelative().toFloat())))
            keepSurfaceOpaque(now);
        else if(const auto alpha=idleSurfaceAlpha(now-lastEngaged);alpha!=surfaceAlpha){
            surfaceAlpha=alpha;
            repaint();
        }
        scheduleNextFrame(elapsed);
        repaint(robotRepaintBounds()); // no repaint of the mixer or panel shell
        if(needsNarrationEntranceRepaint(elapsed))
            repaint(narrationRepaintBounds());
    }
    void visibilityChanged() override {
        if(!isShowing()){
            stopTimer();
            grip.cancel();dragHeld=false;dragged=false;
#if JUCE_WINDOWS
            desktopDragValid=false;
#endif
        }else if(!isTimerRunning())scheduleNextFrame(0u);
    }
    void parentHierarchyChanged() override {visibilityChanged();}

    class RecoveryKey final:public juce::TextButton{
    public:
        RecoveryKey(const juce::String& label,bool primary):juce::TextButton(label),primary_(primary){}
    private:
        void paintButton(juce::Graphics& g,bool hover,bool down)override{
            const auto hit=getLocalBounds();
            const auto* owner=findParentComponentOfClass<NativeSmartIoToast>();
            const bool attention=owner && this==&owner->useDevice &&
                owner->phase==Stage::recovery && !owner->languagePending;
            const auto ink=armix::ui::titanium_fx::paintKey(g,hit.toFloat(),
                juce::Colour(primary_?0xff6fe7ba:0xff64cef1),attention,isEnabled(),hover,down,hasKeyboardFocus(false));
            g.setColour(ink);g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
            g.drawFittedText(getButtonText(),hit.reduced(4,0),juce::Justification::centred,1);
        }
        const bool primary_;
    };
    DismissButton close;
    bool indonesian=useIndonesian(juce::SystemStats::getUserLanguage(),juce::SystemStats::getUserRegion());
    juce::String inputOfferName;
    juce::Component audioActions;
    RecoveryKey languageId{"Bahasa Indonesia",true},languageEn{"English",false};
    juce::File languageFile;
    bool languagePending=false,switchChoosing=false;
    bool startupPrompt=false,switchPrompt=false,inputOffer=false,quietMicOffer=false,soundPadOffer=false,soundPadHasStarterEffects=false,vocalOffer=false,needsManualHelp=false;
    RecoveryKey useDevice{"Use this device",true},manual{"Manual setup",false};
    Stage phase=Stage::standby;
    bool standbyConsent=false;
    juce::String device{"Audio Asistant"},hint,playbackDevice,pendingRestoreDetail;
    juce::File positionFile;
    juce::Point<float> relative{1.f,1.f};
    juce::Rectangle<int> placement;
    juce::Point<int> dragOrigin;
    bool dragHeld=false,dragged=false;
    juce::uint32 started=0,motionStarted=0,life=0,lastEngaged=0;
    bool recommendedStartup=false;
    StartupPurpose startupPurpose=StartupPurpose::output;
    float surfaceAlpha=1.f;
    bool overlayAvailable=false,dismissed=false;
};
static_assert(NativeSmartIoToast::idleSurfaceAlpha(0)==1.f);
static_assert(NativeSmartIoToast::idleSurfaceAlpha(1800)==1.f);
static_assert(NativeSmartIoToast::idleSurfaceAlpha(1910)>.679f&&NativeSmartIoToast::idleSurfaceAlpha(1910)<.681f);
static_assert(NativeSmartIoToast::idleSurfaceAlpha(2020)>.359f&&NativeSmartIoToast::idleSurfaceAlpha(2020)<.361f);
} // namespace armix::native_mixer

