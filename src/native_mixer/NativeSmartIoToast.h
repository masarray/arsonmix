// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../EmbeddedInterLookAndFeel.h"
#include "../NativeTitaniumFxControls.h"
#include "../NativeFxWin32Owner.h"
#include "../NativePopupPlacement.h"
#include "NativeMixerArtworkBinary.h"
#include "SmartIoRobotMotion.h"
#include "SmartIoBubbleMotion.h"
#include "AssistantSpeechQueue.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

namespace armix::native_mixer {
// Presentation only. The caller supplies the lifecycle receipt; the timer
// never advances Preparing to Ready and never touches the audio engine.
class NativeSmartIoToast final : public juce::Component, private juce::Timer {
public:
    static constexpr int minimumWidth=168,preferredWidth=410,preferredHeight=148,recoveryHeight=184;
    enum class Stage { standby, detected, inputPreparing, preparing, deviceReady, routeReady, recovery, vocalPreparing, vocalReady, advice, sessionRestored, speech, outputEvent, setupReceipt, goal };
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
        grip.onClick=[this]{if(!languagePending&&onGoalShortcut)onGoalShortcut();};
        grip.onDoubleClick=[this]{
            if(bubbleDismissed){dismissedHint.clear();if(phase==Stage::standby)refreshIdle(false);beginBubbleEntrance();updateIdleInfoLifetime();return;}
            if(!languagePending&&onDeviceShortcut)onDeviceShortcut();
        };
        addAndMakeVisible(grip);
        addAndMakeVisible(close);
        addAndMakeVisible(audioActions);
        audioActions.setInterceptsMouseClicks(false,true);
        audioActions.addChildComponent(useDevice);audioActions.addChildComponent(manual);
        addChildComponent(languageId);addChildComponent(languageEn);
        for(std::size_t i=0;i<choiceKeys.size();++i){
            addChildComponent(choiceKeys[i]);
            choiceKeys[i].setComponentID("mixer.smartIo.choice"+juce::String(int(i)));
            choiceKeys[i].onClick=[this,i]{selectChoice(i);};
        }
        for(auto* key:{&choiceBack,&choicePrev,&choiceNext})addChildComponent(*key);
        choiceBack.onClick=[this]{
            if(choiceGroup){choiceGroup.reset();choicePage=0;syncChoiceKeys();resized();}
            else closeChoices();
        };
        choicePrev.onClick=[this]{if(choicePage>0){--choicePage;syncChoiceKeys();}};
        choiceNext.onClick=[this]{++choicePage;syncChoiceKeys();};
        languageId.setComponentID("mixer.smartIo.languageId");
        languageEn.setComponentID("mixer.smartIo.languageEn");
        languageId.onClick=[this]{chooseLanguage(true);};
        languageEn.onClick=[this]{chooseLanguage(false);};
        useDevice.setComponentID("mixer.smartIo.useDevice");manual.setComponentID("mixer.smartIo.manual");
        useDevice.onClick=[this]{if(phase==Stage::standby&&outputResumeOffer){if(onResumeOutput)onResumeOutput();}
            else if(phase==Stage::standby&&inputOffer){if(onConnectInput)onConnectInput();}
            else if(phase==Stage::standby&&quietMicOffer){if(onQuietMicGain)onQuietMicGain(true);}
            else if(phase==Stage::standby&&soundPadOffer){if(onStarterSoundPad)onStarterSoundPad(true);}
            else if(phase==Stage::standby&&guidedVocalQuestion.isNotEmpty()){if(onGuidedVocalChoice)onGuidedVocalChoice(true);}
            else if(phase==Stage::standby&&vocalOffer){if(onPrepareVocal)onPrepareVocal(false);}
            else if(phase==Stage::standby&&browserAdOffer){if(onBrowserAdFilter)onBrowserAdFilter(true);}
            else if(phase==Stage::recovery&&onUseDevice)onUseDevice();};
        manual.onClick=[this]{
            if(phase==Stage::standby&&inputOffer){if(onDeferInput)onDeferInput();}
            else if(phase==Stage::standby&&quietMicOffer){if(onQuietMicGain)onQuietMicGain(false);}
            else if(phase==Stage::standby&&soundPadOffer){if(onStarterSoundPad)onStarterSoundPad(false);}
            else if(phase==Stage::standby&&guidedVocalQuestion.isNotEmpty()){if(onGuidedVocalChoice)onGuidedVocalChoice(false);}
            else if(phase==Stage::standby&&vocalOffer){if(onPrepareVocal)onPrepareVocal(true);}
            else if(phase==Stage::standby&&browserAdOffer){if(onBrowserAdFilter)onBrowserAdFilter(false);}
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
        close.setTitle("Close chat bubble");
        close.setDescription("Closes this message; the Audio Assistant stays active");
        close.setTooltip("Close chat bubble");
        close.onClick=[this]{closeChatBubble();};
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
        const auto nextSafe=safeScreenArea.translated(-nextOwner.getX(),-nextOwner.getY());
        const bool placementChanged=desktopOwnerBounds!=nextOwner||desktopSafeInOwner!=nextSafe;
        desktopOwnerBounds=nextOwner;desktopSafeInOwner=nextSafe;
        auto* attachedPeer=getPeer();
        if(isOnDesktop()&&desktopOwner==handle&&attachedPeer&&
           armix::ui::win32::attachOwnedPopup(attachedPeer->getNativeHandle(),handle)){
            // Native ownership, not a global topmost flag, controls stacking.
            // A hidden popup can be restored without activation when its mixer returns.
            if(placementChanged||(!desktopPosition&&!safeScreenArea.contains(getScreenBounds())))layoutDesktop();
            if(isVisible()&&!verifyDefaultPlacement(safeScreenArea))return false;
            if(isVisible()){
                (void)armix::ui::win32::ensureOwnedPopupVisible(attachedPeer->getNativeHandle(),handle);
                if(!isTimerRunning())startTimer(500);
            }
            return true;
        }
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
            if(toast.bubbleDismissed)return false;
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
            if(fallbackParent){
                fallbackParent->addChildComponent(*this);
                setAlwaysOnTop(true); // sibling z-order only, never a top-level peer
            }
            setVisible(wasVisible);
            return false;
        }
        desktopOwner=handle;desktopPresentationFailures=desktopPlacementFailures=0;
        desktopOwnerComponent=&owner;
        setVisible(wasVisible);
        if(wasVisible){
            (void)armix::ui::win32::ensureOwnedPopupVisible(popup->getNativeHandle(),handle);
            if(!isTimerRunning())startTimer(500);
        }
        return true;
#else
        juce::ignoreUnused(owner,safeScreenArea);
        return false;
#endif
    }
    void placeIn(juce::Rectangle<int> area,int width){
        placement=area;
#if JUCE_WINDOWS
        if(isOnDesktop()){layoutDesktop();return;}
#endif
        if(dragHeld)return;
        const int height=std::min(area.getHeight(),desiredBubbleHeight(width));
        setBounds(area.getX()+juce::roundToInt(juce::jmax(0,area.getWidth()-width)*relative.x),
                  area.getY()+juce::roundToInt(juce::jmax(0,area.getHeight()-height)*relative.y),width,height);
    }
    std::function<void()> onUseDevice,onManual,onConnectInput,onDeferInput,onDeviceShortcut,onGoalShortcut,onResumeOutput;
    std::function<void(bool)> onPrepareVocal,onStarterSoundPad,onQuietMicGain,onBrowserAdFilter,onGuidedVocalChoice;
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
        if(phase==Stage::standby)refreshIdle();
    }
    void setBrowserAdFilterOffer(bool available){
        if(browserAdOffer==available)return;
        browserAdOffer=available;
        if(phase==Stage::standby)refreshIdle();
    }
    bool browserAdFilterOfferVisible() const noexcept {
        return isShowing()&&phase==Stage::standby&&browserAdOffer&&!dismissed&&!bubbleDismissed;
    }
    bool browserAdFilterOfferDismissed() const noexcept {return browserAdOffer&&bubbleDismissed;}
    bool canOfferBrowserAdFilter() const noexcept {return canOfferContextHelp()&&!vocalOffer;}
    bool canNarrateAudioWarning() const noexcept {
        return canNarratePassive()||(isShowing()&&!dismissed&&!languagePending&&
            phase==Stage::standby&&browserAdOffer&&!inputOffer&&!quietMicOffer&&!soundPadOffer&&!vocalOffer);
    }
    bool canOfferContextHelp() const noexcept {
        return isVisible()&&!dismissed&&!languagePending&&phase==Stage::standby&&
            !inputOffer&&!quietMicOffer&&!soundPadOffer&&!browserAdOffer&&!vocalOffer&&guidedVocalQuestion.isEmpty();
    }
    bool showQuietMicOffer(){
        if(!isVisible()||dismissed||languagePending||phase!=Stage::standby||inputOffer||soundPadOffer||quietMicOffer||browserAdOffer)return false;
        setQuietMicOffer(true);
        return true;
    }
    void setQuietMicOffer(bool active){
        if(quietMicOffer==active)return;
        quietMicOffer=active;
        if(phase==Stage::standby)refreshIdle();
    }
    void setGuidedVocalQuestion(const juce::String& question,bool musicReview=false){
        if(guidedVocalQuestion==question&&musicReviewChoice==musicReview)return;
        guidedVocalQuestion=question;musicReviewChoice=musicReview;
        if(phase==Stage::standby)refreshIdle();
    }
    bool assistantQuestionVisible()const noexcept {
        return isShowing()&&!dismissed&&!bubbleDismissed&&phase==Stage::standby&&guidedVocalQuestion.isNotEmpty();
    }
    bool guidedVocalCanAsk()const noexcept{
        return isShowing()&&!dismissed&&!languagePending&&phase==Stage::standby&&
            !inputOffer&&!quietMicOffer&&!soundPadOffer&&!browserAdOffer;
    }
    bool isAssistantDismissed()const noexcept{return dismissed;}
    bool isChatBubbleDismissed()const noexcept{return bubbleDismissed;}
    void setVocalOffer(bool available){
        if(vocalOffer==available)return;
        vocalOffer=available;
        if(phase==Stage::standby)refreshIdle();
    }
    bool hasPriorityDevicePrompt() const noexcept {return phase==Stage::recovery||phase==Stage::preparing;}
    bool canNarratePassive() const noexcept {
        return isVisible()&&!dismissed&&!languagePending&&
            ((phase==Stage::standby&&!hasActions())||isNarration(phase));
    }
    void setOutputResumeOffer(bool available){
        if(outputResumeOffer==available)return;
        outputResumeOffer=available;
        if(phase==Stage::standby)refreshIdle();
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
    juce::Component& primaryAction() noexcept {return useDevice;}
    struct Choice {
        int id{};
        juce::String label;
        bool recommended{};
        std::vector<Choice> alternatives;
    };
    void showChoices(juce::String question,std::vector<Choice> choices,std::function<void(int)> select){
        if((!recoveryShowing()&&phase!=Stage::goal)||languagePending||choices.empty()||!select)return;
        choiceQuestion=std::move(question);
        choiceRows=std::move(choices);
        choiceSelected=std::move(select);
        choiceGroup.reset();choicePage=0;
        syncChoiceKeys();
        relayoutPlacement();resized();beginBubbleEntrance();
    }
    bool showGoalChoices(std::vector<Choice> choices,std::function<void(int)> select,bool micReady=false){
        if(!isShowing()||dismissed||languagePending||hasPriorityDevicePrompt()||
           (phase==Stage::inputPreparing&&!micReady)||phase==Stage::goal)return false;
        present(Stage::goal,"Audio Asistant",{});
        life=0u; // An explicit menu is not transient speech.
        showChoices(micReady?local("Your mic is on CH 01. What would you like to do?",
                                  "Mic sudah masuk CH 01. Mau ngapain sekarang?"):
                             local("What would you like to do?","Mau ngapain sekarang?"),
                    std::move(choices),std::move(select));
        return true;
    }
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
    void offerAsioRecoveryPanel(){
        offerRecovery("ASIO4ALL",local("The ASIO4ALL mixer route is not ready. Open its settings or choose Windows speakers.",
            "Rute mixer ASIO4ALL belum siap. Buka pengaturan ASIO4ALL atau pilih speaker Windows."));
        if(!recoveryShowing())return;
        asioPanelPrompt=true;needsManualHelp=false;
        useDevice.setButtonText(local("Open ASIO4ALL","Buka ASIO4ALL"));
        manual.setButtonText(local("Choose speaker","Pilih speaker"));
        useDevice.setVisible(true);manual.setVisible(true);
        setTitle(caption());resized();repaint();
    }
    void offerAsioReturn(const juce::String& device){
        offerRecovery(device,local("ASIO detected. Switch back?","Perangkat audio kamu sudah tersambung lagi. Mau saya pakai kembali?"));
        if(!recoveryShowing())return;
        useDevice.setButtonText(local("Return to ASIO","Pakai ASIO"));
        manual.setButtonText(local("Not now","Nanti saja"));
    }
    void offerRecovery(const juce::String& suggested,const juce::String& reason={}){
        if(!isVisible()||dismissed)return;
        startupPrompt=false;recommendedStartup=false;switchPrompt=false;switchChoosing=false;standbyConsent=false;asioPanelPrompt=false;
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
    enum class MixerAudioStatus { connected, running, working, checking, paused, muted, backup };
    void setPlaybackDeviceName(const juce::String& name,MixerAudioStatus status=MixerAudioStatus::connected){
        const auto next=name.trim().substring(0,160);
        if(next==playbackDevice&&status==mixerAudioStatus)return;
        const bool deviceChanged=next!=playbackDevice;
        playbackDevice=next;
        mixerAudioStatus=status;
        if(phase==Stage::standby){
            // Keep optional prompts and dismissed bubbles intact. An active
            // status bubble, however, must not report obsolete device health.
            if(bubbleDismissed&&!deviceChanged)return;
            refreshIdle(false);
            if(bubbleDismissed&&deviceChanged&&next.isNotEmpty()&&status!=MixerAudioStatus::connected&&
               !hasActions()&&speechQueue.empty()){
                dismissedHint.clear();beginBubbleEntrance();updateIdleInfoLifetime();
            }
        }
    }
    void setPlaybackAudioStatus(MixerAudioStatus status){
        setPlaybackDeviceName(playbackDevice,status);
    }
    juce::String standbyMixerCopy() const {
        switch(paintedAudioStatus){
            case MixerAudioStatus::working:return local("Your mixer is running smoothly.","Mixer aktif dan bekerja dengan baik.");
            case MixerAudioStatus::running:return local("Your mixer is running.","Mixer sudah jalan.");
            case MixerAudioStatus::checking:return local("I'm checking the audio connection.","Saya lagi cek sambungan audio.");
            case MixerAudioStatus::paused:return local("Your mixer is ready. Sound is paused.","Mixer siap. Suaranya lagi dijeda.");
            case MixerAudioStatus::muted:return local("Your mixer is ready. Sound is muted.","Mixer siap. Suaranya lagi dibisukan.");
            case MixerAudioStatus::backup:return local("You're on a backup audio device.","Suara dialihkan ke perangkat cadangan.");
            case MixerAudioStatus::connected:return local("Audio device connected.","Perangkat audio tersambung.");
        }
        return {};
    }
    void setOverlayAvailable(bool available){
        overlayAvailable=available;
        syncVisibility(); // presentation changes never reset the pending conversation
    }
    void showAssistant(bool recoverPosition=false){
        dismissed=false;
#if JUCE_WINDOWS
        if(recoverPosition){
            desktopPosition.reset();
            // Show is an explicit rescue command. A compositor can report
            // a layered HWND visible while its pixels are absent; never
            // require that same OS peer to recover the robot. Reattach the
            // existing component to its mixer once, without restarting it.
            if(isOnDesktop()&&fallbackParent)restoreEmbeddedAssistant();
        }
#else
        juce::ignoreUnused(recoverPosition);
#endif
        syncVisibility();
        if(bubbleDismissed){
            dismissedHint.clear();
            if(phase==Stage::standby)refreshIdle(false);
            beginBubbleEntrance();updateIdleInfoLifetime();
        }
        if(isVisible()&&!isOnDesktop())toFront(false);
#if JUCE_WINDOWS
        if(isVisible()&&isOnDesktop()){
            layoutDesktop(); // explicit Show returns the robot to the mixer
            if(auto* popup=getPeer()){
                (void)armix::ui::win32::ensureOwnedPopupVisible(popup->getNativeHandle(),desktopOwner);
                if(recoverPosition)(void)armix::ui::win32::raiseOwnedPopup(popup->getNativeHandle(),desktopOwner);
            }
            if(!isTimerRunning())startTimer(500);
            repaint();
        }
#endif
    }
    bool present(Stage stage,const juce::String& endpoint,const juce::String& detail) {
        if(endpoint.isEmpty()||!isVisible()||dismissed)return false;
        Speech message{stage,endpoint.substring(0,96),detail.substring(0,512)};
        if(isNarration(stage)){
            if(phase==stage&&device==message.endpoint&&hint==message.detail&&!bubbleDismissed)return true;
            const auto now=juce::Time::getMillisecondCounter();
            if(stage==Stage::outputEvent){
                speechQueue.discardIf([](const Speech& old){return old.stage==Stage::outputEvent;});
                if(phase==stage&&!bubbleDismissed){
                    // Replace an obsolete hot-plug message without a second entrance.
                    device=message.endpoint;
                    hint=message.detail;
                    setDescription(device+" - "+hint);
                    started=now-speechEntranceMs;
                    life=speechEntranceMs+AssistantSpeechQueue<Speech>::readTime(hint.length());
                    narrationEntranceSettled=true;setBubbleControlAlpha(1.f);
                    resized();repaint();
                    scheduleNextFrame(speechEntranceMs);
                    return true;
                }
            }
            // Real device/apply prompts own the interaction, not the FIFO.
            // A verified result may finish a non-interactive preparation.
            if(!speechQueue.empty()||languagePending||phase==Stage::goal||
                (phase==Stage::standby&&!bubbleDismissed&&(hasActions()||life))||
                (isNarration(phase)&&!bubbleDismissed)){
                const bool accepted=stage==Stage::setupReceipt?
                    speechQueue.push(std::move(message),now,90'000u,18):
                    speechQueue.push(std::move(message),now);
                if(accepted&&isShowing())scheduleNextFrame(now-started);
                return accepted;
            }
        }else if(stage==Stage::goal||stage==Stage::recovery||stage==Stage::preparing){
            speechQueue.clear();
        }else if((stage==Stage::vocalPreparing||stage==Stage::inputPreparing||stage==Stage::detected)&&
                (languagePending||phase==Stage::goal||
                 (isNarration(phase)&&!bubbleDismissed)||
                 (phase==Stage::standby&&!bubbleDismissed&&(hasActions()||life)))){
            // A progress ticker is obsolete once its actual result arrives.
            return false;
        }
        activateSpeech(message);
        return true;
    }
private:
    struct Speech {
        Stage stage;
        juce::String endpoint,detail;
        bool operator==(const Speech&)const=default;
    };
    static bool isNarration(Stage stage)noexcept{
        return stage==Stage::speech||stage==Stage::outputEvent||stage==Stage::setupReceipt||stage==Stage::advice||stage==Stage::sessionRestored||
               stage==Stage::deviceReady||stage==Stage::routeReady||stage==Stage::vocalReady;
    }
    void activateSpeech(const Speech& message){
        const auto stage=message.stage;
        bubbleDismissed=false;dismissedHint.clear();
        resetChoices();
        phase=stage;
        if(stage!=Stage::recovery){useDevice.setVisible(false);manual.setVisible(false);}
        relayoutPlacement();
        device=message.endpoint;
        hint=message.detail;
        resized();
        setTitle(caption());
        setDescription(device + " - " + hint);
        started=juce::Time::getMillisecondCounter();
        prepareBubbleEntrance();
        life=stage==Stage::recovery?0u:(stage==Stage::preparing||stage==Stage::inputPreparing||stage==Stage::vocalPreparing)?30'000u:stage==Stage::detected?8'000u:
            stage==Stage::setupReceipt?juce::jlimit(3000u,4200u,1800u+30u*static_cast<unsigned>(hint.length())):
            AssistantSpeechQueue<Speech>::readTime(hint.length());
        scheduleNextFrame(0u);
        repaint();
    }
public:
    bool deviceSpeechVisible() const noexcept {
        return isShowing()&&!bubbleDismissed&&(phase==Stage::speech||phase==Stage::outputEvent)&&
            !narrationBounds.isEmpty();
    }
    void clearStatus(){
        resetChoices();
        narrationEntranceSettled=true;setBubbleControlAlpha(1.f);
        if(dismissed)quietMicOffer=false;
        phase=Stage::standby;
        useDevice.setVisible(false);manual.setVisible(false);
        relayoutPlacement();
        hint.clear();
        life=0u;
        refreshIdle();
        showRestoredSessionIfIdle();
        if(isVisible()){
            if(languagePending)beginBubbleEntrance();
            else scheduleNextFrame(0u);
            repaint();
        }
    }
    void closeChatBubble(){
        if(bubbleDismissed)return;
        if(phase==Stage::goal)closeChoices();
        dismissedHint=hint; // identical optional prompts do not immediately return
        bubbleDismissed=true;
        if(isNarration(phase)||phase==Stage::standby)life=0u;
        narrationEntranceSettled=true;
        resized();
        repaint(); // clear the old transparent peer pixels, not the robot
    }
    void resized() override {
        grip.setBounds(getLocalBounds());
        rebuildNarration();
        close.setVisible(!bubbleDismissed&&!narrationBounds.isEmpty());
        if(bubbleDismissed||narrationBounds.isEmpty()){
            grip.setSurfaces(artworkBounds().toFloat(),{});
            audioActions.setVisible(false);
            languageId.setVisible(false);languageEn.setVisible(false);
            for(auto& key:choiceKeys)key.setVisible(false);
            for(auto* key:{&choiceBack,&choicePrev,&choiceNext})key->setVisible(false);
            return;
        }
        syncLanguageControls();
        if(choiceSelected)syncChoiceKeys();
        auto content=narrationBounds.reduced(12,7);
        close.setBounds(content.getRight()-21,content.getY(),21,21);
        audioActions.setBounds(getLocalBounds());
        if(choiceSelected){
            auto rows=content.withTrimmedTop(51);
            for(auto& key:choiceKeys){key.setBounds(rows.removeFromTop(25));rows.removeFromTop(3);}
            auto nav=content.removeFromBottom(24);
            choiceBack.setBounds(nav.removeFromLeft(nav.getWidth()/2).withTrimmedRight(4));
            choiceNext.setBounds(nav.removeFromRight(nav.getWidth()/2).withTrimmedLeft(4));
            choicePrev.setBounds(nav);
            return;
        }
        auto actions=content.removeFromBottom(26);
        const auto split=[&](auto& first,auto& second){
            if(content.getWidth()<160){
                first.setBounds(actions.translated(0,-29));second.setBounds(actions);return;
            }
            first.setBounds(actions.removeFromLeft((actions.getWidth()-5)/2));
            actions.removeFromLeft(5);second.setBounds(actions);
        };
        if(languagePending)split(languageId,languageEn);
        else if(useDevice.isVisible()&&manual.isVisible())split(useDevice,manual);
        else if(useDevice.isVisible())useDevice.setBounds(actions);
        else manual.setBounds(actions);
    }
    juce::String caption() const {
        if(languagePending)return "Bahasa / Language";
        switch(phase){
            case Stage::standby:return playbackDevice.isEmpty()?local("Here to help","Siap membantu"):local("Audio device","Perangkat audio");
            case Stage::vocalPreparing:return local("Setting up vocal FX","Menyiapkan FX vokal");
            case Stage::vocalReady:return local("Vocal FX ready","FX vokal siap");
            case Stage::advice:return local("Setup guidance","Panduan pengaturan");
            case Stage::outputEvent:return local("Audio device","Perangkat audio");
            case Stage::setupReceipt:case Stage::speech:case Stage::goal:return local("Audio Assistant","Asisten Audio");
            case Stage::sessionRestored:return local("Previous mixer restored","Mixer sebelumnya dipulihkan");
            case Stage::detected:return local("Interface detected","Perangkat terdeteksi");
            case Stage::inputPreparing:return local("Routing your mic","Menyambungkan mic");
            case Stage::preparing:return local("Setting up audio","Menyiapkan audio");
            case Stage::routeReady:return local("Audio is ready","Audio siap");
            case Stage::deviceReady:return local("Audio interface connected","Perangkat audio tersambung");
            case Stage::recovery:
                if(asioPanelPrompt)return local("ASIO4ALL routing","Rute ASIO4ALL");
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
        drawCurrentRobot(g);
        if(bubbleDismissed)return;
        if(narrationBounds.isEmpty()||!g.clipRegionIntersects(narrationRepaintBounds()))return;
        juce::Graphics::ScopedSaveState speechState(g);
        const auto pose=smartIoBubblePose(age,narrationMotionEnabled);
        if(narrationMotionEnabled&&age<speechEntranceMs){
            const auto x=float(narrationBounds.getX()),y=bubbleTailY();
            g.addTransform(juce::AffineTransform::scale(pose.scaleX,pose.scaleY,x,y).translated(pose.dx,pose.dy));
        }
        // The cartoon entrance moves the bubble without fading it into the mixer.
        drawNarrationSkin(g);
        if(g.reduceClipRegion(narrationTextBounds))narrationLayout.draw(g,narrationTextBounds.toFloat());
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
        return narrationBounds.expanded(26,17).getIntersection(getLocalBounds());
    }
    juce::TextLayout narrationLayout;
    void drawCurrentRobot(juce::Graphics& g) const {
        const auto art=artworkBounds();
        if(!g.clipRegionIntersects(art))return;
        const auto motionAge=juce::Time::getMillisecondCounter()-motionStarted;
        paintArtwork(g,art,phase,motionAge,smartIoRobotPose(motionAge,motionStarted,
            phase==Stage::recovery&&needsManualHelp));
    }
    int desiredBubbleHeight(int width)const noexcept {
        const int base=choiceSelected?230:(hasActions()?recoveryHeight:preferredHeight);
        return width<250?base+56:base;
    }
    float bubbleTailY()const noexcept{
        return juce::jlimit(float(narrationBounds.getY()+15),float(narrationBounds.getBottom()-15),
            float(artworkBounds().getY()+18));
    }
    void rebuildNarration(){
        const auto art=artworkBounds();
        // Merely enumerating an endpoint is not a useful conversation.
        // This is presentation only: do not dismiss the robot or action prompts.
        if(phase==Stage::standby&&paintedAudioStatus==MixerAudioStatus::connected&&
           !paintedPlaybackDevice.isEmpty()&&!hasActions()&&!choiceSelected&&hint.isEmpty()){
            narrationBounds={};
            narrationTextBounds={};
            grip.setSurfaces(art.toFloat(),{});
            return;
        }
        const int x=art.getRight()+7;
        constexpr int bubbleTop=3, textInset=8;
        const int availableHeight=juce::jmax(0,getHeight()-bubbleTop-8);
        narrationBounds={x,bubbleTop,juce::jmax(0,getWidth()-x-8),availableHeight};
        const auto question=languagePending?
            juce::String::fromUTF8("Kamu nyaman ngobrol pakai Bahasa atau English?"):
            choiceSelected?(choiceGroup?choiceRows[*choiceGroup].label:choiceQuestion):hint;
        const bool idleDevice=phase==Stage::standby&&!hasActions()&&!paintedPlaybackDevice.isEmpty();
        const auto title=choiceSelected?local("Audio Assistant","Asisten Audio"):caption();
        const auto identity=(phase==Stage::standby&&!hasActions())?paintedPlaybackDevice:
            (phase==Stage::standby&&inputOffer?inputOfferName:
                (phase!=Stage::standby&&device!="Audio Asistant"?device:juce::String{}));
        juce::AttributedString copy;
        copy.setJustification(juce::Justification::topLeft);
        copy.setWordWrap(juce::AttributedString::WordWrap::byWord);
        const auto heading=armix::ui::EmbeddedInterLookAndFeel::cssSize(13.f,true);
        const auto normal=armix::ui::EmbeddedInterLookAndFeel::cssSize(getWidth()<250?12.f:13.f);
        const auto ink=juce::Colour(0xffeffaff);
        const bool informativeTitle=phase!=Stage::standby||question.isEmpty();
        if(informativeTitle||choiceSelected)copy.append(title,heading,juce::Colour(0xff8ff4ff));
        if(!languagePending&&!choiceSelected&&identity.isNotEmpty()&&
            (question.isEmpty()||!question.containsIgnoreCase(identity)))
            copy.append((informativeTitle?"\n":"")+identity,heading,ink);
        if(question.isNotEmpty())
            copy.append((copy.getText().isNotEmpty()?"\n":"")+question,normal,ink);
        else if(idleDevice)
            copy.append("\n"+standbyMixerCopy(),normal,juce::Colour(0xffcee6ef));
        // Size the speech shell to the wrapped copy, not to the full popup.
        // The transparent peer stays stable (dragging, animation, and placement).
        const int textWidth=juce::jmax(1,narrationBounds.getWidth()-24-23);
        const int actionsHeight=hasActions()?(narrationBounds.getWidth()-24<160?58:29):0;
        if(!choiceSelected){
            narrationLayout.createLayout(copy,float(textWidth));
            const int compactHeight=juce::jmax(54,2*textInset+actionsHeight+
                int(std::ceil(narrationLayout.getHeight())));
            narrationBounds=narrationBounds.withHeight(juce::jmin(availableHeight,compactHeight));
        }
        // Mirror the action row in resized(), and leave room for close at top right.
        narrationTextBounds=narrationBounds.reduced(12,textInset).withTrimmedRight(23);
        if(choiceSelected)narrationTextBounds=narrationTextBounds.withHeight(43);
        else if(actionsHeight>0)narrationTextBounds=narrationTextBounds.withTrimmedBottom(actionsHeight);
        if(choiceSelected)narrationLayout.createLayout(copy,float(textWidth));
        const float height=float(juce::jmax(0,narrationTextBounds.getHeight()));
        if(narrationLayout.getHeight()>height||narrationLayout.getWidth()>float(textWidth)+0.5f){
            // In a short/narrow work area, keep the message before its heading or long device name.
            const auto body=question.isNotEmpty()?question:(idleDevice?standbyMixerCopy():copy.getText());
            const auto fit=[&](const juce::String& value){
                juce::AttributedString plain;
                plain.setWordWrap(juce::AttributedString::WordWrap::byChar);
                plain.append(value,normal,ink);
                narrationLayout.createLayout(plain,float(textWidth));
                return narrationLayout.getHeight()<=height;
            };
            if(!fit(body)){
                int lo=0,hi=body.length();
                while(lo<hi){
                    const int mid=(lo+hi+1)/2;
                    if(fit(body.substring(0,mid).trimEnd()+"..."))lo=mid;
                    else hi=mid-1;
                }
                if(lo==0||!fit(body.substring(0,lo).trimEnd()+"..."))fit({});
            }
        }
        grip.setSurfaces(art.toFloat(),narrationBounds.toFloat());
    }
    void drawNarrationSkin(juce::Graphics& g) const {
        const auto r=narrationBounds.toFloat();
        if(r.getWidth()<24.f||r.getHeight()<32.f)return;
        const auto x=r.getX(),y=r.getY(),right=r.getRight(),bottom=r.getBottom(),t=bubbleTailY();
        constexpr float radius=11.f;
        juce::Path shell;
        shell.startNewSubPath(x+radius,y);
        shell.lineTo(right-radius,y);shell.quadraticTo(right,y,right,y+radius);
        shell.lineTo(right,bottom-radius);shell.quadraticTo(right,bottom,right-radius,bottom);
        shell.lineTo(x+radius,bottom);shell.quadraticTo(x,bottom,x,bottom-radius);
        shell.lineTo(x,t+7.f);shell.quadraticTo(x-4.f,t+4.f,x-11.f,t+2.f);
        shell.quadraticTo(x-4.f,t,x,t-5.f);shell.lineTo(x,y+radius);
        shell.quadraticTo(x,y,x+radius,y);shell.closeSubPath();
        // The peer stays transparent outside the bubble; its copy and fill stay opaque.
        g.setColour(juce::Colour(0x90000000));
        g.fillPath(shell,juce::AffineTransform::translation(0.f,3.f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff182f42),x,y,
            juce::Colour(0xff0a1521),x,bottom,false));
        g.fillPath(shell);
        const auto edge=juce::Colour(hasActions()?0xff76eaff:0xff48adcb);
        g.setColour(edge.withAlpha(.20f));g.strokePath(shell,juce::PathStrokeType(3.5f));
        g.setColour(edge.withAlpha(.92f));g.strokePath(shell,juce::PathStrokeType(1.15f));
    }
    void prepareBubbleEntrance(){
        narrationMotionEnabled=systemAllowsNarrationMotion();
        narrationEntranceSettled=!narrationMotionEnabled;
        setBubbleControlAlpha(narrationEntranceSettled?1.f:0.f);
    }
    void setBubbleControlAlpha(float opacity){
        for(auto* control:std::array<juce::Component*,7>{&close,&audioActions,
            &languageId,&languageEn,&choiceBack,&choicePrev,&choiceNext})
            control->setAlpha(opacity);
        for(auto& key:choiceKeys)key.setAlpha(opacity);
    }
    void beginBubbleEntrance(){
        if(bubbleDismissed){
            if(dismissedHint.isNotEmpty()&&hint==dismissedHint)return;
            bubbleDismissed=false;dismissedHint.clear();
            resized();
        }
        started=juce::Time::getMillisecondCounter();
        prepareBubbleEntrance();
        if(isVisible()){scheduleNextFrame(0u);repaint(narrationRepaintBounds());}
    }
    const std::vector<Choice>& visibleChoices() const {
        return choiceGroup?choiceRows[*choiceGroup].alternatives:choiceRows;
    }
    void syncChoiceKeys(){
        const bool showing=bool(choiceSelected);
        audioActions.setVisible(!languagePending&&!showing);
        const auto& rows=visibleChoices();
        const auto offset=choicePage*choiceKeys.size();
        for(std::size_t i=0;i<choiceKeys.size();++i){
            auto& key=choiceKeys[i];
            key.setVisible(showing&&offset+i<rows.size());
            if(key.isVisible()){
                const auto& row=rows[offset+i];
                key.setButtonText(row.label);
                key.setTitle(row.label);
                key.setTooltip(row.label);
                key.setToggleState(row.recommended,juce::dontSendNotification);
            }
        }
        choiceBack.setButtonText(choiceGroup?local("Back","Kembali"):local("Close list","Tutup daftar"));
        choicePrev.setButtonText(local("Prev","Sebelum"));
        choiceNext.setButtonText(local("Next","Lanjut"));
        choiceBack.setVisible(showing);
        choicePrev.setVisible(showing&&choicePage>0);
        choiceNext.setVisible(showing&&offset+choiceKeys.size()<rows.size());
        repaint();
    }
    void resetChoices(){
        if(!choiceSelected)return;
        choiceSelected={};choiceGroup.reset();choicePage=0;choiceRows.clear();
        syncChoiceKeys();
    }
    void closeChoices(){
        if(phase==Stage::goal){clearStatus();return;}
        resetChoices();relayoutPlacement();resized();repaint();
    }
    void selectChoice(std::size_t slot){
        if(!choiceSelected||(!recoveryShowing()&&phase!=Stage::goal))return;
        const auto i=choicePage*choiceKeys.size()+slot;
        const auto& rows=visibleChoices();
        if(i>=rows.size())return;
        const auto id=rows[i].id;
        if(!rows[i].alternatives.empty()){
            choiceGroup=i;choicePage=0;syncChoiceKeys();resized();beginBubbleEntrance();return;
        }
        auto selected=choiceSelected;
        closeChoices();
        selected(id);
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
    bool verifyDefaultPlacement(juce::Rectangle<int> safe){
        if(desktopPosition||desktopOwnerMoving||dragHeld||!fallbackParent||
           safe.getWidth()<minimumWidth||
           safe.getHeight()<desiredBubbleHeight(std::min(preferredWidth,safe.getWidth()))){
            desktopPlacementFailures=0;return true;
        }
        if(safe.contains(getScreenBounds())){desktopPlacementFailures=0;return true;}
        const auto owner=static_cast<HWND>(desktopOwner);
        if(!::IsWindowVisible(owner)||::IsIconic(owner))return true;
        // A native peer may refuse the re-anchor after a rare restore or
        // DPI transition. Two distinct presentation observations suffice;
        // preserve the live robot in the mixer instead of repeated moves.
        if(++desktopPlacementFailures<2)return true;
        restoreEmbeddedAssistant();syncVisibility();return false;
    }
    void restoreEmbeddedAssistant(){
        const auto owner=desktopOwner;
        const auto wasVisible=isVisible();
        auto* parent=fallbackParent.getComponent();
        if(!parent)return;
        const auto globalSafe=desktopSafeInOwner.translated(desktopOwnerBounds.getX(),desktopOwnerBounds.getY());
        setVisible(false);
        armix::ui::win32::removePopupOwnerMoveObserver(owner,this);
        desktopOwner=nullptr;desktopOwnerComponent=nullptr;desktopOwnerMoving=false;
        desktopFailedOwner=owner; // fallback lasts for this owner, not all future sessions
        if(isOnDesktop())removeFromDesktop();
        parent->addChildComponent(*this);
        setAlwaysOnTop(true); // only within that mixer, never system-wide
        auto safe=parent->getLocalArea(nullptr,globalSafe).getIntersection(parent->getLocalBounds());
        if(safe.getWidth()<minimumWidth||safe.getHeight()<preferredHeight)safe=parent->getLocalBounds().reduced(10);
        placeIn(safe,std::min(preferredWidth,safe.getWidth()));
        setVisible(wasVisible);
        if(wasVisible)toFront(false);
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
        // Minimized owner coordinates are not a placement target.
        if(desktopOwner){
            const auto h=static_cast<HWND>(desktopOwner);
            if(!::IsWindowVisible(h)||::IsIconic(h))return;
        }
        if(auto* owner=desktopOwnerComponent.getComponent())desktopOwnerBounds=owner->getScreenBounds();
        const auto& displays=juce::Desktop::getInstance().getDisplays();
        const auto* display=desktopPosition?displays.getDisplayForPoint(*desktopPosition):nullptr;
        // JUCE returns the *nearest* display for a removed monitor's position.
        // Restore the safe default on the current owner screen in that case.
        if(!display||!desktopPosition||!display->logicalBounds.contains(desktopPosition->toFloat())){
            desktopPosition.reset();
            const auto safe=desktopSafeInOwner.translated(desktopOwnerBounds.getX(),desktopOwnerBounds.getY());
            display=displays.getDisplayForRect(safe.isEmpty()?desktopOwnerBounds:safe);
        }
        if(!display)display=displays.getPrimaryDisplay();
        if(!display)return;
        const auto area=display->userBounds;
        const int left=int(std::ceil(area.getX())),top=int(std::ceil(area.getY()));
        const armix::ui::popup::Box work{left,top,int(std::floor(area.getRight()))-left,
                                      int(std::floor(area.getBottom()))-top};
        if(work.w<=0||work.h<=0)return;
        // Only explicit user drag/persisted coordinates pin the companion.
        // First presentation follows the actual mixer safe area, not an
        // arbitrary desktop corner (which can be off the mixer entirely).
        const auto defaultArea=juce::Rectangle<int>{work.x,work.y,work.w,work.h}
            .withTrimmedRight(std::min(128,std::max(8,work.w/8))).withTrimmedBottom(20);
        const auto safe=desktopSafeInOwner.translated(desktopOwnerBounds.getX(),desktopOwnerBounds.getY())
            .getIntersection(defaultArea);
        const auto ownerArea=desktopOwnerBounds.getIntersection(defaultArea);
        const auto anchor=safe.getWidth()>=minimumWidth&&safe.getHeight()>=preferredHeight?safe:ownerArea;
        const bool anchored=anchor.getWidth()>=minimumWidth&&anchor.getHeight()>=preferredHeight;
        const auto width=desktopPosition||!anchored?preferredWidth:std::clamp(anchor.getWidth(),minimumWidth,preferredWidth);
        const armix::ui::popup::Size desired{width,desiredBubbleHeight(width)};
        const auto placed=desktopPosition
            ?armix::ui::popup::fit(work,desired,{desktopPosition->x,desktopPosition->y})
            :anchored?armix::ui::popup::fit(work,desired,{anchor.getRight()-desired.w,anchor.getBottom()-desired.h})
                     :armix::ui::popup::firstPlacement(work,desired);
        const juce::Rectangle<int> bounds{placed.x,placed.y,placed.w,placed.h};
        if(bounds!=getBounds())setBounds(bounds);
        // After native hide/minimize/restore, JUCE's cached bounds can
        // already equal the desired rectangle while the actual HWND drifted.
        // Only correct a differing native peer, once, without activation.
        if(auto* peer=getPeer();isOnDesktop()&&peer->getBounds()!=bounds)peer->setBounds(bounds,false);
    }
    juce::File desktopPositionFile;
    std::optional<juce::Point<int>> desktopPosition;
    juce::Rectangle<int> desktopOwnerBounds,desktopSafeInOwner;
    void* desktopOwner=nullptr;
    bool desktopOwnerMoving=false,desktopDragValid=false;
    juce::uint32 lastOwnedPopupCheck=0;
    unsigned desktopPresentationFailures=0,desktopPlacementFailures=0;
    armix::ui::win32::PopupDragAnchor desktopDragAnchor;
    juce::Component::SafePointer<juce::Component> desktopOwnerComponent;
    void* desktopFailedOwner=nullptr;
    juce::Component::SafePointer<juce::Component> fallbackParent;
#endif
    void showRestoredSessionIfIdle(){
        if(!isVisible()||dismissed||phase!=Stage::standby||outputResumeOffer||pendingRestoreDetail.isEmpty())return;
        const auto detail=pendingRestoreDetail;
        pendingRestoreDetail.clear();
        present(Stage::sessionRestored,"Previous mixer",detail);
    }
    void syncLanguageControls(){
        audioActions.setVisible(!languagePending&&!choiceSelected);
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
            if(asioPanelPrompt){
                useDevice.setButtonText(local("Open ASIO4ALL","Buka ASIO4ALL"));
                manual.setButtonText(local("Choose speaker","Pilih speaker"));
            }else if(switchPrompt){
                useDevice.setButtonText(local("Yes","Ya"));
                manual.setButtonText(local("No","Tidak"));
            }else{
                useDevice.setButtonText(startupPrompt?startupActionCaption():local("Use this device","Pakai perangkat ini"));
                manual.setButtonText(switchChoosing?local("Cancel","Batal"):local("Manual setup","Atur manual"));
            }
        }
        setTitle(caption());relayoutPlacement();resized();repaint();
    }
    bool hasActions() const noexcept {return languagePending||phase==Stage::recovery||(phase==Stage::standby&&(outputResumeOffer||inputOffer||quietMicOffer||soundPadOffer||vocalOffer||browserAdOffer||guidedVocalQuestion.isNotEmpty()));}
    void refreshInputAction(bool animate=true){
        const auto previous=hint;
        if(outputResumeOffer){
            useDevice.setButtonText(local("Resume audio","Lanjutkan audio"));
        }
        else if(inputOffer){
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
        else if(guidedVocalQuestion.isNotEmpty()){
            useDevice.setButtonText(musicReviewChoice?local("I like it","Suka"):local("OK","Oke"));
            manual.setButtonText(musicReviewChoice?local("Remove 8D","Hapus 8D"):local("Skip","Lewati"));
        }
        else if(vocalOffer){
            useDevice.setButtonText(local("Start","Mulai"));
            manual.setButtonText(local("Not now","Nanti"));
        }
        else if(browserAdOffer){
            useDevice.setButtonText(local("OK","Oke"));
            manual.setButtonText(local("Not now","Nanti"));
        }
        const bool contextual=inputOffer||quietMicOffer||soundPadOffer||vocalOffer||browserAdOffer||guidedVocalQuestion.isNotEmpty();
        useDevice.setVisible(outputResumeOffer||contextual);
        manual.setVisible(!outputResumeOffer&&contextual);
        hint=outputResumeOffer?local("Your output is connected. Audio was paused in the saved mixer.",
            "Perangkat sudah tersambung. Suara masih dijeda dari setelan sebelumnya."):
            inputOffer?local("Connect ","Mau saya sambungkan ")+inputOfferName+
            local(" as your mic on CH 1?"," sebagai mic di CH 1?"):
            quietMicOffer?local("Your mic sounds quiet. Turn it up a little?","Mic kamu terdengar pelan. Mau saya naikkan sedikit?"):
            soundPadOffer?(soundPadHasStarterEffects?
                local("I have four sound effects for you. Want to try them?","Saya sudah siapkan empat efek suara. Mau mencobanya?"):
                local("Want me to open SoundPad?","Mau saya bukakan SoundPad?")):guidedVocalQuestion.isNotEmpty()?guidedVocalQuestion:
            vocalOffer?local("Want help setting up your mic, compressor and limiter?","Mau saya bantu siapkan mic, kompresor, dan limiter?"):
            browserAdOffer?local("Want me to block distracting ads in the Browser?","Mau saya bantu kurangi iklan yang mengganggu saat kamu nonton atau putar musik?"):"";
        relayoutPlacement();
        resized();repaint();
        if(animate&&hint.isNotEmpty()&&hint!=previous)beginBubbleEntrance();
    }
    bool idleInfoCanExpire()const noexcept{
        return phase==Stage::standby&&!bubbleDismissed&&!hasActions()&&!choiceSelected&&
            !paintedPlaybackDevice.isEmpty()&&(paintedAudioStatus==MixerAudioStatus::working||
                                       paintedAudioStatus==MixerAudioStatus::running);
    }
    void updateIdleInfoLifetime(){
        if(phase!=Stage::standby)return;
        if(!idleInfoCanExpire()){life=0u;return;}
        if(life)return; // unchanged status/telemetry must not extend the bubble
        started=juce::Time::getMillisecondCounter();
        life=5000u;
        if(isShowing())scheduleNextFrame(0u);
    }
    void refreshIdle(bool animate=true){
        paintedAudioStatus=mixerAudioStatus;
        paintedPlaybackDevice=playbackDevice;
        refreshInputAction(animate);
        updateIdleInfoLifetime();
        device="Audio Asistant";
        setTitle("Audio Asistant");
        setDescription((playbackDevice.isEmpty()?local("Audio device setup and recovery","Penyiapan dan pemulihan audio"):
            local("Audio device: ","Perangkat audio: ")+playbackDevice+". "+standbyMixerCopy())+
            (hint.isNotEmpty()?". "+hint:juce::String{}));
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
        std::function<void()> onEnd,onDoubleClick,onClick;
        std::function<bool(juce::Point<int>&)> desktopPointer;
        bool usesDesktopPointer()const noexcept{return nativePointer;}
        std::function<void(juce::Point<int>,juce::Point<int>)> onMove;
        void setSurfaces(juce::Rectangle<float> art,juce::Rectangle<float> bubble){
            surface.clear();
            artHit=art.reduced(2.f);
            surface.addRoundedRectangle(artHit,8.f);
            surface.addRoundedRectangle(bubble.reduced(2.f),6.f);
        }
        bool hitTest(int x,int y)override{return surface.contains(float(x),float(y));}
        void mouseDown(const juce::MouseEvent& e)override{
            if(!armed&&e.mods.isLeftButtonDown()&&onStart){
                armed=true;
                clickArmed=artHit.contains(e.position)&&e.getNumberOfClicks()==1;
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
        void mouseUp(const juce::MouseEvent& e)override{
            if(!armed)return;
            if(nativePointer){timerCallback();return;}
            sample(e.getScreenPosition());
            finish();
        }
        void cancel(){
            stopTimer();
            armed=false;moving=false;nativePointer=false;clickArmed=false;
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
            const bool clicked=clickArmed&&!moving;
            cancel();
            if(onEnd)onEnd();
            if(clicked&&onClick)onClick();
        }
        void timerCallback()override{
#if JUCE_WINDOWS
            if(armed&&nativePointer){
                if(armix::ui::win32::isPopupPrimaryButtonDown()){
                    juce::Point<int> point;
                    if(desktopPointer&&desktopPointer(point))sample(point);
                }else{
                    juce::Point<int> point;
                    if(desktopPointer&&desktopPointer(point))sample(point);
                    finish();
                }
                return;
            }
#endif
            stopTimer();
        }
        juce::Path surface;
        juce::Rectangle<float> artHit;
        juce::Point<int> pointerDown,lastSample;
        bool over=false,armed=false,moving=false,nativePointer=false,clickArmed=false;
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
    void syncVisibility(){
        const bool wanted=overlayAvailable&&!dismissed;
        if(isVisible()!=wanted){
            setVisible(wanted);
            if(!wanted){stopTimer();return;}
            motionStarted=juce::Time::getMillisecondCounter();
            if(!isOnDesktop())toFront(false);
            if(!hasPresented){hasPresented=true;clearStatus();}
            else{relayoutPlacement();resized();repaint();}
        }
        if(wanted&&!isTimerRunning())startTimer(500);
    }
    juce::Rectangle<float> panelBounds() const noexcept {
        return {4.f,3.f,juce::jmax(0.f,float(getWidth())-8.f),juce::jmax(0.f,float(getHeight())-11.f)};
    }
    juce::Rectangle<int> artworkBounds() const noexcept {
        const auto body=panelBounds();
        const float artWidth=juce::jmin(124.f,body.getWidth()*.31f);
        const auto artArea=body.withHeight(81.f);
        const auto height=juce::jlimit(1.f,60.f,artArea.getHeight()-5.f);
        return juce::Rectangle<float>(body.getX()+5.f,artArea.getCentreY()-height*.5f+6.f,artWidth,height).toNearestInt();
    }
    static juce::Rectangle<float> robotLane(juce::Rectangle<float> scene) noexcept {
        return scene.withLeft(scene.getRight()-juce::jmin(37.f,scene.getWidth()*.385f));
    }
    juce::Rectangle<int> robotRepaintBounds() const noexcept {
        return robotLane(artworkBounds().toFloat()).getSmallestIntegerContainer()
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
            const auto lane=robotLane(scene).translated(0.f,-bounce);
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
            auto base=scene.withWidth(scene.getWidth()*.815f).removeFromBottom(scene.getHeight()*.62f);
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
        const auto remaining=life?(elapsed>=life?1u:life-elapsed):pose.nextFrame;
        const auto frame=age<settleEnds||(!narrationBounds.isEmpty()&&!narrationEntranceSettled&&elapsed<speechEntranceMs+16u)?16u:pose.nextFrame;
        // The pose already schedules its next changing pixel. Do not redraw a
        // static face every 120 ms; active motion still wakes at 16 ms.
        // Keep a bounded wake even if an animation has no forthcoming cue.
        startTimer(int(juce::jlimit(1u,1500u,juce::jmin(remaining,frame))));
    }
    bool needsNarrationEntranceRepaint(juce::uint32 elapsed) noexcept {
        if(narrationBounds.isEmpty()||narrationEntranceSettled)return false;
        // JUCE timers can miss the entire entrance while the message thread is
        // busy. Invalidate the final frame once even if that callback is late.
        narrationEntranceSettled=elapsed>=speechEntranceMs;
        if(narrationEntranceSettled)setBubbleControlAlpha(1.f);
        return true;
    }
    void timerCallback() override {
        // The owner's presentation intent is independent of the native
        // peer's actual visible flag (Windows can change either one).
        if(!overlayAvailable||dismissed){stopTimer();return;}
#if JUCE_WINDOWS
        if(desktopOwnerMoving){startTimer(120);return;}
        if(desktopOwner&&isOnDesktop()){
            const auto tick=juce::Time::getMillisecondCounter();
            if(!isVisible()||!isShowing()||tick-lastOwnedPopupCheck>=1000u){
                lastOwnedPopupCheck=tick;
                if(auto* popup=getPeer()){
                    const bool wasHidden=!isVisible()||!::IsWindowVisible(static_cast<HWND>(popup->getNativeHandle()));
                    if(!armix::ui::win32::ensureOwnedPopupVisible(popup->getNativeHandle(),desktopOwner)){
                        // Minimized/hidden owner is not a fault. If the
                        // visible owner cannot present its popup twice,
                        // degrade to the mixer child without retry churn.
                        const auto owner=static_cast<HWND>(desktopOwner);
                        if(::IsWindowVisible(owner)&&!::IsIconic(owner)){
                            if(++desktopPresentationFailures>=2&&fallbackParent){
                                restoreEmbeddedAssistant();syncVisibility();return;
                            }
                        }else desktopPresentationFailures=0;
                        startTimer(500);return;
                    }
                    desktopPresentationFailures=0;
                    if(!isVisible())syncVisibility();
                    if(wasHidden&&!desktopPosition)layoutDesktop(); // recovered HWND follows its current owner
                    if(!desktopPosition&&!verifyDefaultPlacement(desktopSafeInOwner.translated(
                        desktopOwnerBounds.getX(),desktopOwnerBounds.getY())))return;
                }
            }
        }
#endif
        if(!isVisible()){stopTimer();return;}
        if(!isShowing()){startTimer(500);return;} // parent can be hidden without flipping this child flag
        const auto now=juce::Time::getMillisecondCounter();
        const auto elapsed=now-started;
        if(life&&elapsed>=life){
            if(isNarration(phase)||idleInfoCanExpire())closeChatBubble();
            else if(phase!=Stage::standby){clearStatus();return;}
            else life=0u;
        }
        if(bubbleDismissed&&isNarration(phase)){
            // Retire the chat without painting the idle status in between.
            phase=Stage::standby;
            hint.clear();
            refreshIdle(false); // restore actions without popping a second bubble
        }
        if(phase==Stage::standby&&!languagePending&&(bubbleDismissed||(!life&&!hasActions()))){
            if(auto next=speechQueue.pop(now)){activateSpeech(*next);return;}
            showRestoredSessionIfIdle();
            if(phase!=Stage::standby)return;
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
            // An OS-hidden owned peer can still be logically visible.
            // Keep the existing bounded animator alive until its owner returns.
            if(overlayAvailable&&!dismissed&&desktopOwner&&isOnDesktop())startTimer(500);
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
                juce::Colour(primary_?0xff6fe7ba:0xff64cef1),attention||getToggleState(),isEnabled(),hover,down,hasKeyboardFocus(false));
            g.setColour(ink);g.setFont(armix::ui::EmbeddedInterLookAndFeel::cssSize(11.f,true));
            g.drawFittedText(getButtonText(),hit.reduced(4,0),juce::Justification::centred,1);
        }
        const bool primary_;
    };
    std::array<RecoveryKey,3> choiceKeys{{{"",false},{"",false},{"",false}}};
    RecoveryKey choiceBack{"Back",false},choicePrev{"Prev",false},choiceNext{"Next",false};
    std::vector<Choice> choiceRows;
    std::optional<std::size_t> choiceGroup;
    std::size_t choicePage=0;
    juce::String choiceQuestion;
    std::function<void(int)> choiceSelected;
    DismissButton close;
    bool indonesian=useIndonesian(juce::SystemStats::getUserLanguage(),juce::SystemStats::getUserRegion());
    juce::String inputOfferName,guidedVocalQuestion;
    bool musicReviewChoice=false;
    MixerAudioStatus mixerAudioStatus=MixerAudioStatus::connected;
    MixerAudioStatus paintedAudioStatus=MixerAudioStatus::connected;
    AssistantSpeechQueue<Speech> speechQueue;
    juce::Component audioActions;
    RecoveryKey languageId{"Bahasa Indonesia",true},languageEn{"English",false};
    juce::File languageFile;
    bool languagePending=false,switchChoosing=false;
    bool outputResumeOffer=false;
    bool startupPrompt=false,switchPrompt=false,inputOffer=false,quietMicOffer=false,soundPadOffer=false,soundPadHasStarterEffects=false,vocalOffer=false,browserAdOffer=false,needsManualHelp=false;
    RecoveryKey useDevice{"Use this device",true},manual{"Manual setup",false};
    Stage phase=Stage::standby;
    bool standbyConsent=false,asioPanelPrompt=false;
    juce::String device{"Audio Asistant"},hint,playbackDevice,paintedPlaybackDevice,pendingRestoreDetail;
    juce::File positionFile;
    juce::Point<float> relative{1.f,1.f};
    juce::Rectangle<int> placement;
    juce::Point<int> dragOrigin;
    bool dragHeld=false,dragged=false;
    juce::uint32 started=0,motionStarted=0,life=0;
    bool recommendedStartup=false;
    StartupPurpose startupPurpose=StartupPurpose::output;
    bool hasPresented=false;
    bool overlayAvailable=false,dismissed=false,bubbleDismissed=false;
    juce::String dismissedHint;
};
} // namespace armix::native_mixer

