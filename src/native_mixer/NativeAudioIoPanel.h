// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/device/AudioContinuityPolicy.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <charconv>
#include <cmath>
#include <functional>
#include "NativePanelLook.h"
#include "../ArSonFloatingCloseButton.h"
#include "NativeNamedPresetPanel.h"
#include "NativeAudioPinDraft.h"
#include "NativeAudioInputMatrix.h"
#include "NativeSecondaryOutputPanel.h"
#include "../../engine/device/RegisteredAsioArtworkWin.h"

namespace armix::native_mixer {
inline juce::StringArray deviceNames(const juce::var& v){
    juce::StringArray names;
    if(auto* list=v.getArray())for(const auto& x:*list)
        if(x.isString()&&x.toString().isNotEmpty())names.addIfNotAlreadyThere(x.toString());
    return names;
}
struct NativeDeviceEndpoints {
    juce::String backend,capture,playback;
    bool operator==(const NativeDeviceEndpoints&) const = default;
    static juce::var typeFor(const juce::var& types,const juce::String& backend){
        if(auto* list=types.getArray())for(const auto& row:*list)
            if(row.getProperty("name",{}).toString()==backend)return row;
        return {};
    }
    bool offeredBy(const juce::var& types)const{
        const auto type=typeFor(types,backend);
        const bool separate=type.getProperty("separate",{})==juce::var(true);
        return type.isObject()&&backend.isNotEmpty()&&playback.isNotEmpty()&&
            deviceNames(type.getProperty("outputs",{})).contains(playback)&&
            ((separate&&capture.isEmpty())||deviceNames(type.getProperty("inputs",{})).contains(capture))&&
            (separate||capture==playback);
    }
};
// Carry endpoint intent, not old pin indices or clock settings, between
// Windows Audio modes that actually advertise the same devices.
inline std::optional<NativeDeviceEndpoints> carryWindowsAudioEndpoints(
        const juce::var& types,const juce::String& backend,bool previousSeparate,
        const juce::String& capture,const juce::String& playback){
    if(!previousSeparate||!backend.startsWith("Windows Audio"))return {};
    const auto next=NativeDeviceEndpoints::typeFor(types,backend);
    if(next.getProperty("separate",{})!=juce::var(true))return {};
    const auto ins=deviceNames(next.getProperty("inputs",{}));
    const auto outs=deviceNames(next.getProperty("outputs",{}));
    if(!outs.contains(playback)||(capture.isNotEmpty()&&!ins.contains(capture)))return {};
    return NativeDeviceEndpoints{backend,capture,playback};
}
// Only a CONTROL-owned registration+present physical driver-package proof
// may preselect a first-run draft. Never opens a device; Apply is explicit.
inline juce::String firstSetupAsioCandidate(const juce::var& inventory){
    if(inventory.getProperty("firstSetup",{})!=juce::var(true)||
       inventory.getProperty("starterInputsAllowed",{})!=juce::var(true)||
       inventory.getProperty("driverReadbackStale",{})!=juce::var(false))return {};
    const auto name=inventory.getProperty("verifiedFirstRunAsio",{}).toString();
    const auto types=inventory.getProperty("types",{});
    return NativeDeviceEndpoints{"ASIO",name,name}.offeredBy(types)?name:juce::String{};
}
struct NativeRecoveryOutput {
    NativeDeviceEndpoints endpoints;
    juce::String endpointId;
    bool operator==(const NativeRecoveryOutput&) const = default;
};
inline std::optional<NativeRecoveryOutput> recoveryOutputCandidate(const juce::var& inventory){
    const auto active=inventory.getProperty("active",{});
    if(inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("authorized",{})==juce::var(true))return {};
    const auto draft=inventory.getProperty("recoveryOutputSuggestion",{});
    const auto id=draft.getProperty("endpointId",{}), name=draft.getProperty("name",{});
    if(!id.isString()||id.toString().isEmpty()||id.toString().length()>512||!name.isString())return {};
    NativeDeviceEndpoints endpoints{"Windows Audio",{},name.toString()};
    if(active.getProperty("backend",{})==juce::var("Windows Audio")){
        const auto capture=active.getProperty("captureDevice",{}).toString();
        if(NativeDeviceEndpoints{"Windows Audio",capture,endpoints.playback}.offeredBy(inventory.getProperty("types",{})))
            endpoints.capture=capture;
    }
    if(!endpoints.offeredBy(inventory.getProperty("types",{})))return {};
    return NativeRecoveryOutput{std::move(endpoints),id.toString()};
}
// Presentation only: never a second device manager or output authority.
inline juce::var nativeDeviceRequest(const juce::var& inventory,const juce::String& backend,
        const juce::String& capture,const juce::String& playback,double rate,int buffer,
        const juce::String& requestId,bool seedStarter=false){
    const auto active=inventory.getProperty("active",{}),gen=active.getProperty("deviceGeneration",{});
    if(inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("driverReadbackStale",{})!=juce::var(false)||
       !(gen.isInt()||gen.isInt64()||gen.isDouble())||!std::isfinite(double(gen))||
       double(gen)<0||std::floor(double(gen))!=double(gen)||requestId.isEmpty()||requestId.length()>64)return {};
    if(!NativeDeviceEndpoints{backend,capture,playback}.offeredBy(inventory.getProperty("types",{})))return {};
    const bool same=active.getProperty("open",{})==juce::var(true)&&
        active.getProperty("backend",{}).toString()==backend&&
        active.getProperty("captureDevice",{}).toString()==capture&&active.getProperty("playbackDevice",{}).toString()==playback;
    const auto allPins=[&](const char* key,bool endpointSelected){
        juce::Array<juce::var> pins;
        const auto names=active.getProperty(key,{});
        const auto count=endpointSelected?names.size():0;
        for(int i=0;i<count;++i)pins.add(i);
        return juce::var(pins);
    };
    const bool seed=seedStarter&&capture.isNotEmpty()&&inventory.getProperty("starterInputsAllowed",{})==juce::var(true);
    // An ASIO4ALL driver can advertise pins from several WDM devices.
    // A format-only Apply must not activate devices outside the live masks.
    // New endpoints still use the normal driver-default open.
    const bool asio4all=backend=="ASIO"&&playback.startsWithIgnoreCase("ASIO4ALL");
    const auto emptyPins=juce::var(juce::Array<juce::var>{});
    const auto inputs=!same?emptyPins:asio4all?active.getProperty("enabledInputs",{}):
        allPins("inputNames",capture.isNotEmpty());
    const bool stereoPicker=capture.isEmpty() &&
        armix::device::DirectWasapiRecoveryMode::supported(backend.toRawUTF8());
    const auto outputs=!same?emptyPins:(asio4all||stereoPicker)?active.getProperty("enabledOutputs",{}):
        allPins("outputNames",true);
    if(!inputs.isArray()||!outputs.isArray())return {};
    const bool missingOutputs=same&&outputs.size()<2;
    // A previously opened output-only WASAPI endpoint may have lost its
    // active stereo mask. Explicit Apply is allowed to re-open that same
    // endpoint with its inspected FL/FR pair, not silently drop the click.
    // ASIO4ALL may advertise a stale WDM pin mask: rediscover its own
    // defaults without inventing a physical WDM endpoint or enabling all pins.
    const bool recoverAggregate=asio4all&&missingOutputs;
    if(missingOutputs&&!recoverAggregate&&
       (!stereoPicker||active.getProperty("outputNames",{}).size()<2))return {};
    auto config=std::make_unique<juce::DynamicObject>();
    config->setProperty("backend",backend);config->setProperty("captureDevice",capture);config->setProperty("playbackDevice",playback);
    config->setProperty("sampleRate",same?rate:0.);config->setProperty("bufferSize",same?buffer:0);
    // The simple picker selects a stereo listening endpoint. Preserve a
    // healthy same-device mask; Hardware Pins has its own explicit Apply.
    const bool defaultStereo=stereoPicker &&
        (!same || missingOutputs || active.getProperty("audioPathCode",{}).toString()=="NATIVE_ROUTE_UNBOUND");
    if(recoverAggregate){
        config->setProperty("enabledInputs",inputs);
        config->setProperty("recoverDefaultOutputPins",true);
    }else if(!defaultStereo){
        config->setProperty("enabledInputs",inputs);
        config->setProperty("enabledOutputs",outputs);
    }
    config->setProperty("enableAllDevicePins",!asio4all&&!stereoPicker);
    if(defaultStereo)config->setProperty("useStereoPlayback",true);
    if(seed)config->setProperty("seedStarterInputs",true);
    auto request=std::make_unique<juce::DynamicObject>();
    request->setProperty("action","audioDeviceApply");request->setProperty("requestId",requestId);
    request->setProperty("expectedDeviceGeneration",gen);request->setProperty("config",juce::var(config.release()));
    return juce::var(request.release());
}
// A strip choice describes the complete device intent. On Windows preserve the
// capture device; switching to a duplex ASIO device explicitly selects that
// interface for both directions. Never silently drop a selected capture.
inline std::vector<NativeDeviceEndpoints> quickMainOutputChoices(const juce::var& inventory){
    const auto active=inventory.getProperty("active",{}),types=inventory.getProperty("types",{});
    const auto current=active.getProperty("backend",{}).toString();
    const auto capture=active.getProperty("captureDevice",{}).toString();
    std::vector<NativeDeviceEndpoints> choices;
    const auto append=[&](const juce::String& backend){
        const auto type=NativeDeviceEndpoints::typeFor(types,backend);
        const bool separate=type.getProperty("separate",{})==juce::var(true);
        for(const auto& out:deviceNames(type.getProperty("outputs",{}))){
            NativeDeviceEndpoints choice{backend,separate?capture:out,out};
            if(choice.offeredBy(types))choices.push_back(std::move(choice));
        }
    };
    if(current.isNotEmpty())append(current);
    if(current!="ASIO")append("ASIO");
    if(current!="Windows Audio"&&(capture.isEmpty()||current.startsWith("Windows Audio")))append("Windows Audio");
    return choices;
}
// Display continuity is independent from the catalog that authorizes Apply.
inline NativeDeviceEndpoints mainOutputIdentity(const juce::var& active){
    return {active.getProperty("backend",{}).toString(),
            active.getProperty("captureDevice",{}).toString(),
            active.getProperty("playbackDevice",{}).toString()};
}
inline std::optional<NativeDeviceEndpoints> pinnedMainOutput(
    const NativeDeviceEndpoints& identity,const std::vector<NativeDeviceEndpoints>& choices){
    if(identity.backend.isEmpty()||identity.playback.isEmpty()||
       std::find(choices.begin(),choices.end(),identity)!=choices.end())return {};
    return identity;
}
// Use only live catalog choices. ASIO is duplex; shared Windows Audio retains
// an offered capture if already present, otherwise the choice is output-only.
inline std::vector<NativeDeviceEndpoints> firstSetupDeviceChoices(const juce::var& inventory){
    const auto active=inventory.getProperty("active",{});
    if(inventory.getProperty("firstSetup",{})!=juce::var(true)||
       inventory.getProperty("starterInputsAllowed",{})!=juce::var(true)||
       inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("driverReadbackStale",{})!=juce::var(false))return {};
    auto options=quickMainOutputChoices(inventory);
    const auto suggested=firstSetupAsioCandidate(inventory);
    const auto it=std::find(options.begin(),options.end(),NativeDeviceEndpoints{"ASIO",suggested,suggested});
    if(it!=options.end())std::rotate(options.begin(),it,it+1);
    return options;
}
// Assistant selection is explicit. Prioritize a proved vendor interface;
// a clearly labelled Windows default mic is offered, never silently patched.
inline std::vector<NativeDeviceEndpoints> assistantStartupChoices(const juce::var& inventory){
    const auto active=inventory.getProperty("active",{}), types=inventory.getProperty("types",{});
    if(inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("driverReadbackStale",{})!=juce::var(false))return {};
    auto options=quickMainOutputChoices(inventory);
    // The native Apply API accepts exact backend + friendly name, not an
    // occurrence index. Don't silently fold two raw endpoints sharing a name.
    const auto uniqueName=[](const juce::var& raw,const juce::String& name){
        if(name.isEmpty())return true;
        const auto* array=raw.getArray();
        if(!array)return false;
        int count=0;
        for(const auto& row:*array)if(row.isString()&&row.toString()==name)++count;
        return count==1;
    };
    const auto unambiguous=[&](const NativeDeviceEndpoints& opt){
        const auto type=NativeDeviceEndpoints::typeFor(types,opt.backend);
        return uniqueName(type.getProperty("outputs",{}),opt.playback)&&
            uniqueName(type.getProperty("inputs",{}),opt.capture);
    };
    std::erase_if(options,[&](const auto& opt){return !unambiguous(opt);});
    if(inventory.getProperty("starterInputsAllowed",{})==juce::var(true)){
        const auto windows=NativeDeviceEndpoints::typeFor(types,"Windows Audio");
        const auto mic=windows.getProperty("defaultCapture",{}).toString();
        std::vector<NativeDeviceEndpoints> duplex;
        for(const auto& option:options)if(option.backend=="Windows Audio"&&option.capture.isEmpty()&&mic.isNotEmpty()){
            NativeDeviceEndpoints pair{option.backend,mic,option.playback};
            if(pair.offeredBy(types)&&unambiguous(pair))duplex.push_back(std::move(pair));
        }
        options.insert(options.begin(),duplex.begin(),duplex.end());
    }
    const auto proved=firstSetupAsioCandidate(inventory);
    const auto it=std::find(options.begin(),options.end(),NativeDeviceEndpoints{"ASIO",proved,proved});
    if(it!=options.end())std::rotate(options.begin(),it,it+1);
    return options;
}
// A verified, open device does not need output recovery merely because
// the first-run flow is also offering a microphone.
inline bool assistantPlaybackVerified(const juce::var& inventory){
    const auto active=inventory.getProperty("active",{});
    return inventory.getProperty("driverReadbackStale",{})==juce::var(false)&&
        active.getProperty("driverReadbackStale",{})==juce::var(false)&&
        active.getProperty("open",{})==juce::var(true)&&
        active.getProperty("authorized",{})==juce::var(true)&&
        active.getProperty("audioPathCode",{})!=juce::var("NATIVE_ROUTE_UNBOUND")&&
        active.getProperty("playbackDevice",{}).toString().isNotEmpty();
}
// Reuse CONTROL-ranked verified hardware; never promote the first row of
// an arbitrary inventory or a virtual cable to a recommended device.
inline std::optional<NativeRecoveryOutput> assistantRecommendedDevice(const juce::var& inventory,
        const std::vector<NativeDeviceEndpoints>& choices){
    if(assistantPlaybackVerified(inventory))return {};
    if(const auto recovery=recoveryOutputCandidate(inventory);recovery&&
       std::find(choices.begin(),choices.end(),recovery->endpoints)!=choices.end())return recovery;
    const auto asio=firstSetupAsioCandidate(inventory);
    if(asio.isNotEmpty()){
        const NativeDeviceEndpoints proved{"ASIO",asio,asio};
        if(std::find(choices.begin(),choices.end(),proved)!=choices.end())return NativeRecoveryOutput{proved,{}};
    }
    return {};
}
// Read-only counterpart to WebView setupLatencyReadback. Unknown clock or
// missing driver hints must never look like zero added delay.
inline juce::String nativeDeviceLatencyLabel(const juce::var& active,bool same){
    const auto rawRate=active.getProperty("rate",{});
    const auto hz=double(rawRate);
    if(!same||active.getProperty("driverReadbackStale",{})!=juce::var(false)||
       active.getProperty("open",{})!=juce::var(true)||active.getProperty("authorized",{})!=juce::var(true)||
       !(rawRate.isInt()||rawRate.isInt64()||rawRate.isDouble())||!std::isfinite(hz)||hz<=0.)
        return juce::String::fromUTF8("MAIN round-trip latency — Apply device first");
    const auto frames=[&](const char* key)->std::optional<double>{
        const auto raw=active.getProperty(key,{});
        if(!(raw.isInt()||raw.isInt64()||raw.isDouble()))return {};
        const auto n=double(raw);
        if(!std::isfinite(n)||n<0.||n>9007199254740991.||std::floor(n)!=n)return {};
        return n;
    };
    const auto in=frames("driverInputLatencyFrames"),out=frames("driverOutputLatencyFrames"),
        fx=frames("hostFxLatencyFrames"),latest=frames("hostFxLatestLatencyFrames");
    const bool sameClock=active.getProperty("latencyClockScope",{})==juce::var("SINGLE_CLOCK_DRIVER_HINTS");
    const auto driver=in&&out&&sameClock?std::optional<double>(*in+*out):std::nullopt;
    const auto total=driver&&fx?std::optional<double>(*driver+*fx):std::nullopt;
    const bool range=total&&latest&&*latest>*fx;
    const auto ms=[hz](std::optional<double> amount){
        return amount?juce::String(1000.* *amount/hz,2)+" ms":juce::String::fromUTF8("—");
    };
    const auto dash=juce::String::fromUTF8("–");
    return "MAIN round-trip (estimated) "+ms(total)+(range?dash+ms(*driver+*latest):juce::String{})+
        juce::String::fromUTF8(" · Device ")+ms(driver)+juce::String::fromUTF8(" · FX/PDC ")+ms(fx)+
        (range?dash+ms(latest):juce::String{});
}
// Device inventory can become stale independently of the accepted route.
// Beta.2 desktop geometry from Figma 271:8958 / 271:9279.
// This view never creates a device or admits PCM.
class NativeAudioIoPanel final:public juce::Component{
public:
    NativeAudioIoPanel():body(*this){
        setOpaque(false);setLookAndFeel(&look);
        addChildComponent(named);
        addChildComponent(secondary);
        secondary.dispatch=[this](juce::var q){if(onApply)onApply(std::move(q));};
        addAndMakeVisible(controls);
        controls.setViewedComponent(&body,false);
        controls.setScrollBarsShown(true,false);
        controls.setScrollBarThickness(9);
        for(auto* tab:{&deviceTab,&pinsTab,&inputsTab,&outputsTab,&performanceTab,&diagnosticsTab,&presetTab}){
            tab->setWantsKeyboardFocus(true);addAndMakeVisible(*tab);
        }
        deviceTab.onClick=[this]{setPage(Page::device);};
        pinsTab.onClick=[this]{setPage(Page::pins);};
        inputsTab.onClick=[this]{if(inputsMatrix)setPage(Page::inputs);};
        inputsTab.setVisible(false);
        outputsTab.setVisible(false);
        outputsTab.onClick=[this]{if(outputsMatrix)setPage(Page::outputs);};
        diagnosticsTab.onClick=[this]{setPage(Page::diagnostics);};
        for(auto* b:{&refreshHealth,&inspectRouting,&testMain,&markCrackle,&copyAudioReport}){
            panelRibbonGlass(*b);body.addChildComponent(*b);
        }
        refreshHealth.setComponentID("audio.io.diagnostics.refresh");
        testMain.setComponentID("audio.io.diagnostics.main");
        markCrackle.setComponentID("audio.io.diagnostics.mark");
        copyAudioReport.setComponentID("audio.io.diagnostics.copy");
        refreshHealth.onClick=[this]{if(onInventory)onInventory();};
        inspectRouting.onClick=[this]{if(onInspect)onInspect();};
        markCrackle.onClick=[this]{if(onCrackle)onCrackle();};
        copyAudioReport.onClick=[this]{if(onReport)onReport();};
        testMain.onClick=[this]{
            if(!onApply||!toneCapable)return;
            if(!toneActive&&toneConfirmEpoch!=diagnosticEpoch){
                toneConfirmEpoch=diagnosticEpoch;
                testMain.setButtonText(juce::String::fromUTF8("Confirm: replace MAIN audio with a brief test tone · lower volume first"));
                const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
                juce::Timer::callAfterDelay(6000,[safe,token=++toneConfirmSerial]{
                    if(safe&&safe->toneConfirmSerial==token&&!safe->toneActive){
                        safe->toneConfirmEpoch.clear();safe->testMain.setButtonText("Test MAIN output");
                    }
                });
                return;
            }
            toneConfirmEpoch.clear();
            auto request=std::make_unique<juce::DynamicObject>();
            request->setProperty("action","nativeAudioMainTone");
            request->setProperty("deviceEpoch",diagnosticEpoch);
            request->setProperty("start",!toneActive);
            testMain.setButtonText(toneActive?"Stop MAIN test tone":"Test MAIN output");
            onApply(juce::var(request.release()));
        };
        performanceTab.onClick=[this]{setPage(Page::performance);};
        presetTab.onClick=[this]{if(!busy())setPage(Page::presets);};
        named.dispatch=[this](juce::var q){if(onApply)onApply(std::move(q));};
        named.onBusyChanged=[this]{sync();};
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer}){
            body.addAndMakeVisible(*c);
            c->setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff09202c));
            c->setColour(juce::ComboBox::textColourId,juce::Colour(0xffedf9ff));
            c->setColour(juce::ComboBox::outlineColourId,juce::Colour(0xff476778));
        }
        for(auto* b:{&report,&openPerformance}){panelRibbonGlass(*b);body.addAndMakeVisible(*b);}
        panelUtilityAction(report);panelUtilityAction(apply);panelUtilityAction(refresh);panelUtilityAction(chooseDevice);
        panelUtilityHue(apply,UtilityHue::green);
        panelPrimary(apply);
        for(auto* b:{&refresh,&apply}){panelRibbonGlass(*b);addAndMakeVisible(*b);}
        panelUtilityHue(chooseDevice,UtilityHue::green);
        addChildComponent(chooseDevice);
        chooseDevice.setComponentID("audio.io.choose-device");
        chooseDevice.onClick=[this]{showFirstSetupDeviceMenu();};
        for(size_t side=0;side<2;++side){
            panelRibbonGlass(selectAll[side]);body.addChildComponent(selectAll[side]);
            selectAll[side].onClick=[this,side]{
                if(!pinDraft||!inventory.isObject()||busy())return;
                for(int i=0;i<pinDraft->names[side].size();++i)pinDraft->staged[side].set(static_cast<size_t>(i));
                syncPinControls();
            };
        }
        deviceTab.selected=true;openPerformance.setVisible(false);panelPrimary(apply);
        addAndMakeVisible(close);
        body.addChildComponent(starterInputs);starterInputs.setToggleState(true,juce::dontSendNotification);
        starterInputs.setComponentID("audio.io.starter");
        starterInputs.setTooltip("Only on a new mixer: the first two available mono device inputs are assigned to channels 1 and 2.");
        report.onClick=[this]{if(onReport)onReport();};
        openPerformance.onClick=[this]{if(onPerformance)onPerformance();};
        backend.setComponentID("audio.io.backend");
        capture.setComponentID("audio.io.capture");
        playback.setComponentID("audio.io.playback");
        rate.setComponentID("audio.io.rate");
        buffer.setComponentID("audio.io.buffer");
        close.setComponentID("audio.io.close");
        apply.setComponentID("audio.io.apply");
        openPerformance.setComponentID("audio.io.performance.open");
        backend.onChange=[this]{
            // The backend text has changed, but the endpoint controls still
            // hold the previous explicit draft until endpoints() rebuilds them.
            const auto carry=carryWindowsAudioEndpoints(inventory.getProperty("types",{}),
                backend.getText(),separate,captureName(),playback.getText());
            endpoints(false,carry?&*carry:nullptr);
        };
        capture.onChange=[this]{if(!separate)select(playback,capture.getText());formats();};
        playback.onChange=[this]{if(!separate)select(capture,playback.getText());formats();};
        refresh.onClick=[this]{requestInventory();};
        close.onClick=[this]{hide();};
        apply.onClick=[this]{submitCurrentSetup();};
    }
    ~NativeAudioIoPanel()override{setLookAndFeel(nullptr);}
    void setArtwork(const HardwareArtwork* a){artwork=a;named.setArtwork(a);repaint();}
    void bindInputs(NativeMixerBank& bank){
        if(inputsMatrix)return;
        routingBank=&bank;
        inputsMatrix=std::make_unique<NativeAudioInputMatrix>(bank);
        inputsMatrix->onDeviceSetup=[this]{setPage(Page::device);};
        addChildComponent(*inputsMatrix);inputsTab.setVisible(true);
        outputsMatrix=std::make_unique<NativeAudioInputMatrix>(bank,true);
        outputsMatrix->onDeviceSetup=[this]{setPage(Page::device);};
        outputsMatrix->onMainOutput=[this](juce::Component& anchor){pickMainOutput(anchor);};
        addChildComponent(*outputsMatrix);outputsTab.setVisible(true);resized();
    }
    std::function<void()> onHidden,onPresented,onInventory,onReport,onPerformance,onInspect,onCrackle;
    std::function<void(juce::var)> onApply;
    std::function<void(juce::String)> onQuickStatus;
    bool busy()const{return pending.isNotEmpty()||named.busy();}
    // Request correlation also fences delayed timers and late ACKs after retry.
    bool expireApplyReceipt(const juce::String& id){
        if(id.isEmpty()||pending!=id)return false;
        finishPins(false,"Audio I/O receipt timed out. Refresh to verify current device; no change is confirmed.");
        return true;
    }
    bool namedReceipt(const char* event,const juce::var& v){return named.receive(event,v);}
    void open(){setVisible(true);if(onPresented)onPresented();else toFront(false);refreshMatrices();if(page==Page::outputs)secondary.read();if(!busy()){if(page==Page::presets)named.read();else if(hasApplyFooter()||page==Page::diagnostics)requestInventory();}}
    void openForSetup(bool first){
        recoveryPanel=!first;
        setPage(Page::device,false);
        open();
        showAttention(first?backend:playback);
    }
    void openOutputs(){setPage(Page::outputs,false);open();}
    bool applyFirstSetupDevice(const NativeDeviceEndpoints& picked,const juce::var& catalogGeneration){
        const auto active=inventory.getProperty("active",{});
        if(!isVisible()||page!=Page::device||busy()||!inventoryFresh||!onApply||
           catalogGeneration!=active.getProperty("deviceGeneration",{}))return false;
        const auto choices=firstSetupDeviceChoices(inventory);
        if(std::find(choices.begin(),choices.end(),picked)==choices.end())return false;
        select(backend,picked.backend);
        endpoints(false,&picked);
        if(selectedEndpoints()!=picked||!apply.isEnabled())return false;
        return submitCurrentSetup(); // same Apply / receipt path, not a second device owner
    }
    void pickMonitorOutput(juce::Component& anchor,juce::Rectangle<int> bounds){secondary.pickFromStrip(anchor,bounds);}
    void pickMonitorOutput(NativeMixerStrip& strip){secondary.pickFromStrip(strip,strip.routeMenuBounds(2));}
    void pickInput(NativeMixerStrip& strip){
        if(!routingBank)return;
        if(quickCapture&&quickCapture->epoch.isNotEmpty())quickCapture.reset();
        if(!onInventory||busy()||routingBank->logicalOnly()){routingBank->pickStripInput(strip);return;}
        quickMainAnchor=nullptr;
        quickInputAnchor=&strip;
        quickInputId=strip.identity();
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        const auto ticket=++quickMainSerial;
        juce::Timer::callAfterDelay(2500,[safe,ticket]{
            if(safe&&safe->quickMainSerial==ticket)safe->finishQuickInput({});
        });
        onInventory();
    }
    void activateInput(std::uint64_t channel,int pin,const juce::String& name){
        if(!onApply||!routingBank||!routingBank->routingReady()||busy()||!inventoryFresh)return;
        auto draft=AudioPinDraft::read(inventory);
        const auto& projection=routingBank->routingProjection();
        if(!draft||!projection.find(channel)||pin<0||pin>=draft->names[0].size()||
           draft->names[0][pin]!=name||draft->installed[0].test(std::size_t(pin))||
           draft->opened.getProperty("readbackRouteEpoch",{}).toString()!=decimalText(projection.epoch))return;
        draft->staged[0].set(std::size_t(pin));
        const auto id="svg-in-"+juce::Uuid().toDashedString();
        const auto request=draft->request(id);
        if(!request.isObject())return;
        quickInputRoute=QuickInputRoute{channel,projection.workspace,pin,name};
        requestedPins=std::move(draft);pinAckGeneration.reset();pinAckRouteEpoch.reset();pending=id;sync();
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        juce::Timer::callAfterDelay(15000,[safe,id]{if(safe)safe->expireApplyReceipt(id);});
        if(onQuickStatus)onQuickStatus("Enabling selected input...");
        onApply(request);
    }
    void activateCaptureDevice(std::uint64_t channel,const juce::String& capture){
        if(!onApply||!routingBank||!routingBank->routingReady()||!inventoryFresh||busy())return;
        const auto active=inventory.getProperty("active",{});
        const auto backend=active.getProperty("backend",{}).toString();
        const auto playback=active.getProperty("playbackDevice",{}).toString();
        const auto& projection=routingBank->routingProjection();
        if(!projection.find(channel)||!backend.startsWith("Windows Audio")||
           active.getProperty("captureDevice",{}).toString().isNotEmpty()||
           active.getProperty("readbackRouteEpoch",{}).toString()!=decimalText(projection.epoch))return;
        const auto rid="svg-capture-"+juce::Uuid().toDashedString();
        const auto request=nativeDeviceRequest(inventory,backend,capture,playback,0.,0,rid);
        if(!request.isObject())return;
        quickCapture=QuickCapture{channel,projection.workspace,capture,playback,backend,{}};
        pending=rid;sync();
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        juce::Timer::callAfterDelay(30000,[safe,rid]{if(safe)safe->expireApplyReceipt(rid);});
        if(onQuickStatus)onQuickStatus("Opening selected input device...");
        onApply(request);
    }
    void pickMainOutput(juce::Component& strip){
        if(busy()){showQuickMainOutput(strip,{}, "Audio device is applying a change");return;}
        if(!onInventory)return;
        quickInputAnchor=nullptr;
        quickMainAnchor=&strip;
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        const auto ticket=++quickMainSerial;
        juce::Timer::callAfterDelay(2500,[safe,ticket]{
            if(safe&&safe->quickMainSerial==ticket)safe->finishQuickMain({}, "Playback devices unavailable");
        });
        onInventory();
    }
    void secondaryInventory(const juce::var& v){secondary.inventory(v);}
    void secondaryAck(const juce::var& v){secondary.ack(v);}
    void hide(){recoveryPanel=false;endpointBaseline=selectedEndpoints();toneConfirmEpoch.clear();testMain.setButtonText(toneActive?"Stop MAIN test tone":"Test MAIN output");setVisible(false);if(onHidden)onHidden();}
    void rejectInventory(const juce::String& reason){
        finishQuickMain({},reason);finishQuickInput({});
        // A transient read failure is not an empty device list. Keep the
        // last choices editable, but require fresh capabilities before Apply.
        if(busy())return;
        inventoryFresh=false;diagnosticDevice=juce::var{};
        latencyLine=nativeDeviceLatencyLabel({},false);named.acceptInventory({});
        if(!refreshAfterApplyError)message=reason;
        sync();repaint();retryInventory();
    }
    void acceptInventory(const juce::var& value){
        if(busy())return;
        const bool keepApplyError=rejected&&refreshAfterApplyError;
        const auto active=value.getProperty("active",{}),types=value.getProperty("types",{});
        if(value.getProperty("driverReadbackStale",true)!=juce::var(false)||
           active.getProperty("driverReadbackStale",true)!=juce::var(false)){
            driverWasStale=true;
            rejectInventory("Waiting for the audio driver. You can still review available choices.");return;
        }
        refreshAfterApplyError=false;inventoryFresh=true;inventoryRetries=0;driverWasStale=false;
        const auto old=inventory.getProperty("active",{});
        // Do not replace the user's in-progress selection on a status refresh
        // when the device and its offered capabilities are unchanged.
        const auto suggestion=firstSetupAsioCandidate(value);
        const auto alternate=recoveryPanel?recoveryOutputCandidate(value):std::nullopt;
        const bool sameCatalog=inventory.isObject()&&suggestion==firstSetupAsioCandidate(inventory)&&
            (!recoveryPanel||alternate==recoveryOutputCandidate(inventory))&&
            std::all_of(std::begin(inventoryKeys),std::end(inventoryKeys),[&](const char* key){
                return juce::JSON::toString(old.getProperty(key,{}),true)==
                       juce::JSON::toString(active.getProperty(key,{}),true);
            })&&juce::JSON::toString(types,true)==juce::JSON::toString(inventory.getProperty("types",{}),true);
        const auto draft=selectedEndpoints();
        const bool preserveEndpoint=!sameCatalog&&isVisible()&&draft!=endpointBaseline&&draft.offeredBy(types);
        named.acceptInventory(value);inventory=value;diagnosticDevice=active;rejected=keepApplyError;
        auto nextPins=AudioPinDraft::read(value);
        if(sameCatalog&&pinDraft&&nextPins&&pinDraft->names==nextPins->names&&pinDraft->installed==nextPins->installed)
            nextPins->staged=pinDraft->staged;
        if(!sameCatalog||bool(pinDraft)!=bool(nextPins)||(pinDraft&&nextPins&&pinDraft->names!=nextPins->names)){
            pinDraft=std::move(nextPins);rebuildPins();
        }else pinDraft=std::move(nextPins);
        if(value.getProperty("driverReadbackStale",{})==juce::var(false))updateAcceptedDevice(active);
        juce::StringArray names;
        if(auto* rows=types.getArray())for(const auto& row:*rows)names.addIfNotAlreadyThere(row.getProperty("name",{}).toString());
        if(!sameCatalog){
            const auto installed=active.getProperty("backend",{}).toString();
            fill(backend,names,suggestion.isNotEmpty()?juce::String("ASIO"):
                alternate?alternate->endpoints.backend:installed);
            // An inventory-only ASIO entry (including wrappers) is not a
            // first-run default; leave it available for a deliberate choice.
            if(suggestion.isEmpty()&&value.getProperty("firstSetup",{})==juce::var(true)&&
               backend.getText()=="ASIO"&&
               (installed!="ASIO"||active.getProperty("open",{})!=juce::var(true)))
                backend.setSelectedId(0,juce::dontSendNotification);
            if(suggestion.isNotEmpty()){
                const NativeDeviceEndpoints recommended{"ASIO",suggestion,suggestion};
                endpoints(false,&recommended);
            }else if(alternate)endpoints(false,&alternate->endpoints);
            else endpoints(true);
            endpointBaseline=selectedEndpoints();
            if(preserveEndpoint&&draft!=endpointBaseline){
                select(backend,draft.backend);
                endpoints(false,&draft);
            }
        }
        else formats(false);
        if(!keepApplyError){
            const auto selected=selectedEndpoints();
            const bool recommended=suggestion.isNotEmpty()&&selected.backend=="ASIO"&&selected.playback==suggestion;
            message=recommended?"Input and output are selected for you.":
                alternate&&selected==alternate->endpoints?
                    (selected.capture.isEmpty()?"Suggested output only. No mic selected.":"Suggested output. Your input stays selected."):
                value.getProperty("firstSetup",{})==juce::var(true)?
                    "Review your device, then click Apply. Change inputs anytime in the mixer.":
                    "Apply device to discover its hardware pins.";
        }
        sync();body.repaint();repaint();
        finishQuickMain(value,{});finishQuickInput(value);
    }
    bool acceptAck(const juce::var& ack){
        if(pending.isEmpty()||ack.getProperty("requestId",{}).toString()!=pending)return false;
        if(requestedPins){
            if(pinAckGeneration)return false; // first ACK wins
            const auto a=ack.getProperty("active",{}),state=ack.getProperty("state",{});
            const auto generation=AudioPinDraft::integer(a.getProperty("deviceGeneration",{}));
            const auto original=AudioPinDraft::integer(requestedPins->opened.getProperty("deviceGeneration",{}));
            const auto routeEpoch=AudioPinDraft::integer(a.getProperty("readbackRouteEpoch",{}));
            const auto originalEpoch=AudioPinDraft::integer(requestedPins->opened.getProperty("readbackRouteEpoch",{}));
            if(ack.getProperty("ok",{})!=juce::var(true)||
               (state!=juce::var("ACCEPTED_LIVE")&&state!=juce::var("ACCEPTED_MUTED"))||
               a.getProperty("driverReadbackStale",{})!=juce::var(false)||
               a.getProperty("open",{})!=juce::var(true)||a.getProperty("authorized",{})!=juce::var(true)||
               !generation||!original||*generation<*original||!routeEpoch||!originalEpoch||
               *routeEpoch<*originalEpoch||!requestedPins->matches(a,false)){
                const auto error=ack.getProperty("error",{}).toString();
                finishPins(false,error.isNotEmpty()?error:"Installed pins not confirmed. Refresh Audio I/O and verify routes.");
                return true;
            }
            pinAckGeneration=generation;pinAckRouteEpoch=routeEpoch;
            message="Verifying installed pins...";body.repaint();return true;
        }
        pending.clear();
        const auto active=ack.getProperty("active",{});const auto error=ack.getProperty("error",{}).toString();
        const auto state=ack.getProperty("state",{}).toString();
        if(quickCapture){
            const auto generation=AudioPinDraft::integer(active.getProperty("deviceGeneration",{}));
            const auto routeEpoch=AudioPinDraft::integer(active.getProperty("readbackRouteEpoch",{}));
            const auto verified=ack.getProperty("ok",{})==juce::var(true)&&generation&&routeEpoch&&
                active.getProperty("driverReadbackStale",{})==juce::var(false)&&
                active.getProperty("open",{})==juce::var(true)&&active.getProperty("authorized",{})==juce::var(true)&&
                active.getProperty("captureDevice",{}).toString()==quickCapture->capture&&
                active.getProperty("playbackDevice",{}).toString()==quickCapture->playback&&
                active.getProperty("backend",{}).toString()==quickCapture->backend;
            if(verified){
                quickCapture->generation=generation;
                quickCapture->epoch=juce::String(*routeEpoch);
                const auto expected=quickCapture->epoch;
                const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
                juce::Timer::callAfterDelay(5000,[safe,expected]{
                    if(safe&&safe->quickCapture&&safe->quickCapture->epoch==expected){
                        safe->quickCapture.reset();
                        if(safe->onQuickStatus)safe->onQuickStatus("Input device opened, but its signal pins were not confirmed.");
                    }
                });
            }else{
                quickCapture.reset();if(onQuickStatus)onQuickStatus(error.isNotEmpty()?error:juce::String("Input device was not confirmed."));
            }
        }
        const bool mixerFxFailed=error.startsWith("FX_PREPARE_FAILED:");
        message=mixerFxFailed?"Mixer FX could not be restored. "+error.fromFirstOccurrenceOf(": ",false,false):
            state+(error.isNotEmpty()?" - "+error:juce::String{});
        if(quickMainRequest==ack.getProperty("requestId",{}).toString()){
            quickMainRequest.clear();
            if(onQuickStatus)onQuickStatus(error.isNotEmpty()?error:juce::String("MAIN output selected."));
        }
        updateAcceptedDevice(active);
        latencyLine=nativeDeviceLatencyLabel(active,ack.getProperty("ok",{})==juce::var(true));
        rejected=ack.getProperty("ok",{})!=juce::var(true);
        if(!rejected){endpointBaseline=selectedEndpoints();if(isVisible())hide();}
        else if(state=="NEEDS_REMAP")showAttention(playback);
        inventoryFresh=false;sync();repaint();
        // An FX restore rejection is not a request to retry the driver.
        // When native readback is safe, refresh the capability list once
        // and keep the actual mixer error visible while choices unlock.
        refreshAfterApplyError=rejected;
        scheduleInventoryRefresh();
        return true;
    }
    void observeDeviceSnapshot(const juce::var& state){
        const auto stale=state.getProperty("driverReadbackStale",{});
        const auto observedGeneration=AudioPinDraft::integer(state.getProperty("audioDeviceGeneration",{}));
        const auto observedDevice=state.getProperty("device",{});
        const auto epochText=observedDevice.getProperty("epoch",{}).toString();
        const auto epochBytes=epochText.toStdString();
        juce::int64 observedRouteEpoch{};
        const auto epochParse=std::from_chars(epochBytes.data(),epochBytes.data()+epochBytes.size(),observedRouteEpoch);
        const bool validRouteEpoch=observedDevice.getProperty("epoch",{}).isString()&&
            epochParse.ec==std::errc{}&&epochParse.ptr==epochBytes.data()+epochBytes.size()&&observedRouteEpoch>=0;
        const bool canonical=state.getProperty("schemaVersion",{})==juce::var(6)&&
            stale==juce::var(false)&&validRouteEpoch&&observedGeneration;
        // A healthy restart need not toggle the stale-driver flag. The
        // fresh inventory receipt belongs to its own device/route tokens;
        // invalidate it once on any newer authoritative token, preserving
        // the staged endpoint until the normal fresh catalog readback.
        if(canonical&&isVisible()&&!busy()&&inventoryFresh){
            const auto current=inventory.getProperty("active",{});
            const auto generation=AudioPinDraft::integer(current.getProperty("deviceGeneration",{}));
            const auto routeEpoch=AudioPinDraft::integer(current.getProperty("readbackRouteEpoch",{}));
            if((generation&&*observedGeneration>*generation)||
               (routeEpoch&&observedRouteEpoch>*routeEpoch)){
                rejectInventory("Audio device changed. Updating available choices.");
                scheduleInventoryRefresh();
            }
        }
        if(stale.isBool()&&!busy()){
            const bool was=std::exchange(driverWasStale,bool(stale));
            if(bool(stale)&&!was)
                rejectInventory("Waiting for the audio driver. You can still review available choices.");
            else if(was&&!bool(stale)&&!inventoryFresh&&
                    (hasApplyFooter()||page==Page::diagnostics))
                scheduleInventoryRefresh();
        }
        secondary.observe(state);
        secondary.setSuspended(busy());
        if(isVisible())refreshMatrices();
        const bool active=state.getProperty("nativeAudioMainToneActive",{})==juce::var(true);
        const bool capable=active||(state.getProperty("nativeAudioMainToneAvailable",{})==juce::var(true)&&epochText.isNotEmpty()&&!busy());
        if(diagnosticEpoch!=epochText||toneActive!=active||toneCapable!=capable){
            diagnosticEpoch=epochText;toneActive=active;toneCapable=capable;toneConfirmEpoch.clear();
            testMain.setButtonText(active?"Stop MAIN test tone":"Test MAIN output");
            testMain.setEnabled(toneCapable);
            if(page==Page::diagnostics)body.repaint();
        }
        const auto& device=observedDevice;
        const auto& epoch=epochText;
        if(!canonical)return;
        if(quickCapture&&quickCapture->generation&&
           (observedRouteEpoch>quickCapture->epoch.getLargeIntValue()||*observedGeneration>*quickCapture->generation)){
            quickCapture.reset();
            if(onQuickStatus)onQuickStatus("Audio device changed before input assignment. Choose the input again.");
        }
        if(quickCapture&&quickCapture->generation==observedGeneration&&quickCapture->epoch==epoch&&
           device.getProperty("captureDevice",{}).toString()==quickCapture->capture&&
           device.getProperty("playbackDevice",{}).toString()==quickCapture->playback&&
           device.getProperty("backend",{}).toString()==quickCapture->backend&&!captureRouteScheduled){
            captureRouteScheduled=true;
            const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
            juce::MessageManager::callAsync([safe,epoch,generation=observedGeneration]{
                if(!safe)return;
                safe->captureRouteScheduled=false;
                if(!safe->quickCapture||safe->quickCapture->epoch!=epoch||safe->quickCapture->generation!=generation||!safe->routingBank||
                   safe->routingBank->routingSnapshot().getProperty("device",{}).getProperty("epoch",{}).toString()!=epoch||
                   AudioPinDraft::integer(safe->routingBank->routingSnapshot().getProperty("audioDeviceGeneration",{}))!=generation)return;
                auto choice=*safe->quickCapture;
                if(safe->routingBank->assignNewlyOpenedInput(choice.channel,choice.workspace,-1,{}))safe->quickCapture.reset();
            });
        }
        if(!requestedPins||!pinAckGeneration||!pinAckRouteEpoch)return;
        if(observedRouteEpoch<*pinAckRouteEpoch||*observedGeneration<*pinAckGeneration)return;
        if(observedRouteEpoch!=*pinAckRouteEpoch||*observedGeneration!=*pinAckGeneration){
            finishPins(false,"Audio device changed before pin verification. Review current pins.");
            return;
        }
        if(!requestedPins->matches(device,true))return;
        const auto route=std::exchange(quickInputRoute,std::optional<QuickInputRoute>{});
        finishPins(true,"Hardware pins verified. Mixer routing and output state remain explicit.");
        if(route){
            const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
            juce::MessageManager::callAsync([safe,route,epoch,generation=observedGeneration]{
                if(!safe||!safe->routingBank)return;
                if(safe->routingBank->routingSnapshot().getProperty("device",{}).getProperty("epoch",{}).toString()==epoch&&
                   AudioPinDraft::integer(safe->routingBank->routingSnapshot().getProperty("audioDeviceGeneration",{}))==generation&&
                   safe->routingBank->assignNewlyOpenedInput(route->channel,route->workspace,route->pin,route->name))return;
                if(safe->onQuickStatus)safe->onQuickStatus("Input enabled. Choose it again if the mixer changed during the switch.");
            });
        }
    }
    void setWindowCaption(bool value){windowCaption=value;close.setVisible(!value);resized();repaint();}
    void resized()override{
        const int w=getWidth(),h=getHeight();
        const int top=windowCaption?4:52;
        close.setBounds(w-43,14,24,24);
        if(w>=744){
            deviceTab.setBounds(15,top,110,35);pinsTab.setBounds(127,top,117,35);
            inputsTab.setBounds(246,top,66,35);outputsTab.setBounds(314,top,77,35);
            performanceTab.setBounds(393,top,109,35);
            presetTab.setBounds(505,top,114,35);diagnosticsTab.setBounds(w-115,top,100,35);
        }else{
            constexpr std::array<int,7> weight{110,117,66,77,109,114,100};
            const std::array<juce::Button*,7> tabs{&deviceTab,&pinsTab,&inputsTab,&outputsTab,&performanceTab,&presetTab,&diagnosticsTab};
            int earlier=0;
            const int span=std::max(0,w-20);
            for(size_t i=0;i<tabs.size();++i){
                const int x=span*earlier/693;earlier+=weight[i];
                tabs[i]->setBounds(10+x,top,span*earlier/693-x,35);
            }
        }
        const int footer=hasApplyFooter()?56:0;
        auto inner=juce::Rectangle<int>(1,top+36,std::max(0,w-2),std::max(0,h-top-37-footer));
        controls.setBounds(inner);
        named.setBounds(inner.reduced(12,6));
        if(inputsMatrix)inputsMatrix->setBounds(inner.reduced(20,12));
        if(outputsMatrix){
            auto out=inner.reduced(20,12);
            secondary.setBounds(out.removeFromBottom(std::min(out.getHeight(),118)));
            if(out.getHeight()>14)out.removeFromBottom(12);
            outputsMatrix->setBounds(out);
        }
        const int contentHeight=page==Page::device?470:page==Page::pins?pinBodyHeight():page==Page::diagnostics?274:94;
        const int gutter=contentHeight>inner.getHeight()?controls.getScrollBarThickness():0;
        body.setSize(std::max(0,inner.getWidth()-gutter),contentHeight);
        layoutBody(body.getWidth()); // same-size inventory can replace every pin child
        apply.setBounds(w-133,h-44,112,UtilityMetrics::action);
        refresh.setBounds(21,h-44,96,UtilityMetrics::action);
        chooseDevice.setBounds(127,h-44,std::min(132,std::max(0,w-272)),UtilityMetrics::action);
    }
    void paint(juce::Graphics& g)override{
        const int w=getWidth(),h=getHeight();
        {
            juce::Graphics::ScopedSaveState save(g);
            juce::Path face;face.addRoundedRectangle(getLocalBounds().toFloat(),8.f);
            g.reduceClipRegion(face);HardwareArtwork::drawPopupChassis(g,getLocalBounds());
        }
        NativePanelLook::paintUtilityPlate(g,{1,1,juce::jmax(0,w-2),windowCaption?39:87});
        g.setColour(juce::Colour(0xff444a4e));
        if(!windowCaption)g.drawHorizontalLine(51,1.f,float(w-1));
        g.drawHorizontalLine(windowCaption?39:87,1.f,float(w-1));
        if(hasApplyFooter()){
            g.setColour(juce::Colour(0xff292c2f));g.fillRoundedRectangle(1.f,float(h-56),float(w-2),55.f,7.f);g.fillRect(1,h-56,w-2,48);
            g.setColour(juce::Colour(0xff45494c));g.drawHorizontalLine(h-56,1.f,float(w-1));
        }
        g.setColour(juce::Colour(0xffe3eff4));g.setFont(labelFont(14.f));
        if(!windowCaption)g.drawText("Audio I/O Setup",19,12,w-86,28,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xff50575c));g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f),8.f,1.f);
    }
    const juce::String& verifiedDeviceLabel()const noexcept{return acceptedDevice;}
    bool keyPressed(const juce::KeyPress& key)override{
        if(key==juce::KeyPress::escapeKey){hide();return true;}
        return juce::Component::keyPressed(key);
    }
