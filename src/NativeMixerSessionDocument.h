// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <bitset>
#include <optional>
#include "../engine/core/UnifiedLegacyProductionAdmission.h"
#include "../engine/core/WetReturnCatalog.h"
#include "../engine/lms/LmsOfflineDraft.h"
#include <initializer_list>
#include "../engine/device/DeviceSessionTransitionPolicy.h"
#include "../engine/device/NamedDevicePins.h"
#include "../engine/device/LogicalInputRegistry.h"
#include "../engine/device/LogicalOutputRegistry.h"
#include "NativeShowStore.h"
#include "BoundedDataInput.h"
#include "NativeHotkeyRegistry.h"
#include "midi/NativeMidiMappingStore.h"
#include "NativeSoundPadBank.h"
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

// The logical session and its hardware binding are deliberately separate.
// This is a DOCUMENT, not another graph, DSP engine or audio callback.
// All validation/conversion occurs on the JUCE CONTROL / I/O threads.
namespace armix::session {
using namespace armix::mixer;

struct HardwareBinding final {
    juce::String backend,capture,playback,inputMask,outputMask;
    double rate=0.;
    int frames=0;
    // Live pin names guard device switches in this process. Older documents
    // still decode without inventing an ASIO pin inventory.
    juce::StringArray inputNames,outputNames;
};
// A disconnected source has a physical identity but no live PCM ordinal.
struct WaitingAsioInput final {
    ChannelId id{};
    int left=-1,right=-1; // physical pin indices, for legacy files without labels
    juce::String leftName,rightName;
};
// Physical pin identity is durable intent only. Never serialize callback
// ordinals, a LIVE flag, an armed amplifier or a native processor pointer.
struct StoredExternalOutput final {
    ChannelId channel{};
    int left=-1,right=-1; // actual 0-based driver physical pins
    juce::String leftName,rightName;
    // The ASIO playback registration that the operator actually confirmed.
    // Never overwrite this when a .smix is rebound to a different device:
    // generic OUT 3/4 labels do not authorize a new physical amplifier.
    juce::String playbackDevice;
    bool speakerProtected=false; // requires explicit re-arm against the current DLMS patch
};
// Opaque machine-local Windows render endpoint; its label is presentation only.
struct StoredWasapiExternalOutput final {
    ChannelId channel{};
    juce::String endpointId,label;
    bool speakerProtected=false;
};
struct StoredInsert final {
    ChannelId channel{};
    std::size_t slot=0;
    juce::String catalogId,path,sha256,name;
    int uid=0;
    bool bypass=false;
    juce::String instanceId; // durable identity of this specific native FX owner
    bool stateUnavailable=false; // explicit detached quarantine, never a default or a fake state blob
};
struct PlannedSlotBypass final {
    ChannelId channel{};
    std::size_t slot=0;
};
struct MixerSessionDocument final {
    juce::String id;
    DynamicChannelRoster roster{ChannelRosterBudget{
        32u*1024u*1024u,8u,static_cast<std::size_t>(maxChannelSends+maxAuxSends+2)}};
    DynamicGraphRequest request{};
    LegacyChannelIds legacyIds{};
    VerifiedNativeOutputs outputs{};
    HardwareBinding binding{};
    std::vector<WaitingAsioInput> waitingAsioInputs;
    armix::device::LogicalInputRegistry logicalInputs;
    armix::device::LogicalOutputRegistry logicalOutputs;
    std::vector<StoredExternalOutput> externalOutputs;
    std::vector<StoredWasapiExternalOutput> wasapiExternalOutputs;
    std::vector<StoredInsert> inserts;
    std::vector<ChannelId> rackBypassed;
    // Logical-only per-slot bypass intentions; no fabricated FX processor
    // state or fake vendor SHA. Physical sessions keep existing inserts.
    std::vector<PlannedSlotBypass> plannedSlotBypassed;
    // Session-specific global shortcuts; app-wide keys live in native settings.
    std::vector<armix::hotkey::Mapping> hotkeys;
    juce::var midiMappings; // optional durable portable mapping snapshot; no driver authorization
    std::optional<armix::lms::OfflineSpeakerDraft> lmsDraft; // disconnected design only
    juce::var soundPadBank; // optional media references + metadata; never PCM or playback intent
    float masterGain=1.f;
    bool masterMute=false,masterMono=false;
    // Internal checkpoint preference, distinct from the hardware monitor pair.
    std::optional<bool> resumeMain;
    std::uint64_t acceptedRevision=0;
    juce::int64 savedMs=0;
    // True only for a device-independent logical editor document. It carries
    // NO physical output admission; never treat it as a verified device route.
    bool logicalOnly=false;
};
// Materialize logical references only from an already attested CONTROL
// inventory. A missing port leaves its channel unpatched, not a fallback.
// Direct physical / PLAYER sources remain independent. No PCM is published here.
struct LogicalInputProjection final {
    using Registry=armix::device::LogicalInputRegistry;
    static bool prepare(MixerSessionDocument& doc,const Registry::Inventory& live) {
        if(doc.logicalInputs.empty())return true;
        if(doc.logicalOnly||!live.authorized||!live.epoch||
           doc.request.physicalInputs!=static_cast<int>(live.pins.size()))return false;
        auto sources=doc.request.sources;
        for(const auto& ref:doc.logicalInputs.references()){
            const auto* channel=doc.roster.find({ref.channel});
            if(!channel||channel->role!=ChannelRole::input||
               std::any_of(sources.begin(),sources.end(),[&](const auto& p){return p.id.value==ref.channel;})||
               std::any_of(doc.waitingAsioInputs.begin(),doc.waitingAsioInputs.end(),
                   [&](const auto& p){return p.id.value==ref.channel;}))return false;
            const auto resolved=doc.logicalInputs.resolve(ref.channel,live);
            if(resolved.status==Registry::Resolution::resolved)
                sources.push_back({{ref.channel},resolved.left,resolved.right,
                    resolved.format==Registry::Format::stereo});
        }
        doc.request.sources=std::move(sources);
        return true;
    }
    enum class Operation { add,rename,remove,bind,unbind,assign,clear };
    struct Edit final {
        Operation operation=Operation::add;
        Registry::PortId port=0;
        Registry::ChannelId channel=0;
        std::string name;
        Registry::Format format=Registry::Format::mono;
        Registry::Binding binding;
    };
    static constexpr bool definitionOnly(Operation op) noexcept {
        return op==Operation::add||op==Operation::rename||op==Operation::remove;
    }
    static bool editDefinition(Registry& registry,const Edit& e){
        switch(e.operation){
            case Operation::add:return registry.add(e.port,e.name,e.format);
            case Operation::rename:return registry.rename(e.port,e.name);
            case Operation::remove:return registry.erase(e.port);
            default:return false;
        }
    }
    // Prepare a complete candidate without changing the accepted document.
    static bool edit(MixerSessionDocument& doc,const Edit& e,
                     const Registry::Inventory& live,bool& graphChanged) {
        if(doc.logicalOnly||!live.authorized||!live.epoch)return false;
        auto candidate=doc;
        auto& registry=candidate.logicalInputs;
        const auto used=std::any_of(registry.references().begin(),registry.references().end(),
            [&](const auto& r){return r.port==e.port;});
        bool rebuild=false;
        switch(e.operation){
            case Operation::add:
            case Operation::rename:
            case Operation::remove:if(!editDefinition(registry,e))return false;break;
            case Operation::bind:
                if(!registry.bind(e.port,e.binding,live,live.epoch))return false;
                rebuild=used;break;
            case Operation::unbind:
                if(!registry.unbind(e.port))return false;
                rebuild=used;break;
            case Operation::assign:
            case Operation::clear:{
                const auto* row=candidate.roster.find({e.channel});
                if(!row||row->role!=ChannelRole::input||
                   (e.operation==Operation::assign&&!e.port)||
                   (e.operation==Operation::clear&&!registry.assignedPort(e.channel)))return false;
                if(!registry.assign(e.channel,e.operation==Operation::clear?0:e.port))return false;
                // Explicit source replacement only for this ChannelId.
                std::erase_if(candidate.request.sources,[&](const auto& p){return p.id.value==e.channel;});
                std::erase_if(candidate.waitingAsioInputs,[&](const auto& p){return p.id.value==e.channel;});
                rebuild=true;break;
            }
            default:return false;
        }
        if(rebuild){
            strip(candidate);
            if(!prepare(candidate,live))return false;
        }
        doc=std::move(candidate);graphChanged=rebuild;return true;
    }
    // Captures/retained rebind must not retain an old callback projection
    // as an independent direct source. The logical identity is authoritative.
    static void strip(MixerSessionDocument& doc) {
        std::erase_if(doc.request.sources,[&](const auto& p){
            return p.kind==DynamicSourceKind::physical&&doc.logicalInputs.assignedPort(p.id.value)!=0;
        });
    }
};
// CONTROL-only logical output projection. MAIN/MONITOR must match the
// already verified hardware pair; no default speaker fallback. Missing
// external destinations remain inert with durable references intact.
struct LogicalOutputProjection final {
    using R=armix::device::LogicalOutputRegistry;
    static bool matchesRole(const MixerSessionDocument& doc,const R::Reference& ref){
        const auto* row=doc.roster.find({ref.channel});
        if(!row)return false;
        switch(ref.role){
            case R::Role::main:return row->role==ChannelRole::main&&doc.legacyIds.main.value==ref.channel;
            case R::Role::monitor:return row->role==ChannelRole::monitor&&doc.legacyIds.monitor.value==ref.channel;
            case R::Role::external:return row->role==ChannelRole::input||row->role==ChannelRole::group||row->role==ChannelRole::fxReturn;
        }
        return false;
    }
    static void strip(MixerSessionDocument& doc){
        std::erase_if(doc.externalOutputs,[&](const auto& p){return doc.logicalOutputs.assignedPort(p.channel.value)!=0;});
    }
    static bool prepare(MixerSessionDocument& doc,const R::Inventory& live){
        if(doc.logicalOutputs.empty())return true;
        if(doc.logicalOnly||!live.authorized||!live.epoch||
           doc.outputs.activeOutputChannels!=static_cast<int>(live.pins.size())||!doc.outputs.valid())return false;
        auto physical=doc.externalOutputs;
        for(const auto& ref:doc.logicalOutputs.references())
            if(!matchesRole(doc,ref)||std::any_of(physical.begin(),physical.end(),
                [&](const auto& p){return p.channel.value==ref.channel;}))return false;
        // Direct assignments on this endpoint reserve physical pins even
        // while disconnected. MAIN/MONITOR are checked per resolved role.
        std::vector<int> reserved(live.reserved.begin(),live.reserved.end());
        for(const auto& p:physical)if(p.playbackDevice.toStdString()==live.device.playback){
            reserved.push_back(p.left);reserved.push_back(p.right);
        }
        auto inventory=live;inventory.reserved=reserved;
        const auto plan=doc.logicalOutputs.prepare(inventory);
        const auto& hw=doc.outputs;
        for(const auto& d:plan.destinations){
            const auto& ref=d.reference;
            if(ref.role==R::Role::main||ref.role==R::Role::monitor){
                const bool main=ref.role==R::Role::main;
                // Dormant optional MONITOR has no PCM destination.
                // Keep its logical reference without blocking verified MAIN.
                if(!main&&!hw.monitorEnabled)continue;
                if(d.state!=R::State::resolved||
                   d.callback!=R::Pair{main?hw.mainL:hw.monitorL,main?hw.mainR:hw.monitorR})return false;
                continue;
            }
            if(d.state!=R::State::resolved)continue;
            const auto collision=[&](int pin){return pin==hw.mainL||pin==hw.mainR||
                (hw.monitorEnabled&&(pin==hw.monitorL||pin==hw.monitorR));};
            if(collision(d.callback[0])||collision(d.callback[1]))continue;
            const auto* port=doc.logicalOutputs.find(ref.port);
            if(!port||!port->binding)return false;
            const auto& b=*port->binding;
            physical.push_back({{ref.channel},b.left,b.right,juce::String(b.leftName),
                juce::String(b.rightName),juce::String(b.device.playback)});
        }
        doc.externalOutputs=std::move(physical);
        return true;
    }
    enum class Operation {add,rename,remove,bind,unbind,assign,clear};
    struct Edit {
        Operation operation=Operation::add;
        R::PortId port=0;R::ChannelId channel=0;
        std::string name;R::Binding binding;
        bool confirmed=false;
    };
    // Pure definition changes never project physical destinations or touch PCM.
    static constexpr bool definitionOnly(Operation op) noexcept {
        return op==Operation::add||op==Operation::rename||op==Operation::remove;
    }
    static bool editDefinition(R& reg,const Edit& e){
        switch(e.operation){
            case Operation::add:return reg.add(e.port,e.name);
            case Operation::rename:return reg.rename(e.port,e.name);
            case Operation::remove:return reg.erase(e.port);
            default:return false;
        }
    }
    // Stage a complete candidate. MAIN/MONITOR aliases describe only the
    // verified physical pair; changing that pair is a separate muted operation.
    static bool edit(MixerSessionDocument& doc,const Edit& e,const R::Inventory& live,bool& graphChanged){
        if(doc.logicalOnly||!live.authorized||!live.epoch||live.device.backend!="ASIO")return false;
        auto candidate=doc;auto& reg=candidate.logicalOutputs;
        const bool used=std::any_of(reg.references().begin(),reg.references().end(),
            [&](const auto& ref){return ref.port==e.port;});
        bool rebuild=false,check=false;
        switch(e.operation){
            case Operation::add:
            case Operation::rename:
            case Operation::remove:if(!editDefinition(reg,e))return false;break;
            case Operation::bind:{
                if(!e.confirmed)return false;
                std::vector<int> reserved(live.reserved.begin(),live.reserved.end());
                for(const auto& p:candidate.externalOutputs)
                    if(!reg.assignedPort(p.channel.value)&&p.playbackDevice.toStdString()==live.device.playback){
                        reserved.push_back(p.left);reserved.push_back(p.right);
                    }
                auto inventory=live;inventory.reserved=reserved;
                if(!reg.bind(e.port,e.binding,inventory,live.epoch,true))return false;
                check=used;rebuild=used;break;
            }
            case Operation::unbind:
                if(!e.confirmed||!reg.unbind(e.port))return false;
                check=used;rebuild=used;break;
            case Operation::assign:
            case Operation::clear:{
                if(!e.confirmed)return false;
                const auto* row=candidate.roster.find({e.channel});
                if(!row)return false;
                const auto role=row->role==ChannelRole::main?R::Role::main:
                    row->role==ChannelRole::monitor?R::Role::monitor:R::Role::external;
                if(!matchesRole(candidate,{e.channel,e.port,role}))return false;
                if(e.operation==Operation::assign){
                    if(!e.port||!reg.assign(e.channel,e.port,role))return false;
                }else if(!reg.clear(e.channel))return false;
                std::erase_if(candidate.externalOutputs,[&](const auto& p){return p.channel.value==e.channel;});
                check=true;rebuild=role==R::Role::external;break;
            }
            default:return false;
        }
        if(check){
            strip(candidate);
            if(!prepare(candidate,live))return false;
            // Explicit bound external edits cannot succeed if a reservation
            // prevented their projection. Unbound ports intentionally silence.
            if(e.operation==Operation::bind||e.operation==Operation::assign)
                for(const auto& ref:reg.references()){
                    if(ref.port!=e.port)continue;
                    if(ref.role==R::Role::monitor&&!candidate.outputs.monitorEnabled)return false;
                    if(ref.role!=R::Role::external)continue;
                    const auto* port=reg.find(ref.port);
                    if(port&&port->binding&&port->binding->device==live.device&&
                       std::none_of(candidate.externalOutputs.begin(),candidate.externalOutputs.end(),
                           [&](const auto& p){return p.channel.value==ref.channel;}))return false;
                }
        }
        doc=std::move(candidate);graphChanged=rebuild;return true;
    }
};
// Logical topology never authorizes a different physical endpoint. An
// operator-confirmed rebind changes only verified hardware metadata; it
// cannot change the ChannelId graph, vendor state, or ARM an output.
struct MixerDeviceBindingPolicy final {
    static bool sameBinding(const HardwareBinding& a,const HardwareBinding& b) {
        return a.backend==b.backend && a.capture==b.capture &&
               a.playback==b.playback && a.inputMask==b.inputMask &&
               a.outputMask==b.outputMask && a.rate==b.rate;
    }
    static bool sameOutputs(const VerifiedNativeOutputs& a,
                            const VerifiedNativeOutputs& b) {
        return a.activeOutputChannels==b.activeOutputChannels &&
               a.mainL==b.mainL && a.mainR==b.mainR &&
               a.monitorEnabled==b.monitorEnabled &&
               (!a.monitorEnabled ||
                (a.monitorL==b.monitorL && a.monitorR==b.monitorR));
    }
    using Mode=armix::device::DeviceBindingMode;
    // A user-approved named playback mapping can survive a new Windows
    // clock or an unused capture endpoint changing. Never translate a
    // physical mic, MAIN, MON or speaker in this automatic startup path.
    static bool sameWasapiStartupPlayback(const MixerSessionDocument& doc,
                                          const HardwareBinding& live) {
        const auto& saved=doc.binding;
        if(saved.backend!="Windows Audio"||live.backend!=saved.backend||
           saved.playback.isEmpty()||live.playback!=saved.playback||
           saved.outputNames.isEmpty()||live.outputNames!=saved.outputNames||
           mask(live.outputMask)!=mask(saved.outputMask)||doc.outputs.secondaryMain())
            return false;
        const bool captureUnchanged=saved.capture==live.capture&&
            mask(saved.inputMask)==mask(live.inputMask)&&saved.inputNames==live.inputNames;
        return captureUnchanged||(doc.logicalInputs.empty()&&doc.waitingAsioInputs.empty()&&
            std::none_of(doc.request.sources.begin(),doc.request.sources.end(),[](const auto& patch){
                return patch.kind==DynamicSourceKind::physical;
            }));
    }
    // Many vendor drivers prefix their positively named physical mic.
    static bool isPhysicalAsioMicOne(const juce::String& label) {
        return armix::device::isPhysicalAsioMicOne(label);
    }
    // CONTROL-only independent ASIO EXTERNAL restore admission. Each saved
    // ChannelId is judged against its original driver and currently enabled
    // physical pins; a missing pair or MAIN/MONITOR collision cannot arm an
    // unrelated amp. The supplied callback ordinals are NOT physical labels.
    static bool canRestoreExternalOutput(
            const StoredExternalOutput& patch,
            const juce::String& currentDevice,
            std::span<const int> physicalByCallback,
            const juce::StringArray& physicalNames,
            const VerifiedNativeOutputs& hw) {
        if(patch.speakerProtected || patch.playbackDevice.isEmpty() ||
           patch.playbackDevice!=currentDevice ||
           !hw.valid() ||
           hw.activeOutputChannels!=static_cast<int>(physicalByCallback.size()) ||
           patch.left<0 || patch.left%2!=0 || patch.right!=patch.left+1 ||
           patch.right>=physicalNames.size() ||
           patch.leftName.isEmpty() || patch.rightName.isEmpty() ||
           armix::device::uniqueNamedPin(physicalNames,patch.leftName)!=patch.left ||
           armix::device::uniqueNamedPin(physicalNames,patch.rightName)!=patch.right)return false;
        std::bitset<256> seen;
        for(const auto pin:physicalByCallback){
            if(pin<0||pin>255||seen[static_cast<std::size_t>(pin)])return false;
            seen.set(static_cast<std::size_t>(pin));
        }
        int left=-1,right=-1;
        for(std::size_t i=0;i<physicalByCallback.size();++i) {
            if(physicalByCallback[i]==patch.left)left=static_cast<int>(i);
            if(physicalByCallback[i]==patch.right)right=static_cast<int>(i);
        }
        if(left<0 || right<0 || left==right ||
           left==hw.mainL || left==hw.mainR ||
           right==hw.mainL || right==hw.mainR)return false;
        return !hw.monitorEnabled ||
           (left!=hw.monitorL && left!=hw.monitorR &&
            right!=hw.monitorL && right!=hw.monitorR);
    }
    // Fresh vendor-ASIO only. Return physical IDs so the native graph
    // resolves them against the current verified callback map.
    static std::optional<std::pair<int,int>> firstRunAsioMainPhysicalPair(
            const juce::BigInteger& pins,const juce::StringArray& names) {
        if(const auto pair=uniqueNamedSpeakerPair(pins,names,true))
            return std::make_pair(physicalAt(pins,pair->first),physicalAt(pins,pair->second));
        if(pins.countNumberOfSetBits()==2 && names.size()==2 && pins[0] && pins[1] &&
           uniquePin(names,names[0])==0 && uniquePin(names,names[1])==1 &&
           !nonMainOutput(names[0]) && !nonMainOutput(names[1]))
            return std::make_pair(0,1);
        return {};
    }
    // Only the independently verified DEDICATED first-run owner may choose
    // conventional analog outputs 1/2 when a multi-output interface labels
    // its physical pins generically. Saved/restart mapping is unchanged.
    static std::optional<std::pair<int,int>> initialDedicatedAsioMainPhysicalPair(
            const juce::BigInteger& pins,const juce::StringArray& names) {
        if(const auto pair=firstRunAsioMainPhysicalPair(pins,names))return pair;
        if(names.size()<2||!pins[0]||!pins[1]||
           uniquePin(names,names[0])!=0||uniquePin(names,names[1])!=1||
           nonMainOutput(names[0])||nonMainOutput(names[1]))return {};
        const auto l=names[0].trim().toLowerCase(),r=names[1].trim().toLowerCase();
        if(!l.endsWith(" 1")||!r.endsWith(" 2"))return {};
        const auto stem=l.dropLastCharacters(2);
        if(stem!=r.dropLastCharacters(2))return {};
        for(const auto* label:{"analog","out","output","line out","line output","analog out","analog output"})
            if(stem==label||stem.endsWith(" "+juce::String(label))) {
                // Explicit MAIN/HP labels may be ambiguous; never override
                // the named-speaker policy or select monitor/loopback pins.
                if(!stem.contains("main")&&!stem.contains("hp out")&&
                   !stem.contains("headphone")&&!stem.contains("speaker"))
                    return std::make_pair(0,1);
            }
        return {};
    }
    static bool isVirtualAsioOutputLabel(const juce::String& name) {
        const auto label=name.toLowerCase();
        return label.contains("vb-audio")||label.contains("virtual cable")||label.contains("virtual audio");
    }
    // A physical listening fallback must not silently redirect a live
    // microphone, MON/EXT or intentional virtual programme route.
    static bool mediaOnlyFallbackDocument(const MixerSessionDocument& doc,bool allowMuted=false) {
        return (allowMuted||!doc.masterMute)&&!doc.outputs.secondaryMain()&&!doc.outputs.monitorEnabled&&
            doc.externalOutputs.empty()&&doc.wasapiExternalOutputs.empty()&&
            doc.logicalOutputs.empty()&&doc.logicalInputs.empty()&&doc.waitingAsioInputs.empty()&&
            std::none_of(doc.request.sources.begin(),doc.request.sources.end(),[](const auto& source){
                return source.kind==DynamicSourceKind::physical||
                    (source.kind==DynamicSourceKind::playerDeck&&isEphemeralApplicationPcmSource(source.deckId));
            });
    }
    // Cold startup only: the *machine* selected stereo endpoint has
    // already opened with its stable MMDevice identity. A stale media-only
    // checkpoint may describe an older capture/driver layout. Rebind only
    // its conventional MAIN pair, never a mic, MON, EXT or logical alias.
    // The caller must attest the pinned machine selection and pristine
    // native bootstrap; neither a saved Show name nor a device count is
    // authority to select a different output. Preserve all route/FX controls
    // and explicit mute/resume intent, including a deliberately muted MAIN.
    static bool projectColdWasapiMediaMain(MixerSessionDocument& doc,
            const HardwareBinding& live,int count,bool selectedStereoVerified) {
        const auto& saved=doc.binding;
        if(!selectedStereoVerified||doc.logicalOnly||
           saved.backend!="Windows Audio"||live.backend!="Windows Audio"||
           saved.playback.isEmpty()||live.playback.isEmpty()||
           live.capture.isNotEmpty()||!mask(live.inputMask).isZero()||
           !mediaOnlyFallbackDocument(doc,true)||!doc.outputs.valid()||
           doc.outputs.activeOutputChannels!=2||doc.outputs.mainL!=0||doc.outputs.mainR!=1||
           count!=2||mask(saved.outputMask).countNumberOfSetBits()!=2||
           mask(saved.inputMask).countNumberOfSetBits()!=doc.request.physicalInputs||
           mask(live.outputMask).countNumberOfSetBits()!=2||
           !mask(live.outputMask)[0]||!mask(live.outputMask)[1]||
           live.outputNames.size()!=2||live.outputNames[0].isEmpty()||
           live.outputNames[1].isEmpty()||live.outputNames[0]==live.outputNames[1]||
           !std::isfinite(live.rate)||live.rate<8000.||live.rate>384000.||
           live.frames<16||live.frames>8192)return false;
        // An explicitly reversed same-endpoint pin inventory is not a
        // conventional stereo recovery. Let Audio I/O resolve it instead.
        if(saved.playback==live.playback&&saved.outputNames.size()==2&&
           saved.outputNames[0]==live.outputNames[1]&&
           saved.outputNames[1]==live.outputNames[0])return false;
        doc.binding=live;
        doc.request.physicalInputs=0;
        doc.outputs={2,0,1,-1,-1,false};
        return true;
    }
    static bool physicalMainLostToVirtualReset(const MixerSessionDocument& doc,
            const HardwareBinding& live,int count) {
        const auto& saved=doc.binding;
        if(!isAsio4All(saved)||!isAsio4All(live)||saved.playback!=live.playback||
           saved.capture!=live.capture||!mediaOnlyFallbackDocument(doc)||count!=2)return false;
        const auto oldPins=mask(saved.outputMask),current=mask(live.outputMask);
        const auto oldPair=uniqueNamedSpeakerPair(oldPins,saved.outputNames);
        if(!oldPair||oldPair->first!=doc.outputs.mainL||oldPair->second!=doc.outputs.mainR||
           current.countNumberOfSetBits()!=2)return false;
        for(int pin=current.findNextSetBit(0);pin>=0;pin=current.findNextSetBit(pin+1))
            if(pin>=live.outputNames.size()||uniquePin(live.outputNames,live.outputNames[pin])!=pin||
               !isVirtualAsioOutputLabel(live.outputNames[pin]))return false;
        return !proposedOutputs(doc,live,count,Mode::verifiedAsioRestart).valid();
    }
    static bool isAsio4All(const HardwareBinding& binding) {
        return binding.backend=="ASIO" && binding.playback.startsWithIgnoreCase("ASIO4ALL");
    }
    static std::optional<juce::BigInteger> translateNamedPins(
            const juce::BigInteger& previous,const juce::StringArray& oldNames,
            const juce::StringArray& newNames) {
        return armix::device::translateNamedPins(previous,oldNames,newNames);
    }
    static bool addReturningCapturePins(std::span<const WaitingAsioInput> waiting,
            const juce::StringArray& names,juce::BigInteger& mask) {
        const auto previous=mask;
        for(const auto& patch:waiting) {
            const int left=uniquePin(names,patch.leftName);
            const int right=uniquePin(names,patch.rightName);
            if(left<0 || left>=64 || (patch.right>=0 && (right<0 || right>=64 || right==left)))continue;
            mask.setBit(left);
            if(patch.right>=0)mask.setBit(right);
        }
        return mask!=previous;
    }
    static VerifiedNativeOutputs proposedOutputs(const MixerSessionDocument& document,
            const HardwareBinding& live,int count,Mode mode=Mode::exact) {
        const auto& saved=document.binding;
        const VerifiedNativeOutputs unavailable{count,-1,-1,-1,-1,false};
        if(mode==Mode::verifiedWasapiStartup) {
            return sameWasapiStartupPlayback(document,live)&&
                document.outputs.activeOutputChannels==count?document.outputs:unavailable;
        }
        // Never fall back to physical MAIN on a singer's saved MONITOR pair.
        if(document.outputs.secondaryMain()){
            if(mode==Mode::verifiedMainPinApply || count!=2 ||
               saved.backend!="ASIO" || live.backend!="ASIO" ||
               saved.playback!=live.playback || saved.outputMask!=live.outputMask ||
               saved.outputNames.isEmpty() || saved.outputNames!=live.outputNames)
                return unavailable;
            return document.outputs;
        }
        if(mode==Mode::verifiedMainPinApply) {
            // Consent is to two inspected physical pins, not a vendor's
            // naming convention. ASIO labels are identity, not a hardware
            // classification; unnamed/duplicate labels cannot persist safely.
            if(count!=2)return unavailable;
            if(live.backend=="ASIO") {
                const auto pins=mask(live.outputMask);
                if(pins.countNumberOfSetBits()!=count)return unavailable;
                for(int pin=pins.findNextSetBit(0);pin>=0;pin=pins.findNextSetBit(pin+1))
                    if(pin>=live.outputNames.size() ||
                       uniquePin(live.outputNames,live.outputNames[pin])!=pin)return unavailable;
            }
            return {count,0,1,-1,-1,false};
        }
        if(mode==Mode::verifiedDeviceApply &&
           (saved.backend!=live.backend || saved.playback!=live.playback)) {
            if(live.backend!="ASIO")
                return count==2?VerifiedNativeOutputs{count,0,1,-1,-1,false}:unavailable;
            // An explicit ASIO driver choice is not consent to output on
            // arbitrary virtual pins. Resolve a unique named hardware MAIN
            // on the verified enabled inventory, not a callback count.
            const auto pins=mask(live.outputMask);
            if(pins.countNumberOfSetBits()!=count)return unavailable;
            if(const auto pair=uniqueNamedSpeakerPair(pins,live.outputNames,!isAsio4All(live)))
                return {count,pair->first,pair->second,-1,-1,false};
            // A dedicated two-output device with no other advertised jacks
            // is unambiguous even if the manufacturer uses generic labels.
            // A two-pin subset of a multi-output device is NOT that case.
            if(!isAsio4All(live) && count==2 && live.outputNames.size()==2 &&
               pins[0] && pins[1] &&
               uniquePin(live.outputNames,live.outputNames[0])==0 &&
               uniquePin(live.outputNames,live.outputNames[1])==1 &&
               !nonMainOutput(live.outputNames[0]) && !nonMainOutput(live.outputNames[1]))
                return {count,0,1,-1,-1,false};
            return unavailable;
        }
        // The host checks the pinned registered ASIO driver identity first.
        // Physical MAIN pin mapping still requires exact verified readback.
        if(mode==Mode::verifiedAsioRestart &&
           (saved.backend!="ASIO" || live.backend!="ASIO" ||
            saved.capture!=live.capture || saved.playback!=live.playback))
            return unavailable;
        auto outputs=document.outputs;
        outputs.activeOutputChannels=count;
        const auto oldPins=mask(saved.outputMask),newPins=mask(live.outputMask);
        if(mode!=Mode::exact || saved.outputMask!=live.outputMask) {
            const auto remap=[&](int ordinal) {
                return remapPin(oldPins,newPins,saved.outputNames,live.outputNames,
                                ordinal,live.backend=="ASIO");
            };
            outputs.mainL=remap(outputs.mainL);
            outputs.mainR=remap(outputs.mainR);
            if(outputs.monitorEnabled) {
                outputs.monitorL=remap(outputs.monitorL);
                outputs.monitorR=remap(outputs.monitorR);
            }
        }
        if(!outputs.valid()) {
            outputs.monitorL=outputs.monitorR=-1;
            outputs.monitorEnabled=false;
        }
        // With a saved request to resume MAIN, a dedicated ASIO interface
        // may recover to its sole named hardware output. Do not reinterpret a
        // deliberate VC/Loopback route, a MON/EXT layout, or a logical alias.
        // Keep the live ASIO mask: these are existing callback ordinals.
        if(!outputs.valid() && mode==Mode::verifiedAsioRestart && !isAsio4All(live) &&
           document.resumeMain.value_or(false) && !document.outputs.monitorEnabled &&
           document.externalOutputs.empty() && document.logicalOutputs.empty() &&
           newPins.countNumberOfSetBits()==count) {
            const int l=physicalAt(oldPins,document.outputs.mainL);
            const int r=physicalAt(oldPins,document.outputs.mainR);
            if(l>=0 && r>=0 && l!=r && l<saved.outputNames.size() && r<saved.outputNames.size() &&
               !nonMainOutput(saved.outputNames[l]) && !nonMainOutput(saved.outputNames[r]))
                if(const auto pair=uniqueNamedSpeakerPair(newPins,live.outputNames,true))
                    return {count,pair->first,pair->second,-1,-1,false};
        }
        // The same approved ASIO4ALL driver can expose a different speaker
        // after a WDM selection. Adopt the sole verified physical pair.
        if(!outputs.valid() && (mode==Mode::verifiedDeviceApply || mode==Mode::verifiedAsioRestart) &&
           isAsio4All(live) && count>=2) {
            // ASIO4ALL can expose virtual and physical WDM outputs together.
            // A unique, enabled physical stereo pair is safe to recover even
            // when its callback ordinals are 3/4 or arrive in reverse order.
            // Ambiguous speakers and virtual-only inventories remain muted.
            if(const auto pair=uniqueNamedSpeakerPair(newPins,live.outputNames))
                return {count,pair->first,pair->second,-1,-1,false};
        }
        return outputs;
    }
    // CONTROL, after the caller pins the currently opened ASIO driver.
    // Reconcile the saved MAIN without letting a stale optional monitor or
    // separate EXT destination veto a positively identified physical pair.
    // Only output provenance is projected; apply() still remaps capture
    // independently and validates the projected route against the device.
    static bool projectColdAsioMain(MixerSessionDocument& doc,
                                    const HardwareBinding& live,int count) {
        const auto& saved=doc.binding;
        if(doc.logicalOnly||!doc.resumeMain.value_or(true)||doc.masterMute||
           doc.outputs.secondaryMain()||saved.backend!="ASIO"||live.backend!="ASIO"||
           isAsio4All(saved)||saved.playback.isEmpty()||saved.playback!=live.playback||
           saved.capture!=live.capture||
           doc.logicalOutputs.assignedPort(doc.legacyIds.main.value))return false;
        const auto oldPins=mask(saved.outputMask),newPins=mask(live.outputMask);
        if(newPins.countNumberOfSetBits()!=count)return false;
        const auto physical=firstRunAsioMainPhysicalPair(newPins,live.outputNames);
        if(!physical)return false;
        const auto named=proposedOutputs(doc,live,count,Mode::verifiedAsioRestart);
        if(named.valid()){
            // A working explicit route is never replaced as a side effect.
            if(!sameVerifiedPhysicalAsioMain(live,named))return false;
            doc.resumeMain=true;
            return true;
        }
        const int left=physicalAt(oldPins,doc.outputs.mainL);
        const int right=physicalAt(oldPins,doc.outputs.mainR);
        if(left<0||right<0||left==right)return false;
        const auto unsafeName=[&](int p){
            const auto name=saved.outputNames[p];
            return name.isNotEmpty()&&nonMainOutput(name);
        };
        if(unsafeName(left)||unsafeName(right))return false;
        const auto oldPhysical=firstRunAsioMainPhysicalPair(oldPins,saved.outputNames);
        const bool oldKnownStereo=oldPhysical&&*oldPhysical==std::make_pair(left,right);
        // Missing/generic legacy labels can only retain the exact original
        // physical pins after they are identified as the live speaker pair.
        if(!oldKnownStereo&&*physical!=std::make_pair(left,right))return false;
        if(!doc.logicalOutputs.empty())return false; // never redirect a reserved logical sink
        for(const auto& ext:doc.externalOutputs)
            if((ext.playbackDevice.isEmpty()||ext.playbackDevice==live.playback)&&
               (ext.left==physical->first||ext.left==physical->second||
                ext.right==physical->first||ext.right==physical->second))return false;

        VerifiedNativeOutputs recovered{count,callbackAt(newPins,physical->first),
            callbackAt(newPins,physical->second),-1,-1,false};
        if(doc.outputs.monitorEnabled){
            // Only preserve a separate MON when both original names resolve.
            // Do not invent/disable an explicit monitor assignment here.
            if(saved.outputNames.isEmpty())return false;
            recovered.monitorL=remapPin(oldPins,newPins,saved.outputNames,live.outputNames,
                                        doc.outputs.monitorL,true);
            recovered.monitorR=remapPin(oldPins,newPins,saved.outputNames,live.outputNames,
                                        doc.outputs.monitorR,true);
            recovered.monitorEnabled=true;
        }
        if(!recovered.valid())return false;
        doc.outputs=recovered;
        doc.binding.outputMask=live.outputMask;
        doc.binding.outputNames=live.outputNames;
        doc.resumeMain=true;
        return true;
    }
    // An intact MAIN route can still be held by legacy capture-first startup.
    // Only promote a pair that really is the physical stereo sink; do not
    // treat callback ordinals as physical indexes on a sparse ASIO mask.
    // Crash-safe source-none startup only. This does NOT classify an
    // aggregate driver as dedicated or allow old FX/input restoration.
    static bool sameVerifiedAggregateSafePlayback(const HardwareBinding& saved,const HardwareBinding& live,
            const VerifiedNativeOutputs& oldOutputs,const VerifiedNativeOutputs& outputs) {
        if(!isAsio4All(saved)||!isAsio4All(live)||!sameBinding(saved,live)||
           saved.frames!=live.frames||saved.outputNames.isEmpty()||saved.outputNames!=live.outputNames||
           !sameOutputs(oldOutputs,outputs)||!outputs.valid()||outputs.secondaryMain())return false;
        const auto pins=mask(live.outputMask);
        if(pins.countNumberOfSetBits()!=outputs.activeOutputChannels)return false;
        const auto pair=firstRunAsioMainPhysicalPair(pins,live.outputNames);
        return pair&&physicalAt(pins,outputs.mainL)==pair->first&&physicalAt(pins,outputs.mainR)==pair->second;
    }
    static bool sameVerifiedPhysicalAsioMain(const HardwareBinding& live,
                                             const VerifiedNativeOutputs& outputs) {
        if(live.backend!="ASIO"||isAsio4All(live)||!outputs.valid())return false;
        const auto pins=mask(live.outputMask);
        if(pins.countNumberOfSetBits()!=outputs.activeOutputChannels)return false;
        const auto pair=firstRunAsioMainPhysicalPair(pins,live.outputNames);
        return pair&&physicalAt(pins,outputs.mainL)==pair->first&&
            physicalAt(pins,outputs.mainR)==pair->second;
    }
    static juce::String apply(MixerSessionDocument& document,
            const HardwareBinding& live,
            const VerifiedNativeOutputs& outputs,
            int callbackInputs,Mode mode) {
        if(callbackInputs<0 || callbackInputs>256 ||
           live.backend.isEmpty() ||
           (callbackInputs>0 && live.capture.isEmpty()) ||
           live.playback.isEmpty() || live.inputMask.isEmpty() ||
           live.outputMask.isEmpty() || !std::isfinite(live.rate) ||
           live.rate<8000. || live.rate>384000. ||
           live.frames<16 || live.frames>8192)
            return "NEEDS_REMAP: live device verification incomplete";
        if(!outputs.valid())
            return "NEEDS_REMAP: saved MAIN pair unavailable on the active playback pins";
        const auto oldPins=mask(document.binding.inputMask);
        const auto newPins=mask(live.inputMask);
        if(oldPins.countNumberOfSetBits()!=document.request.physicalInputs ||
           newPins.countNumberOfSetBits()!=callbackInputs ||
           mask(live.outputMask).countNumberOfSetBits()!=outputs.activeOutputChannels)
            return "NEEDS_REMAP: callback pin inventory does not match device masks";
        const auto& saved=document.binding;
        const bool knownInputChanged=!saved.inputNames.isEmpty()&&saved.inputNames!=live.inputNames;
        const bool knownOutputChanged=!saved.outputNames.isEmpty()&&saved.outputNames!=live.outputNames;
        const bool exact=sameBinding(saved,live)&&sameOutputs(document.outputs,outputs)&&
                         !knownInputChanged&&!knownOutputChanged;
        if(mode==Mode::verifiedWasapiStartup) {
            if(!sameWasapiStartupPlayback(document,live)||!sameOutputs(document.outputs,outputs))
                return "NEEDS_REMAP: saved playback selection changed";
            document.request.physicalInputs=callbackInputs;
            document.binding=live;
            return {};
        }
        if(mode==Mode::exact){
            if(!exact)return "NEEDS_REMAP: select the saved audio device and pin layout in Audio I/O";
            // Project logical sources using freshly verified labels, even
            // when historical optional inventory metadata is absent.
            if(!document.logicalInputs.empty())document.binding=live;
            return {};
        }

        if(mode==Mode::verifiedMainPinApply || mode==Mode::verifiedAsioRestart ||
           (saved.backend==live.backend && saved.playback==live.playback)) {
            const auto mapped=proposedOutputs(document,live,outputs.activeOutputChannels,mode);
            if(!mapped.valid() || !sameOutputs(mapped,outputs))
                return "NEEDS_REMAP: MAIN does not match the verified playback pair";
        }

        // Explicit MAIN-pair Apply may rebind that logical alias, retaining
        // its stable PortId. Normal Apply never changes a saved alias.
        using OutputRegistry=armix::device::LogicalOutputRegistry;
        std::optional<OutputRegistry> reboundOutputs;
        const auto mainPort=document.logicalOutputs.assignedPort(document.legacyIds.main.value);
        if(mainPort && mode==Mode::verifiedMainPinApply && live.backend=="ASIO") {
            const auto pins=mask(live.outputMask);
            const int left=physicalAt(pins,outputs.mainL),right=physicalAt(pins,outputs.mainR);
            if(left<0||right<0||left>=live.outputNames.size()||right>=live.outputNames.size())
                return "NEEDS_REMAP: explicit logical MAIN pair is not uniquely identified";
            const auto leftName=live.outputNames[left],rightName=live.outputNames[right];
            if(uniquePin(live.outputNames,leftName)!=left||uniquePin(live.outputNames,rightName)!=right)
                return "NEEDS_REMAP: explicit logical MAIN pair is not uniquely identified";
            for(const auto& p:document.externalOutputs) {
                const auto& owner=p.playbackDevice.isEmpty()?saved.playback:p.playbackDevice;
                if(owner==live.playback&&(p.left==left||p.left==right||p.right==left||p.right==right))
                    return "NEEDS_REMAP: explicit logical MAIN pair is reserved";
            }
            reboundOutputs=document.logicalOutputs;
            if(!reboundOutputs->restoreIntent(mainPort,{{live.backend.toStdString(),
                live.playback.toStdString()},left,right,leftName.toStdString(),rightName.toStdString()}))
                return "NEEDS_REMAP: explicit logical MAIN pair is reserved or incompatible";
        }

        auto& sources=document.request.sources;
        if(saved.backend=="ASIO" && live.backend=="ASIO" &&
           saved.capture==live.capture && saved.playback==live.playback) {
            // Capture availability is independent of verified playback for
            // every ASIO driver, not only ASIO4ALL. Missing physical inputs
            // remain silent with their durable intent until they return.
            auto desired=std::move(document.waitingAsioInputs);
            desired.reserve(desired.size()+sources.size());
            std::vector<DynamicSourcePatch> virtualSources;
            virtualSources.reserve(sources.size());
            for(const auto& source:sources) {
                // ASIO capture remap never translates virtual music into pin 0.
                if(source.kind==DynamicSourceKind::playerDeck) {
                    virtualSources.push_back(source);
                    continue;
                }
                const auto left=physicalAt(oldPins,source.inputL);
                const auto right=physicalAt(oldPins,source.inputR);
                // An unnamed legacy pin can be retained as intent, but
                // must never auto-reconnect by ordinal after disappearance.
                // Preserve existing ordinal mapping only if the inventory
                // and enabled mask did not change in this transaction.
                const auto leftName=saved.inputNames[left],rightName=saved.inputNames[right];
                if(oldPins==newPins && saved.inputNames==live.inputNames) {
                    virtualSources.push_back(source);
                    continue;
                }
                desired.push_back({source.id,left,right,leftName,rightName});
            }
            sources=std::move(virtualSources);
            document.waitingAsioInputs.clear();
            for(auto& source:desired) {
                const auto* channel=document.roster.find(source.id);
                if(!channel || channel->role!=ChannelRole::input)continue;
                const auto resolve=[&](const juce::String& label) {
                    return callbackAt(newPins,uniquePin(live.inputNames,label));
                };
                const auto left=resolve(source.leftName);
                const auto right=resolve(source.rightName);
                const bool stereo=source.right>=0;
                if(left>=0 && (!stereo || (right>=0 && left!=right)))
                    sources.push_back({source.id,left,right,stereo});
                else
                    document.waitingAsioInputs.push_back(std::move(source));
            }
        } else {
            document.waitingAsioInputs.clear();
            if(saved.backend!=live.backend || saved.capture!=live.capture) {
                sources.erase(std::remove_if(sources.begin(),sources.end(),
                    [](const DynamicSourcePatch& p) {
                        return p.kind==DynamicSourceKind::physical;
                    }),sources.end());
            } else if(oldPins!=newPins || saved.inputNames!=live.inputNames) {
                std::vector<DynamicSourcePatch> mapped;
                mapped.reserve(sources.size());
                for(auto source:sources) {
                    if(source.kind==DynamicSourceKind::playerDeck) {
                        mapped.push_back(source);
                        continue;
                    }
                    source.inputL=remapPin(oldPins,newPins,saved.inputNames,live.inputNames,source.inputL,false);
                    if(source.stereo)
                        source.inputR=remapPin(oldPins,newPins,saved.inputNames,live.inputNames,source.inputR,false);
                    if(source.inputL>=0 && (!source.stereo || source.inputR>=0))mapped.push_back(source);
                }
                sources=std::move(mapped);
            }
        }
        // Legacy in-memory O1 patches may lack explicit provenance. Capture
        // the OLD registered ASIO device before rebinding document.binding.
        // Keeping this identifier through later Save/Open stops a changed
        // driver with coincidentally matching "OUT 3/4" labels auto-arming.
        for(auto& patch:document.externalOutputs)
            if(patch.playbackDevice.isEmpty())
                patch.playbackDevice=document.binding.playback;
        if(reboundOutputs)document.logicalOutputs=std::move(*reboundOutputs);
        document.request.physicalInputs=callbackInputs;
        document.binding=live;
        document.outputs=outputs;
        return {};
    }
private:
    static juce::BigInteger mask(const juce::String& text) {
        juce::BigInteger bits;
        bits.parseString(text,16);
        return bits;
    }
    static bool nonMainOutput(const juce::String& name) {
        const auto label=name.trim().toLowerCase();
        return label.isEmpty() || label.contains("vb-audio") ||
            label.contains("cable") || label.contains("virtual") ||
            label.contains("loopback") || label.contains("monitor") ||
            label.contains("digital") || label.contains("spdif") ||
            (" "+label+" ").contains(" vc ");
    }
    static std::optional<std::pair<int,int>> uniqueNamedSpeakerPair(
            const juce::BigInteger& pins,const juce::StringArray& names,
            bool dedicatedDriver=false) {
        std::optional<std::pair<int,int>> chosen;
        for(int leftPin=pins.findNextSetBit(0);leftPin>=0;
            leftPin=pins.findNextSetBit(leftPin+1)) {
            if(leftPin>=names.size() || uniquePin(names,names[leftPin])!=leftPin)continue;
            const auto label=names[leftPin].trim().toLowerCase();
            if(!label.endsWith(" 1"))continue;
            const auto stem=label.dropLastCharacters(2);
            const bool namedSpeaker=stem.contains("realtek") || stem.contains("speaker") ||
                stem.contains("output with sst");
            const bool namedDedicatedMain=dedicatedDriver &&
                (stem=="hp out" || stem.endsWith(" hp out") ||
                 stem.contains("headphone") ||
                 stem=="main out" || stem.endsWith(" main out") ||
                 stem=="main output" || stem.endsWith(" main output"));
            if(nonMainOutput(stem) || !(namedSpeaker || namedDedicatedMain))continue;
            int rightPin=-1;
            for(int pin=pins.findNextSetBit(0);pin>=0;pin=pins.findNextSetBit(pin+1)) {
                if(pin<names.size() &&
                   names[pin].trim().toLowerCase()==stem+" 2") {
                    if(rightPin>=0)return {}; // duplicate right endpoint
                    rightPin=pin;
                }
            }
            if(rightPin<0 || uniquePin(names,names[rightPin])!=rightPin)continue;
            const int left=callbackAt(pins,leftPin),right=callbackAt(pins,rightPin);
            if(left<0 || right<0 || left==right || chosen)return {};
            chosen=std::make_pair(left,right);
        }
        return chosen;
    }
    static int uniquePin(const juce::StringArray& names,const juce::String& name) {
        return armix::device::uniqueNamedPin(names,name);
    }
    static int physicalAt(const juce::BigInteger& mask,int ordinal) {
        if(ordinal<0)return -1;
        int pin=mask.findNextSetBit(0);
        for(int i=0;i<ordinal && pin>=0;++i)pin=mask.findNextSetBit(pin+1);
        return pin;
    }
    static int callbackAt(const juce::BigInteger& mask,int physical) {
        if(physical<0 || !mask[physical])return -1;
        int index=0;
        for(int pin=mask.findNextSetBit(0);pin<physical;pin=mask.findNextSetBit(pin+1))++index;
        return index;
    }
    static int remapPin(const juce::BigInteger& saved,const juce::BigInteger& current,
            const juce::StringArray& savedNames,const juce::StringArray& currentNames,
            int ordinal,bool requireNames) {
        int physical=physicalAt(saved,ordinal);
        if(physical<0)return -1;
        if(savedNames!=currentNames || requireNames) {
            if(savedNames.isEmpty()) {
                if(requireNames && saved!=current)return -1;
            } else {
                physical=armix::device::findSameNamedPin(savedNames,currentNames,physical);
            }
        }
        return callbackAt(current,physical);
    }
};
inline juce::String decimal(std::uint64_t value) {
    return juce::String(std::to_string(value));
}
inline bool parseDecimal(const juce::var& v,std::uint64_t& result,bool allowZero=false) {
    if(!v.isString())return false;
    const auto s=v.toString().toStdString();
    if(s.empty()||s.size()>20||(s[0]=='0'&&s.size()!=1))return false;
    std::uint64_t n=0;
    auto [end,err]=std::from_chars(s.data(),s.data()+s.size(),n);
    if(err!=std::errc{}||end!=s.data()+s.size()||(!allowZero&&!n))return false;
    result=n;return true;
}
inline bool real(const juce::var& v,double& n,double lo,double hi) {
    if(!(v.isDouble()||v.isInt()||v.isInt64()))return false;
    n=static_cast<double>(v);
    return std::isfinite(n)&&n>=lo&&n<=hi;
}
inline bool integral(const juce::var& v,int& n,int lo,int hi) {
    if(!v.isInt())return false;
    n=static_cast<int>(v);
    return n>=lo&&n<=hi;
}
inline juce::var get(const juce::var& v,const char* key) {
    return v.isObject()?v.getProperty(key,juce::var()):juce::var();
}
inline bool strictBool(const juce::var& v,bool& out) {
    if(!v.isBool())return false;
    out=static_cast<bool>(v);return true;
}
inline bool textField(const juce::var& v,juce::String& out,int max,bool empty=false) {
    if(!v.isString()||v.toString().getNumBytesAsUTF8()>max||
       (!empty&&v.toString().isEmpty()))return false;
    out=v.toString();return true;
}
class Codec final {
    static juce::var object(){return juce::var(new juce::DynamicObject());}
    static void set(juce::var& obj,const char* k,const juce::var& v) {
        obj.getDynamicObject()->setProperty(k,v);
    }
    static juce::var pinNames(const juce::StringArray& names) {
        juce::Array<juce::var> values;
        for(const auto& name:names)values.add(name);
        return juce::var(values);
    }
    static bool readPinNames(const juce::var& value,juce::StringArray& names) {
        const auto* values=value.getArray();
        if(!values || values->size()>256)return false;
        for(const auto& entry:*values) {
            juce::String name;
            if(!textField(entry,name,256,true))return false;
            names.add(name);
        }
        return true;
    }
    static juce::var ids(const LegacyChannelIds& ids) {
        auto v=object();
        juce::Array<juce::var> in,aux;
        for(auto id:ids.inputs)in.add(decimal(id.value));
        for(auto id:ids.aux)aux.add(decimal(id.value));
        set(v,"inputs",juce::var(in));set(v,"aux",juce::var(aux));
        set(v,"main",decimal(ids.main.value));
        set(v,"monitor",decimal(ids.monitor.value));
        return v;
    }
    static bool readIds(const juce::var& v,LegacyChannelIds& ids) {
        const auto inputVar=get(v,"inputs"),auxVar=get(v,"aux");
        const auto* in=inputVar.getArray(),*aux=auxVar.getArray();
        if(!in||!aux||in->size()!=stripCount||aux->size()!=auxBusCount)
            return false;
        for(int i=0;i<stripCount;++i)
            if(!parseDecimal(in->getReference(i),ids.inputs[i].value,true))return false;
        for(int i=0;i<auxBusCount;++i)
            if(!parseDecimal(aux->getReference(i),ids.aux[i].value,true))return false;
        return parseDecimal(get(v,"main"),ids.main.value) &&
               parseDecimal(get(v,"monitor"),ids.monitor.value,true);
    }
    // LMS-only strict whitelist. Unlike unknown ordinary v1 session fields,
    // a speaker-related key cannot silently become physical authority during
    // a future migration or typo'd session-import workflow.
    static bool strictKeys(const juce::var& item,
                           std::initializer_list<const char*> allowed) {
        const auto* object=item.getDynamicObject();
        if(!object)return false;
        const auto& properties=object->getProperties();
        for(int i=0;i<properties.size();++i) {
            const auto name=properties.getName(i).toString();
            bool accepted=false;
            for(const auto* key:allowed)if(name==key){accepted=true;break;}
            if(!accepted)return false;
        }
        return true;
    }
    static juce::var offlineSpeaker(const armix::lms::OfflineSpeakerDraft& d) {
        auto root=object();
        set(root,"schema","arsonmix.lms.offline-draft.v1");
        set(root,"version",d.version);
        set(root,"designRateHz",d.designRateHz);
        set(root,"ways",d.ways);set(root,"stereo",d.stereo);
        juce::Array<juce::var> cutoffs,outputs;
        for(const auto hz:d.crossoverHz)cutoffs.add(hz);
        set(root,"crossoverHz",juce::var(cutoffs));
        if(!d.inputPeq.empty()){juce::Array<juce::var> bands;for(const auto& eq:d.inputPeq){auto band=object();set(band,"frequencyHz",eq.frequencyHz);set(band,"q",eq.q);set(band,"gainDb",eq.gainDb);set(band,"enabled",eq.enabled);bands.add(band);}set(root,"inputPeq",juce::var(bands));}
        for(const auto& p:d.outputs) {
            auto out=object();
            set(out,"outputId",juce::String::fromUTF8(p.outputId.c_str()));
            set(out,"sourceSide",p.sourceSide);
            set(out,"section",p.section);
            set(out,"gainDb",p.gainDb);
            set(out,"delayMs",p.delayMs);
            set(out,"polarityInverted",p.polarityInverted);
            set(out,"limiterEnabled",p.limiterEnabled);
            set(out,"ceilingDbfs",p.ceilingDbfs);
            if(p.compressor!=armix::lms::OutputCompressor{}){const auto& c=p.compressor.settings;auto comp=object();
                set(comp,"enabled",p.compressor.enabled);set(comp,"thresholdDb",double(c.thresholdDb));set(comp,"ratio",double(c.ratio));
                set(comp,"attackMs",double(c.attackMs));set(comp,"releaseMs",double(c.releaseMs));
                set(comp,"kneeDb",double(c.kneeDb));set(comp,"makeupDb",double(c.makeupDb));set(comp,"mix",double(c.mix));
                set(out,"compressor",comp);
            }
            juce::Array<juce::var> bands;
            for(const auto& eq:p.peq) {
                auto band=object();
                set(band,"frequencyHz",eq.frequencyHz);
                set(band,"q",eq.q);
                set(band,"gainDb",eq.gainDb);
                set(band,"enabled",eq.enabled);
                bands.add(band);
            }
            set(out,"peq",juce::var(bands));
            outputs.add(out);
        }
        set(root,"outputs",juce::var(outputs));
        if(d.afsSettings!=armix::lms::afs::SavedSettings{}){
            auto afs=object();const auto& o=d.afsSettings.options;
            set(afs,"profile",o.profile);set(afs,"sensitivity",o.sensitivity);set(afs,"range",o.range);set(afs,"lift",o.lift);
            juce::Array<juce::var> fixed;
            for(std::size_t i=0;i<d.afsSettings.fixed.size();++i){const auto& n=d.afsSettings.fixed[i];if(n.hz==0.)continue;
                auto row=object();set(row,"slot",int(i));set(row,"hz",n.hz);set(row,"depthDb",n.depthDb);set(row,"bandwidthHz",n.bandwidthHz);fixed.add(row);
            }
            set(afs,"fixed",juce::var(fixed));set(root,"afs",afs);
        }
        return root;
    }
    static bool readOfflineSpeaker(const juce::var& v,
                                   armix::lms::OfflineSpeakerDraft& accepted) {
        using armix::lms::OfflineSpeakerDraft;
        using armix::lms::OfflineSpeakerDraftPolicy;
        if(!strictKeys(v,{"schema","version","designRateHz","ways",
                          "stereo","crossoverHz","outputs","afs","inputPeq"})||
           get(v,"schema").toString()!="arsonmix.lms.offline-draft.v1")
            return false;
        OfflineSpeakerDraft next;
        if(!integral(get(v,"version"),next.version,1,1)||
           !real(get(v,"designRateHz"),next.designRateHz,8000.,384000.)||
           !integral(get(v,"ways"),next.ways,1,16)||
           !strictBool(get(v,"stereo"),next.stereo))return false;
        const auto cutoffs=get(v,"crossoverHz"),outputs=get(v,"outputs");
        const auto* hz=cutoffs.getArray(),*list=outputs.getArray();
        if(!hz||!list||hz->size()!=next.ways-1||list->size()>256)return false;
        for(const auto& item:*hz) {
            double value=0.;
            if(!real(item,value,20.,384000.))return false;
            next.crossoverHz.push_back(value);
        }
        if(v.getDynamicObject()->hasProperty("inputPeq")){
            const auto eq=get(v,"inputPeq");const auto* bands=eq.getArray();if(!bands||bands->size()>8)return false;
            for(const auto& b:*bands){armix::lms::ParametricBand row;
                if(!strictKeys(b,{"frequencyHz","q","gainDb","enabled"})||!real(get(b,"frequencyHz"),row.frequencyHz,20.,384000.)||
                   !real(get(b,"q"),row.q,.1,18.)||!real(get(b,"gainDb"),row.gainDb,-18.,18.)||!strictBool(get(b,"enabled"),row.enabled))return false;
                next.inputPeq.push_back(row);
            }
        }
        for(const auto& item:*list) {
            if(!strictKeys(item,{"outputId","sourceSide","section",
                     "gainDb","delayMs","polarityInverted","limiterEnabled",
                     "ceilingDbfs","peq","compressor"}))return false;
            armix::lms::OutputPatch p;
            juce::String outputId;
            if(!textField(get(item,"outputId"),outputId,256)||
               !integral(get(item,"sourceSide"),p.sourceSide,0,1)||
               !integral(get(item,"section"),p.section,0,15)||
               !real(get(item,"gainDb"),p.gainDb,-60.,6.)||
               !real(get(item,"delayMs"),p.delayMs,0.,500.)||
               !real(get(item,"ceilingDbfs"),p.ceilingDbfs,-60.,0.)||
               !strictBool(get(item,"polarityInverted"),p.polarityInverted)||
               !strictBool(get(item,"limiterEnabled"),p.limiterEnabled))
                return false;
            p.outputId=outputId.toStdString();
            if(item.getDynamicObject()->hasProperty("compressor")){
                const auto comp=get(item,"compressor");
                if(!strictKeys(comp,{"enabled","thresholdDb","ratio","attackMs","releaseMs","kneeDb","makeupDb","mix"}))return false;
                auto& c=p.compressor.settings;
                const auto read=[&](const char* name,float& target,double lo,double hi){double n=0.;if(!real(get(comp,name),n,lo,hi))return false;target=static_cast<float>(n);return true;};
                if(!strictBool(get(comp,"enabled"),p.compressor.enabled)||!read("thresholdDb",c.thresholdDb,-60.,0.)||!read("ratio",c.ratio,1.,20.)||
                   !read("attackMs",c.attackMs,.1,100.)||!read("releaseMs",c.releaseMs,10.,2000.)||
                   !read("kneeDb",c.kneeDb,0.,24.)||!read("makeupDb",c.makeupDb,-12.,24.)||!read("mix",c.mix,0.,1.))return false;
            }
            const auto eq=get(item,"peq");
            const auto* bands=eq.getArray();
            if(!bands||bands->size()>8)return false;
            for(const auto& b:*bands) {
                if(!strictKeys(b,{"frequencyHz","q","gainDb","enabled"}))
                    return false;
                armix::lms::ParametricBand row;
                if(!real(get(b,"frequencyHz"),row.frequencyHz,20.,384000.)||
                   !real(get(b,"q"),row.q,.1,18.)||
                   !real(get(b,"gainDb"),row.gainDb,-18.,18.)||
                   !strictBool(get(b,"enabled"),row.enabled))return false;
                p.peq.push_back(row);
            }
            // Patch ctor defaults to mute=true with portIdentity blank.
            // No saved hardware data is ever accepted by this decoder.
            next.outputs.push_back(std::move(p));
        }
        if(v.getDynamicObject()->hasProperty("afs")){
            const auto a=get(v,"afs");auto& o=next.afsSettings.options;
            if(!strictKeys(a,{"profile","sensitivity","range","lift","fixed"})||!integral(get(a,"profile"),o.profile,0,2)||
               !integral(get(a,"sensitivity"),o.sensitivity,0,2)||!integral(get(a,"range"),o.range,0,2)||!integral(get(a,"lift"),o.lift,0,4))return false;
            const auto fixed=get(a,"fixed");const auto* rows=fixed.getArray();if(!rows||rows->size()>12)return false;
            for(const auto& row:*rows){int i=-1;armix::lms::afs::NotchSpec n;
                if(!strictKeys(row,{"slot","hz","depthDb","bandwidthHz"})||!integral(get(row,"slot"),i,0,11)||
                   !real(get(row,"hz"),n.hz,20.,384000.)||!real(get(row,"depthDb"),n.depthDb,4.,24.)||
                   !real(get(row,"bandwidthHz"),n.bandwidthHz,.1,96000.)||next.afsSettings.fixed[std::size_t(i)].hz!=0.)return false;
                next.afsSettings.fixed[std::size_t(i)]=n;
            }
        }
        if(!OfflineSpeakerDraftPolicy::valid(next))return false;
        accepted=std::move(next);
        return true;
    }
public:
    // The local DLMS profile shares the validated portable DSP format, but
    // keeps machine-specific routes outside the .smix document.
    static juce::var encodeDlmsDesign(const armix::lms::OfflineSpeakerDraft& draft) {
        return armix::lms::OfflineSpeakerDraftPolicy::valid(draft)?offlineSpeaker(draft):juce::var{};
    }
    static bool decodeDlmsDesign(const juce::var& json,armix::lms::OfflineSpeakerDraft& draft) {
        return readOfflineSpeaker(json,draft);
    }
    static juce::String encode(const MixerSessionDocument& d) {
        if(d.lmsDraft && !armix::lms::OfflineSpeakerDraftPolicy::valid(*d.lmsDraft))return {};
        auto root=object();
        const bool hasLogicalInputs=!d.logicalInputs.empty();
        const bool hasLogicalOutputs=!d.logicalOutputs.empty();
        set(root,"schema",hasLogicalOutputs?"arsonmix.mixer-session.v3":
            hasLogicalInputs?"arsonmix.mixer-session.v2":"arsonmix.mixer-session.v1");
        if(hasLogicalOutputs){
            using R=armix::device::LogicalOutputRegistry;
            auto logical=object();juce::Array<juce::var> ports,refs;
            for(const auto& p:d.logicalOutputs.ports()){
                auto row=object();set(row,"id",decimal(p.id));set(row,"name",juce::String(p.name));
                if(p.binding){
                    const auto& b=*p.binding;auto binding=object();
                    set(binding,"backend",juce::String(b.device.backend));
                    set(binding,"playback",juce::String(b.device.playback));
                    set(binding,"left",b.left);set(binding,"right",b.right);
                    set(binding,"leftName",juce::String(b.leftName));
                    set(binding,"rightName",juce::String(b.rightName));
                    set(row,"binding",binding);
                }
                ports.add(row);
            }
            for(const auto& ref:d.logicalOutputs.references()){
                auto row=object();set(row,"channelId",decimal(ref.channel));set(row,"portId",decimal(ref.port));
                set(row,"role",ref.role==R::Role::main?"MAIN":ref.role==R::Role::monitor?"MONITOR":"EXTERNAL");
                refs.add(row);
            }
            set(logical,"ports",juce::var(ports));set(logical,"references",juce::var(refs));
            set(root,"logicalOutputs",logical);
        }
        if(hasLogicalInputs){
            using R=armix::device::LogicalInputRegistry;
            auto logical=object();
            juce::Array<juce::var> ports,refs;
            for(const auto& p:d.logicalInputs.ports()){
                auto row=object();
                set(row,"id",decimal(p.id));set(row,"name",juce::String(p.name));
                set(row,"format",p.format==R::Format::mono?"MONO":"STEREO");
                if(p.binding){
                    const auto& b=*p.binding;auto binding=object();
                    set(binding,"backend",juce::String(b.device.backend));
                    set(binding,"capture",juce::String(b.device.capture));
                    set(binding,"playback",juce::String(b.device.playback));
                    set(binding,"left",b.left);set(binding,"right",b.right);
                    set(binding,"leftName",juce::String(b.leftName));
                    set(binding,"rightName",juce::String(b.rightName));
                    set(row,"binding",binding);
                }
                ports.add(row);
            }
            for(const auto& ref:d.logicalInputs.references()){
                auto row=object();set(row,"channelId",decimal(ref.channel));
                set(row,"portId",decimal(ref.port));refs.add(row);
            }
            set(logical,"ports",juce::var(ports));set(logical,"references",juce::var(refs));
            set(root,"logicalInputs",logical);
        }
        if(d.logicalOnly)set(root,"logicalOnly",true);
        if(d.lmsDraft)set(root,"lmsDraft",offlineSpeaker(*d.lmsDraft));
        set(root,"id",d.id);
        set(root,"acceptedRevision",decimal(d.acceptedRevision));
        set(root,"savedMs",decimal(static_cast<std::uint64_t>(d.savedMs)));
        if(d.resumeMain.has_value())set(root,"resumeMain",*d.resumeMain);
        set(root,"legacyIds",ids(d.legacyIds));
        if(!d.hotkeys.empty()) {
            const auto rows=armix::hotkey::Registry::encodeRows(d.hotkeys);
            set(root,"hotkeys",juce::var(rows.primary));
            if(!rows.shared.isEmpty())set(root,"sharedFxHotkeys",juce::var(rows.shared));
        }
        if(d.midiMappings.isObject())set(root,"midiMappings",d.midiMappings);
        if(!d.soundPadBank.isVoid())set(root,"soundPadBank",d.soundPadBank);
        auto bind=object();
        set(bind,"backend",d.binding.backend);
        set(bind,"capture",d.binding.capture);
        set(bind,"playback",d.binding.playback);
        set(bind,"inputMask",d.binding.inputMask);
        set(bind,"outputMask",d.binding.outputMask);
        set(bind,"rate",d.binding.rate);
        set(bind,"frames",d.binding.frames);
        if(!d.binding.inputNames.isEmpty())set(bind,"inputNames",pinNames(d.binding.inputNames));
        if(!d.binding.outputNames.isEmpty())set(bind,"outputNames",pinNames(d.binding.outputNames));
        set(root,"binding",bind);
        if(!d.waitingAsioInputs.empty()) {
            juce::Array<juce::var> waiting;
            for(const auto& pin:d.waitingAsioInputs) {
                auto entry=object();
                set(entry,"id",decimal(pin.id.value));
                set(entry,"left",pin.left);set(entry,"right",pin.right);
                set(entry,"leftName",pin.leftName);set(entry,"rightName",pin.rightName);
                waiting.add(entry);
            }
            set(root,"waitingAsioInputs",juce::var(waiting));
        }
        auto output=object();
        set(output,"active",d.outputs.activeOutputChannels);
        set(output,"mainL",d.outputs.mainL);set(output,"mainR",d.outputs.mainR);
        set(output,"monitorL",d.outputs.monitorL);
        set(output,"monitorR",d.outputs.monitorR);
        set(output,"monitorEnabled",d.outputs.monitorEnabled);
        set(root,"outputs",output);
        if(!d.externalOutputs.empty()) {
            juce::Array<juce::var> assignments;
            for(const auto& patch:d.externalOutputs) {
                if(d.logicalOutputs.assignedPort(patch.channel.value))continue;
                auto row=object();
                set(row,"channelId",decimal(patch.channel.value));
                set(row,"left",patch.left);set(row,"right",patch.right);
                set(row,"leftName",patch.leftName);
                set(row,"rightName",patch.rightName);
                if(patch.playbackDevice.isNotEmpty())
                    set(row,"playbackDevice",patch.playbackDevice);
                if(patch.speakerProtected)set(row,"speakerProtected",true);
                assignments.add(row);
            }
            if(!assignments.isEmpty())set(root,"externalOutputs",juce::var(assignments));
        }
        if(!d.wasapiExternalOutputs.empty()) {
            juce::Array<juce::var> assignments;
            for(const auto& patch:d.wasapiExternalOutputs) {
                if(!d.roster.find(patch.channel)||d.logicalOutputs.assignedPort(patch.channel.value)||
                   std::any_of(d.externalOutputs.begin(),d.externalOutputs.end(),
                       [&](const auto& p){return p.channel==patch.channel;}))continue;
                auto row=object();
                set(row,"channelId",decimal(patch.channel.value));
                set(row,"endpointId",patch.endpointId);
                set(row,"label",patch.label);
                if(patch.speakerProtected)set(row,"speakerProtected",true);
                assignments.add(row);
            }
            if(!assignments.isEmpty())set(root,"wasapiExternalOutputs",juce::var(assignments));
        }
        auto master=object();
        set(master,"gain",d.masterGain);set(master,"mute",d.masterMute);
        set(master,"mono",d.masterMono);set(root,"master",master);
        juce::Array<juce::var> channels;
        for(const auto& row:d.roster.channels()) {
            auto ch=object();
            set(ch,"id",decimal(row.id.value));
            set(ch,"role",static_cast<int>(row.role));
            set(ch,"format",static_cast<int>(row.format));
            set(ch,"name",juce::String::fromUTF8(row.name.c_str()));
            set(ch,"gain",row.faderLinear);
            set(ch,"inputGain",row.inputGainLinear);
            // Old documents default to normal; only non-default needs storage.
            if(row.polarityInverted)set(ch,"polarityInverted",true);
            if(row.auxOutputLimiter)set(ch,"auxOutputLimiter",true);
            set(ch,"wireSumGain",row.wireSumGainLinear);
            set(ch,"pan",row.pan);set(ch,"mute",row.mute);set(ch,"solo",row.solo);
            juce::Array<juce::var> catalogs,sends;
            for(const auto& c:row.insertCatalogIds)
                catalogs.add(juce::String::fromUTF8(c.c_str()));
            for(const auto& s:row.sends){
                auto e=object();
                set(e,"edgeId",decimal(s.edgeId));
                set(e,"to",decimal(s.destination.value));
                set(e,"gain",s.gain);set(e,"pan",s.pan);
                set(e,"pre",s.preFader);set(e,"primary",s.primaryOutput);
                set(e,"enabled",s.enabled);
                sends.add(e);
            }
            set(ch,"catalogs",juce::var(catalogs));
            set(ch,"sends",juce::var(sends));
            channels.add(ch);
        }
        set(root,"channels",juce::var(channels));
        auto request=object();
        set(request,"physicalInputs",d.request.physicalInputs);
        set(request,"maxFrames",d.request.maxFrames);
        set(request,"mainMonoAfterFx",d.request.mainMonoAfterFx);
        juce::Array<juce::var> sources;
        for(const auto& p:d.request.sources) {
            // Never persist a callback projection of a logical reference or
            // revive external application capture without an explicit pick.
            if((p.kind==DynamicSourceKind::physical&&d.logicalInputs.assignedPort(p.id.value))||
               (p.kind==DynamicSourceKind::playerDeck&&isEphemeralApplicationPcmSource(p.deckId)))continue;
            auto source=object();
            set(source,"id",decimal(p.id.value));
            set(source,"left",p.inputL);
            set(source,"right",p.inputR);
            set(source,"stereo",p.stereo);
            // Physical v1 JSON stays byte-identical. Only virtual sources
            // add an optional extension with strict nonzero deck identity.
            if(p.kind==DynamicSourceKind::playerDeck) {
                set(source,"kind","PLAYER_DECK");
                set(source,"deckId",decimal(p.deckId));
            }
            sources.add(source);
        }
        set(request,"sources",juce::var(sources));
        set(root,"request",request);
        juce::Array<juce::var> inserts,racks;
        for(const auto& f:d.inserts) {
            auto fx=object();
            set(fx,"channel",decimal(f.channel.value));
            set(fx,"slot",static_cast<int>(f.slot));
            set(fx,"catalogId",f.catalogId);set(fx,"path",f.path);
            set(fx,"uid",f.uid);set(fx,"name",f.name);
            set(fx,"sha256",f.sha256);set(fx,"bypass",f.bypass);
            // Optional v1 field; old .smix files remain byte-for-byte valid.
            if(f.instanceId.isNotEmpty())set(fx,"instanceId",f.instanceId);
            if(f.stateUnavailable)set(fx,"stateUnavailable",true);
            inserts.add(fx);
        }
        for(auto id:d.rackBypassed)racks.add(decimal(id.value));
        set(root,"inserts",juce::var(inserts));set(root,"rackBypassed",juce::var(racks));
        if(d.logicalOnly) {
            juce::Array<juce::var> planned;
            for(const auto& item:d.plannedSlotBypassed) {
                auto p=object();
                set(p,"channel",decimal(item.channel.value));
                set(p,"slot",static_cast<int>(item.slot));
                planned.add(p);
            }
            set(root,"plannedSlotBypassed",juce::var(planned));
        }
        return juce::JSON::toString(root,false);
    }
    static bool decode(const juce::String& json,MixerSessionDocument& output) {
        if(json.getNumBytesAsUTF8()>4U*1024U*1024U||
           !armix::storage::BoundedDataInput::jsonStructure(json))return false;
        auto root=juce::JSON::parse(json);
        if(!root.isObject())return false;
        const auto schema=get(root,"schema").toString();
        const bool logicalV3=schema=="arsonmix.mixer-session.v3";
        const bool logicalV2=schema=="arsonmix.mixer-session.v2";
        const bool hasLogicalInputs=root.getDynamicObject()->hasProperty("logicalInputs");
        if((!logicalV3&&!logicalV2&&schema!="arsonmix.mixer-session.v1")||
           (!logicalV3&&logicalV2!=hasLogicalInputs)||
           logicalV3!=root.getDynamicObject()->hasProperty("logicalOutputs"))return false;
        MixerSessionDocument doc;
        if(root.getDynamicObject()->hasProperty("lmsDraft")) {
            armix::lms::OfflineSpeakerDraft offline;
            if(!readOfflineSpeaker(get(root,"lmsDraft"),offline))return false;
            doc.lmsDraft=std::move(offline);
        }
        const auto logicalFlag=get(root,"logicalOnly");
        if(!logicalFlag.isVoid()) {
            if(!logicalFlag.isBool() || !static_cast<bool>(logicalFlag))return false;
            doc.logicalOnly=true;
        }
        if(root.getDynamicObject()->hasProperty("resumeMain")) {
            bool resume=false;
            if(!strictBool(get(root,"resumeMain"),resume))return false;
            doc.resumeMain=resume;
        }
        if(!textField(get(root,"id"),doc.id,48)||
           !armix::shows::detail::uuid(doc.id)||
           !parseDecimal(get(root,"acceptedRevision"),doc.acceptedRevision)||
           !readIds(get(root,"legacyIds"),doc.legacyIds))
            return false;
        std::uint64_t ms=0;
        if(!parseDecimal(get(root,"savedMs"),ms)||ms>static_cast<std::uint64_t>(
            std::numeric_limits<juce::int64>::max()))return false;
        doc.savedMs=static_cast<juce::int64>(ms);
        const auto binding=get(root,"binding");
        if(!textField(get(binding,"backend"),doc.binding.backend,128,doc.logicalOnly)||
           !textField(get(binding,"capture"),doc.binding.capture,256,true)||
           !textField(get(binding,"playback"),doc.binding.playback,256,doc.logicalOnly)||
           !textField(get(binding,"inputMask"),doc.binding.inputMask,256)||
           !textField(get(binding,"outputMask"),doc.binding.outputMask,256))
            return false;
        double n=0.;
        if(!real(get(binding,"rate"),n,doc.logicalOnly?0.:8000.,
                 doc.logicalOnly?0.:384000.))return false;
        doc.binding.rate=n;
        if(!integral(get(binding,"frames"),doc.binding.frames,
                     doc.logicalOnly?0:16,doc.logicalOnly?0:8192))return false;
        // Decode pin inventories first: logical-only files must not
        // smuggle a physical endpoint identity through optional fields.
        if((binding.getDynamicObject()->hasProperty("inputNames") &&
            !readPinNames(get(binding,"inputNames"),doc.binding.inputNames)) ||
           (binding.getDynamicObject()->hasProperty("outputNames") &&
            !readPinNames(get(binding,"outputNames"),doc.binding.outputNames)))return false;
        if(doc.logicalOnly &&
           (doc.binding.backend.isNotEmpty() || doc.binding.capture.isNotEmpty() ||
            doc.binding.playback.isNotEmpty() ||
            doc.binding.inputMask!="0" || doc.binding.outputMask!="0" ||
            !doc.binding.inputNames.isEmpty() || !doc.binding.outputNames.isEmpty()))
            return false;
        auto outputs=get(root,"outputs");
        if(!integral(get(outputs,"active"),doc.outputs.activeOutputChannels,
                     doc.logicalOnly?0:2,doc.logicalOnly?0:256)||
           !integral(get(outputs,"mainL"),doc.outputs.mainL,-1,
                     doc.logicalOnly?-1:255)||
           !integral(get(outputs,"mainR"),doc.outputs.mainR,-1,
                     doc.logicalOnly?-1:255)||
           !integral(get(outputs,"monitorL"),doc.outputs.monitorL,-1,255)||
           !integral(get(outputs,"monitorR"),doc.outputs.monitorR,-1,255)||
           !strictBool(get(outputs,"monitorEnabled"),doc.outputs.monitorEnabled)||
           (doc.logicalOnly?
             (doc.outputs.mainL!=-1 || doc.outputs.mainR!=-1 || doc.outputs.monitorEnabled ||
              doc.outputs.monitorL!=-1 || doc.outputs.monitorR!=-1):!doc.outputs.valid()))return false;
        auto master=get(root,"master");
        if(!real(get(master,"gain"),n,0.,4.))return false;
        doc.masterGain=static_cast<float>(n);
        if(!strictBool(get(master,"mute"),doc.masterMute)||
           !strictBool(get(master,"mono"),doc.masterMono))return false;
        const auto channelsVar=get(root,"channels");
        const auto* channels=channelsVar.getArray();
        if(!channels||channels->isEmpty()||channels->size()>2048)return false;
        std::vector<ChannelStripDefinition> entries;
        entries.reserve(static_cast<std::size_t>(channels->size()));
        for(const auto& ch:*channels) {
            ChannelStripDefinition row;
            int role=0,format=0;
            if(!parseDecimal(get(ch,"id"),row.id.value)||
               !integral(get(ch,"role"),role,0,4)||
               !integral(get(ch,"format"),format,0,1))return false;
            row.role=static_cast<ChannelRole>(role);
            row.format=static_cast<ProcessingFormat>(format);
            juce::String name;
            if(!textField(get(ch,"name"),name,96)||
               !real(get(ch,"gain"),n,0.,4.))return false;
            row.name=name.toStdString();row.faderLinear=static_cast<float>(n);
            // Optional since v1 .smix predates independent input gain.
            // Absent means unity; malformed/present values fail closed.
            const auto inputGain=get(ch,"inputGain");
            if(!inputGain.isVoid()) {
                if(!real(inputGain,n,0.,16.))return false;
                row.inputGainLinear=static_cast<float>(n);
            }
            const auto polarity=get(ch,"polarityInverted");
            if(!polarity.isVoid()&&(!strictBool(polarity,row.polarityInverted)||
               (row.polarityInverted&&row.role!=ChannelRole::input)))return false;
            const auto auxLimit=get(ch,"auxOutputLimiter");
            if(!auxLimit.isVoid()&&(!strictBool(auxLimit,row.auxOutputLimiter)||
               row.role!=ChannelRole::group))return false;
            const auto wireSumGain=get(ch,"wireSumGain");
            if(!wireSumGain.isVoid()) {
                if(!real(wireSumGain,n,0.,2.))return false;
                row.wireSumGainLinear=static_cast<float>(n);
            }
            if(!real(get(ch,"pan"),n,-1.,1.))return false;
            row.pan=static_cast<float>(n);
            if(!strictBool(get(ch,"mute"),row.mute)||
               !strictBool(get(ch,"solo"),row.solo))return false;
            const auto catalogsVar=get(ch,"catalogs"),sendsVar=get(ch,"sends");
            const auto* catalogs=catalogsVar.getArray();
            const auto* sends=sendsVar.getArray();
            if(!catalogs||!sends||catalogs->size()>8||sends->size()>128)
                return false;
            for(const auto& catalog:*catalogs) {
                juce::String value;
                if(!textField(catalog,value,256))return false;
                row.insertCatalogIds.push_back(value.toStdString());
            }
            for(const auto& send:*sends) {
                ChannelSendRef edge;
                if(!parseDecimal(get(send,"edgeId"),edge.edgeId)||
                   !parseDecimal(get(send,"to"),edge.destination.value)||
                   !real(get(send,"gain"),n,0.,4.))return false;
                edge.gain=static_cast<float>(n);
                if(!real(get(send,"pan"),n,-1.,1.))return false;
                edge.pan=static_cast<float>(n);
                if(!strictBool(get(send,"pre"),edge.preFader)||
                   !strictBool(get(send,"primary"),edge.primaryOutput))return false;
                const auto enabled=get(send,"enabled");
                if(!enabled.isVoid()&&!strictBool(enabled,edge.enabled))return false;
                row.sends.push_back(edge);
            }
            entries.push_back(std::move(row));
        }
        if(!doc.roster.restoreExact(doc.acceptedRevision,entries))return false;
        // O1 additive intent, never implicit hardware admission on Open.
        const auto external=get(root,"externalOutputs");
        if(!external.isVoid()) {
            const auto* assignments=external.getArray();
            if(!assignments || assignments->size()>channels->size())return false;
            std::set<std::uint64_t> seen;
            for(const auto& item:*assignments) {
                StoredExternalOutput patch;
                if(!parseDecimal(get(item,"channelId"),patch.channel.value) ||
                   !seen.insert(patch.channel.value).second ||
                   !integral(get(item,"left"),patch.left,0,255) ||
                   !integral(get(item,"right"),patch.right,0,255) ||
                   patch.left%2!=0 || patch.right!=patch.left+1 ||
                   !textField(get(item,"leftName"),patch.leftName,256) ||
                   !textField(get(item,"rightName"),patch.rightName,256))
                    return false;
                const auto protectedIntent=get(item,"speakerProtected");
                if(!protectedIntent.isVoid()&&!protectedIntent.isBool())return false;
                patch.speakerProtected=protectedIntent==juce::var(true);
                const auto origin=get(item,"playbackDevice");
                if(!origin.isVoid() &&
                   !textField(origin,patch.playbackDevice,256))return false;
                if(patch.playbackDevice.isEmpty())
                    patch.playbackDevice=doc.binding.playback; // legacy .smix
                const auto* owner=doc.roster.find(patch.channel);
                if(!owner || (owner->role!=ChannelRole::input &&
                              owner->role!=ChannelRole::group &&
                              owner->role!=ChannelRole::fxReturn))return false;
                doc.externalOutputs.push_back(std::move(patch));
            }
        }
        const auto wasapi=get(root,"wasapiExternalOutputs");
        if(!wasapi.isVoid()) {
            const auto* assignments=wasapi.getArray();
            if(!assignments||assignments->size()>channels->size())return false;
            std::set<std::uint64_t> seen;
            for(const auto& patch:doc.externalOutputs)seen.insert(patch.channel.value);
            for(const auto& item:*assignments) {
                StoredWasapiExternalOutput patch;
                if(!parseDecimal(get(item,"channelId"),patch.channel.value)||
                   !seen.insert(patch.channel.value).second||
                   !textField(get(item,"endpointId"),patch.endpointId,4096)||patch.endpointId.length()>1024||
                   !textField(get(item,"label"),patch.label,1024))return false;
                const auto protectedField=get(item,"speakerProtected");
                if(!protectedField.isVoid()&&!protectedField.isBool())return false;
                patch.speakerProtected=protectedField==juce::var(true);
                const auto* owner=doc.roster.find(patch.channel);
                if(!owner||(owner->role!=ChannelRole::input&&owner->role!=ChannelRole::group&&
                            owner->role!=ChannelRole::fxReturn))return false;
                doc.wasapiExternalOutputs.push_back(std::move(patch));
            }
        }
        // Optional additive H1 field. Old .smix sessions decode unchanged.
        // Exact ChannelId ownership prevents rename/reorder/strip replacement
        // from silently retargeting an operator's global shortcut.
        const auto hotkeys=get(root,"hotkeys"),sharedHotkeys=get(root,"sharedFxHotkeys");
        if(!hotkeys.isVoid()||!sharedHotkeys.isVoid()) {
            std::vector<armix::hotkey::Mapping> rows;
            if(!armix::hotkey::Registry::decodeRows(hotkeys,sharedHotkeys,128,rows))return false;
            for(const auto& mapping:rows) {
                std::uint64_t channelId=0;
                // A removed channel retains an inert stable-id shortcut.
                if(mapping.scope!="SESSION"||mapping.sessionId!=doc.id||
                   !parseDecimal(juce::var(mapping.channelId),channelId)||
                   juce::String(std::to_string(channelId))!=mapping.channelId)return false;
            }
            doc.hotkeys=std::move(rows);
        }
        const auto midi=get(root,"midiMappings");
        if(!midi.isVoid()){
            if(!armix::midi::MappingStore::validatePortable(midi,doc.id))return false;
            doc.midiMappings=midi;
        }
        const auto bank=get(root,"soundPadBank");
        if(!bank.isVoid()){
            armix::soundpad::BankCodec::Bank decoded;
            if(!armix::soundpad::BankCodec::decode(bank,decoded))return false;
            doc.soundPadBank=bank;
        }
        const auto seek=[&doc](ChannelId id,ChannelRole role){
            const auto* row=doc.roster.find(id);
            return row && row->role==role;
        };
        if(!doc.logicalOnly) {
            for(auto id:doc.legacyIds.inputs)if(id.value&&!seek(id,ChannelRole::input))return false;
            for(auto id:doc.legacyIds.aux)if(id.value&&!seek(id,ChannelRole::fxReturn))return false;
        }
        if(!seek(doc.legacyIds.main,ChannelRole::main) ||
           (doc.legacyIds.monitor.value&&!seek(doc.legacyIds.monitor,ChannelRole::monitor)) ||
           (doc.outputs.secondaryMain()&&(!doc.legacyIds.monitor.value ||
            doc.binding.backend!="ASIO" || doc.binding.outputNames.isEmpty())))
            return false;
        auto req=get(root,"request");
        if(!integral(get(req,"physicalInputs"),doc.request.physicalInputs,
                     0,doc.logicalOnly?0:256)||
           !integral(get(req,"maxFrames"),doc.request.maxFrames,16,8192)||
           !strictBool(get(req,"mainMonoAfterFx"),doc.request.mainMonoAfterFx))
            return false;
        const auto sourcesVar=get(req,"sources");
        const auto* sources=sourcesVar.getArray();
        // An all-virtual MUSIC session is legitimate even with zero
        // connected capture pins. The per-source decoder below still
        // rejects EVERY physical ordinal when physicalInputs == 0.
        if(!sources||sources->size()>channels->size())return false;
        if(doc.binding.capture.isEmpty() &&
           (doc.request.physicalInputs!=0 || doc.binding.inputMask!="0"))
            return false;
        std::set<std::uint64_t> seenSources;
        for(const auto& src:*sources) {
            DynamicSourcePatch p;
            if(!parseDecimal(get(src,"id"),p.id.value)||
               !seenSources.insert(p.id.value).second ||
               !seek(p.id,ChannelRole::input))
                return false;
            const auto sourceKind=get(src,"kind");
            if(!sourceKind.isVoid() &&
               sourceKind.toString()!="PLAYER_DECK")return false;
            if(sourceKind.toString()=="PLAYER_DECK") {
                p.kind=DynamicSourceKind::playerDeck;
                if(!parseDecimal(get(src,"deckId"),p.deckId) ||
                   p.deckId==0 || isEphemeralApplicationPcmSource(p.deckId) ||
                   !integral(get(src,"left"),p.inputL,-1,-1)||
                   !integral(get(src,"right"),p.inputR,-1,-1)||
                   !strictBool(get(src,"stereo"),p.stereo)||!p.stereo)
                    return false;
            } else {
                if(!integral(get(src,"left"),p.inputL,0,doc.request.physicalInputs-1)||
                   !integral(get(src,"right"),p.inputR,-1,doc.request.physicalInputs-1)||
                   !strictBool(get(src,"stereo"),p.stereo)||
                   (p.stereo && (p.inputR<0||p.inputR==p.inputL))||
                   (!p.stereo&&p.inputR>=0))
                    return false;
            }
            doc.request.sources.push_back(p);
        }
        if(root.getDynamicObject()->hasProperty("waitingAsioInputs")) {
            const auto waiting=get(root,"waitingAsioInputs");
            const auto* entries=waiting.getArray();
            if(!entries || entries->size()>channels->size() ||
               doc.binding.backend!="ASIO"||doc.binding.capture.isEmpty()||
               doc.binding.capture!=doc.binding.playback)return false;
            for(const auto& entry:*entries) {
                WaitingAsioInput pin;
                if(!parseDecimal(get(entry,"id"),pin.id.value) ||
                   !seenSources.insert(pin.id.value).second || !seek(pin.id,ChannelRole::input) ||
                   !integral(get(entry,"left"),pin.left,0,255) ||
                   !integral(get(entry,"right"),pin.right,-1,255) || pin.left==pin.right ||
                   !textField(get(entry,"leftName"),pin.leftName,256,true) ||
                   !textField(get(entry,"rightName"),pin.rightName,256,true))return false;
                doc.waitingAsioInputs.push_back(std::move(pin));
            }
        }
        if(hasLogicalInputs){
            using R=armix::device::LogicalInputRegistry;
            const auto logical=get(root,"logicalInputs");
            const auto ports=get(logical,"ports"),refs=get(logical,"references");
            if(!logical.isObject()||!ports.isArray()||!refs.isArray()||
               ports.getArray()->isEmpty()||ports.getArray()->size()>static_cast<int>(R::maxPorts)||
               refs.getArray()->size()>static_cast<int>(R::maxReferences))return false;
            for(const auto& row:*ports.getArray()){
                std::uint64_t id=0;juce::String name;
                const auto fmt=get(row,"format");
                if(!parseDecimal(get(row,"id"),id)||!textField(get(row,"name"),name,192)||
                   !fmt.isString()||(fmt.toString()!="MONO"&&fmt.toString()!="STEREO")||
                   !doc.logicalInputs.add(id,name.toStdString(),
                       fmt.toString()=="MONO"?R::Format::mono:R::Format::stereo))return false;
                if(row.getDynamicObject()->hasProperty("binding")){
                    const auto b=get(row,"binding");
                    R::Binding intent;juce::String backend,capture,playback,l,r;
                    // Offline-only files may carry names/references, not
                    // physical intent until an explicit live binding.
                    if(doc.logicalOnly||!b.isObject()||
                       !textField(get(b,"backend"),backend,128)||
                       !textField(get(b,"capture"),capture,256)||
                       !textField(get(b,"playback"),playback,256)||
                       !integral(get(b,"left"),intent.left,0,255)||
                       !integral(get(b,"right"),intent.right,-1,255)||
                       !textField(get(b,"leftName"),l,256)||
                       !textField(get(b,"rightName"),r,256,true))return false;
                    intent.device={backend.toStdString(),capture.toStdString(),playback.toStdString()};
                    intent.leftName=l.toStdString();intent.rightName=r.toStdString();
                    if(!doc.logicalInputs.restoreIntent(id,intent))return false;
                }
            }
            for(const auto& row:*refs.getArray()){
                std::uint64_t channel=0,port=0;
                if(!parseDecimal(get(row,"channelId"),channel)||!parseDecimal(get(row,"portId"),port)||
                   !seek({channel},ChannelRole::input)||!seenSources.insert(channel).second||
                   !doc.logicalInputs.assign(channel,port))return false;
            }
        }
        if(logicalV3){
            using R=armix::device::LogicalOutputRegistry;
            const auto logical=get(root,"logicalOutputs");
            const auto ports=get(logical,"ports"),refs=get(logical,"references");
            if(!logical.isObject()||!ports.isArray()||!refs.isArray()||ports.getArray()->isEmpty()||
               ports.getArray()->size()>static_cast<int>(R::maxPorts)||
               refs.getArray()->size()>static_cast<int>(R::maxReferences))return false;
            for(const auto& row:*ports.getArray()){
                std::uint64_t id=0;juce::String name;
                if(!row.isObject()||!parseDecimal(get(row,"id"),id)||!textField(get(row,"name"),name,192)||
                   !doc.logicalOutputs.add(id,name.toStdString()))return false;
                if(row.getDynamicObject()->hasProperty("binding")){
                    const auto b=get(row,"binding");R::Binding intent;
                    juce::String backend,playback,l,r;
                    if(doc.logicalOnly||!b.isObject()||!textField(get(b,"backend"),backend,128)||
                       !textField(get(b,"playback"),playback,256)||
                       !integral(get(b,"left"),intent.left,0,255)||!integral(get(b,"right"),intent.right,0,255)||
                       !textField(get(b,"leftName"),l,256)||!textField(get(b,"rightName"),r,256))return false;
                    intent.device={backend.toStdString(),playback.toStdString()};
                    intent.leftName=l.toStdString();intent.rightName=r.toStdString();
                    if(!doc.logicalOutputs.restoreIntent(id,intent))return false;
                }
            }
            std::set<std::uint64_t> seen;
            for(const auto& p:doc.externalOutputs)seen.insert(p.channel.value);
            for(const auto& p:doc.wasapiExternalOutputs)seen.insert(p.channel.value);
            for(const auto& row:*refs.getArray()){
                std::uint64_t channel=0,port=0;
                const auto role=get(row,"role").toString();
                if(!row.isObject()||!parseDecimal(get(row,"channelId"),channel)||!parseDecimal(get(row,"portId"),port)||
                   (role!="MAIN"&&role!="MONITOR"&&role!="EXTERNAL")||!seen.insert(channel).second)return false;
                const auto kind=role=="MAIN"?R::Role::main:role=="MONITOR"?R::Role::monitor:R::Role::external;
                if(!LogicalOutputProjection::matchesRole(doc,{channel,port,kind})||
                   !doc.logicalOutputs.assign(channel,port,kind))return false;
            }
        }
        const auto fxVar=get(root,"inserts"),racksVar=get(root,"rackBypassed");
        const auto* fx=fxVar.getArray();
        const auto* racks=racksVar.getArray();
        if(!fx||!racks||fx->size()>16384||racks->size()>channels->size())return false;
        std::set<std::pair<std::uint64_t,std::size_t>> seenFx;
        std::set<juce::String> seenInstances;
        for(const auto& item:*fx) {
            StoredInsert p;int slot=0;
            if(!parseDecimal(get(item,"channel"),p.channel.value)||
               !doc.roster.find(p.channel)||
               !integral(get(item,"slot"),slot,0,7))return false;
            p.slot=static_cast<std::size_t>(slot);
            if(!seenFx.emplace(p.channel.value,p.slot).second||
               !textField(get(item,"catalogId"),p.catalogId,256)||
               !textField(get(item,"path"),p.path,2048,true)||
               !textField(get(item,"name"),p.name,256,true)||
               !integral(get(item,"uid"),p.uid,std::numeric_limits<int>::min(),
                         std::numeric_limits<int>::max())||
               !textField(get(item,"sha256"),p.sha256,64,true)||
               !strictBool(get(item,"bypass"),p.bypass))return false;
            const auto unavailable=get(item,"stateUnavailable");
            if(!unavailable.isVoid()&&(!strictBool(unavailable,p.stateUnavailable)||!p.stateUnavailable))
                return false;
            if(p.stateUnavailable){
                if(p.sha256.isNotEmpty()||doc.resumeMain.value_or(false))return false;
            }else if(p.sha256.length()!=64||!p.sha256.containsOnly("0123456789abcdef"))
                return false;
            const auto durable=get(item,"instanceId");
            if(!durable.isVoid()) {
                if(!durable.isString())return false;
                const auto token=durable.toString();
                const auto digits=token.startsWith("g5c-")?
                    token.substring(4):juce::String{};
                if(digits.isEmpty()||digits.length()>18||digits[0]=='0'||
                   !digits.containsOnly("0123456789")||
                   !seenInstances.insert(token).second)return false;
                p.instanceId=token;
            }
            if(p.stateUnavailable&&p.instanceId.isEmpty())return false;
            doc.inserts.push_back(std::move(p));
        }
        for(const auto& item:*racks) {
            ChannelId id;
            if(!parseDecimal(item,id.value)||!doc.roster.find(id)||
               std::find(doc.rackBypassed.begin(),doc.rackBypassed.end(),id)!=
               doc.rackBypassed.end())return false;
            doc.rackBypassed.push_back(id);
        }
        const auto planned=get(root,"plannedSlotBypassed");
        if(!planned.isVoid()) {
            const auto* list=planned.getArray();
            if(!doc.logicalOnly || !list ||
               list->size()>channels->size()*8)return false;
            std::set<std::pair<std::uint64_t,int>> seen;
            for(const auto& item:*list) {
                PlannedSlotBypass p;
                int slot=0;
                if(!parseDecimal(get(item,"channel"),p.channel.value) ||
                   !integral(get(item,"slot"),slot,0,7) ||
                   !doc.roster.find(p.channel) ||
                   static_cast<std::size_t>(slot)>=
                     doc.roster.find(p.channel)->insertCatalogIds.size() ||
                   !seen.emplace(p.channel.value,slot).second)
                    return false;
                p.slot=static_cast<std::size_t>(slot);
                doc.plannedSlotBypassed.push_back(p);
            }
        }
        // Validate each stored owner once, then compare per-channel counts.
        // Old validation scanned the full manifest for every channel
        // (up to 2048 x 16384). Preserve per-channel ordering, sparse
        // logical plans and the legacy AUX placeholder exactly.
        std::unordered_map<std::uint64_t,std::size_t> slotCounts;
        slotCounts.reserve(std::min(doc.inserts.size(),doc.roster.channels().size()));
        for(const auto& fxRow:doc.inserts){
            const auto* ch=doc.roster.find(fxRow.channel);
            if(!ch)return false;
            const bool legacyMarker=ch->insertCatalogIds.size()==1 &&
                ch->insertCatalogIds[0]=="legacy:aux-rack";
            auto& slot=slotCounts[fxRow.channel.value];
            if((!doc.logicalOnly||legacyMarker)&&fxRow.slot!=slot)return false;
            ++slot;
            if(!legacyMarker&&(fxRow.slot>=ch->insertCatalogIds.size()||
                ch->insertCatalogIds[fxRow.slot]!=fxRow.catalogId.toStdString()))return false;
        }
        for(const auto& ch:doc.roster.channels()){
            if(ch.role!=ChannelRole::fxReturn&&
               std::any_of(ch.insertCatalogIds.begin(),ch.insertCatalogIds.end(),
                           armix::mixer::isWetReturnCatalog))return false;
            const auto found=slotCounts.find(ch.id.value);
            const auto slot=found==slotCounts.end()?std::size_t{0}:found->second;
            const bool legacyMarker=ch.insertCatalogIds.size()==1&&
                ch.insertCatalogIds[0]=="legacy:aux-rack";
            if(!legacyMarker&&(doc.logicalOnly?
                slot>ch.insertCatalogIds.size():slot!=ch.insertCatalogIds.size()))return false;
        }
        output=std::move(doc);
        return true;
    }

    // The caller supplies an already verified native callback layout.
    // Logical sessions never gain physical capture patches from first binding.
    static bool bindLogicalToVerifiedMain(MixerSessionDocument& document,
            const HardwareBinding& binding,const VerifiedNativeOutputs& outputs,int captureCount) {
        if(!document.logicalOnly || !outputs.valid() ||
           std::any_of(document.request.sources.begin(),document.request.sources.end(),
               [](const auto& source){return source.kind==DynamicSourceKind::physical;}))
            return false;
        auto bound=document;
        bound.binding=binding;
        bound.outputs=outputs;
        bound.request.physicalInputs=captureCount;
        bound.logicalOnly=false;
        bound.plannedSlotBypassed.clear(); // already materialized into each insert
        for(auto& id:bound.legacyIds.inputs)
            if(!bound.roster.find(id))id={};
        for(auto& id:bound.legacyIds.aux)
            if(!bound.roster.find(id))id={};
        MixerSessionDocument verified;
        if(!decode(encode(bound),verified))return false;
        document=std::move(bound);
        return true;
    }

};
} // namespace armix::session