private:
    bool windowCaption=false;
    void showAttention(juce::ComboBox& field){
        for(auto* c:{&backend,&capture,&playback}){c->getProperties().remove("armixSetupAttention");c->repaint();}
        field.getProperties().set("armixSetupAttention",true);field.repaint();
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        const auto target=juce::Component::SafePointer<juce::ComboBox>(&field);
        juce::Timer::callAfterDelay(4000,[safe,target,token=++attentionSerial]{
            if(!safe||!target||safe->attentionSerial!=token)return;
            target->getProperties().remove("armixSetupAttention");target->repaint();
        });
    }
    void refreshDeviceArtwork(){
        const auto choice=selectedEndpoints();
        const auto name=choice.backend=="ASIO"&&choice.offeredBy(inventory.getProperty("types",{}))?
            choice.playback:juce::String{};
        if(name==artworkDeviceName)return;
        artworkDeviceName=name;deviceIcon={};
#if defined(_WIN32)
        if(name.isNotEmpty()&&name.length()<=256){
            try{deviceIcon=armix::device::RegisteredAsioArtworkWin::image(name);}catch(...){}
        }
#endif
    }
    static juce::FontOptions labelFont(float em){
        return juce::FontOptions("Inter","Regular",em).withPointHeight(em);
    }
    enum class Page{device,pins,inputs,outputs,performance,diagnostics,presets};
    class Tab final:public juce::Button{
    public:
        explicit Tab(const juce::String& name):juce::Button(name){setTitle(name);}
        bool selected=false;
        void paintButton(juce::Graphics& g,bool hovered,bool pressed)override{
            const auto ink=selected?0xfff2fcff:0xffa9c5d2;
            if(selected||hovered||pressed){
                g.setColour(juce::Colour(selected?0xff335b73:0xff303a41));g.fillAll();
            }
            if(selected){g.setColour(juce::Colour(0xff79c3e6));g.fillRect(0,getHeight()-2,getWidth(),2);}
            if(hasKeyboardFocus(false)){NativePanelLook::paintFocusGlow(g,getLocalBounds().toFloat());}
            g.setColour(juce::Colour(ink));g.setFont(labelFont(12.f));
            g.drawText(getButtonText(),getLocalBounds(),juce::Justification::centred);
        }
    };
    class Body final:public juce::Component{
    public:
        explicit Body(NativeAudioIoPanel& panel):owner(panel){}
        void resized()override{owner.layoutBody(getWidth());}
        void paint(juce::Graphics& g)override{owner.paintBody(g,getWidth());}
    private:NativeAudioIoPanel& owner;
    };
    class AudioIoLook final:public NativePanelLook{
    public:
        void drawComboBox(juce::Graphics& g,int w,int h,bool,int,int,int,int,juce::ComboBox& b)override{
            const auto a=juce::Rectangle<float>(0.f,0.f,float(w),float(h)).reduced(.5f);
            const bool attention=bool(b.getProperties().getWithDefault("armixSetupAttention",false));
            g.setColour(juce::Colour(attention?0xff474135:b.isEnabled()?0xff09202c:0xff1a282e));g.fillRoundedRectangle(a,4.f);
            g.setColour(juce::Colour(b.isPopupActive()||b.hasKeyboardFocus(true)?0xff9de4fa:0xff476778));g.drawRoundedRectangle(a,4.f,1.f);
            chevron(g,{float(w)-9,float(h)/2.f},juce::Colour(b.isEnabled()?0xffedf9ff:0xff78919a));
        }
        juce::Font getComboBoxFont(juce::ComboBox&)override{return juce::Font(labelFont(12.f));}
        void positionComboBoxText(juce::ComboBox& b,juce::Label& l)override{
            l.setBounds(11,1,std::max(0,b.getWidth()-26),std::max(0,b.getHeight()-2));
            l.setFont(getComboBoxFont(b));l.setJustificationType(juce::Justification::centredLeft);
        }
    };
    AudioIoLook look;
    bool refreshAfterApplyError=false,inventoryFresh=false,retryScheduled=false,driverWasStale=false;
    unsigned inventoryRetries=0;
    static constexpr const char* inventoryKeys[]{"deviceGeneration","backend","captureDevice","playbackDevice",
        "readbackRouteEpoch","open","rate","buffer","rates","buffers","enabledInputs","enabledOutputs","inputNames","outputNames"};
    void requestInventory(){
        if(busy()||!onInventory)return;
        inventoryRetries=3;onInventory();
    }
    void retryInventory(){
        if(retryScheduled||inventoryRetries==0||!isVisible()||!onInventory)return;
        --inventoryRetries;retryScheduled=true;
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        juce::Timer::callAfterDelay(450,[safe]{
            if(!safe)return;
            safe->retryScheduled=false;
            if(safe->isVisible()&&!safe->busy()&&!safe->inventoryFresh&&safe->onInventory)safe->onInventory();
        });
    }
    NativeMixerBank* routingBank=nullptr;
    juce::Component::SafePointer<juce::Component> quickMainAnchor;
    juce::Component::SafePointer<NativeMixerStrip> quickInputAnchor;
    std::uint64_t quickInputId=0;
    unsigned quickMainSerial=0;
    juce::String quickMainRequest;
    struct QuickInputRoute{ std::uint64_t channel,workspace;int pin;juce::String name; };
    std::optional<QuickInputRoute> quickInputRoute;
    struct QuickCapture{ std::uint64_t channel,workspace;juce::String capture,playback,backend,epoch;
        std::optional<juce::int64> generation; };
    std::optional<QuickCapture> quickCapture;
    bool captureRouteScheduled=false;
    void finishQuickInput(const juce::var& v){
        const auto strip=std::exchange(quickInputAnchor,juce::Component::SafePointer<NativeMixerStrip>{});
        if(strip&&strip->isShowing()&&strip->identity()==quickInputId&&routingBank)routingBank->pickStripInput(*strip,v);
    }
    void finishQuickMain(const juce::var& v,const juce::String& error){
        const auto strip=std::exchange(quickMainAnchor,juce::Component::SafePointer<juce::Component>{});
        if(strip&&strip->isShowing())showQuickMainOutput(*strip,v,error);
    }
    void showQuickMainOutput(juce::Component& strip,const juce::var& v,const juce::String& error){
        auto menu=makeStripRouteSvgMenu();
        // Physical inventory authorizes a device change, not the read-only
        // menu or a pin-pair edit in the already accepted routing graph.
        const auto& listed=v.isObject()?v:inventory;
        const auto choices=quickMainOutputChoices(listed);
        const auto active=listed.getProperty("active",{});
        const bool deviceChoicesLive=v.isObject()&&inventoryFresh&&!busy()&&
            v.getProperty("driverReadbackStale",{})==juce::var(false)&&
            active.getProperty("driverReadbackStale",{})==juce::var(false);
        const auto identity=mainOutputIdentity(active);
        const bool verifiedOpen=active.getProperty("open",{})==juce::var(true)&&
            active.getProperty("driverReadbackStale",true)==juce::var(false);
        const auto& retained=identity.playback.isNotEmpty()?identity:lastVerifiedOutput;
        const auto pinned=pinnedMainOutput(retained,choices);
        const auto previous=routingBank?busPairReadback(routingBank->routingSnapshot(),false).clone():juce::var{};
        const auto pairs=routingBank&&routingBank->routingReady()?busPairs(routingBank->routingProjection(),routingBank->routingSnapshot(),false):std::vector<BusPair>{};
        if(pairs.size()){
            menu.addSectionHeader("MAIN output pair");
            for(std::size_t i=0;i<pairs.size();++i)menu.addItem(int(1+i),pairs[i].label());
        }
        if(!deviceChoicesLive&&!choices.empty())
            menu.addSectionHeader("Last known devices · waiting for audio I/O");
        if(pinned){
            menu.addSectionHeader("Current MAIN device");
            constexpr int displayOnlyMain=49999;
            menu.addItem(displayOnlyMain,pinned->playback+juce::String::fromUTF8(" · ")+pinned->backend+
                (verifiedOpen?" (in use)":" (not connected)"),false,verifiedOpen);
        }
        juce::String group;
        for(std::size_t i=0;i<choices.size();++i){
            const auto& choice=choices[i];
            if(group!=choice.backend){group=choice.backend;menu.addSectionHeader(group=="ASIO"?"ASIO interface (input and output)":group);}
            const bool selected=choice==retained;
            const bool inUse=selected&&verifiedOpen;
            menu.addItem(1000+int(i),choice.playback+(inUse?" (in use)":selected?" (last selected)":""),
                deviceChoicesLive&&!inUse,inUse);
        }
        if(pairs.empty()&&choices.empty()&&!pinned)
            menu.addItem(1,error.isEmpty()?"No compatible playback device available":error,false);
        auto* mixerStrip=dynamic_cast<NativeMixerStrip*>(&strip);
        const auto bounds=mixerStrip?mixerStrip->routeMenuBounds(1):strip.getScreenBounds();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&strip)
            .withTargetScreenArea(bounds).withMinimumWidth(bounds.getWidth()),
            [safe=juce::Component::SafePointer<NativeAudioIoPanel>(this),
             target=juce::Component::SafePointer<juce::Component>(&strip),anchorId=strip.getComponentID(),
             stripId=mixerStrip?mixerStrip->identity():0,choices,pairs,previous,deviceChoicesLive,generation=active.getProperty("deviceGeneration",{})](int n){
                if(!safe||!target||!target->isShowing()||target->getComponentID()!=anchorId||n<=0)return;
                if(stripId){const auto* currentStrip=dynamic_cast<NativeMixerStrip*>(target.getComponent());
                    if(!currentStrip||currentStrip->identity()!=stripId)return;}
                if(n<1000&&std::size_t(n)<=pairs.size()){
                    if(safe->routingBank&&!safe->routingBank->pickMainPair(pairs[std::size_t(n-1)],previous)&&safe->onQuickStatus)
                        safe->onQuickStatus("MAIN routing changed. Choose the output again.");
                    return;
                }
                if(!deviceChoicesLive||n<1000||std::size_t(n-1000)>=choices.size()||!safe->onApply)return;
                const auto latest=safe->inventory.getProperty("active",{});
                const auto& choice=choices[std::size_t(n-1000)];
                const auto requestId="svg-main-"+juce::Uuid().toDashedString();
                const auto request=nativeDeviceRequest(safe->inventory,choice.backend,choice.capture,choice.playback,
                    double(latest.getProperty("rate",0)),int(latest.getProperty("buffer",0)),requestId);
                if(safe->busy()||!safe->inventoryFresh||generation!=latest.getProperty("deviceGeneration",{})||!request.isObject()){
                    if(safe->onQuickStatus)safe->onQuickStatus("Audio device changed. Open OUT and choose again.");
                    return;
                }
                safe->quickMainRequest=requestId;
                safe->pending=requestId;safe->sync();
                juce::Timer::callAfterDelay(30000,[safe,requestId]{if(safe)safe->expireApplyReceipt(requestId);});
                if(safe->onQuickStatus)safe->onQuickStatus("Switching MAIN output...");
                safe->onApply(request);
            });
    }
    const HardwareArtwork* artwork=nullptr;
    NativeNamedPresetPanel named;
    NativeSecondaryOutputPanel secondary;
    Tab deviceTab{"Audio Device"},pinsTab{"Hardware Pins"},inputsTab{"Inputs"},outputsTab{"Outputs"},performanceTab{"Performance"},diagnosticsTab{"Diagnostics"},presetTab{"Named Presets"};
    Page page=Page::device;
    std::unique_ptr<NativeAudioInputMatrix> inputsMatrix,outputsMatrix;
    juce::TextButton refreshHealth{"Refresh audio status"},inspectRouting{"Inspect selected routing"},testMain{"Test MAIN output"},markCrackle{"Mark Crackle"},copyAudioReport{"Copy Audio Report"};
    juce::String diagnosticEpoch,toneConfirmEpoch;
    juce::var diagnosticDevice;
    bool toneActive=false,toneCapable=false;
    unsigned toneConfirmSerial=0;
    void refreshMatrices(){
        if(auto* matrix=page==Page::inputs?inputsMatrix.get():page==Page::outputs?outputsMatrix.get():nullptr){
            matrix->setSuspended(busy());matrix->refresh();
        }
    }
    Body body;
    juce::Viewport controls;
    std::optional<AudioPinDraft> pinDraft,requestedPins;
    std::optional<juce::int64> pinAckGeneration,pinAckRouteEpoch;
    std::array<std::vector<std::unique_ptr<juce::ToggleButton>>,2> pinControls;
    std::array<juce::TextButton,2> selectAll;
    bool hasApplyFooter()const{return page==Page::device||page==Page::pins;}
    int pinBodyHeight()const{
        return 132+24*static_cast<int>(std::max(pinControls[0].size(),pinControls[1].size()));
    }
    void rebuildPins(){
        for(auto& side:pinControls)side.clear();
        if(pinDraft)for(size_t side=0;side<2;++side)
            for(int i=0;i<pinDraft->names[side].size();++i){
                auto label=juce::String(side?"OUT ":"IN ")+juce::String(i+1);
                const auto& name=pinDraft->names[side][i];
                if(name.isNotEmpty())label+=" / "+name;
                auto pin=std::make_unique<juce::ToggleButton>(label);
                pin->setComponentID(juce::String(side?"audio.pin.out.":"audio.pin.in.")+juce::String(i));
                auto* raw=pin.get();
                pin->onClick=[this,side,i,raw]{
                    if(!pinDraft||!inventory.isObject()||busy())return;
                    pinDraft->staged[side].set(static_cast<size_t>(i),raw->getToggleState());
                    syncPinControls();
                };
                body.addChildComponent(*pin);pinControls[side].push_back(std::move(pin));
            }
        syncPinControls();
        if(page==Page::pins)resized();
    }
    void syncPinControls(){
        for(size_t side=0;side<2;++side){
            selectAll[side].setVisible(page==Page::pins&&pinDraft.has_value()&&!pinControls[side].empty());
            const auto count=static_cast<int>(pinControls[side].size());
            selectAll[side].setButtonText("Select all "+juce::String(count));
            selectAll[side].setEnabled(pinDraft&&inventory.isObject()&&!busy()&&pinDraft->staged[side].count()!=static_cast<size_t>(count));
            for(size_t i=0;i<pinControls[side].size();++i){
                auto& pin=*pinControls[side][i];
                pin.setVisible(page==Page::pins);
                pin.setEnabled(pinDraft.has_value()&&inventory.isObject()&&!busy());
                if(pinDraft)pin.setToggleState(pinDraft->staged[side].test(i),juce::dontSendNotification);
                pin.setColour(juce::ToggleButton::textColourId,juce::Colour(0xffa4c4d0));
            }
        }
        if(page==Page::pins)apply.setEnabled(pinDraft&&inventoryFresh&&pinDraft->canApply()&&!busy());
        body.repaint();
    }
    void finishPins(bool verified,const juce::String& text){
        if(!verified&&(quickInputRoute||quickCapture||quickMainRequest.isNotEmpty())){
            quickInputRoute.reset();quickCapture.reset();quickMainRequest.clear();
            if(onQuickStatus)onQuickStatus(text);
        }
        pending.clear();pinAckGeneration.reset();pinAckRouteEpoch.reset();
        // Require fresh inventory before allowing another Apply. An ACK
        // or a graph snapshot does not replace the driver capability list.
        if(verified&&requestedPins){pinDraft=requestedPins;pinDraft->installed=pinDraft->staged;}
        requestedPins.reset();inventoryFresh=false;
        message=text;rejected=!verified;refreshAfterApplyError=!verified;sync();repaint();
        if(verified&&isVisible())hide();
        else scheduleInventoryRefresh();
    }
    void scheduleInventoryRefresh(){
        // The host emits the ACK before releasing its synchronous device
        // transaction. Refresh on the next message-loop turn, not inside it.
        auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        juce::MessageManager::callAsync([safe]{
            if(safe&&safe->isVisible()&&!safe->busy()&&!safe->inventoryFresh)
                safe->requestInventory();
        });
    }
    static constexpr int rows[]={18,61,104,323,366};
    void setPage(Page next,bool requestReadback=true){
        if(page==next)return;
        page=next;toneConfirmEpoch.clear();testMain.setButtonText(toneActive?"Stop MAIN test tone":"Test MAIN output");testMain.setEnabled(toneCapable);
        deviceTab.selected=page==Page::device;pinsTab.selected=page==Page::pins;inputsTab.selected=page==Page::inputs;
        outputsTab.selected=page==Page::outputs;performanceTab.selected=page==Page::performance;
        diagnosticsTab.selected=page==Page::diagnostics;presetTab.selected=page==Page::presets;
        named.setVisible(page==Page::presets);controls.setVisible(page!=Page::presets&&page!=Page::inputs&&page!=Page::outputs);
        if(inputsMatrix)inputsMatrix->setVisible(page==Page::inputs);
        if(outputsMatrix)outputsMatrix->setVisible(page==Page::outputs);
        secondary.setVisible(page==Page::outputs);
        refreshMatrices();
        for(auto* b:{&refreshHealth,&inspectRouting,&testMain,&markCrackle,&copyAudioReport})b->setVisible(page==Page::diagnostics);
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})c->setVisible(page==Page::device);
        apply.setVisible(hasApplyFooter());refresh.setVisible(hasApplyFooter());report.setVisible(page==Page::device);
        sync();
        openPerformance.setVisible(page==Page::performance);controls.setViewPosition(0,0);
        resized();body.repaint();for(auto* t:{&deviceTab,&pinsTab,&inputsTab,&outputsTab,&performanceTab,&presetTab,&diagnosticsTab})t->repaint();repaint();
        if(!requestReadback||!isVisible())return;
        if(page==Page::presets)named.read();
        else if(page==Page::outputs)secondary.read();
        else if(hasApplyFooter()||page==Page::diagnostics)requestInventory();
    }
    void layoutBody(int w){
        const int x=w<485?140:187;int i=0;
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})
            c->setBounds(x,rows[i++],std::max(0,w-x-29),UtilityMetrics::field);
        starterInputs.setBounds(20,403,std::max(0,w-40),28);
        report.setBounds(w-187,226,138,UtilityMetrics::action);
        openPerformance.setBounds(w-216,42,176,UtilityMetrics::action);
        refreshHealth.setBounds(20,62,148,UtilityMetrics::action);
        int y=123;
        for(auto* b:{&inspectRouting,&testMain,&markCrackle,&copyAudioReport}){
            b->setBounds(20,y,std::max(0,w-40),30);y+=36;
        }
        const int half=w/2;
        for(size_t side=0;side<2;++side){
            const int x=20+static_cast<int>(side)*(half-12);
            selectAll[side].setBounds(x+83,57,90,30);
            for(size_t j=0;j<pinControls[side].size();++j)
                pinControls[side][j]->setBounds(x,88+24*static_cast<int>(j),std::max(0,half-32),21);
        }
    }
    void paintBody(juce::Graphics& g,int w){
        g.setFont(labelFont(12.f));
        g.setColour(juce::Colour(0xffa4c4d0));
        if(page==Page::diagnostics){
            const auto count=[&](const char* key){
                const auto v=diagnosticDevice.getProperty(key,{});
                return diagnosticDevice.getProperty("driverReadbackStale",{})==juce::var(false)&&(v.isInt()||v.isInt64()||v.isDouble())&&double(v)>=0.?v.toString():juce::String("N/A");
            };
            const auto rate=double(diagnosticDevice.getProperty("rate",0));
            const auto samples=int(diagnosticDevice.getProperty("buffer",0));
            const auto period=rate>0.&&samples>0?juce::String(1000.*samples/rate,2)+" ms":juce::String("N/A");
            const auto verified=diagnosticDevice.getProperty("driverReadbackStale",{})==juce::var(false)&&
                diagnosticDevice.getProperty("open",{})==juce::var(true);
            g.drawText("Requested callback period "+period+juce::String::fromUTF8(" · not round-trip latency"),20,10,w-40,22,juce::Justification::centredLeft);
            g.drawFittedText(juce::String::fromUTF8("Cumulative timing snapshot · P99 budget ")+count("callbackP99BudgetUpperPct")+
                juce::String::fromUTF8(" · deadline misses ")+count("overBudgetCount")+juce::String::fromUTF8(" · callback gaps ")+count("callbackGapCount")+
                juce::String::fromUTF8(" · driver XRUN ")+count("backendXrunCount")+juce::String::fromUTF8(" · not a crackle-free guarantee"),20,31,w-40,30,juce::Justification::centredLeft,2);
            g.drawText(toneActive?juce::String::fromUTF8("MAIN test tone active · press Stop to return to normal audio."):
                verified?"Driver status read. Actual listening is not verified.":"No fresh driver readback. Refresh audio status.",
                20,98,w-40,22,juce::Justification::centredLeft,true);
            return;
        }
        if(page==Page::performance){
            g.drawFittedText("Open the independent monitor to inspect live FX and callback performance.",20,8,w-40,25,juce::Justification::centredLeft,2);
            return;
        }
        if(page==Page::pins){
            g.drawText("DRIVER CHANNELS / available and enabled",20,10,w-40,22,juce::Justification::centredLeft);
            if(pinDraft){
                const auto& d=*pinDraft;
                const auto c=juce::String("IN ")+juce::String(int(d.installed[0].count()))+"/"+juce::String(d.names[0].size())+
                    " enabled / OUT "+juce::String(int(d.installed[1].count()))+"/"+juce::String(d.names[1].size())+" enabled";
                g.drawText(c,20,33,w-40,20,juce::Justification::centredLeft);
                g.drawText("Capture pins",20,57,80,30,juce::Justification::centredLeft);
                g.drawText("Playback pins",w/2+8,57,80,30,juce::Justification::centredLeft);
            }
            const bool needsPair=pinDraft&&pinDraft->staged[1].count()<2;
            const auto note=needsPair?juce::String("MAIN needs two playback pins. Select a pair or choose another playback device."):
                pending.isNotEmpty()||rejected||!inventory.isObject()||!pinDraft?message:
                juce::String("Select pins, then Apply. Additional pins are not automatically patched to mixer channels or outputs.");
            g.drawFittedText(note,20,pinDraft?pinBodyHeight()-36:37,w-40,34,juce::Justification::centredLeft,2);
            return;
        }
        if(page!=Page::device)return;
        g.setColour(juce::Colour(0xffd0e0e6));
        int i=0;
        for(const auto* label:{"Audio driver","Recording / input","Playback / monitor","Sample rate","Buffer size"})
            g.drawText(label,20,rows[i++],120,33,juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffa4c4d0));
        g.drawFittedText(acceptedDeviceSummary,20,147,w-40,23,juce::Justification::centredLeft,1);
        if(artworkDeviceName.isNotEmpty()){
            if(deviceIcon.isValid())g.drawImageWithin(deviceIcon,20,177,25,25,juce::RectanglePlacement::centred);
            else{
                g.setColour(juce::Colour(0xff7ba2b6));g.drawRoundedRectangle(21.f,182.f,22.f,15.f,3.f,1.f);
                g.fillEllipse(25.f,187.f,4.f,4.f);g.fillEllipse(34.f,187.f,4.f,4.f);
            }
            g.setColour(juce::Colour(0xffa4c4d0));
            g.drawFittedText("Selected ASIO: "+artworkDeviceName,53,177,w-74,25,juce::Justification::centredLeft,1);
        }else g.drawFittedText("Device readback only; actual audio is not certified.",20,180,w-40,23,juce::Justification::centredLeft,1);
        g.setColour(juce::Colour(0xff344a52));g.drawRoundedRectangle(20.5f,278.5f,float(w-50),35.f,4.f,1.f);
        g.setColour(juce::Colour(0xffa4c4d0));
        g.drawFittedText(latencyLine,20,279,w-40,34,juce::Justification::centredLeft,2);
        g.setColour(juce::Colour(pending.isNotEmpty()||rejected?0xffe0bc84:0xffa4c4d0));
        g.drawFittedText(message,20,437,w-40,38,juce::Justification::centredLeft,2);
    }
    juce::ComboBox backend,capture,playback,rate,buffer;
    juce::ToggleButton starterInputs{"Assign first device inputs to CH 1 / CH 2"};
    juce::String artworkDeviceName;
    juce::Image deviceIcon;
    unsigned attentionSerial=0;
    std::vector<double> rateChoices,bufferChoices;
    juce::TextButton refresh{"Refresh"},apply{"Apply device"},report{"Copy Audio Report"},openPerformance{"Open Performance Monitor"};
    juce::TextButton chooseDevice{"Choose device"};
    bool submitCurrentSetup(){
        if(busy()||!inventoryFresh||!onApply)return false;
        const auto id="native-io-"+juce::Uuid().toDashedString();
        const bool applyingPins=page==Page::pins;
        const auto request=applyingPins?(pinDraft&&inventory.isObject()?pinDraft->request(id):juce::var{}):
            nativeDeviceRequest(inventory,backend.getText(),captureName(),playback.getText(),
                                selectedFormat(rate,rateChoices),static_cast<int>(selectedFormat(buffer,bufferChoices)),id,
                                starterInputs.isVisible()&&starterInputs.getToggleState());
        if(!request.isObject()){
            const auto active=inventory.getProperty("active",{});
            const bool inspectedMono=!applyingPins&&active.getProperty("open",{})==juce::var(true)&&
                selectedEndpoints()==mainOutputIdentity(active)&&active.getProperty("outputNames",{}).size()<2;
            message=inspectedMono?"This device reports fewer than two playback channels. Review its driver or choose a stereo output.":
                "Refresh inventory and review the current device settings.";
            rejected=true;body.repaint();return false;
        }
        if(!applyingPins&&recoveryPanel){
            const auto alternate=recoveryOutputCandidate(inventory);
            if(alternate&&alternate->endpoints==selectedEndpoints())
                request.getProperty("config",{}).getDynamicObject()->setProperty("suggestedRenderId",alternate->endpointId);
        }
        if(applyingPins){requestedPins=pinDraft;pinAckGeneration.reset();pinAckRouteEpoch.reset();}
        pending=id;
        // A missing receipt must not hold the panel forever. This expires
        // only the presentation request, never the host's device lease.
        const auto safe=juce::Component::SafePointer<NativeAudioIoPanel>(this);
        juce::Timer::callAfterDelay(applyingPins?15000:30000,[safe,id]{
            if(safe)safe->expireApplyReceipt(id);
        });
        message=applyingPins?"Applying selected hardware pins...":"Applying device configuration. You can keep using the mixer.";
        sync();body.repaint();repaint();onApply(request);return true;
    }
    void showFirstSetupDeviceMenu(){
        if(!chooseDevice.isEnabled()||!chooseDevice.isShowing())return;
        const auto choices=firstSetupDeviceChoices(inventory);
        if(choices.empty())return;
        juce::PopupMenu menu;menu.setLookAndFeel(&look);
        menu.addSectionHeader("Choose your audio device");
        for(std::size_t i=0;i<choices.size();++i){
            const auto& picked=choices[i];
            const bool duplicate=std::count_if(choices.begin(),choices.end(),[&](const auto& other){
                return other.playback==picked.playback;
            })>1;
            auto label=picked.playback;
            if(duplicate)label+=" ("+(picked.backend=="ASIO"?juce::String("ASIO"):juce::String("Windows Audio"))+")";
            // Output-only is intentional, visible, and never substitutes an existing mic.
            if(picked.capture.isEmpty())label+=" (output only)";
            menu.addItem(int(i+1),label);
        }
        const auto generation=inventory.getProperty("active",{}).getProperty("deviceGeneration",{});
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&chooseDevice).withMinimumWidth(215),
            [safe=juce::Component::SafePointer<NativeAudioIoPanel>(this),choices,generation](int result){
                if(!safe||!safe->isVisible()||result<=0||std::size_t(result)>choices.size())return;
                if(!safe->applyFirstSetupDevice(choices[std::size_t(result-1)],generation)){
                    safe->message="Device changed. Choose it again.";
                    safe->body.repaint();
                }
            });
    }
    armix::ui::FloatingCloseButton close{"Close Audio I/O"};
    juce::var inventory;
    NativeDeviceEndpoints endpointBaseline,lastVerifiedOutput;
    juce::String pending,message,acceptedDevice{"Device not yet verified"};
    juce::String acceptedDeviceSummary=acceptedDevice,latencyLine=nativeDeviceLatencyLabel({},false);
    bool separate=false,rejected=false,recoveryPanel=false;
    void updateAcceptedDevice(const juce::var& active){
        if(!active.isObject()||active.getProperty("driverReadbackStale",{})!=juce::var(false))return;
        const auto open=active.getProperty("open",{});
        if(!open.isBool())return;
        if(open==juce::var(false)){
            acceptedDevice=acceptedDeviceSummary="No open device (verified)";
            return;
        }
        const auto backendName=active.getProperty("backend",{}).toString();
        const auto playbackName=active.getProperty("playbackDevice",{}).toString();
        if(backendName.isEmpty()||playbackName.isEmpty())return;
        lastVerifiedOutput=mainOutputIdentity(active);
        acceptedDevice="Last verified: "+backendName+" / "+playbackName;
        const auto hz=formatValue(active.getProperty("rate",{}));
        const auto frames=formatValue(active.getProperty("buffer",{}));
        const auto dot=juce::String::fromUTF8(" · ");
        acceptedDeviceSummary="Last verified"+dot+backendName+" / "+playbackName;
        if(hz>0.&&frames>0.)
            acceptedDeviceSummary+=dot+juce::String(hz,0)+" Hz / "+juce::String(static_cast<int>(frames))+" samples";
    }
    static double formatValue(const juce::var& raw){
        if(!(raw.isInt()||raw.isInt64()||raw.isDouble()))return 0.;
        const auto n=double(raw);
        return std::isfinite(n)&&n>0.&&n<=10000000.?n:0.;
    }
    static double selectedFormat(const juce::ComboBox& box,const std::vector<double>& choices){
        const int i=box.getSelectedItemIndex();
        return i>=0&&size_t(i)<choices.size()?choices[size_t(i)]:0.;
    }
    static void fillFormats(juce::ComboBox& box,std::vector<double>& choices,
                            const juce::var& available,double installed,bool isBuffer,double hz){
        box.clear(juce::dontSendNotification);
        choices.assign(1,0.);
        box.addItem("Auto",1);
        int current=1;
        const auto dot=juce::String::fromUTF8(" · ");
        const auto add=[&](double value){
            if(value<=0.||(isBuffer&&std::floor(value)!=value)||
               std::find(choices.begin(),choices.end(),value)!=choices.end())return;
            juce::String label(value,std::floor(value)==value?0:2);
            label+=isBuffer?" samples":" Hz";
            if(isBuffer&&hz>0.)label+=dot+juce::String(1000.*value/hz,2)+" ms";
            choices.push_back(value);
            const auto id=static_cast<int>(choices.size());
            if(value==installed){current=id;label+=dot+"current";}
            box.addItem(label,id);
        };
        if(const auto* items=available.getArray())for(const auto& v:*items)add(formatValue(v));
        add(installed);
        box.setSelectedId(current,juce::dontSendNotification);
    }
    static void select(juce::ComboBox& box,const juce::String& name){
        for(int i=0;i<box.getNumItems();++i)if(box.getItemText(i)==name){box.setSelectedItemIndex(i,juce::dontSendNotification);return;}
        box.setSelectedItemIndex(box.getNumItems()?0:-1,juce::dontSendNotification);
    }
    static void fill(juce::ComboBox& box,const juce::StringArray& names,const juce::String& chosen){
        box.clear(juce::dontSendNotification);int id=1;
        for(const auto& name:names)box.addItem(name,id++);
        select(box,chosen);
    }
    juce::String captureName()const{return separate&&capture.getSelectedId()==1?juce::String{}:capture.getText();}
    NativeDeviceEndpoints selectedEndpoints()const{return {backend.getText(),captureName(),playback.getText()};}
    void endpoints(bool useInstalled,const NativeDeviceEndpoints* draft=nullptr){
        const auto active=inventory.getProperty("active",{}),types=inventory.getProperty("types",{});
        const auto type=NativeDeviceEndpoints::typeFor(types,backend.getText());
        separate=type.getProperty("separate",{})==juce::var(true);
        auto ins=deviceNames(type.getProperty("inputs",{})),outs=deviceNames(type.getProperty("outputs",{}));
        if(!separate){for(int i=ins.size();--i>=0;)if(!outs.contains(ins[i]))ins.remove(i);outs=ins;}
        if(separate)ins.insert(0,"None (output only)");
        const auto captureChoice=draft?draft->capture:active.getProperty("captureDevice",{}).toString();
        const auto playbackChoice=draft?draft->playback:active.getProperty("playbackDevice",{}).toString();
        fill(capture,ins,(draft||useInstalled)?(separate&&captureChoice.isEmpty()?"None (output only)":captureChoice):juce::String{});
        fill(playback,outs,(draft||useInstalled)?playbackChoice:juce::String{});
        if(!separate)select(capture,playback.getText());formats();
    }
    void formats(bool reset=true){
        const auto active=inventory.getProperty("active",{});
        const bool same=active.getProperty("open",{})==juce::var(true)&&
            active.getProperty("backend",{}).toString()==backend.getText()&&
            active.getProperty("captureDevice",{}).toString()==captureName()&&active.getProperty("playbackDevice",{}).toString()==playback.getText();
        const auto hz=same?formatValue(active.getProperty("rate",{})):0.;
        const auto frames=same?formatValue(active.getProperty("buffer",{})):0.;
        if(reset){
            fillFormats(rate,rateChoices,same?active.getProperty("rates",{}):juce::var{},hz,false,0.);
            fillFormats(buffer,bufferChoices,same?active.getProperty("buffers",{}):juce::var{},frames,true,hz);
        }
        latencyLine=nativeDeviceLatencyLabel(active,same&&inventoryFresh);
        refreshDeviceArtwork();
        sync();body.repaint();
    }
    void sync(){
        starterInputs.setVisible(page==Page::device&&inventory.getProperty("starterInputsAllowed",{})==juce::var(true)&&captureName().isNotEmpty());
        starterInputs.setEnabled(!busy());
        // Editable choices and authority to commit are separate.
        for(auto* c:{&backend,&capture,&playback,&rate,&buffer})c->setEnabled(!busy()&&c->getNumItems()>0);
        const auto suggested=firstSetupAsioCandidate(inventory);
        const bool usesSuggestion=page==Page::device&&suggested.isNotEmpty()&&backend.getText()=="ASIO"&&
            captureName()==suggested&&playback.getText()==suggested;
        const auto alternate=recoveryPanel?recoveryOutputCandidate(inventory):std::nullopt;
        apply.setButtonText(page==Page::pins?"Apply pins":usesSuggestion?"Use this interface":
            alternate&&selectedEndpoints()==alternate->endpoints?"Use this output":"Apply device");
        const bool starterChoice=page==Page::device&&inventoryFresh&&onApply&&
            !firstSetupDeviceChoices(inventory).empty();
        chooseDevice.setVisible(starterChoice);
        chooseDevice.setEnabled(starterChoice&&!busy());
        apply.setEnabled(!busy()&&inventoryFresh&&page==Page::device&&playback.getText().isNotEmpty());refresh.setEnabled(!busy());presetTab.setEnabled(!busy());syncPinControls();
        secondary.setSuspended(busy());refreshMatrices();
    }
};
}
