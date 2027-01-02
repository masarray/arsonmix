// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/browser/BrowserSourceIdentity.h"
#include "../engine/core/StandbyMeterMailbox.h"
#include <juce_cryptography/juce_cryptography.h>
#include "Vst3DescriptionCache.h"
#include "RuntimeVendorCrashJournal.h"
#include "RuntimeVst3GraphProcessor.h"
#include "../engine/core/PreparedMixerBlock.h"
#include "../engine/core/SmartMediaChannelPolicy.h"
#include "../engine/core/DmxOutputSinkPlan.h"
#include "../engine/core/RealtimeSlew64.h"
#include "../engine/core/MasterOutputMonoPolicy.h"
#include "../engine/audio_editor/LogicalMainTap.h"
#include "../engine/core/LiveChannelFxGraph.h"
#include "../engine/core/DynamicChannelFxLeaseBank.h"
#include "../engine/core/NativeMusicTempoMonitor.h"
#include "../engine/core/NativeSourceStatusIndex.h"
#include "../engine/device/DeviceSessionTransitionPolicy.h"
#include "../engine/core/NativeFxRackTransaction.h"
#include "../engine/builtin_fx/VocalReverbProcessor.h"
#include "../engine/builtin_fx/ChannelEqProcessor.h"
#include "../engine/builtin_fx/GraphicEq31Processor.h"
#include "../engine/builtin_fx/ChannelCompressorProcessor.h"
#include "../engine/builtin_fx/AutoDuckerProcessor.h"
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#include "../engine/core/UnifiedLegacyProductionAdmission.h"
#include "VstBusLayout.h"
#include "../engine/core/NativeDryRouteCommand.h"
#include "NativeVerifiedSourcePatch.h"
#include "NativeOutputBusPatch.h"
#include "../engine/core/MonitorTimingEdit.h"
#include "NativeTopologyEditSafety.h"
#include "NativeMixerSessionDocument.h"
#include "SessionFxCaptureBatch.h"
#include "../engine/midi/MidiMixerScalar.h"
#include "NativeFxRackArchive.h"
#include "NativeIoDefaults.h"
#include "../engine/device/JuceActivePortSnapshot.h"
#include "../engine/core/RealtimeRoutePublisher.h"
#include "../engine/lms/LiveSpeakerOutputStage.h"
#include "../engine/core/RealtimeRenderPermit.h"
#include "../engine/core/ProductionRenderAudit.h"
#include "../engine/core/LiveOutputRouteGate.h"
#include "../engine/device/LiveInputPortRegistry.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <set>
#include <vector>

// P1E — user-opt-in, *DRY / NO VST3* physical multichannel routing laboratory.
// Uses the P1D core already on main, not a competing mixer/DSP engine.
// Hardware rate/port identity and DIRECT route authorization are owned by
// LiveAudioEngine. No disk I/O, heap allocation, plugin or device operation
// on process() callback. This is a FAT diagnostic, NOT performance mode.
class LiveDryRoutingLab final {
public:
    using Plan=armix::mixer::PreparedRenderGraph;
    using Block=armix::mixer::PreparedMixerBlock;
    using FxGraph=armix::mixer::LiveChannelFxGraph;
    using Publisher=armix::rt::RealtimeRoutePublisher<FxGraph>;
    using LiveSessionFxBatch=armix::session::SessionFxCaptureBatch<armix::shows::BinaryState>;
    struct FxSelection final {
        juce::String id,path,name;
        int uid=0;
    };
    struct CapturedFxState final {
        int lane=0,slot=0;
        juce::String catalogId,instanceId;
        bool bypass=false;
        juce::MemoryBlock binary;
    };
    static constexpr int count=armix::mixer::stripCount;
    static constexpr int auxCount=armix::mixer::auxBusCount;
    static constexpr int fxSlots=count+auxCount;
    static constexpr int maxFxPerLane=FxGraph::maxInsertsPerStrip;
    using FxSelections=std::array<std::array<FxSelection,maxFxPerLane>,fxSlots>;
    using PreparedRoutingFx=std::function<juce::String(int,int,const FxSelection&,
        std::unique_ptr<juce::AudioPluginInstance>&)>;
    struct FxRestore final {
        bool present=false,bypass=false;
        // Borrowed only while synchronous APPLY builds candidate processors.
        // The IO result owns the verified bytes until APPLY returns, so even
        // a 128 MB Show needs no duplicated state buffers on the UI thread.
        const juce::MemoryBlock* binary=nullptr;
    };
    using FxRestores=std::array<std::array<FxRestore,maxFxPerLane>,fxSlots>;
    // CONTROL/UI-thread snapshot of the three independent audio bypass gates.
    // Do not overwrite saved slot/rack flags when global A/B changes.
    struct RetainedFxPowerState final {
        bool valid=false,slotBypassed=false,rackBypassed=false,globalBypassed=false;
        bool effectiveBypassed() const noexcept {
            return valid && (slotBypassed || rackBypassed || globalBypassed);
        }
    };
    struct ChannelEdit {
        float linear=1.f, pan=0.f;
        bool mute=false, solo=false, mono=false;
    };

    // Device callbacks only invalidate admission. CONTROL can later rebind
    // the previously active graph after independent hardware verification.
    void invalidateDeviceAdmission() noexcept {
        channelIdPcmEpoch_.store(0,std::memory_order_release);
    }

    // JUCE calls aboutToStart after configuring the input/output device.
    // One device session gets a new epoch; stored route cannot survive it.
    void prepareDevice (juce::AudioIODevice* device) noexcept {
        invalidateDeviceAdmission();
        const auto generation=deviceEpoch_.fetch_add(1,std::memory_order_acq_rel)+1;
        userPatched_.store(false,std::memory_order_release);
        registryValid_.store(false,std::memory_order_release);
        topologyFault_.store(false,std::memory_order_release);
        monitorOutputUnavailable_.store(false,std::memory_order_relaxed);
        mainOutputUnavailable_.store(false,std::memory_order_relaxed);
        portCount_.store(0,std::memory_order_release);
        callbackInputCount_.store(-1,std::memory_order_release);
        callbackOutputCount_.store(-1,std::memory_order_release);
        if(!device) return;
        // P1F: snapshot both actually negotiated JUCE active masks. This
        // is invoked only during the device lifecycle, never in RT.
        armix::device::JuceActivePortSnapshot snapshot;
        armix::device::JuceActivePortSnapshot::Fault reason;
        if(!armix::device::JuceActivePortSnapshot::capture(
               device,generation,snapshot,reason))return;
        auxLimiterRelease_.store(armix::mixer::DynamicPreparedMixerBlock::auxLimiterRelease(
            device->getCurrentSampleRate()),std::memory_order_release);
        const int inputs=snapshot.inputs.enabledCount;
        const int outputs=snapshot.outputCount;
        if(inputs<0 || outputs<2) return; // output-only is a real SILENT native session
        for(int i=0;i<inputs;++i)
            enabledPorts_[i].store(snapshot.inputs.physicalIndex(i),
                                  std::memory_order_relaxed);
        for(int i=0;i<outputs;++i)
            enabledOutputPorts_[i].store(snapshot.outputPhysicalPort(i),
                                        std::memory_order_relaxed);
        portCount_.store(inputs,std::memory_order_release);
        callbackInputCount_.store(inputs,std::memory_order_release);
        callbackOutputCount_.store(outputs,std::memory_order_release);
        registryValid_.store(true,std::memory_order_release);
    }
    void deviceStopped() noexcept {
        invalidateDeviceAdmission();
        // A stale lab cannot silently resume legacy CH1 on device hotplug.
        userPatched_.store(false,std::memory_order_release);
        deviceEpoch_.fetch_add(1,std::memory_order_acq_rel);
        registryValid_.store(false,std::memory_order_release);
        portCount_.store(0,std::memory_order_release);
        callbackInputCount_.store(-1,std::memory_order_release);
        callbackOutputCount_.store(-1,std::memory_order_release);
        topologyFault_.store(false,std::memory_order_release);
        monitorOutputUnavailable_.store(false,std::memory_order_relaxed);
        mainOutputUnavailable_.store(false,std::memory_order_relaxed);
        sendCount_.store(0,std::memory_order_relaxed);
        fxCount_.store(0,std::memory_order_relaxed);
        auxCountActive_.store(0,std::memory_order_relaxed);
        auxSendCount_.store(0,std::memory_order_relaxed);
        fxReused_.store(0,std::memory_order_relaxed);
        // Device lifecycle callback may run off the message thread.
        // acceptedRoute_ is a JUCE var owned by the CONTROL thread and must
        // never be mutated from the device thread. Epoch gates hide stale data.
        for(auto& p:channelPeaks_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksL_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksR_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:auxPeaks_)p.store(0.f,std::memory_order_relaxed);
        peakL_.store(0.f,std::memory_order_relaxed);
        peakR_.store(0.f,std::memory_order_relaxed);
    }

    // R0B B3: One native production topology exists immediately after an
    // explicitly VERIFIED DIRECT device is selected. NONE of its ten strips
    // is mapped to an input, all four AUX returns and sends are OFF.
    // Use the SAME decode/compile/publish transaction as an operator patch:
    // no second DSP, fake default IN-1 mapping or callback initialization.
    // Message/control thread ONLY; all allocations happen outside realtime.
    juce::String startUnpatchedSession(bool directPermitted, bool independentClock,
                       int loadedFx, juce::AudioPluginFormatManager& formats,
                       double sampleRate,int deviceFrames,std::optional<std::pair<int,int>> mainPhysical={}) {
        if(!directPermitted || independentClock)
            return "Production session requires a verified DIRECT audio device";
        if(!registryValid_.load(std::memory_order_acquire) ||
           topologyFault_.load(std::memory_order_acquire))
            return "Verified stereo input/output masks are unavailable";
        if(active() && ready() && hasExplicitRoute())
            return "Clear the active input patch before creating an unpatched session";
        if(active() && ready() && !hasExplicitRoute())return {};
        auto request=std::make_unique<juce::DynamicObject>();
        // New silent sessions use typed v2 from the first callback so the
        // operator can choose MONO/STEREO processing BEFORE a physical IN.
        // Old saved v1 Shows remain readable by NativeDryRouteCommand.
        request->setProperty("schemaVersion",2);
        request->setProperty("deviceEpoch",static_cast<juce::int64>(epoch()));
        request->setProperty("revision",static_cast<juce::int64>(revision()));
        juce::Array<juce::var> channels;
        for(int i=0;i<count;++i) {
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("mode","NONE");
            row->setProperty("sourceKind","NONE");
            row->setProperty("sourceFormat","NONE");
            row->setProperty("channelFormat","STEREO");
            row->setProperty("left",-1);
            row->setProperty("right",-1);
            row->setProperty("gain",0.25);
            row->setProperty("pan",0.0);
            row->setProperty("mute",false);
            row->setProperty("solo",false);
            row->setProperty("main",true);
            channels.add(juce::var(row.release()));
        }
        request->setProperty("channels",juce::var(channels));
        if(mainPhysical)request->setProperty("mainOutputs",juce::var(juce::Array<juce::var>{
            mainPhysical->first,mainPhysical->second}));
        const FxSelections none{};
        // Keep M4's historical unpatched/fail-silent behavior. Startup
        // explicitly promotes this same genuine SOURCE NONE graph to PCM.
        return apply(juce::var(request.release()),directPermitted,
                     independentClock,loadedFx,none,formats,
                     sampleRate,deviceFrames,false);
    }

    // Plan only missing leases. The transient lane+1 staging identity is
    // never published; the canonical compiler assigns the actual ChannelId.
    juce::String planQualifiedRoutingFx(const juce::var& command,const FxSelections& selections,
            int frames,std::vector<armix::session::StoredInsert>& missing) const {
        const auto ep=static_cast<std::uint64_t>(static_cast<juce::int64>(command.getProperty("deviceEpoch",0)));
        const auto rev=static_cast<std::uint64_t>(static_cast<juce::int64>(command.getProperty("revision",0)));
        if(!ep||ep!=epoch()||rev!=revision()||!ready()||nativeStructureLive_)
            return "Routing changed before isolated preparation";
        const auto* prior=publisher_.controlPrepared(ep,rev);
        std::vector<armix::session::StoredInsert> planned;
        for(int lane=0;lane<fxSlots;++lane){
            bool hole=false;
            std::array<bool,maxFxPerLane> consumed{};
            for(int slot=0;slot<maxFxPerLane;++slot){
                const auto& fx=selections[lane][slot];
                if(fx.id.isEmpty()){hole=true;continue;}
                if(hole||fx.path.isEmpty()||fx.name.isEmpty())return "Invalid routing FX chain";
                bool reused=false;
                if(prior&&prior->maxFramesPerPlugin()==juce::jlimit(32,Block::hardFrameLimit,frames))
                    for(int pass=0;pass<2&&!reused;++pass)
                        for(int old=0;old<prior->insertsOn(lane);++old){
                            if(consumed[old]||(pass==0)!=(old==slot)||prior->insertId(lane,old)!=fx.id)continue;
                            consumed[old]=true;reused=true;break;
                        }
                if(reused)continue;
                armix::session::StoredInsert insert;
                insert.channel={static_cast<std::uint64_t>(lane+1)};insert.slot=static_cast<std::size_t>(slot);
                insert.catalogId=fx.id;insert.path=fx.path;insert.name=fx.name;insert.uid=fx.uid;
                planned.push_back(std::move(insert));
            }
        }
        missing=std::move(planned);return {};
    }
    juce::String apply (const juce::var& command, bool directPermitted,
                        bool independentClock, int loadedFx,
                        const FxSelections& selections,
                        juce::AudioPluginFormatManager& formats,
                        double sampleRate,int deviceFrames,bool explicitSelection=true,
                        const FxRestores* restores=nullptr,
                        const std::function<void()>& beforePublish={},
                        bool reuseOnly=false,
                        const PreparedRoutingFx* preparedFx=nullptr,
                        armix::mixer::DynamicChannelFxLeaseBank::ExternalLease externalCh1={}) {
        // E5: the M4 compiler cannot encode an admitted native GROUP/FX RETURN.
        // An M4 APPLY, Show recall or structural SOURCE/AUX edit must not
        // erase native BUS PCM while its ChannelId graph owns the callback.
        // After real device reopen a new epoch can start with a clean roster.
        if(nativeStructureLive_ && nativeAccepted_.deviceEpoch==epoch())
            return "REMOVE native GROUP/FX RETURN buses before replacing the M4 route";
        // Called by the native message thread only. Not callable from RT.
        if(!directPermitted || independentClock)
            return "Dry Routing LAB requires one verified DIRECT audio device";
        // Keep the existing multi-insert CH1 rack and vendor Orbit alive.
        // Native CH1 insert and legacy CH1 rack are mutually exclusive;
        // running both would process plugins twice and corrupt user sound.
        if(loadedFx>0 && std::any_of(selections[0].begin(),selections[0].end(),
                [](const auto& fx){return fx.id.isNotEmpty();}))
            return "CH1 has a live FX rack: remove the duplicate CH1 insert from this route";
        if(!command.isObject()) return "Invalid Dry Routing configuration";
        if(restores)for(int lane=0;lane<fxSlots;++lane)
            for(int slot=0;slot<maxFxPerLane;++slot) {
                const bool selected=selections[lane][slot].id.isNotEmpty();
                const auto& state=(*restores)[lane][slot];
                if(selected!=state.present ||
                   (state.present && (!state.binary ||
                       state.binary->getSize()>8U*1024U*1024U)))
                    return "Show FX state incomplete or oversized: lane "+
                           juce::String(lane+1)+" slot "+juce::String(slot+1);
            }
        const auto currentEpoch=deviceEpoch_.load(std::memory_order_acquire);
        if(!registryValid_.load(std::memory_order_acquire))
            return "Audio device has no validated active capture ports";
        if(topologyFault_.load(std::memory_order_acquire))
            return "Device callback channel layout changed; reopen AUDIO SETUP before applying";
        const int countNow=portCount_.load(std::memory_order_acquire);
        if(countNow<0 || countNow>armix::device::LiveInputPortRegistry::limit)
            return "Invalid active device input channel mask";
        std::array<int,armix::device::LiveInputPortRegistry::limit> physicalPorts{};
        for(int i=0;i<countNow;++i)
            physicalPorts[i]=enabledPorts_[i].load(std::memory_order_relaxed);
        if(deviceEpoch_.load(std::memory_order_acquire)!=currentEpoch ||
           !registryValid_.load(std::memory_order_acquire))
            return "Audio input map changed during routing preparation";
        // MS3A explicit MAIN output destination by *physical* port ID.
        // Resolve against JUCE's validated sparse callback mask. Never use
        // port ID as an array subscript; an 8-output device may be sparse.
        const auto rawMain=command.getProperty("mainOutputs",juce::var());
        int mainLeft=0,mainRight=1;
        if(!rawMain.isVoid()){
            const auto* pins=rawMain.getArray();
            if(!pins||pins->size()!=2||!pins->getReference(0).isInt()||
               !pins->getReference(1).isInt())
                return "MAIN output patch requires two physical port IDs";
            const int physicalLeft=static_cast<int>(pins->getReference(0));
            const int physicalRight=static_cast<int>(pins->getReference(1));
            const int available=callbackOutputCount_.load(std::memory_order_acquire);
            mainLeft=mainRight=-1;
            for(int i=0;i<available;++i){
                const auto pin=enabledOutputPorts_[i].load(std::memory_order_relaxed);
                if(pin==physicalLeft)mainLeft=i;
                if(pin==physicalRight)mainRight=i;
            }
            if(mainLeft<0||mainRight<0||mainLeft==mainRight)
                return "MAIN output patch uses inactive or duplicate physical ports";
        }
        // Optional independent MONITOR mix: resolve physical pins through
        // the actual sparse enabled output mask, disjoint from MAIN.
        const auto rawMonitor=command.getProperty("monitorOutputs",juce::var());
        std::array<float,fxSlots> monitorSends{};
        bool monitorEnabled=false;
        int monitorLeft=-1,monitorRight=-1;
        if(!rawMonitor.isVoid()) {
            const auto* pins=rawMonitor.getArray();
            const auto sendsValue=command.getProperty("monitorSends",juce::var());
            const auto* gains=sendsValue.getArray();
            if(!pins||pins->size()!=2||!gains||gains->size()!=fxSlots ||
               !pins->getReference(0).isInt()||!pins->getReference(1).isInt())
                return "MONITOR requires two physical pins and 14 send gains";
            const int physL=static_cast<int>(pins->getReference(0));
            const int physR=static_cast<int>(pins->getReference(1));
            const int n=callbackOutputCount_.load(std::memory_order_acquire);
            for(int i=0;i<n;++i) {
                const int physical=enabledOutputPorts_[i].load(std::memory_order_relaxed);
                if(physical==physL)monitorLeft=i;
                if(physical==physR)monitorRight=i;
            }
            if(monitorLeft<0||monitorRight<0||monitorLeft==monitorRight||
               monitorLeft==mainLeft||monitorLeft==mainRight||
               monitorRight==mainLeft||monitorRight==mainRight)
                return "MONITOR pins unavailable, duplicated or already used by MAIN";
            for(int i=0;i<fxSlots;++i) {
                const auto v=gains->getReference(i);
                if(!(v.isInt()||v.isDouble()))
                    return "MONITOR sends require numeric gain levels";
                const double gain=static_cast<double>(v);
                if(!std::isfinite(gain)||gain<0.0||gain>1.0)
                    return "MONITOR gain must be between 0 and 1";
                monitorSends[i]=static_cast<float>(gain);
            }
            monitorEnabled=true;
        }
        const auto expectedEpoch=static_cast<std::uint64_t>(
            static_cast<juce::int64>(command.getProperty("deviceEpoch",juce::var(0))));
        const auto expectedRevision=static_cast<std::uint64_t>(
            static_cast<juce::int64>(command.getProperty("revision",juce::var(0))));
        if(currentEpoch==0 || expectedEpoch!=currentEpoch)
            return "Audio device changed: reopen ROUTING to remap physical ports";
        if(expectedRevision!=revision())
            return "Routing revision changed before preparation; refresh accepted state";
        armix::mixer::NativeDryRouteCommand decoded;
        juce::String validationError;
        if(!armix::mixer::NativeDryRouteCommand::decode(
               command,decoded,validationError))return validationError;
        const auto& cfg=decoded.channels;
        const auto& sends=decoded.sends;
        // All physical and BUS nodes stay scheduled for realtime SOLO/MUTE;
        // only the runtime parameter plane controls audibility thereafter.
        // This prevents re-instantiating VST3 when a musician moves a fader.
        auto topology=cfg;
        for(auto& strip:topology.stripsAndMaster.strips) {
            strip.mute=false;
            strip.solo=false;
        }
        Plan plan;
        armix::mixer::RenderError error;
        if(!Plan::compile(topology,
                          {physicalPorts.data(),static_cast<std::size_t>(countNow)},
                          sends,plan,error,decoded.aux))
            return "Invalid physical routing (inactive port, format or mapping)";
        const auto revision=expectedRevision+1;
        if(revision==0) return "Routing revision overflow";
        auto next=std::make_unique<Publisher::Snapshot>();
        next->deviceEpoch=currentEpoch;
        next->graphRevision=revision;
        next->prepared=std::make_unique<FxGraph>(plan,Block::hardFrameLimit,
             juce::jlimit(32,Block::hardFrameLimit,deviceFrames));
        // Immutable pointer to one global RT atomic; prepared before publish.
        next->prepared->bindGlobalRackOverride(&globalFxBypassed_);
        if(!next->prepared || next->prepared->capacity()==0)
            return "Cannot allocate routing workspace";
        if(!next->prepared->setMainOutputPair(
              mainLeft,mainRight,callbackOutputCount_.load(std::memory_order_acquire)))
            return "MAIN output patch references invalid callback channels";
        if(monitorEnabled && !next->prepared->setMonitorOutputBus(
             monitorLeft,monitorRight,callbackOutputCount_.load(std::memory_order_acquire),
             monitorSends))
            return "MONITOR output ownership or send plan invalid";
        std::array<ChannelEdit,count> proposed{};
        for(int i=0;i<count;++i) {
            const auto& strip=cfg.stripsAndMaster.strips[i];
            // The runtime control's bool denotes MONO PAN law, not merely
            // the selected plugin processing width. A single physical MONO
            // input projected into a stereo channel must keep equal-power
            // panning, never jump +3 dB when a live fader or PAN changes.
            proposed[i]={strip.faderLinear,strip.pan,strip.mute,strip.solo,
                plan.channels.effectiveFormats[i]==armix::mixer::ChannelFormat::mono ||
                strip.source==armix::mixer::SourceMode::mono};
            if(!next->prepared->setStripControl(i,proposed[i].linear,
                   proposed[i].pan,proposed[i].mono,
                   proposed[i].mute,proposed[i].solo))
                return "Cannot prepare native channel controls";
        }
        // P1J: a structural APPLY owns only the new topology. Retain a
        // same-strip/same-ID prepared VST3 from this device epoch, including
        // its vendor parameter state and reverb/delay tail. A prior snapshot
        // may remain leased by one callback: shared_ptr copy is CONTROL only,
        // and FxInstance has an atomic try-enter to guard against overlap.
        // Never reuse across a device epoch or changed device quantum.
        const auto* prior=publisher_.controlPrepared(currentEpoch,expectedRevision);
        int insertCount=0,reusedCount=0;
        for(int lane=0;lane<fxSlots;++lane) {
            // FX ownership is independent of assigned hardware PCM.
            // Disconnected lanes remain silent in the already-compiled
            // render graph, but can retain the real prepared VST3 instance.
            const juce::String label=lane<count
                ?"CH "+juce::String(lane+1)
                :"AUX "+juce::String(lane-count+1);
            bool hole=false;
            std::array<bool,maxFxPerLane> consumed{};
            for(int slot=0;slot<maxFxPerLane;++slot) {
                const auto& req=selections[lane][slot];
                if(req.id.isEmpty()){hole=true;continue;}
                if(hole)return label+": FX chain must be contiguous; remove empty slots";
                bool reused=false;
                if(prior && !restores){
                    // Restoring a Show MUST create independent prepared VST
                    // instances; never call setStateInformation on a live one.
                    // Keep exact position first for ordinary graph edits.
                    // Reorder searches other old positions only if necessary.
                    for(int pass=0;pass<2&&!reused;++pass)
                        for(int old=0;old<prior->insertsOn(lane);++old) {
                            if(consumed[old] || (pass==0)!=(old==slot) ||
                               prior->insertId(lane,old)!=req.id)continue;
                            if(next->prepared->reuseAt(lane,slot,*prior,old,req.id)){
                                consumed[old]=true;reused=true;++insertCount;++reusedCount;break;
                            }
                        }
                }
                if(reused)continue; // DO NOT restart unchanged vendor/Orbit/tail.
                // SOURCE/OUT/AUX topology edits never create a vendor owner.
                // An unavailable lease is a stale graph, not permission to
                // synchronously scan/load a DLL on the mixer message thread.
                if(reuseOnly)return label+": accepted FX lease changed; previous mix preserved";
                if(preparedFx){
                    std::unique_ptr<juce::AudioPluginInstance> processor;
                    const auto failure=(*preparedFx)(lane,slot,req,processor);
                    if(failure.isNotEmpty())return label+": "+failure;
                    if(!processor||!next->prepared->installAt(lane,slot,std::move(processor),req.name,req.id))
                        return label+": invalid isolated routing owner";
                    ++insertCount;continue;
                }
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
                return label+": VST3 requires a prepared isolated worker";
#else
                if(!(sampleRate>0.0) || deviceFrames<=0)
                    return "Audio device sample rate or buffer size is invalid";
                auto* fmt=formats.getFormat(0);
                if(!fmt || !fmt->fileMightContainThisPluginType(req.path))
                    return label+": VST3 module unavailable; rescan catalog";
                armix::startup::RuntimeVendorCrashJournal::Operation vendorGuard(
                    armix::startup::RuntimeVendorCrashJournal::process(),req.path,
                    restores?"SHOW_RESTORE":"ROUTING_ADD");
                if(!vendorGuard)return label+": VST3 recovery journal unavailable or vendor operation busy";
                const auto chosen=armix::vst::DescriptionCache::resolve(*fmt,req.path,req.uid);
                if(!chosen)
                    return label+": selected effect identity is unavailable or instrument";
                juce::String pluginError;
                auto instance=formats.createPluginInstance(*chosen,sampleRate,
                    juce::jmax(32,deviceFrames),pluginError);
                if(!instance)
                    return label+": slot "+juce::String(slot+1)+
                        " VST3 instantiation failed: "+pluginError;
                const auto layoutError=armix::vst::prepareStereoEffectLayout(*instance);
                if(layoutError.isNotEmpty())return label+": "+layoutError;
                try {
                    instance->prepareToPlay(sampleRate,juce::jmax(32,deviceFrames));
                } catch(const std::exception& ex) {
                    return label+": prepare failed: "+juce::String(ex.what());
                } catch(...) {return label+": prepare failed";}
                if(restores) {
                    const auto& saved=(*restores)[lane][slot];
                    try {
                        instance->setStateInformation(saved.binary->getData(),
                            static_cast<int>(saved.binary->getSize()));
                    } catch(const std::exception& ex) {
                        return label+": vendor VST3 restore failed: "+juce::String(ex.what());
                    } catch(...) {return label+": vendor VST3 restore failed";}
                }
                if(instance->getLatencySamples()!=0)
                    return label+": VST3 slot "+juce::String(slot+1)+
                        " reports latency; PDC is not yet implemented";
                if(!next->prepared->installAt(lane,slot,std::move(instance),chosen->name,req.id))
                    return label+": invalid prepared insert slot";
                if(restores && (*restores)[lane][slot].bypass &&
                   !next->prepared->setInsertBypass(lane,slot,
                       next->prepared->insertInstanceId(lane,slot),true))
                    return label+": cannot restore plugin bypass";
                ++insertCount;
#endif
            }
        }
        const auto epochAtPublish=deviceEpoch_.load(std::memory_order_acquire);
        if(!registryValid_.load(std::memory_order_acquire) ||
           epochAtPublish!=currentEpoch)
            return "Audio device changed before routing publication";
        if(preparedFx){
            // This M4 graph is only a CONTROL staging container. Its
            // latent isolated processors must NEVER be published as M4 PCM.
            // Publish the complete rack and PDC via the canonical owner.
            using namespace armix::mixer;
            VerifiedNativeOutputs hw{callbackOutputCount_.load(std::memory_order_acquire),
                mainLeft,mainRight,monitorLeft,monitorRight,monitorEnabled};
            const auto admitted=UnifiedLegacyProductionAdmission::compileAndCommit(
                cfg,{physicalPorts.data(),static_cast<std::size_t>(countNow)},sends,decoded.aux,
                monitorSends,*next->prepared,loadedFx>0,hw,juce::jmax(32,deviceFrames),32u*1024u*1024u,
                nativePublisher_.acceptedRevision(),currentEpoch,epochAtPublish,true,
                nativePublisher_,nativeAccepted_,std::move(externalCh1),&globalFxBypassed_,nullptr,
                {},true);
            if(!admitted.ok())return "Isolated routing ChannelId/PDC admission rejected";
            programmeWorkspace_.fetch_add(1,std::memory_order_release);
            nativeStructureLive_=true;nativeControlDirty_=true;
            acceptedRoute_=command;sourceTemplate_=command;acceptedFxSelections_=selections;
            channelEdits_=proposed;
            sendCount_.store(sends.count,std::memory_order_relaxed);
            fxCount_.store(insertCount,std::memory_order_relaxed);
            fxReused_.store(reusedCount,std::memory_order_relaxed);
            for(int i=0;i<count;++i)channelFxNames_[i]=selections[i][0].name;
            for(int b=0;b<auxCount;++b)auxFxNames_[b]=selections[count+b][0].name;
            auxCountActive_.store(static_cast<int>(std::count_if(plan.aux.buses.begin(),plan.aux.buses.end(),
                [](const auto& b){return b.enabled;})),std::memory_order_relaxed);
            auxSendCount_.store(decoded.aux.count,std::memory_order_relaxed);
            installNativeHardware(currentEpoch,nativeAccepted_.hardware,nativeAccepted_.graph.request.maxFrames);
            publishedEpoch_.store(0,std::memory_order_release);
            publisher_.unpublish();
            return channelIdPhysicalPcmActive()?juce::String{}:
                juce::String("Device changed during isolated routing publication");
        }
        // The old accepted graph continues to render while a new vendor
        // instance is scanned, constructed and prepared on CONTROL. Only
        // after ALL fallible preparation and the last device-epoch check
        // may the caller briefly close the physical output at commit.
        // Never call the gate on a failed plugin admission.
        if(beforePublish)beforePublish();
        // New M4 routing must not render against an older ChannelId graph.
        // The output must be disarmed by the caller at the publication edge.
        const auto previousPcmEpoch=channelIdPcmEpoch_.exchange(
            0,std::memory_order_acq_rel);
        const auto result=publisher_.publish(std::move(next),expectedRevision,epochAtPublish);
        // A rejected publication did NOT replace the callback graph. Keep
        // the previous admitted native PCM authority rather than silently
        // falling back to potentially stale M4 controls on this device.
        if(result!=Publisher::Result::applied &&
           previousPcmEpoch==epochAtPublish &&
           deviceEpoch_.load(std::memory_order_acquire)==epochAtPublish)
            channelIdPcmEpoch_.store(previousPcmEpoch,std::memory_order_release);
        switch(result) {
            case Publisher::Result::applied:
                reboundQuantum_.store(Block::hardFrameLimit,std::memory_order_release);
                publishedEpoch_.store(currentEpoch,std::memory_order_release);
                enabled_.store(true,std::memory_order_release);
                sendCount_.store(sends.count,std::memory_order_relaxed);
                fxCount_.store(insertCount,std::memory_order_relaxed);
                fxReused_.store(reusedCount,std::memory_order_relaxed);
                // Native control state is the routing SSOT. The GUI only
                // displays an acknowledged immutable copy; draft changes
                // never update this until graph publication succeeds.
                acceptedRoute_=explicitSelection?command:juce::var();
                // Retain the REAL prepared (possibly UNPATCHED/SILENT) M4
                // input topology so a single native SOURCE selection can
                // compile the first mono route. No UI draft is authoritative.
                sourceTemplate_=command;
                acceptedFxSelections_=selections;
                // Release-store only AFTER a valid immutable graph publishes.
                // Even if OUTPUT is mistakenly armed, unpatched renders never
                // enter ANY channel/master vendor DSP or produce sound.
                userPatched_.store(explicitSelection,std::memory_order_release);
                channelEdits_=proposed; // control thread SSOT for this route revision
                // The freshly accepted M4 graph now owns these exact controls.
                // Dirty native-only gestures have been captured into the new
                // graph or superseded by a deliberate explicit APPLY.
                // Otherwise re-admission would reject forever after one fader
                // gesture and disable all fallback live controls.
                nativeControlDirty_=false;
                for(int i=0;i<count;++i)channelFxNames_[i]=selections[i][0].name;
                for(int b=0;b<auxCount;++b)
                    auxFxNames_[b]=selections[count+b][0].name;
                auxCountActive_.store(
                    static_cast<int>(std::count_if(plan.aux.buses.begin(),
                        plan.aux.buses.end(),
                        [](const auto& b){return b.enabled;})),
                    std::memory_order_relaxed);
                auxSendCount_.store(decoded.aux.count,std::memory_order_relaxed);
                return {};
            case Publisher::Result::staleDevice:
                return "Device epoch changed during preparation";
            case Publisher::Result::staleRevision:
                return "Routing changed elsewhere: refresh before applying";
            case Publisher::Result::retirementFull:
                return "Routing edits are too fast; retry after callback retirement";
            default:
                return "Invalid prepared route";
        }
    }


    // Realtime audio must not briefly MUTE for an FX command guaranteed
    // to reject (stale epoch, invalid lane/slot, unsupported native BUS,
    // non-contiguous inserts). Validate BEFORE the guarded graph edit.
    // CONTROL-only, bounded and read-only: no vendor scan/heap/RT effects.
    juce::String fxInsertPreflight(int lane,int slot,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            const FxSelection& chosen) const {
        if(lane<0||lane>=fxSlots||slot<0||slot>=maxFxPerLane||
           chosen.id.isEmpty()||chosen.path.isEmpty()||chosen.name.isEmpty()||
           !ready()||!hasExplicitRoute()||nativeStructureLive_||
           topologyFault_.load(std::memory_order_acquire)||
           !registryValid_.load(std::memory_order_acquire)||
           expectedEpoch!=epoch()||expectedRevision!=revision()||
           !sourceTemplate_.isObject())
            return "FX INSERT: stale routing/ChannelId authority or invalid catalog slot";
        if(acceptedFxSelections_[lane][slot].id.isNotEmpty())
            return "FX INSERT: this slot already has a native VST3";
        if(slot>0&&acceptedFxSelections_[lane][slot-1].id.isEmpty())
            return "FX INSERT: choose the first empty insert position";
        return {};
    }

    // SINGLE CONTROL-thread control-state inheritance used by BOTH SOURCE/
    // OUT edits and vendor VST3 insertion. An FX add must not recompile an
    // earlier APPLY's fader/PAN/MUTE/SOLO into the already-audible PCM.
    // This copies authoritative M4 controls, or the actual ChannelId roster
    // while ChannelId owns PCM; it never borrows a browser/demo state.
    juce::String inheritLiveControlsForRecompile(juce::var& staged,
                                                 std::uint64_t expectedEpoch) const {
        auto stagedRows=staged.getProperty("channels",juce::var());
        auto* editable=stagedRows.getArray();
        if(!editable||editable->size()!=count)
            return "malformed accepted native channel topology";
        const bool nativeControls=channelIdPhysicalPcmActive();
        if(nativeControls && (nativeStructureLive_ ||
           nativeAccepted_.deviceEpoch!=expectedEpoch))
            return "incompatible ChannelId roster or stale device epoch";
        for(int i=0;i<count;++i) {
            auto* row=editable->getReference(i).getDynamicObject();
            if(!row)return "missing accepted native channel";
            const auto& c=channelEdits_[i];
            const auto* accepted=nativeControls
                ?nativeAccepted_.graph.roster.find(nativeAccepted_.graph.ids.inputs[i])
                :nullptr;
            if(nativeControls && (!accepted ||
                accepted->role!=armix::mixer::ChannelRole::input))
                return "admitted input channel roster is stale";
            const armix::mixer::NativeTopologyEditSafety::MixSnapshot legacy{
                c.linear,c.pan,c.mute,c.solo};
            const armix::mixer::NativeTopologyEditSafety::MixSnapshot native{
                accepted?accepted->faderLinear:c.linear,
                accepted?accepted->pan:c.pan,
                accepted?accepted->mute:c.mute,
                accepted?accepted->solo:c.solo};
            const auto kept=armix::mixer::NativeTopologyEditSafety::preserveAcceptedMix(
                legacy,native,nativeControls);
            row->setProperty("gain",static_cast<double>(kept.linear));
            row->setProperty("pan",static_cast<double>(kept.pan));
            row->setProperty("mute",kept.mute);
            row->setProperty("solo",kept.solo);
        }
        return {};
    }

    // Native /preview/ FX picker: append one catalog-verified stereo VST3 to
    // the SAME accepted ten-channel/4AUX renderer. This is a prepared graph
    // transaction on JUCE CONTROL, never a JS plugin or RT instantiation.
    juce::String insertCatalogFx(int lane,int slot,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            const FxSelection& chosen,bool directPermitted,
            bool independentClock,int occupiedCh1Fx,
            juce::AudioPluginFormatManager& formats,double sampleRate,
            int deviceFrames,
            const std::function<void()>& beforePublish={}) {
        const auto preflight=fxInsertPreflight(
            lane,slot,expectedEpoch,expectedRevision,chosen);
        if(preflight.isNotEmpty())return preflight;
        auto command=juce::JSON::parse(
            juce::JSON::toString(sourceTemplate_,false));
        if(!command.isObject())
            return "FX INSERT: accepted source template cannot be cloned";
        command.getDynamicObject()->setProperty("deviceEpoch",static_cast<juce::int64>(expectedEpoch));
        command.getDynamicObject()->setProperty("revision",static_cast<juce::int64>(expectedRevision));
        // A vendor plugin prepare happens AFTER live native fader/PAN edits.
        // Recompile from the last accepted operator controls, not the stale
        // pre-fader sourceTemplate_ values. Rejection keeps the old PCM live.
        const auto inherited=inheritLiveControlsForRecompile(
            command,expectedEpoch);
        if(inherited.isNotEmpty())return "FX INSERT: "+inherited;
        auto next=acceptedFxSelections_;
        next[lane][slot]=chosen;
        return apply(command,directPermitted,independentClock,occupiedCh1Fx,
                     next,formats,sampleRate,deviceFrames,true,nullptr,
                     beforePublish);
    }

    // M1 direct-source parameter: only same-format physical→physical
    // input on an ALREADY scheduled channel. Route DAG, VST3 lease, FX
    // identity and hardware output ownership are immutable. Epoch/revision
    // and actual enabled sparse port mask are checked on CONTROL thread.
    juce::String switchPhysicalSource(int strip,std::uint64_t expectedEpoch,
            std::uint64_t expectedRevision,const juce::String& mode,
            int physicalLeft,int physicalRight) noexcept {
        if(strip<0||strip>=count||!hasExplicitRoute()||
           expectedEpoch!=epoch()||expectedRevision!=revision()||
           topologyFault_.load(std::memory_order_acquire))
            return "SOURCE SWITCH: stale native device, graph or channel";
        if(mode!="MONO"&&mode!="STEREO")
            return "SOURCE SWITCH: existing MONO/STEREO format required";
        auto channels=acceptedRoute_.getProperty("channels",juce::var());
        auto* rows=channels.getArray();
        if(!rows||rows->size()!=count)
            return "SOURCE SWITCH: missing accepted input routing";
        auto& row=rows->getReference(strip);
        if(row.getProperty("mode",{}).toString()!=mode)
            return "SOURCE SWITCH: channel format/topology change requires MUTE + APPLY";
        const int n=portCount_.load(std::memory_order_acquire);
        int callbackLeft=-1,callbackRight=-1;
        for(int i=0;i<n;++i){
            const int p=enabledPorts_[i].load(std::memory_order_relaxed);
            if(p==physicalLeft)callbackLeft=i;
            if(p==physicalRight)callbackRight=i;
        }
        if(mode=="MONO")callbackRight=callbackLeft;
        if(callbackLeft<0||callbackRight<0||
           (mode=="STEREO"&&(callbackLeft==callbackRight||physicalLeft==physicalRight)))
            return "SOURCE SWITCH: input is not in verified enabled device pins";
        if(expectedEpoch!=epoch()||!registryValid_.load(std::memory_order_acquire))
            return "SOURCE SWITCH: audio device changed during selection";
        const auto format=mode=="MONO"
            ?armix::mixer::SourceMode::mono:armix::mixer::SourceMode::stereo;
        if(!publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {
                return fx.switchPhysicalSource(strip,format,callbackLeft,callbackRight);
            }))
            return "SOURCE SWITCH: native graph rejected same-format input";
        // This is the authoritative native parameter target, not an
        // unacknowledged browser draft. The callback fades PCM over 64 samples.
        if(channelIdPhysicalPcmActive()) {
            const auto id=nativeAccepted_.graph.ids.inputs[strip];
            if(!nativePublisher_.setPhysicalSource(
                expectedEpoch,nativeAccepted_.pcmRevision,id,
                callbackLeft,mode=="STEREO"?callbackRight:-1,
                mode=="STEREO")) {
                rejectedNativeMirror();
                return "SOURCE SWITCH: native PCM rejected mirror; refresh/recover routing";
            } else {
                // Physical SOURCE changes are LIVE atomic controls. Persist
                // the actual callback ordinals for the NEXT Group/FX Return
                // structural compile rather than reusing stale APPLY pins.
                auto& patches=nativeAccepted_.graph.request.sources;
                const auto found=std::find_if(patches.begin(),patches.end(),
                    [id](const auto& patch){return patch.id==id;});
                if(found!=patches.end()) {
                    found->inputL=callbackLeft;
                    found->inputR=mode=="STEREO"?callbackRight:-1;
                    if(logicalInputs_.assignedPort(id.value)){
                        (void)logicalInputs_.assign(id.value,0);++logicalInputRevision_;
                    }
                }
            }
        }
        if(auto* object=row.getDynamicObject()){
            object->setProperty("left",physicalLeft);
            object->setProperty("right",mode=="STEREO"?physicalRight:-1);
        }
        return {};
    }

    // CONTROL-only classification for the operator's direct IN dropdown.
    // Fail conservatively to the guarded path for an absent/invalid template.
    bool sourceNeedsPreparedGraph(int strip,const juce::String& mode) const {
        if(!sourceTemplate_.isObject() || !hasExplicitRoute())return true;
        const auto channels=sourceTemplate_.getProperty("channels",juce::var());
        const auto* rows=channels.getArray();
        if(!rows||rows->size()!=count||strip<0||strip>=count)return true;
        return armix::mixer::NativeTopologyEditSafety::structuralSource(
            true,rows->getReference(strip).getProperty("mode",{}).toString()==mode);
    }

    // A source changing from NONE to MONO/STEREO needs a new prepared
    // topology. A source changing physical pin within the same format uses
    // the existing zero-heap atomic source switch above. Both cases are
    // handled through ONE native command and ONE ACK, not GUI APPLY wizard.
    // All heavy preparation/reuse and deep cloning happen on message thread.
    juce::String repatchPhysicalSource(int strip,std::uint64_t expectedEpoch,
            std::uint64_t expectedRevision,const juce::String& mode,
            int physicalLeft,int physicalRight,bool directPermitted,
            bool independentClock,int occupiedCh1Fx,
            juce::AudioPluginFormatManager& formats,double sampleRate,
            int deviceFrames,
            const std::function<void()>& beforePublish={})
    {
        if(!ready() || !registryValid_.load(std::memory_order_acquire) ||
           topologyFault_.load(std::memory_order_acquire) ||
           expectedEpoch!=epoch() || expectedRevision!=revision() ||
           !sourceTemplate_.isObject())
            return "SOURCE: native device, graph or accepted template stale";
        const auto sourceRows=sourceTemplate_.getProperty("channels",juce::var());
        const auto* rows=sourceRows.getArray();
        if(!rows || strip<0 || strip>=count || rows->size()!=count)
            return "SOURCE: target channel unavailable";
        // Preserve the proven live-safe atomic path for an already scheduled
        // channel. Never force a vendor graph rebuild for ordinary pin moves.
        if(hasExplicitRoute() &&
           rows->getReference(strip).getProperty("mode",{}).toString()==mode)
            return switchPhysicalSource(strip,expectedEpoch,expectedRevision,
                                        mode,physicalLeft,physicalRight);
        const int available=portCount_.load(std::memory_order_acquire);
        if(available<=0||available>armix::device::LiveInputPortRegistry::limit)
            return "SOURCE: driver did not verify active capture pins";
        std::array<int,armix::device::LiveInputPortRegistry::limit> pins{};
        for(int i=0;i<available;++i)
            pins[i]=enabledPorts_[i].load(std::memory_order_relaxed);
        juce::var staged;
        const auto error=armix::mixer::NativeVerifiedSourcePatch::prepare(
            sourceTemplate_,strip,mode,physicalLeft,physicalRight,
            {pins.data(),static_cast<std::size_t>(available)},
            expectedEpoch,expectedRevision,staged);
        if(error.isNotEmpty())return error;
        return publishRevisedTopology(staged,expectedEpoch,expectedRevision,
             directPermitted,independentClock,occupiedCh1Fx,formats,
             sampleRate,deviceFrames,beforePublish);
    }

    // One-click channel OUT and format: the existing native M4 routing/FX
    // graph is the sole PCM owner. Prepare OUT/format on the JUCE control
    // thread, then publish with exactly the same epoch/VST3 lease/Show
    // rollback transaction as SOURCE. No device restart or UI-side routing.
    juce::String repatchChannelStructure(int strip,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            const juce::String& operation,const juce::String& requested,
            bool directPermitted,bool independentClock,int occupiedCh1Fx,
            juce::AudioPluginFormatManager& formats,double sampleRate,
            int deviceFrames,
            const std::function<void()>& beforePublish={}) {
        if(!ready()||!registryValid_.load(std::memory_order_acquire)||
           topologyFault_.load(std::memory_order_acquire)||
           epoch()!=expectedEpoch||revision()!=expectedRevision||
           !sourceTemplate_.isObject())
            return "CHANNEL PATCH: native device or graph is stale";
        if(strip<0||strip>=count)
            return "CHANNEL PATCH: invalid native channel";
        // This preserves all source pins, AUX taps, master and monitor
        // destinations, original VST3 vendor state and all other channels.
        auto staged=juce::JSON::parse(juce::JSON::toString(sourceTemplate_,false));
        if(!staged.isObject())return "CHANNEL PATCH: cannot clone accepted graph";
        auto rows=staged.getProperty("channels",juce::var());
        auto* list=rows.getArray();
        if(!list||list->size()!=count||
           !list->getReference(strip).isObject())
            return "CHANNEL PATCH: no accepted channel row";
        auto* row=list->getReference(strip).getDynamicObject();
        if(operation=="SET_PRIMARY_OUT") {
            if(requested!="MAIN"&&requested!="NONE")
                return "CHANNEL PATCH: only MAIN and NONE are installed M4 outputs";
            row->setProperty("main",requested=="MAIN");
        } else if(operation=="SET_PROCESSING_FORMAT") {
            if(requested!="MONO"&&requested!="STEREO")
                return "CHANNEL PATCH: processing format must be MONO or STEREO";
            const auto schema=staged.getProperty("schemaVersion",juce::var());
            if(!schema.isInt() || static_cast<int>(schema)!=2)
                return "CHANNEL PATCH: typed processing format requires native schema v2";
            row->setProperty("channelFormat",requested);
        } else return "CHANNEL PATCH: unsupported graph operation";
        return publishRevisedTopology(staged,expectedEpoch,expectedRevision,
             directPermitted,independentClock,occupiedCh1Fx,formats,
             sampleRate,deviceFrames,beforePublish);
    }

    // Operator one-action AUX send connection: prepare a real parallel
    // edge in the SAME M4 graph that owns the channel VST3/AUX rack.
    // The recipient must already own a genuine prepared effect. An empty
    // AUX summed into MAIN doubles the dry path and is rejected.
    juce::String connectPreparedAuxSend(int source,int bus,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            armix::mixer::SendTap tap,float gain,float pan,
            bool directPermitted,bool independentClock,int occupiedCh1Fx,
            juce::AudioPluginFormatManager& formats,double sampleRate,
            int deviceFrames) {
        if(!hasExplicitRoute()||!ready()||!registryValid_.load(std::memory_order_acquire)||
           epoch()!=expectedEpoch||revision()!=expectedRevision||
           topologyFault_.load(std::memory_order_acquire)||
           source<0||source>=count||bus<0||bus>=auxCount||
           (tap!=armix::mixer::SendTap::preFader&&
            tap!=armix::mixer::SendTap::postFader)||
           !std::isfinite(gain)||gain<0.f||gain>1.f||
           !std::isfinite(pan)||pan< -1.f||pan>1.f)
            return "AUX CONNECT: invalid source, send or stale native graph";
        const auto* old=publisher_.controlPrepared(expectedEpoch,expectedRevision);
        if(!old||old->insertsOn(count+bus)<=0)
            return "AUX CONNECT: insert a real effect on AUX first; an empty return doubles dry MAIN";
        auto staged=juce::JSON::parse(juce::JSON::toString(sourceTemplate_,false));
        if(!staged.isObject())return "AUX CONNECT: accepted topology unavailable";
        const auto lanes=staged.getProperty("channels",juce::var());
        const auto* sources=lanes.getArray();
        if(!sources||sources->size()!=count||
           sources->getReference(source).getProperty("mode","NONE").toString()=="NONE")
            return "AUX CONNECT: select a verified physical source first";
        auto aux=staged.getProperty("auxes",juce::var());
        if(aux.isVoid()) {
            juce::Array<juce::var> defaults;
            for(int b=0;b<auxCount;++b) {
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("enabled",false);
                row->setProperty("main",true);
                row->setProperty("mute",false);
                row->setProperty("gain",1.0);
                defaults.add(juce::var(row.release()));
            }
            staged.getDynamicObject()->setProperty("auxes",juce::var(defaults));
            aux=staged.getProperty("auxes",juce::var());
        }
        auto* auxes=aux.getArray();
        if(!auxes||auxes->size()!=auxCount)return "AUX CONNECT: corrupt return roster";
        auto* returnRow=auxes->getReference(bus).getDynamicObject();
        if(!returnRow)return "AUX CONNECT: invalid return";
        if(!static_cast<bool>(returnRow->getProperty("enabled"))) {
            returnRow->setProperty("enabled",true);
            returnRow->setProperty("main",true); // one-click parallel effect to MAIN
        }
        auto rawSends=staged.getProperty("sends",juce::var());
        if(rawSends.isVoid()) {
            staged.getDynamicObject()->setProperty("sends",
                juce::var(juce::Array<juce::var>{}));
            rawSends=staged.getProperty("sends",juce::var());
        }
        auto* sendRows=rawSends.getArray();
        if(!sendRows)return "AUX CONNECT: invalid accepted sends";
        juce::DynamicObject* existing=nullptr;
        for(auto& item:*sendRows) {
            if(static_cast<int>(item.getProperty("from",-1))==source &&
               static_cast<int>(item.getProperty("to",-1))==count+bus) {
                existing=item.getDynamicObject();
                if(!existing)return "AUX CONNECT: invalid existing edge";
                break;
            }
        }
        if(!existing) {
            if(sendRows->size()>=armix::mixer::maxChannelSends)
                return "AUX CONNECT: send capacity exhausted";
            auto row=std::make_unique<juce::DynamicObject>();
            existing=row.get();
            sendRows->add(juce::var(row.release()));
        }
        existing->setProperty("from",source);
        existing->setProperty("to",count+bus);
        existing->setProperty("tap",tap==armix::mixer::SendTap::preFader?"PRE":"POST");
        existing->setProperty("gain",static_cast<double>(gain));
        existing->setProperty("pan",static_cast<double>(pan));
        return publishRevisedTopology(staged,expectedEpoch,expectedRevision,
            directPermitted,independentClock,occupiedCh1Fx,formats,
            sampleRate,deviceFrames);
    }

    // Both SOURCE and channel structure edits share one graph compiler,
    // VST3 lease policy and rollback path. Keep fast faders/pan/mute/solo
    // on their separate atomic parameter path without any compilation.
    juce::String publishRevisedTopology(juce::var& staged,
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            bool directPermitted,bool independentClock,int occupiedCh1Fx,
            juce::AudioPluginFormatManager& formats,double sampleRate,
            int deviceFrames,
            const std::function<void()>& beforePublish={}) {
        const auto inherited=inheritLiveControlsForRecompile(
            staged,expectedEpoch);
        if(inherited.isNotEmpty())return "CHANNEL PATCH: "+inherited;
        if(expectedEpoch!=epoch()||expectedRevision!=revision()||
           !registryValid_.load(std::memory_order_acquire))
            return "CHANNEL PATCH: device changed; previous mix preserved";
        return apply(staged,directPermitted,independentClock,occupiedCh1Fx,
                     acceptedFxSelections_,formats,sampleRate,deviceFrames,true,
                     nullptr,beforePublish,true);
    }

    // Native live control path. Only the JUCE message thread writes. No
    // graph recompilation, VST3 instantiation or callback detach.
    // Browser carries the exact acknowledged route token to reject stale
    // events following hotplug, reload or another user's APPLY transaction.
    bool setChannelParameter(int strip,std::uint64_t expectedEpoch,
                             std::uint64_t expectedRevision,
                             const juce::String& name,float value) noexcept {
        if(strip<0||strip>=count || !ready() ||
           expectedEpoch!=epoch() || expectedRevision!=revision())return false;
        auto updated=channelEdits_[strip];
        if(name=="faderDb") {
            if(!std::isfinite(value)||value< -60.f||value>10.f)return false;
            updated.linear=value<= -60.f?0.f:std::pow(10.f,value/20.f);
        }else if(name=="pan") {
            if(!std::isfinite(value)||value< -100.f||value>100.f)return false;
            updated.pan=value*.01f;
        }else if(name=="mute"||name=="solo") {
            if(value!=0.f && value!=1.f)return false;
            if(name=="mute")updated.mute=value>0.5f;
            else updated.solo=value>0.5f;
        }else return false;
        // The admitted native ChannelId graph is the ONLY active PCM control
        // authority. Reject before changing legacy M4 DSP or claiming ACK.
        if(channelIdPhysicalPcmActive()) {
            if(nativeStructureLive_)return false; // old ordinal is now stale
            const auto id=nativeAccepted_.graph.ids.inputs[strip];
            const bool accepted=(name=="mute"||name=="solo")
                ?setNativeInputMuteSolo(expectedEpoch,nativeAccepted_.pcmRevision,
                                        id,updated.mute,updated.solo)
                :setNativeInputMix(expectedEpoch,nativeAccepted_.pcmRevision,
                                   id,updated.linear,updated.pan);
            if(!accepted)return false;
            channelEdits_[strip]=updated; // CONTROL-thread Show/re-admission baseline
            return true;
        }
        if(nativeStructureLive_ || nativeControlDirty_)return false;
        // Legacy M4 is still the installed PCM owner before native cutover.
        if(!publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {
                return fx.setStripControl(strip,updated.linear,updated.pan,
                    updated.mono,updated.mute,updated.solo);
            }))return false;
        channelEdits_[strip]=updated;
        return true;
    }

    // Real AUX FX RETURN: one existing PRE or POST send has an independent
    // realtime level. The tap/destination/edge identity are immutable here.
    // A single render of source PCM, vendor VST, and AUX return remains
    // authoritative on the installed JUCE callback.
    // The UI may adjust it while physical output is ARMED; no new plugin,
    // graph, callback or device restart occurs.
    bool setAuxSendGain(int source,int bus,std::uint64_t expectedEpoch,
                        std::uint64_t expectedRevision,float gain,
                        armix::mixer::SendTap tap=armix::mixer::SendTap::postFader) noexcept {
        if(source<0||source>=count||bus<0||bus>=auxCount||
           !std::isfinite(gain)||gain<0.f||gain>1.f||
           !ready()||!hasExplicitRoute()||
           expectedEpoch!=epoch()||expectedRevision!=revision())return false;
        auto sends=acceptedRoute_.getProperty("sends",juce::var());
        auto* list=sends.getArray();
        if(!list)return false;
        juce::var* accepted=nullptr;
        for(auto& item:*list) {
            if(static_cast<int>(item.getProperty("from",-1))==source &&
               static_cast<int>(item.getProperty("to",-1))==count+bus &&
               item.getProperty("tap",{}).toString()==
                   (tap==armix::mixer::SendTap::preFader?"PRE":"POST")) {
                accepted=&item;break;
            }
        }
        if(!accepted)return false; // No implicit creation of an AUX edge.
        if(!publisher_.updateActiveControl(expectedEpoch,expectedRevision,
           [&](FxGraph& fx) noexcept {
               return fx.setAuxSendGain(source,bus,tap,gain);
           }))return false;
        accepted->getDynamicObject()->setProperty("gain",static_cast<double>(gain));
        if(channelIdPhysicalPcmActive()) {
            const auto id=nativeAccepted_.graph.ids.inputs[source];
            const auto target=nativeAccepted_.graph.ids.aux[bus];
            const bool pre=tap==armix::mixer::SendTap::preFader;
            if(!nativePublisher_.setParallelSendGain(
                  expectedEpoch,nativeAccepted_.pcmRevision,
                  id,target,pre,gain))rejectedNativeMirror();
            else nativeAccepted_.graph.roster.rememberLiveParallelSend(
                  id,target,pre,gain);
        }
        return true;
    }

    // M1: an existing ENABLED AUX FX return has its own realtime master
    // fader, applied after AUX inserts and before both MAIN and MONITOR.
    // Only one GUI/control writer, never plugin/graph changes in the callback.
    bool setAuxBusGain(int bus,std::uint64_t expectedEpoch,
                       std::uint64_t expectedRevision,float gain) noexcept {
        if(bus<0||bus>=auxCount||!std::isfinite(gain)||gain<0.f||gain>4.f||
           !ready()||!hasExplicitRoute()||expectedEpoch!=epoch()||
           expectedRevision!=revision())return false;
        auto auxes=acceptedRoute_.getProperty("auxes",juce::var());
        auto* arr=auxes.getArray();
        if(!arr||bus>=arr->size()||!(*arr)[bus].getProperty("enabled",false))
            return false;
        if(!publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {return fx.setAuxBusGain(bus,gain);}))
            return false;
        if(auto* obj=(*arr)[bus].getDynamicObject())
            obj->setProperty("gain",static_cast<double>(gain));
        if(channelIdPhysicalPcmActive()) {
            const auto id=nativeAccepted_.graph.ids.aux[bus];
            if(!nativePublisher_.setChannelMix(
                  expectedEpoch,nativeAccepted_.pcmRevision,
                  id,gain,0.f))rejectedNativeMirror();
            else nativeAccepted_.graph.roster.rememberLiveMix(id,gain,0.f);
        }
        return true;
    }

    // Independent physical MONITOR/CUE bus: control only changes one
    // existing send's target. PRE/POST AUX and MAIN VST PCM remain unchanged.
    // If no verified distinct MONITOR output pair exists, reject.
    bool setMonitorSendGain(int source,std::uint64_t expectedEpoch,
                            std::uint64_t expectedRevision,float gain) noexcept {
        if(source<0||source>=fxSlots||!std::isfinite(gain)||
           gain<0.f||gain>1.f||!hasExplicitRoute()||
           expectedEpoch!=epoch()||expectedRevision!=revision())
            return false;
        auto gains=acceptedRoute_.getProperty("monitorSends",juce::var());
        auto* array=gains.getArray();
        const auto* current=publisher_.controlPrepared(expectedEpoch,expectedRevision);
        if(!array||array->size()!=fxSlots||!current||
           !current->monitorEnabled())return false;
        if(!publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {
                return fx.setMonitorSendGain(source,gain);
            }))return false;
        array->set(source,static_cast<double>(gain)); // same accepted topology
        if(channelIdPhysicalPcmActive()) {
            const auto id=source<count?nativeAccepted_.graph.ids.inputs[source]:
                         nativeAccepted_.graph.ids.aux[source-count];
            const auto target=nativeAccepted_.graph.ids.monitor;
            if(!nativePublisher_.setParallelSendGain(
                  expectedEpoch,nativeAccepted_.pcmRevision,
                  id,target,false,gain))rejectedNativeMirror();
            else nativeAccepted_.graph.roster.rememberLiveParallelSend(
                  id,target,false,gain);
        }
        return true;
    }

    // M5 native ChannelId VST3 migration: capture actual current M4 vendor
    // processor LEASES, not catalog names or copied binary state. The writer
    // must hold these control-owned leases within its new published dynamic
    // PCM snapshot until final callback retirement. No callback activity,
    // device reopen, preset restoration or rack instantiation occurs here.
    // The host's special legacy CH1 external chain remains a SEPARATE lease;
    // do not cut over a loaded external CH1 graph without transferring it.
    bool captureDynamicFxLeases(
            std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
            std::span<const armix::mixer::ChannelId> laneIds,
            armix::mixer::DynamicChannelFxLeaseBank& destination,
            juce::String& error) const {
        using Bank=armix::mixer::DynamicChannelFxLeaseBank;
        if(laneIds.size()!=static_cast<std::size_t>(fxSlots) ||
           !hasExplicitRoute() || !ready() ||
           expectedEpoch!=epoch() || expectedRevision!=revision()) {
            error="M5: native epoch/revision or 10CH+4AUX FX roster stale";
            return false;
        }
        const FxGraph* current=publisher_.controlPrepared(expectedEpoch,expectedRevision);
        if(!current) {
            error="M5: no current M4 prepared vendor FX graph";
            return false;
        }
        std::vector<Bank::Assignment> staged;
        staged.reserve(fxSlots);
        for(int lane=0;lane<fxSlots;++lane) {
            Bank::Assignment slot;
            // Mono input is projected into the prepared stereo plugin rack;
            // the actual negotiated M4 VST is always stereo. The native
            // ChannelId PCM renderer owns mono pan law before GROUP sends.
            const auto format=armix::mixer::ProcessingFormat::stereo;
            if(!Bank::captureLegacy(lane,laneIds[static_cast<std::size_t>(lane)],
                                    format,*current,slot)) {
                error="M5: failed to retain M4 VST3 token for lane "+
                      juce::String(lane);
                return false;
            }
            staged.push_back(std::move(slot));
        }
        const auto fault=Bank::prepare(expectedEpoch,expectedRevision,staged,
                                      destination);
        if(fault!=Bank::Fault::none) {
            error="M5: ChannelId VST lease migration rejected, fault "+
                  juce::String(static_cast<int>(fault));
            return false;
        }
        error.clear();
        return true;
    }

    // Live, nonstructural FX power control; all guards bound to a real ACK.
    bool setFxBypass(int lane,int slot,std::uint64_t expectedEpoch,
                     std::uint64_t expectedRevision,const juce::String& token,
                     bool bypass) noexcept {
        if(lane<0||lane>=fxSlots||slot<0||slot>=maxFxPerLane||
           !hasExplicitRoute()||expectedEpoch!=epoch()||
           expectedRevision!=revision()||token.isEmpty())return false;
        return publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {
                return fx.setInsertBypass(lane,slot,token,bypass);
            });
    }

    // Master rack gate is a single RT-visible atomic per lane; never overwrite
    // stored individual insert bypass flags. Safe under current epoch/revision.
    bool setFxRackBypass(int lane,std::uint64_t expectedEpoch,
                         std::uint64_t expectedRevision,bool bypass) noexcept {
        if(lane<0||lane>=fxSlots||!hasExplicitRoute()||
           expectedEpoch!=epoch()||expectedRevision!=revision())return false;
        return publisher_.updateActiveControl(expectedEpoch,expectedRevision,
            [&](FxGraph& fx) noexcept {return fx.setRackBypass(lane,bypass);});
    }

    // Quiescent message-thread identity lease for the vendor's native GUI.
    // Shared lifetime is independent of route reorder, but not authority:
    // an editor request MUST match the current accepted route.
    FxGraph::InstanceLease leaseFxEditor(int lane,int slot,
             std::uint64_t expectedEpoch,std::uint64_t expectedRevision,
             const juce::String& token) const noexcept {
        if(lane<0||lane>=fxSlots||slot<0||slot>=maxFxPerLane||
           !hasExplicitRoute()||expectedEpoch!=epoch()||
           expectedRevision!=revision()||token.isEmpty())return {};
        const auto* fx=publisher_.controlPrepared(expectedEpoch,expectedRevision);
        return fx?fx->leaseInsert(lane,slot,token):FxGraph::InstanceLease{};
    }

    // Transactional FX binary capture, CONTROL only. The caller has muted
    // hardware output before entering. A busy vendor gate rejects the entire
    // capture immediately; there is no retry spin or audio callback I/O.
    juce::String captureRoutedFxStates(std::uint64_t expectedEpoch,
                                      std::uint64_t expectedRevision,
                                      std::vector<CapturedFxState>& out) noexcept {
        if(!hasExplicitRoute()||epoch()!=expectedEpoch||
           revision()!=expectedRevision)
            return "Native route changed before FX state capture";
        const auto* graph=publisher_.controlPrepared(expectedEpoch,expectedRevision);
        if(!graph)return "Accepted FX graph unavailable";
        std::vector<CapturedFxState> prepared;
        std::size_t totalBytes=0;
        try {
            for(int lane=0;lane<fxSlots;++lane)
                for(int slot=0;slot<graph->insertsOn(lane);++slot) {
                    CapturedFxState row;
                    row.lane=lane;row.slot=slot;
                    row.catalogId=graph->insertId(lane,slot);
                    row.instanceId=graph->insertInstanceId(lane,slot);
                    row.bypass=graph->insertBypassed(lane,slot);
                    const auto instance=graph->leaseInsert(lane,slot,row.instanceId);
                    if(!instance||row.catalogId.isEmpty()||
                       !instance->tryCaptureState(row.binary))
                        return "Vendor FX state busy/failed: lane "+
                            juce::String(lane+1)+" slot "+juce::String(slot+1);
                    totalBytes+=row.binary.getSize();
                    if(totalBytes>128U*1024U*1024U)
                        return "Native Show FX state exceeds 128 MB";
                    prepared.push_back(std::move(row));
                }
        } catch(...) {return "Native FX state capture failed";}
        if(epoch()!=expectedEpoch||revision()!=expectedRevision)
            return "Native route changed during FX state capture";
        out=std::move(prepared);
        return {};
    }


    // E2: ACTUAL hardware callback cutover for the admitted fixed 10CH+4AUX
    // topology, retaining original per-lane JUCE VST3 leases and Show state.
    // This CONTROL-only transaction uses real sparse driver port masks and
    // the same physical destinations already validated by the M4 owner.
    // Occupied original CH1/Orbit is leased as its existing shared Graph,
    // including the exact atomic bypass, FX order, state, tail and editor.
    // The published ChannelId snapshot retains this owner until RT retires.
    bool admitChannelIdFromAcceptedM4(int occupiedExternalCh1Fx,
                                     int deviceFrames,bool outputsDisarmed,
             armix::mixer::DynamicChannelFxLeaseBank::ExternalLease externalCh1={},
             bool admitSilentUnpatched=false,
             const armix::mixer::UnifiedLegacyProductionAdmission::PreparedAppend* append=nullptr,
             const std::function<bool()>& beforePublish={}) {
        if(append&&channelIdPhysicalPcmActive())return false;
        // E5: a native BUS uses topology that M4 cannot represent. Never
        // demote its renderer on an unsupported legacy re-admission.
        if((nativeStructureLive_ || nativeControlDirty_) &&
           nativeAccepted_.deviceEpoch==epoch())
            return false;
        // Otherwise the last ACCEPTED M4 graph is the safe physical fallback
        // if migration rejects. This also handles a successfully replaced M4
        // route whose new ChannelId candidate cannot be prepared.
        channelIdPcmEpoch_.store(0,std::memory_order_release);
        nativeStructureLive_=false;
        try {
        const bool silentStarter=admitSilentUnpatched && !hasExplicitRoute() &&
            sourceTemplate_.isObject() && !userPatched_.load(std::memory_order_acquire);
        if(!outputsDisarmed || occupiedExternalCh1Fx<0 ||
           (occupiedExternalCh1Fx>0)!=externalCh1.populated() ||
           (!hasExplicitRoute()&&!silentStarter)||!ready() ||
           topologyFault_.load(std::memory_order_acquire))
            return false;
        const auto generation=epoch(),m4Revision=revision();
        const auto* old=publisher_.controlPrepared(generation,m4Revision);
        if(!old || deviceFrames<=0) return false;
        const auto& route=silentStarter?sourceTemplate_:acceptedRoute_;
        // This admission never upgrades a draft with unverified capture.
        if(silentStarter) {
            const auto* rows=route.getProperty("channels",juce::var()).getArray();
            if(!rows || rows->size()!=count)return false;
            for(const auto& row:*rows)
                if(row.getProperty("mode",{}).toString()!="NONE")return false;
        }
        armix::mixer::NativeDryRouteCommand decoded;
        juce::String problem;
        if(!armix::mixer::NativeDryRouteCommand::decode(
              route,decoded,problem))return false;
        // A native IN is a callback ordinal, not the numerical physical
        // port label. Preserve original order including sparse ASIO pins.
        const int inputs=portCount_.load(std::memory_order_acquire);
        if(inputs<0||inputs>armix::device::LiveInputPortRegistry::limit)
            return false;
        std::array<int,armix::device::LiveInputPortRegistry::limit> ports{};
        for(int i=0;i<inputs;++i)
            ports[i]=enabledPorts_[i].load(std::memory_order_relaxed);
        // M4 live fader/mute/solo controls are authoritative; their original
        // APPLY values can be superseded by thousands of live GUI gestures.
        for(int i=0;i<count;++i) {
            auto& dst=decoded.channels.stripsAndMaster.strips[i];
            const auto& ctl=channelEdits_[i];
            dst.faderLinear=ctl.linear;dst.pan=ctl.pan;
            dst.mute=ctl.mute;dst.solo=ctl.solo;
        }
        armix::mixer::VerifiedNativeOutputs hw{};
        hw.activeOutputChannels=callbackOutputCount_.load(std::memory_order_acquire);
        hw.mainL=old->mainOutputLeft();hw.mainR=old->mainOutputRight();
        hw.monitorEnabled=old->monitorEnabled();
        if(hw.monitorEnabled) {
            hw.monitorL=old->monitorOutputLeft();
            hw.monitorR=old->monitorOutputRight();
        }
        std::array<float,fxSlots> monitor{};
        if(hw.monitorEnabled) {
            const auto gains=acceptedRoute_.getProperty("monitorSends",juce::var());
            const auto* list=gains.getArray();
            if(!list||list->size()!=fxSlots)return false;
            for(int i=0;i<fxSlots;++i)
                monitor[i]=static_cast<float>(
                    static_cast<double>(list->getReference(i)));
        }
        // The previous publisher belongs to another device generation.
        // Retire it only on CONTROL, never from JUCE's device callback.
        if(nativeAccepted_.deviceEpoch!=generation &&
           nativePublisher_.acceptedRevision()!=0)
            nativePublisher_.unpublish(true); // same workspace, retain logical PFL
        const int frames=juce::jmax(32,juce::jmin(
            deviceFrames,old->maxFramesPerPlugin()));
        auto applied=armix::mixer::UnifiedLegacyProductionAdmission::compileAndCommit(
            decoded.channels,{ports.data(),static_cast<std::size_t>(inputs)},
            decoded.sends,decoded.aux,monitor,*old,
            occupiedExternalCh1Fx>0,hw,
            frames,32u*1024u*1024u,
            nativePublisher_.acceptedRevision(),generation,epoch(),
            true,nativePublisher_,nativeAccepted_,std::move(externalCh1),
            &globalFxBypassed_,append,beforePublish);
        if(!applied.ok() || generation!=epoch() || m4Revision!=revision())
            return false; // selected M4 PCM owns the safe fallback
        programmeWorkspace_.fetch_add(1,std::memory_order_release);
        nativeControlDirty_=false; // fresh accepted legacy/native control baseline
        if(append)nativeStructureLive_=true; // native PDC/rack may not demote to M4
        installNativeHardware(generation,nativeAccepted_.hardware,
                              nativeAccepted_.graph.request.maxFrames);
        return true;
        } catch(...) {
            // Failure is on CONTROL; the original M4/Orbit graph remains
            // valid and is the only callback PCM renderer selected.
            return false;
        }
    }
    // The accepted original four AUX/FX RETURNS are fixed M4-owned lanes.
    // Generic roster.removeBus() accepts any FX_RETURN; this physical host
    // must protect their actual stable IDs, not rely on role/display order.
    bool originalM4Aux(armix::mixer::ChannelId id) const noexcept {
        for(const auto aux:nativeAccepted_.graph.ids.aux)
            if(aux.value && aux==id)return true;
        return false;
    }
    // E3: structural native GROUP/FX RETURN transaction on the SAME
    // accepted physical ChannelId publisher. This is the CONTROL writer,
    // not a second graph/audio callback or a simulated Console mutation.
    // An error leaves the last accepted roster, plugin leases and PCM intact.
    struct NativeBusResult final {
        bool accepted=false;
        armix::mixer::ChannelId created{};
        std::uint64_t pcmRevision=0,rosterRevision=0;
        const char* error="NATIVE_GRAPH_NOT_READY";
        std::uint64_t sourceTicket=0;
    };
    int m4AppendSlot(int lane,std::uint64_t ep,std::uint64_t rev) const {
        const auto* graph=publisher_.controlPrepared(ep,rev);
        return graph?graph->insertsOn(lane):-1;
    }
    bool qualifiedM4InsertCurrent(int lane,int slot,std::uint64_t ep,std::uint64_t rev,
            const FxSelection& selected) const {
        if(channelIdPhysicalPcmActive()||nativeControlDirty_||
           fxInsertPreflight(lane,slot,ep,rev,selected).isNotEmpty())return false;
        const auto* old=publisher_.controlPrepared(ep,rev);
        return old&&old->insertsOn(lane)==slot;
    }
    NativeBusResult commitQualifiedM4Insert(int lane,int slot,std::uint64_t ep,std::uint64_t rev,
            const FxSelection& selected,armix::mixer::DynamicChannelFxLeaseBank::Lease lease,
            int occupiedExternalCh1Fx,int frames,
            armix::mixer::DynamicChannelFxLeaseBank::ExternalLease externalCh1,
            const std::function<bool()>& beforePublish) {
        NativeBusResult result;
        result.error="RUNTIME_VST3_M4_ADMISSION_REJECTED";
        if(!lease||lease->catalogId!=selected.id||
           !qualifiedM4InsertCurrent(lane,slot,ep,rev,selected))return result;
        const armix::mixer::UnifiedLegacyProductionAdmission::PreparedAppend append{lane,slot,std::move(lease)};
        if(!admitChannelIdFromAcceptedM4(occupiedExternalCh1Fx,frames,true,
                std::move(externalCh1),false,&append,beforePublish))return result;
        result.accepted=true;result.error="";
        result.created=lane<count?nativeAccepted_.graph.ids.inputs[lane]:
            nativeAccepted_.graph.ids.aux[lane-count];
        result.pcmRevision=nativeAccepted_.pcmRevision;
        result.rosterRevision=nativeAccepted_.graph.roster.revision();
        return result;
    }
    // A real VST3 instance is prepared in LiveAudioEngine on CONTROL before
    // this call. ChannelId roster, actual processor lease and the one PCM
    // renderer commit as ONE accepted native revision. Previous sound/owner
    // survives plugin validation, routing or publication failure.
    NativeBusResult attachNativeInsert(
            std::uint64_t expectedEpoch,std::uint64_t expectedPcmRevision,
            std::uint64_t expectedRosterRevision,armix::mixer::ChannelId target,
            const juce::String& catalogId,
            armix::mixer::DynamicChannelFxLeaseBank::Lease processor,
            bool verifiedPreparedLiveInsert=false,bool explicitlyDisarmed=false) {
        using namespace armix::mixer;
        NativeBusResult out{};
        out.pcmRevision=nativeAccepted_.pcmRevision;
        out.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!channelIdPhysicalPcmActive()||!ready()||
           expectedEpoch!=epoch()||nativeAccepted_.deviceEpoch!=expectedEpoch||
           !nativeAccepted_.fxOwners||!processor||!processor->processor||
           expectedPcmRevision!=nativeAccepted_.pcmRevision||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision())
            return out;
        if(!verifiedPreparedLiveInsert) {
            out.error="NATIVE_INSERT_REQUIRES_PREPARED_INTERNAL_FX";return out;
        }
        const auto* current=nativeAccepted_.graph.roster.find(target);
        if(!current || current->role==ChannelRole::monitor) {
            out.error="NATIVE_INSERT_TARGET_UNAVAILABLE";return out;
        }
        if(processor->silenceBypass&&current->role!=ChannelRole::fxReturn){
            out.error="WET_RETURN_REQUIRES_FX_RETURN_CHANNEL";return out;
        }
        // PCM authority, not historical strip ordinal, owns every new FX.
        // An occupied external CH1 chain still needs a combined lease contract.
        if(nativeAccepted_.fxOwners->externalChannel()==target) {
            out.error="EXTERNAL_CH1_INSERT_CHAIN_ALREADY_OWNED";return out;
        }
        if(catalogId.isEmpty()||catalogId.getNumBytesAsUTF8()>256) {
            out.error="INVALID_VST3_CATALOG_ID";return out;
        }
        try {
            auto next=nativeAccepted_.graph.roster;
            // LiveDryRoutingLab also defines a legacy ChannelEdit; explicitly
            // select the ChannelId roster action, not the M4 routing type.
            armix::mixer::ChannelEdit add;
            add.kind=armix::mixer::ChannelEdit::Kind::addInsertReference;
            add.id=target;add.text=catalogId.toStdString();
            const std::array<armix::mixer::ChannelEdit,1> edits{add};
            if(!next.edit(expectedRosterRevision,edits).ok()) {
                out.error="NATIVE_INSERT_CAPACITY_REJECTED";return out;
            }
            // The native compressor is zero latency. Only prime a fresh,
            // unpublished lease; retain existing processors and their histories.
            const bool zeroLatencyDynamics=catalogId=="armix.builtin.channel-compressor.v1"
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
                ||catalogId=="armix.builtin.limiter.v1"
#endif
                ;
            if(zeroLatencyDynamics &&
               !nativeAccepted_.fxOwners->retainsEditor(processor))
                processor->primeZeroLatencyLiveInsertFade();
            DynamicChannelFxLeaseBank prepared;
            const auto fault=DynamicChannelFxLeaseBank::appendOwned(
                expectedEpoch,expectedPcmRevision+1,*nativeAccepted_.fxOwners,
                target,current->format,std::move(processor),prepared);
            if(fault!=DynamicChannelFxLeaseBank::Fault::none) {
                out.error="NATIVE_VST3_LEASE_PREPARE_REJECTED";return out;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(
                std::move(prepared));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;
            fx.graphRevision=expectedPcmRevision+1;
            const auto published=nativePublisher_.commit(
                next,nativeAccepted_.graph.request,expectedPcmRevision,
                expectedEpoch,epoch(),explicitlyDisarmed,std::move(fx),false,true,nullptr,nullptr,
                zeroLatencyDynamics&&!explicitlyDisarmed,{},0,{},false,false,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(expectedEpoch));
            if(!published.ok()) {
                out.error=published.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable?
                    (catalogId=="armix.builtin.limiter.v1"?"LIMITER_INSERT_REQUIRES_STABLE_LIVE_GRAPH":"COMPRESSOR_INSERT_REQUIRES_STABLE_LIVE_GRAPH"):"NATIVE_VST3_PCM_COMMIT_REJECTED";return out;
            }
            nativeAccepted_.graph.roster=std::move(next);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            nativeStructureLive_=true; // M4 Show cannot represent new inserts.
            nativeMeterEpoch_.store(0,std::memory_order_release);
            out.accepted=true;out.error="";
            out.pcmRevision=published.revision;
            out.rosterRevision=nativeAccepted_.graph.roster.revision();
            out.created=target;
            return out;
        } catch(...) {
            out.error="NATIVE_VST3_ADMISSION_FAILED";return out;
        }
    }
    // Explicit stopped conversion: capture accepted preset, prepare one
    // replacement lease and both WIREs, then publish once. No audio rebind.
    NativeBusResult convertNativeReverbReturn(std::uint64_t ep,std::uint64_t revision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId source,std::size_t slot,
            const juce::String& token,double rate,int frames,
            std::unique_ptr<juce::AudioProcessor>(*factory)(double,int,const void*,int),
            bool outputsDisarmed) {
        using namespace armix::mixer;
        NativeBusResult out;out.error="DMX_CONVERSION_REQUIRES_DISARMED_OUTPUTS";
        if(!outputsDisarmed||!channelIdPhysicalPcmActive()||!ready()||
           ep!=epoch()||nativeAccepted_.deviceEpoch!=ep||
           nativeAccepted_.pcmRevision!=revision||!nativeAccepted_.fxOwners||
           nativeAccepted_.graph.roster.revision()!=rosterRevision||!factory)return out;
        out.error="DMX_CONVERSION_STALE_OR_UNSUPPORTED_INSERT";
        const auto* old=nativeAccepted_.fxOwners->ownerForControl(source,slot);
        if(!old||!*old||(*old)->instanceId!=token||
           (*old)->catalogId!=armix::builtin_fx::VocalReverbProcessor::catalogIdentity)return out;
        try {
            juce::MemoryBlock bytes;
            if(!(*old)->tryCaptureState(bytes)||bytes.isEmpty()){
                out.error="DMX_CONVERSION_PRESET_PENDING";return out;
            }
            armix::builtin_fx::VocalReverbSettings settings;
            if(!armix::builtin_fx::VocalReverbProcessor::decodeState(bytes.getData(),
                static_cast<int>(bytes.getSize()),settings))return out;
            auto processor=factory(rate,frames,bytes.getData(),static_cast<int>(bytes.getSize()));
            if(!processor){out.error="DMX_CONVERSION_PREPARE_FAILED";return out;}
            auto replacement=std::make_shared<FxGraph::FxInstance>(std::move(processor),
                armix::builtin_fx::VocalReverbProcessor::wetReturnIdentity,
                "Reverb-Sis Return",Block::hardFrameLimit);
            replacement->bypassRequested.store((*old)->bypassRequested.load(std::memory_order_acquire)||
                nativeAccepted_.fxOwners->rackBypassed(source),std::memory_order_release);
            // Match the original calibrated wet multiplier (not its serial
            // dry attenuation/pan). Conversion deliberately restores dry unity.
            const float mix=settings.values[0],x=std::clamp(2.f*mix-1.f,0.f,1.f);
            const float gain=std::clamp(std::sin(1.5707963267948966f*mix)*
                (1.f+.5f*x*x*(3.f-2.f*x))/1.5f,0.f,1.f);
            DynamicChannelRoster roster;DynamicChannelFxLeaseBank prepared;ChannelId created{};
            if(!prepareNativeReverbReturnConversion(ep,revision,rosterRevision,
                nativeAccepted_.graph.roster,*nativeAccepted_.fxOwners,source,slot,token,
                std::move(replacement),gain,roster,prepared,created)){
                out.error="DMX_CONVERSION_REQUIRES_LAST_REVERB_DIRECT_MAIN_INPUT";return out;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(prepared));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=revision+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* p,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            const auto committed=nativePublisher_.commit(roster,nativeAccepted_.graph.request,
                revision,ep,epoch(),true,std::move(fx),false,false,nullptr,nullptr,false,{},0,{},false,false,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!committed.ok()){out.error="DMX_CONVERSION_PCM_REJECTED";return out;}
            nativeAccepted_.graph.roster=std::move(roster);nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=committed.revision;reapplyExternalOutputsSameEpoch();
            nativeStructureLive_=true;nativeMeterEpoch_.store(0,std::memory_order_release);
            out.accepted=true;out.error="";out.created=created;out.pcmRevision=committed.revision;
            out.rosterRevision=nativeAccepted_.graph.roster.revision();return out;
        }catch(...){out.error="DMX_CONVERSION_EXCEPTION";return out;}
    }
    NativeBusResult editNativeFxRack(std::uint64_t ep,std::uint64_t revision,
            std::uint64_t rosterRevision,armix::mixer::ChannelId source,std::size_t slot,
            const juce::String& token,armix::mixer::ChannelId target,std::size_t position,bool outputsDisarmed=false) {
        using namespace armix::mixer;
        NativeBusResult reply;reply.error="STALE_NATIVE_FX_RACK";
        if(!channelIdPhysicalPcmActive()||!ready()||ep!=epoch()||
           nativeAccepted_.deviceEpoch!=ep||nativeAccepted_.pcmRevision!=revision||
           !nativeAccepted_.fxOwners)return reply;
        try {
            DynamicChannelRoster roster;DynamicChannelFxLeaseBank prepared;
            if(!prepareNativeFxRackEdit(ep,revision,rosterRevision,
                   nativeAccepted_.graph.roster,*nativeAccepted_.fxOwners,source,
                   slot,token,target,position,roster,prepared)) {
                reply.error="NATIVE_FX_RACK_IDENTITY_OR_POSITION_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(prepared));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=revision+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* p,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            const bool continuousMove=target.value&&!outputsDisarmed;
            if(continuousMove){
                fx.rackJoin=source;
                if(target!=source)fx.rackMoveDestination=target;
            }
            const auto committed=nativePublisher_.commit(roster,nativeAccepted_.graph.request,
                revision,ep,epoch(),outputsDisarmed,std::move(fx),false,true,nullptr,nullptr,continuousMove,{},0,{},false,false,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!committed.ok()){
                reply.error=continuousMove?"FX move would change live latency or routing; current racks retained. Stop outputs to move."
                                          :"NATIVE_FX_RACK_PCM_COMMIT_REJECTED";
                return reply;
            }
            nativeAccepted_.graph.roster=std::move(roster);nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=committed.revision;
            reapplyExternalOutputsSameEpoch();nativeStructureLive_=true;
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";reply.pcmRevision=committed.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();return reply;
        }catch(...){reply.error="NATIVE_FX_RACK_PREPARE_FAILED";return reply;}
    }
    // Exact current owner + revision; new source set and dependency DAG
    // become visible in ONE native publication. No change to physical pins.
    NativeBusResult setNativeDuckerSources(const FxGraph::InstanceLease& held,
            armix::mixer::ChannelId target,std::size_t slot,const juce::String& token,
            const armix::builtin_fx::AutoDuckerProcessor::Settings& selection) {
        using namespace armix::mixer;
        NativeBusResult reply;reply.error="STALE_AUTO_DUCKER";
        if(!retainedNativeFxPower(held,target,slot,token).valid)return reply;
        const auto location=nativeAccepted_.fxOwners->findEditorLocation(held,token);
        if(!location||location.channel!=target||location.slot!=slot)return reply;
        auto* d=dynamic_cast<armix::builtin_fx::AutoDuckerProcessor*>(held->processor.get());
        if(!d||!selection.validSources()||!d->stateSnapshotQuiescent()){
            reply.error="AUTO_DUCKER_PENDING_OR_INVALID_SOURCES";return reply;
        }
        auto settings=d->acceptedSettings();
        const auto previous=settings;
        settings.sources=selection.sources;settings.count=selection.count;
        for(std::size_t i=0;i<settings.count;++i)
            if(settings.sources[i]==target.value||
               (!nativeAccepted_.graph.roster.find(ChannelId{settings.sources[i]})&&
                !std::binary_search(previous.sources.begin(),previous.sources.begin()+previous.count,settings.sources[i]))){
                reply.error="AUTO_DUCKER_SOURCE_UNAVAILABLE";return reply;
            }
        try{
            const auto ep=epoch(),revision=nativeAccepted_.pcmRevision;
            DynamicChannelFxLeaseBank staged;
            if(!DynamicChannelFxLeaseBank::stageDuckerSources(*nativeAccepted_.fxOwners,
                revision+1,target,slot,held,settings,staged))return reply;
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(staged));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan plan;
            plan.owner=owner;plan.context=owner.get();plan.deviceEpoch=ep;plan.graphRevision=revision+1;
            plan.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            plan.latency=+[](void* p,ChannelId id) noexcept{
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            plan.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            const auto result=nativePublisher_.commit(nativeAccepted_.graph.roster,
                nativeAccepted_.graph.request,revision,ep,epoch(),false,std::move(plan),false,true,
                nullptr,nullptr,true,{},0,{},false,false,false,RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!result.ok()){
                reply.error=result.graphError.fault==DynamicGraphFault::cycle?
                    "AUTO_DUCKER_ROUTING_CYCLE":
                    result.graphError.fault==DynamicGraphFault::sidechainLatency?
                    "AUTO_DUCKER_PDC_UNSUPPORTED":
                    result.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable?
                    "AUTO_DUCKER_REQUIRES_STABLE_LIVE_GRAPH":"AUTO_DUCKER_GRAPH_REJECTED";
                return reply;
            }
            d->acknowledgePublishedSources(settings);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=result.revision;
            reapplyExternalOutputsSameEpoch();nativeStructureLive_=true;
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";reply.pcmRevision=result.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        }catch(...){reply.error="AUTO_DUCKER_PREPARE_FAILED";}
        return reply;
    }
    bool isSerialInsertTarget(armix::mixer::ChannelId target) const noexcept {
        const auto* row=nativeAccepted_.graph.roster.find(target);
        return row&&row->role!=armix::mixer::ChannelRole::fxReturn&&
            row->role!=armix::mixer::ChannelRole::monitor;
    }
    bool rackFileTargetCurrent(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target) const noexcept {
        if(!channelIdPhysicalPcmActive()||!ready()||ep!=epoch()||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||!nativeAccepted_.fxOwners||
           nativeAccepted_.graph.roster.revision()!=roster||
           nativeAccepted_.fxOwners->externalChannel()==target)return false;
        const auto* row=nativeAccepted_.graph.roster.find(target);
        return row&&row->role!=armix::mixer::ChannelRole::monitor&&
            row->insertCatalogIds.size()==nativeAccepted_.fxOwners->insertCount(target);
    }
    struct LegacyPresetTarget final {
        std::uint64_t epoch=0,revision=0,roster=0;
        armix::mixer::ChannelId channel{};
        float gain=1.f,pan=0.f;
        bool mute=false;
    };
    std::optional<LegacyPresetTarget> legacyPresetTarget() const noexcept {
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision,roster=nativeAccepted_.graph.roster.revision();
        const auto id=nativeAccepted_.graph.ids.inputs[0];
        if(!rackFileTargetCurrent(ep,rev,roster,id))return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);
        if(!row||row->role!=armix::mixer::ChannelRole::input)return {};
        return LegacyPresetTarget{ep,rev,roster,id,row->faderLinear,row->pan,row->mute};
    }
    // CONTROL-only selection for receipt preparation; never touch another rack.
    template<class Visit>
    bool visitRackFileProcessors(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target,int slot,const juce::String& token,Visit&& visit) const {
        if(!rackFileTargetCurrent(ep,rev,roster,target))return false;
        const auto& owners=nativeAccepted_.fxOwners;
        const auto count=owners->insertCount(target);
        if(slot>=0&&(static_cast<std::size_t>(slot)>=count||token.isEmpty()))return false;
        for(std::size_t i=0;i<count;++i){
            if(slot>=0&&i!=static_cast<std::size_t>(slot))continue;
            const auto* owner=owners->ownerForControl(target,i);
            if(!owner||!*owner||!(*owner)->processor||
               (slot>=0&&(*owner)->instanceId!=token))return false;
            visit((*owner)->processor.get());
        }
        return true;
    }
    bool rackSupportsLiveSnapshot(armix::mixer::ChannelId target,int slot,
                                  bool explicitPortable=false) const noexcept {
        const auto& owners=nativeAccepted_.fxOwners;
        if(!owners)return false;
        const auto count=owners->insertCount(target);
        if(slot>=0&&static_cast<std::size_t>(slot)>=count)return false;
        for(std::size_t i=0;i<count;++i){
            if(slot>=0&&i!=static_cast<std::size_t>(slot))continue;
            const auto* owner=owners->ownerForControl(target,i);
            if(!owner||!*owner||!supportsSessionLiveCapture(**owner,explicitPortable))return false;
        }
        return true;
    }
    juce::String captureRackFile(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId target,int slot,const juce::String& token,
            armix::storage::FxRackFile& result,bool live,bool explicitPortable=false) {
        if(!rackFileTargetCurrent(ep,rev,roster,target))return "FX rack changed or unsupported";
        try {
            auto owners=nativeAccepted_.fxOwners;
            const auto count=owners->insertCount(target);
            if(slot>=0&&(static_cast<std::size_t>(slot)>=count||token.isEmpty()))
                return "FX slot unavailable";
            std::optional<armix::rt::RealtimeRenderPermit> permit;
            if(!live){
                for(int i=0;i<50;++i){
                    permit.emplace(rendering_);
                    if(*permit)break;
                    juce::Thread::sleep(1);
                }
                if(!*permit)return "Audio callback busy; retry FX rack";
            }
            armix::storage::FxRackFile staged;
            staged.single=slot>=0;staged.rackBypassed=owners->rackBypassed(target);
            for(std::size_t i=0;i<count;++i){
                if(slot>=0&&i!=static_cast<std::size_t>(slot))continue;
                const auto* owner=owners->ownerForControl(target,i);
                if(!owner||!*owner||(slot>=0&&(*owner)->instanceId!=token))
                    return "FX instance changed";
                armix::storage::FxState fx;
                fx.catalogId=(*owner)->catalogId;fx.name=(*owner)->name;
                fx.bypass=(*owner)->bypassRequested.load(std::memory_order_acquire);
                const bool captured=live?captureAcceptedLiveFxState(**owner,fx.binary,explicitPortable):
                    (*owner)->tryCaptureState(fx.binary);
                if(!captured||((*owner)->nativeControl&&fx.binary.getSize()==0))
                    return "FX state unavailable; wait for pending edits and retry";
                staged.effects.push_back(std::move(fx));
            }
            if(!rackFileTargetCurrent(ep,rev,roster,target)||nativeAccepted_.fxOwners!=owners)
                return "FX rack changed during capture";
            result=std::move(staged);return {};
        }catch(...){return "FX rack capture failed";}
    }
    // One native graph publication; live edits must preserve topology/PDC.
    // Removed instances retire after the old callback lease is gone.
    NativeBusResult replaceRackFile(std::uint64_t ep,std::uint64_t rev,std::uint64_t rosterRev,
            armix::mixer::ChannelId target,std::vector<FxGraph::InstanceLease> fresh,
            bool append,bool rackBypassed,int removeSlot,const juce::String& token,
            bool outputsDisarmed,const armix::mixer::LegacyPresetMix* presetMix=nullptr,
            const armix::mixer::NativeTrackMix* trackMix=nullptr) {
        using namespace armix::mixer;
        NativeBusResult reply;reply.error="FX_RACK_STALE_OR_OUTPUT_ARMED";
        if(presetMix&&(append||removeSlot>=0||target!=nativeAccepted_.graph.ids.inputs[0]))return reply;
        if(trackMix&&(presetMix||append||removeSlot>=0))return reply;
        if((presetMix&&!outputsDisarmed)||!rackFileTargetCurrent(ep,rev,rosterRev,target))return reply;
        try{
            const auto& prior=*nativeAccepted_.fxOwners;
            if(append||removeSlot>=0){
                const auto count=prior.insertCount(target);
                if(removeSlot>=0&&(static_cast<std::size_t>(removeSlot)>=count||
                    !fresh.empty()||append))return reply;
                std::vector<FxGraph::InstanceLease> retained;
                for(std::size_t i=0;i<count;++i){
                    const auto* lease=prior.ownerForControl(target,i);
                    if(!lease||!*lease)return reply;
                    if(removeSlot>=0&&i==static_cast<std::size_t>(removeSlot)){
                        if((*lease)->instanceId!=token)return reply;
                        continue;
                    }
                    retained.push_back(*lease);
                }
                retained.insert(retained.end(),fresh.begin(),fresh.end());
                fresh=std::move(retained);rackBypassed=prior.rackBypassed(target);
            }
            DynamicChannelRoster roster;DynamicChannelFxLeaseBank prepared;
            if(!prepareNativeFxRackReplacement(ep,rev,rosterRev,nativeAccepted_.graph.roster,
                 prior,target,std::move(fresh),rackBypassed,roster,prepared,presetMix,trackMix)){
                reply.error="FX_RACK_PREPARE_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(prepared));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=rev+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* p,ChannelId id) noexcept{
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            const bool live=!outputsDisarmed;
            if(live)fx.rackJoin=target;
            const auto committed=nativePublisher_.commit(roster,nativeAccepted_.graph.request,
                rev,ep,epoch(),outputsDisarmed,std::move(fx),false,live,nullptr,nullptr,live,{},0,{},false,false,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!committed.ok()){
                reply.error=live?"FX rack cannot preserve live routing or latency; current rack retained. Retry with outputs stopped."
                                :"FX_RACK_PCM_COMMIT_REJECTED";
                return reply;
            }
            nativeAccepted_.graph.roster=std::move(roster);nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=committed.revision;
            reapplyExternalOutputsSameEpoch();nativeStructureLive_=true;
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";reply.pcmRevision=committed.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();return reply;
        }catch(...){reply.error="FX_RACK_PREPARE_FAILED";return reply;}
    }
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
    // CONTROL: only a genuinely different PDC reaches this graph path.
    // Same-PDC recovery stays within its existing processor/PCM owner.
    bool serviceRuntimeLatencyReplacement(bool outputsDisarmed) {
        using namespace armix::mixer;
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision,roster=nativeAccepted_.graph.roster.revision();
        if(!channelIdPhysicalPcmActive()||!ready()||!nativeAccepted_.fxOwners)return false;
        if(!outputsDisarmed&&!nativePublisher_.canRetimeLatency(ep,rev))return false;
        for(const auto& row:nativeAccepted_.graph.roster.channels()){
            if(!rackFileTargetCurrent(ep,rev,roster,row.id))continue;
            const auto count=nativeAccepted_.fxOwners->insertCount(row.id);
            for(std::size_t slot=0;slot<count;++slot){
                const auto* current=nativeAccepted_.fxOwners->ownerForControl(row.id,slot);
                if(!current||!*current)continue;
                auto old=*current;
                auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(old->processor.get());
                if(!proxy||!proxy->latencyReplacementRequired())continue;
                try {
                    auto replacement=proxy->takeLatencyReplacement();
                    if(!replacement)continue;
                    auto* recovery=replacement.get();
                    auto lease=std::make_shared<FxGraph::FxInstance>(std::move(replacement),
                        old->catalogId,old->name,Block::hardFrameLimit,old->instanceId);
                    lease->bypassRequested.store(old->bypassRequested.load(std::memory_order_acquire),std::memory_order_release);
                    DynamicChannelFxLeaseBank bank;
                    if(DynamicChannelFxLeaseBank::replacePreparedOwner(ep,rev+1,*nativeAccepted_.fxOwners,
                        row.id,slot,old,std::move(lease),bank)!=DynamicChannelFxLeaseBank::Fault::none)return false;
                    auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
                    owner->bindGlobalRackOverride(&globalFxBypassed_);
                    DynamicNativeSessionPublisher::FxPlan fx;
                    fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=rev+1;
                    fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
                    fx.latency=+[](void* p,ChannelId id) noexcept{
                        return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
                    };
                    fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                        static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
                    };
                    const auto committed=nativePublisher_.commit(nativeAccepted_.graph.roster,nativeAccepted_.graph.request,
                        rev,ep,epoch(),outputsDisarmed,std::move(fx),false,!outputsDisarmed,nullptr,nullptr,
                        !outputsDisarmed,{},0,{},false,false,false,
                        RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep),
                        outputsDisarmed?std::function<void(int)>{}:
                            std::function<void(int)>{[recovery](int frames){recovery->prepareRecoveryRetimeHold(frames);}});
                    if(!committed.ok())return false;
                    nativeAccepted_.fxOwners=std::move(owner);nativeAccepted_.pcmRevision=committed.revision;
                    reapplyExternalOutputsSameEpoch();nativeStructureLive_=true;
                    nativeMeterEpoch_.store(0,std::memory_order_release);
                    return true; // one canonical publication per control tick
                }catch(...){return false;}
            }
        }
        return false;
    }
#endif
    // CONTROL only: the accepted ChannelId bank may survive hardware loss
    // while the live editor/PCM admission correctly goes unavailable.
    bool retainsFxControlReceipt(const FxGraph::InstanceLease& owner) const noexcept {
        return owner&&((nativeAccepted_.fxOwners&&nativeAccepted_.fxOwners->retainsEditor(owner))||
                       retainsFxEditor(epoch(),owner));
    }
    bool retainsFxEditor(std::uint64_t ep,const FxGraph::InstanceLease& owner) const noexcept {
        if(!owner||ep!=epoch()||!ready())return false;
        if(channelIdPhysicalPcmActive())return nativeAccepted_.fxOwners&&
            nativeAccepted_.fxOwners->retainsEditor(owner);
        const auto* prepared=publisher_.controlPrepared(ep,revision());
        if(prepared)for(int lane=0;lane<fxSlots;++lane)
            for(int slot=0;slot<prepared->insertsOn(lane);++slot)
                if(prepared->insertInstanceId(lane,slot)==owner->instanceId)return true;
        return false;
    }
    // The editor may outlive an FX rack MOVE/revision. Resolve the actual
    // CURRENT accepted owner, rather than using epoch/revision frozen when
    // its window opened. A replaced/retired processor is NEVER controlled.
    RetainedFxPowerState retainedNativeFxPower(
            const FxGraph::InstanceLease& held,armix::mixer::ChannelId id,
            std::size_t slot,const juce::String& token) const noexcept {
        RetainedFxPowerState out{};
        if(!held || !id.value || token.isEmpty() ||
           !channelIdPhysicalPcmActive() || !nativeAccepted_.fxOwners ||
           nativeAccepted_.deviceEpoch!=epoch() || !ready())return out;
        // MOVE may change slot or ChannelId while the same editor HWND and
        // DSP processor remain alive. An old ordinal is NOT a new identity.
        if(slot>=maxFxPerLane)return out;
        const auto current=nativeAccepted_.fxOwners->findEditorLocation(held,token);
        if(!current)return out;
        out.valid=true;
        out.slotBypassed=held->bypassRequested.load(std::memory_order_acquire);
        out.rackBypassed=nativeAccepted_.fxOwners->rackBypassed(current.channel);
        out.globalBypassed=globalFxBypassed();
        return out;
    }
    bool bypassRetainedNativeFx(
            const FxGraph::InstanceLease& held,armix::mixer::ChannelId id,
            std::size_t slot,const juce::String& token,bool bypass) noexcept {
        if(!retainedNativeFxPower(held,id,slot,token).valid)return false;
        const auto current=nativeAccepted_.fxOwners->findEditorLocation(held,token);
        if(!current)return false; // deleted/replaced HWND must never control a new FX
        return nativeAccepted_.setFxBypass(nativePublisher_,epoch(),
                 nativeAccepted_.pcmRevision,current.channel,current.slot,token,bypass);
    }
    RetainedFxPowerState retainedRoutedFxPower(
            const FxGraph::InstanceLease& held,int lane,int slot,
            const juce::String& token) const noexcept {
        RetainedFxPowerState out{};
        if(!held || token.isEmpty() || !ready() ||
           channelIdPhysicalPcmActive() || !hasExplicitRoute() ||
           lane<0 || lane>=fxSlots || slot<0 || slot>=maxFxPerLane)
            return out;
        const auto ep=epoch(),rev=revision();
        const auto* current=publisher_.controlPrepared(ep,rev);
        if(!current || held->instanceId!=token)return out;
        // The accepted M4 graph may also move an FX to another lane/slot.
        // Only the SAME retained processor can remain a valid editor owner.
        for(int liveLane=0;liveLane<fxSlots;++liveLane)
            for(int liveSlot=0;liveSlot<current->insertsOn(liveLane);++liveSlot)
                if(current->leaseInsert(liveLane,liveSlot,token)==held) {
                    out.valid=true;
                    out.slotBypassed=held->bypassRequested.load(std::memory_order_acquire);
                    out.rackBypassed=current->rackBypassed(liveLane);
                    out.globalBypassed=globalFxBypassed();
                    return out;
                }
        return out;
    }
    bool bypassRetainedRoutedFx(
            const FxGraph::InstanceLease& held,int lane,int slot,
            const juce::String& token,bool bypass) noexcept {
        if(!retainedRoutedFxPower(held,lane,slot,token).valid)return false;
        const auto ep=epoch(),rev=revision();
        const auto* current=publisher_.controlPrepared(ep,rev);
        if(!current)return false;
        for(int liveLane=0;liveLane<fxSlots;++liveLane)
            for(int liveSlot=0;liveSlot<current->insertsOn(liveLane);++liveSlot)
                if(current->leaseInsert(liveLane,liveSlot,token)==held)
                    return setFxBypass(liveLane,liveSlot,ep,rev,token,bypass);
        return false;
    }
    bool bypassNativeInsert(std::uint64_t epochAtEdit,std::uint64_t pcmRevision,
            armix::mixer::ChannelId target,std::size_t slot,
            const juce::String& token,bool bypass) noexcept {
        return nativeAccepted_.setFxBypass(nativePublisher_,epochAtEdit,
            pcmRevision,target,slot,token,bypass);
    }
    // Native music onset analysis has no secondary audio callback. A source
    // selector is admitted only against the ACTIVE epoch/revision graph.
    bool selectMusicTempoSource(std::uint64_t ep,std::uint64_t rev,
             armix::mixer::ChannelId source,double sampleRate) noexcept {
        if(!channelIdPhysicalPcmActive()||ep!=epoch()||
           rev!=nativeAccepted_.pcmRevision)return false;
        return nativePublisher_.setMusicTempoSource(ep,rev,source,sampleRate);
    }
    armix::mixer::NativeMusicTempoMonitor::State pollMusicTempo() noexcept {
        const auto ep=channelIdPhysicalPcmActive()?epoch():0;
        return nativePublisher_.pollMusicTempo(ep,nativeAccepted_.pcmRevision);
    }
    // CONTROL traversal of the *published* insert owners. No audio-thread
    // graph search or raw unmanaged pointers survive this synchronous call.
    bool hasRuntimeFxFault() const noexcept {
        if(nativeAccepted_.fxOwners)
            for(const auto& channel:nativeAccepted_.graph.roster.channels()) {
                const auto count=nativeAccepted_.fxOwners->insertCount(channel.id);
                for(std::size_t slot=0;slot<count;++slot) {
                    const auto* owner=nativeAccepted_.fxOwners->ownerForControl(channel.id,slot);
                    if(owner&&*owner&&(*owner)->processFaulted())return true;
                }
            }
        const auto* graph=publisher_.controlPrepared(epoch(),revision());
        return graph&&graph->hasRuntimeFxFault();
    }
    template<class Callback>
    void forEachNativeProcessor(Callback&& visit,bool includeRetained=false) const {
        // The ordinary live projection stays live-only. Recovery supervision
        // may also visit the exact accepted retained bank, never a stale
        // candidate or a separate renderer.
        if((!channelIdPhysicalPcmActive()&&!(includeRetained&&hasRetainedNativeSession()))||
           !nativeAccepted_.fxOwners)return;
        for(const auto& ch:nativeAccepted_.graph.roster.channels()) {
            const auto count=nativeAccepted_.fxOwners->insertCount(ch.id);
            for(std::size_t slot=0;slot<count;++slot) {
                const auto* owner=nativeAccepted_.fxOwners->ownerForControl(ch.id,slot);
                if(owner && *owner && (*owner)->processor)
                    visit(ch.id,(*owner)->processor.get());
            }
        }
    }
    bool nativeChannelIsOriginalCh1(armix::mixer::ChannelId target) const noexcept {
        return nativeAccepted_.fxOwners &&
               nativeAccepted_.fxOwners->externalChannel()==target &&
               target==nativeAccepted_.graph.ids.inputs[0];
    }
    // Off-RT diagnostic only: do not infer the active external vendor Graph
    // from the latest graphOwned_ pointer, which can differ during a staged
    // FX handoff. Read the strong, accepted PCM lease under CONTROL instead.
    const armix::mixer::DynamicChannelFxLeaseBank::ExternalLease*
        acceptedOriginalCh1ExternalLeaseForControl() const noexcept
    {
        if (!channelIdPhysicalPcmActive() || !nativeAccepted_.fxOwners)
            return nullptr;
        const auto* lease =
            nativeAccepted_.fxOwners->externalLeaseForControl();
        return lease != nullptr &&
            lease->id == nativeAccepted_.graph.ids.inputs[0]
                ? lease : nullptr;
    }
    // Single global A/B override for M4 and the authoritative ChannelId PCM
    // graph. Never rewrite saved rack/slot bypass flags or rebuild processors.
    // A physical ACK requires an accepted CURRENT epoch/revision.
    bool setGlobalFxBypassed(std::uint64_t expectedEpoch,
                             std::uint64_t expectedRevision,bool bypass) noexcept {
        if(!ready() || expectedEpoch!=epoch() || !expectedRevision)return false;
        if(channelIdPhysicalPcmActive()) {
            if(!nativeAccepted_.fxOwners ||
               nativeAccepted_.deviceEpoch!=expectedEpoch ||
               nativeAccepted_.pcmRevision!=expectedRevision)return false;
        } else {
            if(!hasExplicitRoute() || expectedRevision!=revision() ||
               !publisher_.controlPrepared(expectedEpoch,expectedRevision))return false;
        }
        globalFxBypassed_.store(bypass,std::memory_order_release);
        return true;
    }
    // Pointer is assigned to the original CH1 Graph on CONTROL before
    // publication. Lab lifetime exceeds every accepted audio callback lease.
    const std::atomic<bool>* globalFxBypassFlag() const noexcept {
        return &globalFxBypassed_;
    }
    bool globalFxBypassed() const noexcept {
        return globalFxBypassed_.load(std::memory_order_acquire);
    }
    bool bypassNativePowerGroup(std::uint64_t epochAtEdit,std::uint64_t pcmRevision,
            std::span<const armix::mixer::NativeFxBypassTarget> targets,bool bypass) noexcept {
        return nativeAccepted_.matches(nativePublisher_,epochAtEdit,pcmRevision)&&
               nativeAccepted_.fxOwners->setPowerGroup(epochAtEdit,pcmRevision,targets,bypass);
    }
    bool bypassNativeRack(std::uint64_t epochAtEdit,std::uint64_t pcmRevision,
                          armix::mixer::ChannelId target,bool bypass) noexcept {
        return nativeAccepted_.setFxRackBypass(nativePublisher_,epochAtEdit,
                                                pcmRevision,target,bypass);
    }
    armix::mixer::DynamicChannelFxLeaseBank::Lease leaseNativeInsertEditor(
            std::uint64_t epochAtEdit,std::uint64_t pcmRevision,
            armix::mixer::ChannelId target,std::size_t slot,
            const juce::String& token) const noexcept {
        return nativeAccepted_.leaseFxEditor(nativePublisher_,epochAtEdit,
            pcmRevision,target,slot,token);
    }

    // PFL owns neither a WIRE nor a second render. Both a four-pin physical
    // MAIN/MONITOR pair and a two-pin split (logical MAIN to Windows) have
    // a distinct physical MONITOR sink. Require callback-observed mapping.
    std::uint64_t nativePflRoute(std::uint64_t ep,std::uint64_t rev,bool physicalAllowed=true,
                                 std::uint64_t secondaryTicket=0) const noexcept {
        if(!ready()||!channelIdPhysicalPcmActive()||
           !nativeAccepted_.matches(nativePublisher_,ep,rev))return 0;
        const auto p=nativeHardware_.load(std::memory_order_acquire);
        // MAIN strip's MON selector is the separate Windows endpoint.
        // In split mode that endpoint owns MAIN instead: keep PFL physical.
        if(const auto secondary=armix::mixer::NativePflMonitor::secondaryRoute(
               secondaryTicket,nativeAccepted_.hardware.secondaryMain()))
            return secondary;
        if(!physicalAllowed||!privateMonitorObserved()||
           !nativePublisher_.pflAvailable(ep,rev))return 0;
        const int ml=nativePin(p,2),mr=nativePin(p,3),l=nativePin(p,0),r=nativePin(p,1);
        const bool split=nativeAccepted_.hardware.secondaryMain()&&l<0&&r<0;
        const bool separate=l>=0&&r>=0&&l!=r&&ml!=l&&ml!=r&&mr!=l&&mr!=r;
        return ml>=0&&mr>=0&&ml!=mr&&(split||separate)&&nativeFrames(p)>0&&
            nativeFrames(p)<=armix::mixer::DynamicPflCapture::capacity?privateMonitorKey(p):0;
    }
    void revokePfl() noexcept {nativePublisher_.revokePfl();}
    bool selectPfl(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId id,bool enable) noexcept {
        if(!ready()||!channelIdPhysicalPcmActive()||!nativeAccepted_.matches(nativePublisher_,ep,rev)||
           !nativePublisher_.pflEligible(ep,rev,id))return false;
        const auto state=nativePublisher_.pflState(ep,rev,0);
        // A delayed OFF for one strip cannot cancel another strip's cue.
        if(!enable&&state.requested!=id)return true;
        return nativePublisher_.selectPfl(ep,rev,0,enable?id:armix::mixer::ChannelId{});
    }
    juce::var nativePflSnapshot(bool outputAllowed,std::uint64_t secondaryTicket=0) const {
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        if(!ready()||!channelIdPhysicalPcmActive()||!nativeAccepted_.matches(nativePublisher_,ep,rev)||
           !nativePublisher_.pflSelectable(ep,rev))return {};
        const auto route=nativePflRoute(ep,rev,outputAllowed,secondaryTicket);
        auto out=std::make_unique<juce::DynamicObject>();
        const auto state=nativePublisher_.pflState(ep,rev,route);
        const auto id=[](std::uint64_t v){return v?juce::String(std::to_string(v)):juce::String{};};
        out->setProperty("deviceEpoch",id(ep));out->setProperty("graphRevision",id(rev));
        out->setProperty("requested",id(state.requested.value));
        out->setProperty("applied",id(state.applied.value));
        out->setProperty("settled",state.settled);
        juce::Array<juce::var> eligible;
        for(const auto& row:nativeAccepted_.graph.roster.channels())
            if(nativePublisher_.pflEligible(ep,rev,row.id))eligible.add(id(row.id.value));
        out->setProperty("eligible",juce::var(eligible));
        out->setProperty("available",route!=0);
        out->setProperty("selectable",true);
        return juce::var(out.release());
    }
    NativeBusResult editNativeBus(std::uint64_t expectedEpoch,
                  std::uint64_t expectedPcmRevision,
                  std::uint64_t expectedRosterRevision,
                  armix::mixer::ChannelRole role,
                  std::span<const armix::mixer::ChannelId> selection,
                  const std::string& name,float sendGain,
                  armix::mixer::ChannelId remove={},
                  bool outputsDisarmed=false,
                  const std::function<bool()>& beforePublish={},bool connectMain=true,
                  armix::mixer::DynamicChannelFxLeaseBank::Lease wetReturn={},bool dormantAddition=false,
                  const std::function<bool()>& stillValid={},bool dormantRemoval=false,int liveFadeFrames=0,
                   armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous) {
        using namespace armix::mixer;
        NativeBusResult reply{};
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!channelIdPhysicalPcmActive() || !ready() ||
           expectedEpoch!=epoch() || nativeAccepted_.deviceEpoch!=expectedEpoch ||
           !nativeAccepted_.fxOwners ||
           expectedPcmRevision!=nativeAccepted_.pcmRevision ||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision())
            return reply;
        if(dormantAddition&&(remove.value||role!=ChannelRole::group||!selection.empty()||wetReturn)){
            reply.error="INVALID_DORMANT_BUS_ADDITION";return reply;
        }
        if(dormantRemoval&&(!remove.value||dormantAddition||role!=ChannelRole::group||!selection.empty()||wetReturn)){
            reply.error="INVALID_DORMANT_BUS_REMOVAL";return reply;
        }
        const bool liveRemoval=liveFadeFrames>0;
        if(liveRemoval&&(!remove.value||outputsDisarmed||dormantAddition||dormantRemoval||
            !selection.empty()||wetReturn||!stillValid||
            (role!=ChannelRole::group&&role!=ChannelRole::fxReturn))){
            reply.error="INVALID_LIVE_BUS_REMOVAL";return reply;
        }
        if(!outputsDisarmed&&!dormantAddition&&!dormantRemoval&&!liveRemoval) {
            reply.error="OUTPUT_MUST_BE_DISARMED";return reply;
        }
        // Require a prepared, independently owned wet-only processor.
        // Roster, insert reference and processor lease publish together.
        // An empty return must never route a second copy of dry PCM.
        if(!remove.value && role==ChannelRole::fxReturn &&
           (!wetReturn||!wetReturn->processor||!wetReturn->silenceBypass||
            wetReturn->catalogId!=armix::builtin_fx::VocalReverbProcessor::wetReturnIdentity||
            !selection.empty()||!connectMain)) {
            reply.error="FX_RETURN_REQUIRES_NATIVE_VST3_OWNER";return reply;
        }
        // Original AUX lanes become ordinary native ChannelId FX returns
        // after accepted graph admission. Their immutable processor owner
        // must be released with the channel, never left orphaned in the bank.
        try {
            auto next=nativeAccepted_.graph.roster; // CONTROL only
            ChannelEditResult changed;
            if(remove.value) {
                changed=next.removeBusAndRestoreSources(
                    expectedRosterRevision,remove);
            } else if(role==ChannelRole::fxReturn) {
                changed=next.createReverbReturn(expectedRosterRevision,name);
            } else if(selection.empty()) {
                changed=next.createStandaloneBus(
                    expectedRosterRevision,name,role,connectMain);
            } else {
                changed=next.createBusForSelected(
                    expectedRosterRevision,selection,name,role,sendGain);
            }
            if(!changed.ok()) {
                reply.error="INVALID_NATIVE_BUS_EDIT";return reply;
            }
            // The bank is a revision-bound immutable map of actual VST3
            // owners. Reuse every current instance incl. original CH1
            // without duplicating, releasing or instantiating a processor.
            DynamicChannelFxLeaseBank bank;
            const auto leaseFault=remove.value?
                DynamicChannelFxLeaseBank::reuseWithoutChannel(
                    expectedEpoch,expectedPcmRevision+1,
                    *nativeAccepted_.fxOwners,remove,bank):
                role==ChannelRole::fxReturn?
                DynamicChannelFxLeaseBank::appendOwned(
                    expectedEpoch,expectedPcmRevision+1,*nativeAccepted_.fxOwners,
                    changed.createdIds.front(),ProcessingFormat::stereo,std::move(wetReturn),bank):
                DynamicChannelFxLeaseBank::reuseRevision(
                    expectedEpoch,expectedPcmRevision+1,
                    *nativeAccepted_.fxOwners,bank);
            if(leaseFault!=DynamicChannelFxLeaseBank::Fault::none) {
                reply.error="NATIVE_FX_LEASE_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(
                std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;
            fx.graphRevision=expectedPcmRevision+1;
            // Keep old PCM running throughout candidate validation/FX lease
            // reuse, and briefly gate hardware only at native publication.
            const auto published=nativePublisher_.commit(
                next,nativeAccepted_.graph.request,expectedPcmRevision,
                expectedEpoch,epoch(),outputsDisarmed,std::move(fx),false,false,nullptr,nullptr,
                false,(dormantRemoval||liveRemoval)?remove:ChannelId{},liveFadeFrames,stillValid,dormantAddition||dormantRemoval,false,false,retirementMode,beforePublish,sameEpochExternalCount(expectedEpoch));
            if(!published.ok()) {
                reply.error=published.fault==DynamicNativeSessionPublisher::Fault::retirementPending?"NATIVE_CHANNEL_RETIREMENT_PENDING":
                    published.fault==DynamicNativeSessionPublisher::Fault::retirementCancelled?"NATIVE_CHANNEL_RETIREMENT_CANCELLED":
                    published.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable?
                    (dormantRemoval?"SILENT_REMOVE_CONTINUITY_NOT_VERIFIED":liveRemoval?"ACTIVE_REMOVE_CONTINUITY_NOT_VERIFIED":dormantAddition?"SILENT_BUS_CONTINUITY_NOT_VERIFIED":"NATIVE_PCM_COMMIT_REJECTED"):
                    published.fault==DynamicNativeSessionPublisher::Fault::retirementTimeout?"DELETE_FADE_NOT_CONFIRMED_RETRY_MUTED":
                    dormantAddition?"SILENT_BUS_CONTINUITY_NOT_VERIFIED":"NATIVE_PCM_COMMIT_REJECTED";return reply;
            }
            nativeAccepted_.graph.roster=std::move(next);
            if(remove.value)
                nativeAccepted_.graph.ids.forgetRetiredStrips(nativeAccepted_.graph.roster);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            // From now on original fixed M4 cannot express the extra BUS.
            // The native publisher remains the authoritative PCM, and a
            // failed scalar mirror MUST fault silent rather than reselect
            // an incompatible legacy route.
            // Deletion of an original AUX changes the fixed M4 roster even
            // when the resulting graph is smaller. Never demote the sole
            // ChannelId PCM renderer back to stale ordinal/M4 routing.
            nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            reply.pcmRevision=published.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
            if(!changed.createdIds.empty())reply.created=changed.createdIds[0];
            return reply;
        } catch(...) {
            reply.error="NATIVE_BUS_PREPARE_FAILED";return reply;
        }
    }

    // User-facing M/ST toggle after ChannelId takes over. This changes
    // processing width and pan semantics, NOT physical source pins, OUT
    // routing or the operator's MONITOR state. Reuse vendor leases and
    // publish the complete accepted PCM DAG atomically from CONTROL.
    NativeBusResult editNativeProcessingFormat(
            std::uint64_t expectedEpoch,std::uint64_t expectedPcmRevision,
            std::uint64_t expectedRosterRevision,armix::mixer::ChannelId channel,
            armix::mixer::ProcessingFormat format,bool outputsDisarmed=false,
            const std::function<bool()>& beforePublish={}) {
        using namespace armix::mixer;
        NativeBusResult reply{};
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!outputsDisarmed){
            reply.error="PROCESSING_FORMAT_REQUIRES_PUBLICATION_GATE";return reply;
        }
        if(!channelIdPhysicalPcmActive()||!ready()||
           expectedEpoch!=epoch()||nativeAccepted_.deviceEpoch!=expectedEpoch||
           !nativeAccepted_.fxOwners||
           expectedPcmRevision!=nativeAccepted_.pcmRevision||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision()) {
            reply.error="STALE_NATIVE_PROCESSING_GRAPH";return reply;
        }
        const auto* current=nativeAccepted_.graph.roster.find(channel);
        if(!current || current->role!=ChannelRole::input ||
           (format!=ProcessingFormat::mono && format!=ProcessingFormat::stereo) ||
           current->format==format) {
            reply.error="INVALID_NATIVE_PROCESSING_FORMAT";return reply;
        }
        // CH1 may have an externally leased vendor graph. Its width needs
        // an explicit combined VST contract; do not reassign that owner here.
        if(nativeAccepted_.fxOwners->externalChannel()==channel) {
            reply.error="EXTERNAL_VST_LAYOUT_NOT_ADMITTED";return reply;
        }
        try {
            auto roster=nativeAccepted_.graph.roster;
            // LiveDryRoutingLab has an unrelated legacy M4 ChannelEdit.
            // Select the ChannelId roster's native edit ABI explicitly.
            armix::mixer::ChannelEdit edit;
            edit.kind=armix::mixer::ChannelEdit::Kind::setFormat;
            edit.id=channel;
            edit.format=format;
            const std::array<armix::mixer::ChannelEdit,1> edits{edit};
            if(!roster.edit(expectedRosterRevision,edits).ok()) {
                reply.error="NATIVE_PROCESSING_ROSTER_REJECTED";return reply;
            }
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseWithProcessingFormat(
                   expectedEpoch,expectedPcmRevision+1,
                   *nativeAccepted_.fxOwners,channel,format,bank)!=
               DynamicChannelFxLeaseBank::Fault::none) {
                reply.error="NATIVE_PROCESSING_FX_REBIND_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(
                std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;
            fx.graphRevision=expectedPcmRevision+1;
            const auto published=nativePublisher_.commit(
                roster,nativeAccepted_.graph.request,expectedPcmRevision,
                expectedEpoch,epoch(),true,std::move(fx),false,false,nullptr,nullptr,
                false,{},0,{},false,false,false,RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(expectedEpoch));
            if(!published.ok()) {
                reply.error="NATIVE_PROCESSING_PCM_COMMIT_REJECTED";return reply;
            }
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            nativeStructureLive_=true; // never restore stale M4 width
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";
            reply.pcmRevision=published.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
            return reply;
        } catch(...) {
            reply.error="NATIVE_PROCESSING_PREPARE_FAILED";return reply;
        }
    }

    // CONTROL-only logical source identity, independent of ASIO pins.
    // Never infer that yesterday's ChannelId is still the attached deck
    // after OPEN mixer / graph reload in the SAME hardware epoch.
    armix::mixer::ChannelId nativePlayerSource(std::uint64_t deckId=1) const noexcept {
        if(!channelIdPhysicalPcmActive())return {};
        for(const auto& p:nativeAccepted_.graph.request.sources)
            if(p.kind==armix::mixer::DynamicSourceKind::playerDeck &&
               p.deckId==deckId &&
               nativeAccepted_.graph.roster.find(p.id))
                return p.id;
        return {};
    }

    juce::String verifiedNativeMediaChannelName(std::uint64_t deck,armix::mixer::ChannelId id,
                                                std::uint64_t ep,std::uint64_t rev) const {
        const auto current=nativeAccepted_.pcmRevision;
        if(!id.value||current<rev||!nativeTopologyMatches(ep,current)||
           renderedNativeRevision()!=current||nativePlayerSource(deck)!=id)return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);
        return row?juce::String(row->name):juce::String{};
    }

    struct ApplicationRestoreLease {std::uint64_t epoch{},revision{},roster{};};
    std::optional<ApplicationRestoreLease> applicationRestoreLease(armix::mixer::ChannelId id) const noexcept {
        using namespace armix::mixer;
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        if(!nativeTopologyMatches(ep,rev)||logicalInputs_.assignedPort(id.value))return {};
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=ChannelRole::input)return {};
        if(std::any_of(waitingAsioInputs_.begin(),waitingAsioInputs_.end(),[id](const auto& p){return p.id==id;}))return {};
        for(const auto& p:nativeAccepted_.graph.request.sources){
            const bool application=p.kind==DynamicSourceKind::playerDeck&&p.deckId==applicationPcmSourceId;
            const bool parked=p.kind==DynamicSourceKind::playerDeck&&p.deckId==parkedApplicationPcmSourceId;
            if(p.id==id&&!(application||parked))return {};
            if(p.id!=id&&application)return {};
        }
        return ApplicationRestoreLease{ep,rev,nativeAccepted_.graph.roster.revision()};
    }

    // CONTROL-only truthful audio-readback. A loaded player can be PLAYING
    // with source meters active while SOURCE ONLY intentionally cuts MAIN.
    // Follow BUS/GROUP WIRE graph, never infer output from the source name.
    bool playerDeckHasMainPath(std::uint64_t deckId=1) const {
        if(!channelIdPhysicalPcmActive())return false;
        const auto& roster=nativeAccepted_.graph.roster;
        const auto& sources=nativeAccepted_.graph.request.sources;
        const auto patch=std::find_if(sources.begin(),sources.end(),
            [deckId](const armix::mixer::DynamicSourcePatch& p) {
                return p.kind==armix::mixer::DynamicSourceKind::playerDeck &&
                       p.deckId==deckId;
            });
        if(patch==sources.end())return false;
        std::vector<armix::mixer::ChannelId> stack{patch->id},visited;
        while(!stack.empty()) {
            const auto id=stack.back();stack.pop_back();
            if(std::find(visited.begin(),visited.end(),id)!=visited.end())continue;
            visited.push_back(id);
            const auto* row=roster.find(id);
            if(!row || row->mute || row->faderLinear<=0.f)continue;
            if(row->role==armix::mixer::ChannelRole::main)return true;
            for(const auto& send:row->sends)
                if(send.gain>0.f)stack.push_back(send.destination);
        }
        return false;
    }

    // One accepted source allocator for Player, SoundPad and Browser.
    NativeBusResult ensureSmartMediaSource(std::uint64_t deck,bool outputsDisarmed,
            const std::function<bool()>& valid) {
        using namespace armix::mixer;
        NativeBusResult reply;reply.error="MEDIA_ROUTE_NOT_READY";
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision,rosterRev=nativeAccepted_.graph.roster.revision();
        if(!valid||!valid()||!channelIdPhysicalPcmActive()||!nativeAccepted_.fxOwners)return reply;
        const auto decision=planSmartMediaChannel(nativeAccepted_.graph.roster,nativeAccepted_.graph.request.sources,deck,
            [&](ChannelId id){
                // A visually empty strip can still own a running key or
                // secondary dependency. Prefer a truly dormant source lane
                // rather than repeatedly trying an inadmissible live join.
                return (!outputsDisarmed&&!nativeStripDormant(ep,rev,id))||
                    logicalInputs_.assignedPort(id.value)||logicalOutputs_.assignedPort(id.value)||
                    nativeAccepted_.fxOwners->insertCount(id)>0||nativeAccepted_.fxOwners->externalChannel()==id||
                    std::any_of(waitingAsioInputs_.begin(),waitingAsioInputs_.end(),[id](const auto& x){return x.id==id;})||
                    std::any_of(externalOutputAssignments_.begin(),externalOutputAssignments_.end(),[id](const auto& x){return x.channel==id;})||
                    nativePublisher_.requestedPhysicalSourceTicket(ep,rev,id)!=nativePublisher_.appliedPhysicalSourceTicket(ep,rev,id);
            });
        using Action=SmartMediaChannelPlan::Action;
        if(decision.action==Action::existing){
            reply.accepted=true;reply.created=decision.channel;reply.error="";
            reply.pcmRevision=rev;reply.rosterRevision=rosterRev;return reply;
        }
        if(decision.action==Action::reuse){
            reply=patchNativeInputSource(ep,rev,rosterRev,decision.channel,-1,-1,true,
                outputsDisarmed,{},deck,valid);
            if(reply.accepted){reply.created=decision.channel;return reply;}
            // A declined continuity proof does not authorize a destructive
            // fallback or a hardware restart. The old graph stays accepted.
            return reply;
        }
        if(decision.action!=Action::create)return reply;
        const char* name=deck==1?"MUSIC":deck==2?"Sound FX":"Browser";
        if(outputsDisarmed)
            return createNativeInputChannel(ep,rev,rosterRev,name,
                ProcessingFormat::stereo,true,{},deck,true,false,valid);
        // All usable inputs are occupied. Publish one dormant strip first,
        // then let the same source intent attach after callback adoption.
        // This is the existing continuity-preserving native add path: do
        // not reset the microphone or MAIN FX history just to add media.
        const auto staged=createNativeInputChannel(ep,rev,rosterRev,name,
            ProcessingFormat::stereo,false,{},0,false,true,valid);
        if(staged.accepted){
            reply.pcmRevision=staged.pcmRevision;reply.rosterRevision=staged.rosterRevision;
            return reply; // MEDIA_ROUTE_NOT_READY; next tick sees the free strip
        }
        return staged;
    }

    // CONTROL only: existing trusted MAIN + one owned PLAYER A channel.
    // Binds in one already-approved ChannelId graph revision, not a Lab,
    // additional audio device or external hardware input patch.
    NativeBusResult ensureNativePlayerA(bool outputsDisarmed,
            bool trustedExistingMain,
            const std::function<bool()>& beforePublish={}) {
        return createNativeInputChannel(epoch(),nativeAccepted_.pcmRevision,
            nativeAccepted_.graph.roster.revision(),"MUSIC",
            armix::mixer::ProcessingFormat::stereo,
            outputsDisarmed,beforePublish,1,trustedExistingMain);
    }

    // Canonical SFX channel scalar: no separate SoundPad gain stage.
    struct SoundPadFaderState {
        std::uint64_t channel=0,deviceEpoch=0,graphRevision=0;
        float gain=1.f,pan=0.f;
        bool meterValid=false;
        float peakL=0.f,peakR=0.f;
        bool mute=false,solo=false,pflAvailable=false,pflApplied=false,pflSettled=false,pflRequested=false;
        bool operator==(const SoundPadFaderState& o)const noexcept {
            return channel==o.channel&&deviceEpoch==o.deviceEpoch&&graphRevision==o.graphRevision&&gain==o.gain&&pan==o.pan&&
                meterValid==o.meterValid&&peakL==o.peakL&&peakR==o.peakR&&
                mute==o.mute&&solo==o.solo&&pflAvailable==o.pflAvailable&&pflApplied==o.pflApplied&&pflSettled==o.pflSettled&&pflRequested==o.pflRequested;
        }
    };
    SoundPadFaderState soundPadFaderState(bool outputAllowed=true,std::uint64_t secondaryTicket=0) const noexcept {
        const auto id=nativePlayerSource(2);
        const auto* row=id.value?nativeAccepted_.graph.roster.find(id):nullptr;
        if(!row)return {};
        SoundPadFaderState state{id.value,epoch(),nativeAccepted_.pcmRevision,row->faderLinear,row->pan};
        state.mute=row->mute;state.solo=row->solo;
        const auto route=nativePflRoute(state.deviceEpoch,state.graphRevision,outputAllowed,secondaryTicket);
        if(nativePublisher_.pflEligible(state.deviceEpoch,state.graphRevision,id)){
            const auto cue=nativePublisher_.pflState(state.deviceEpoch,state.graphRevision,route);
            state.pflAvailable=true;state.pflApplied=cue.applied==id;state.pflSettled=cue.settled;state.pflRequested=cue.requested==id;
        }
        // Same callback-observed post-fader meter taps as the ordinary strip.
        // No additional PCM scan, graph render, gain owner or audio-thread work.
        if(channelIdPhysicalPcmActive()&&
           nativeMeterEpoch_.load(std::memory_order_acquire)==state.deviceEpoch&&
           nativeMeterRevision_.load(std::memory_order_acquire)==state.graphRevision){
            const auto& channels=nativeAccepted_.graph.roster.channels();
            const auto it=std::find_if(channels.begin(),channels.end(),[id](const auto& ch){return ch.id==id;});
            const auto index=static_cast<std::size_t>(it-channels.begin());
            if(it!=channels.end()&&index<nativeMeterCapacity){
                state.peakL=nativeMeterPeaksL_[index].load(std::memory_order_relaxed);
                state.peakR=nativeMeterPeaksR_[index].load(std::memory_order_relaxed);
                state.meterValid=std::isfinite(state.peakL)&&std::isfinite(state.peakR)&&
                    state.peakL>=0.f&&state.peakR>=0.f&&
                    nativeMeterEpoch_.load(std::memory_order_acquire)==state.deviceEpoch&&
                    nativeMeterRevision_.load(std::memory_order_acquire)==state.graphRevision;
            }
        }
        if(!state.meterValid)state.peakL=state.peakR=0.f;
        return state;
    }
    NativeBusResult ensureNativeSoundPad(bool outputsDisarmed,bool trustedExistingMain,
            const std::function<bool()>& beforePublish={}) {
        return createNativeInputChannel(epoch(),nativeAccepted_.pcmRevision,
            nativeAccepted_.graph.roster.revision(),"Sound FX",armix::mixer::ProcessingFormat::stereo,
            outputsDisarmed,beforePublish,2,trustedExistingMain);
    }

    // Product Console: a NEW stable ChannelId input, not a fixed M4 ordinal
    // or an unowned JS strip. Starts unpatched and silent. Structural graph,
    // old vendor FX leases and MAIN routing publish as ONE control transaction.
    NativeBusResult createNativeInputChannel(std::uint64_t expectedEpoch,
            std::uint64_t expectedPcmRevision,std::uint64_t expectedRosterRevision,
            const std::string& name,armix::mixer::ProcessingFormat format,
            bool outputsDisarmed=false,
            const std::function<bool()>& beforePublish={},
            std::uint64_t playerDeckId=0,bool trustedExistingMain=false,
            bool dormantAddition=false,const std::function<bool()>& stillValid={}) {
        using namespace armix::mixer;
        NativeBusResult reply{};
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        // Adding a purely internal music source and its owned MAIN wire
        // changes no physical device pins. The host MUST attest the same
        // already-authorized MAIN and matching epoch before taking this path.
        if(dormantAddition&&playerDeckId){reply.error="INVALID_DORMANT_TRACK_ADDITION";return reply;}
        if(!outputsDisarmed && !dormantAddition && !(playerDeckId && trustedExistingMain)) {
            reply.error="OUTPUT_MUST_BE_DISARMED";return reply;
        }
        if(!channelIdPhysicalPcmActive()||!ready()||
           expectedEpoch!=epoch()||nativeAccepted_.deviceEpoch!=expectedEpoch||
           !nativeAccepted_.fxOwners||
           expectedPcmRevision!=nativeAccepted_.pcmRevision||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision())
            return reply;
        if(name.empty()||name.size()>64 ||
           (format!=ProcessingFormat::mono&&format!=ProcessingFormat::stereo)||
           (playerDeckId && format!=ProcessingFormat::stereo)){
            reply.error="INVALID_NATIVE_CHANNEL";return reply;
        }
        // Repeat PLAY never manufactures a second MUSIC channel or send.
        // An intentionally disconnected SOURCE ONLY remains disconnected.
        if(playerDeckId) {
            const auto& patches=nativeAccepted_.graph.request.sources;
            const auto existing=std::find_if(patches.begin(),patches.end(),
                [&](const DynamicSourcePatch& p) {
                    return p.kind==DynamicSourceKind::playerDeck &&
                           p.deckId==playerDeckId;
                });
            if(existing!=patches.end() &&
               nativeAccepted_.graph.roster.find(existing->id)) {
                reply.created=existing->id;reply.accepted=true;
                reply.error="";return reply;
            }
        }
        try {
            auto roster=nativeAccepted_.graph.roster;
            const auto& existing=roster.channels();
            const auto main=std::find_if(existing.begin(),existing.end(),
                [](const auto& r){return r.role==ChannelRole::main;});
            if(main==existing.end()) {
                reply.error="NATIVE_MAIN_NOT_FOUND";return reply;
            }
            armix::mixer::ChannelEdit add;
            add.kind=armix::mixer::ChannelEdit::Kind::add;add.role=ChannelRole::input;
            add.format=format;add.text=name;
            add.connectMainOnCreate=true; // exact one real POST_FADER MAIN edge
            add.position=static_cast<std::size_t>(main-existing.begin());
            // One accepted roster revision and ONE prepared PCM publication,
            // not create + second independent OUT routing mutation.
            auto created=roster.edit(expectedRosterRevision,
                                     std::span<const armix::mixer::ChannelEdit>(&add,1));
            if(!created.ok()||created.createdIds.size()!=1) {
                reply.error="CHANNEL_MAIN_ADMISSION_REJECTED";return reply;
            }
            auto request=nativeAccepted_.graph.request;
            if(playerDeckId)
                request.sources.push_back({created.createdIds.front(),
                    -1,-1,true,DynamicSourceKind::playerDeck,playerDeckId});
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseRevision(
                    expectedEpoch,expectedPcmRevision+1,
                    *nativeAccepted_.fxOwners,bank)!=
                    DynamicChannelFxLeaseBank::Fault::none) {
                reply.error="NATIVE_FX_LEASE_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;
            fx.graphRevision=expectedPcmRevision+1;
            const auto published=nativePublisher_.commit(
                roster,request,expectedPcmRevision,
                expectedEpoch,epoch(),outputsDisarmed,std::move(fx),
                playerDeckId!=0 && trustedExistingMain,false,nullptr,nullptr,
                false,{},0,stillValid,dormantAddition,false,false,RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(expectedEpoch));
            if(!published.ok()) {
                reply.error=dormantAddition?"SILENT_TRACK_CONTINUITY_NOT_VERIFIED":"CHANNEL_PCM_COMMIT_REJECTED";return reply;
            }
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            nativeStructureLive_=true; // M4 can no longer represent CH11+
            reply.accepted=true;reply.error="";
            reply.created=created.createdIds.front();
            reply.pcmRevision=published.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
            return reply;
        }catch(...){
            reply.error="CHANNEL_NATIVE_PREPARE_FAILED";return reply;
        }
    }

    // One atomic prepared PCM publication for Delete Audio Track. The
    // accepted native source patch, inbound/outbound wires, and VST3 owner
    // references are removed together only after a successful graph commit.
    NativeBusResult removeNativeInputChannel(std::uint64_t expectedEpoch,
            std::uint64_t expectedPcmRevision,std::uint64_t expectedRosterRevision,
            armix::mixer::ChannelId id,bool outputsDisarmed=false,
            const std::function<bool()>& beforePublish={},int liveFadeFrames=0,
            const std::function<bool()>& stillValid={},bool dormantRemoval=false,
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous) {
        return removeNativeInputChannels(expectedEpoch,expectedPcmRevision,expectedRosterRevision,
            std::span<const armix::mixer::ChannelId>{&id,1},outputsDisarmed,beforePublish,liveFadeFrames,
            stillValid,dormantRemoval,retirementMode);
    }

    NativeBusResult removeNativeInputChannels(std::uint64_t expectedEpoch,
            std::uint64_t expectedPcmRevision,std::uint64_t expectedRosterRevision,
            std::span<const armix::mixer::ChannelId> ids,bool outputsDisarmed,
            const std::function<bool()>& beforePublish,int liveFadeFrames=0,
            const std::function<bool()>& stillValid={},bool dormantRemoval=false,
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous) {
        using namespace armix::mixer;
        NativeBusResult reply{};
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!outputsDisarmed&&!dormantRemoval&&liveFadeFrames<=0){reply.error="OUTPUT_MUST_BE_DISARMED";return reply;}
        if(!channelIdPhysicalPcmActive()||!ready()||
           expectedEpoch!=epoch()||nativeAccepted_.deviceEpoch!=expectedEpoch||
           !nativeAccepted_.fxOwners||
           expectedPcmRevision!=nativeAccepted_.pcmRevision||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision()){
            reply.error="STALE_NATIVE_TRACK_DELETE";return reply;
        }
        if(ids.empty()||(ids.size()>1&&(!outputsDisarmed||!beforePublish))){
            reply.error="NATIVE_TRACK_DELETE_EDIT_REJECTED";return reply;
        }
        const auto id=ids.front();
        try {
            auto roster=nativeAccepted_.graph.roster;
            const auto edited=roster.removeInputsAndDisconnect(expectedRosterRevision,ids);
            if(!edited.ok()){
                reply.error="NATIVE_TRACK_DELETE_EDIT_REJECTED";return reply;
            }
            std::unordered_set<std::uint64_t> removed;
            removed.reserve(ids.size());
            for(const auto channel:ids)removed.insert(channel.value);
            const auto wasRemoved=[&](ChannelId channel){return removed.contains(channel.value);};
            auto request=nativeAccepted_.graph.request;
            auto& inputs=request.sources;
            inputs.erase(std::remove_if(inputs.begin(),inputs.end(),
                [&](const auto& source){return wasRemoved(source.id);}),
                inputs.end());
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseRetainedChannels(
                   expectedEpoch,expectedPcmRevision+1,*nativeAccepted_.fxOwners,
                   [&](ChannelId channel){return !wasRemoved(channel);},bank)!=
                   DynamicChannelFxLeaseBank::Fault::none){
                reply.error="NATIVE_TRACK_FX_RELEASE_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId channel) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(channel);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;
            fx.graphRevision=expectedPcmRevision+1;
            const auto published=nativePublisher_.commit(
                roster,request,expectedPcmRevision,
                expectedEpoch,epoch(),outputsDisarmed,std::move(fx),false,false,nullptr,nullptr,
                false,outputsDisarmed&&!dormantRemoval?ChannelId{}:id,liveFadeFrames,stillValid,dormantRemoval,false,false,retirementMode,beforePublish,sameEpochExternalCount(expectedEpoch));
            if(!published.ok()){
                reply.error=published.fault==DynamicNativeSessionPublisher::Fault::retirementPending?"NATIVE_CHANNEL_RETIREMENT_PENDING":
                    published.fault==DynamicNativeSessionPublisher::Fault::retirementCancelled?"NATIVE_CHANNEL_RETIREMENT_CANCELLED":
                    published.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable?
                    (dormantRemoval?"SILENT_REMOVE_CONTINUITY_NOT_VERIFIED":"DELETE_REQUIRES_MUTED_OUTPUTS_PDC_OR_ROUTING"):
                    published.fault==DynamicNativeSessionPublisher::Fault::retirementTimeout?
                    "DELETE_FADE_NOT_CONFIRMED_RETRY_MUTED":"NATIVE_TRACK_PCM_COMMIT_REJECTED";return reply;
            }
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            nativeAccepted_.graph.ids.forgetRetiredStrips(nativeAccepted_.graph.roster);
            reapplyExternalOutputsSameEpoch();
            std::erase_if(waitingAsioInputs_,[&](const auto& pin){return wasRemoved(pin.id);});
            bool logicalChanged=false;
            for(const auto removed:ids)
                if(logicalInputs_.assignedPort(removed.value)){
                    (void)logicalInputs_.assign(removed.value,0);logicalChanged=true;
                }
            if(logicalChanged)++logicalInputRevision_;
            nativeStructureLive_=true;
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";
            reply.pcmRevision=published.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
            return reply;
        }catch(...){
            reply.error="NATIVE_TRACK_DELETE_PREPARE_FAILED";return reply;
        }
    }

    // CONTROL-only input patch identity and sparse pin resolution. This
    // is the same accepted roster/physical registry used by publication;
    // never build an entire UI snapshot just to validate one channel.
    std::optional<std::pair<int,int>> nativeInputPatchPins(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId id,int left,int right,bool stereo,
            bool player=false) const noexcept {
        using namespace armix::mixer;
        if(!nativeTopologyMatches(ep,rev)||roster!=nativeAccepted_.graph.roster.revision()||
           !registryValid_.load(std::memory_order_acquire))return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);
        if(!row||row->role!=ChannelRole::input)return {};
        if(player)return stereo&&left==-1&&right==-1?
            std::optional<std::pair<int,int>>{{-1,-1}}:std::nullopt;
        if(!stereo&&left==-1&&right==-1)return std::pair<int,int>{-1,-1};
        if(left<0||(stereo?(right<0||left==right):right!=-1))return {};
        int l=-1,r=-1;
        const int count=portCount_.load(std::memory_order_acquire);
        for(int i=0;i<count;++i){
            const int pin=enabledPorts_[i].load(std::memory_order_relaxed);
            if(pin==left)l=i;
            if(pin==right)r=i;
        }
        if(l<0||(stereo&&(r<0||l==r))||ep!=epoch()||
           !registryValid_.load(std::memory_order_acquire))return {};
        return std::pair<int,int>{l,stereo?r:-1};
    }

    // Same-shape retarget (including NONE): park one prepared capture
    // feeder without changing its timeline, render order, rack or PDC.
    std::optional<std::pair<int,int>> livePhysicalSourceCandidate(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId id,int left,int right,bool stereo) const noexcept {
        using namespace armix::mixer;
        const auto pins=nativeInputPatchPins(ep,rev,roster,id,left,right,stereo);
        if(!pins)return {};
        const auto& sources=nativeAccepted_.graph.request.sources;
        const auto found=std::find_if(sources.begin(),sources.end(),[id](const auto& p){return p.id==id;});
        if(found!=sources.end()&&found->kind!=DynamicSourceKind::physical)return {};
        if(!nativePublisher_.canSwitchPhysicalSource(ep,rev,id,pins->first,pins->second,stereo))return {};
        return pins;
    }
    NativeBusResult switchNativePhysicalSource(
            std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            armix::mixer::ChannelId id,int left,int right,bool stereo) noexcept {
        NativeBusResult reply;reply.pcmRevision=rev;reply.rosterRevision=roster;
        reply.error="NATIVE_LIVE_SOURCE_NOT_VERIFIED";
        const auto pins=livePhysicalSourceCandidate(ep,rev,roster,id,left,right,stereo);
        if(!pins)return reply;
        auto& sources=nativeAccepted_.graph.request.sources;
        auto findSource=[&]{return std::find_if(sources.begin(),sources.end(),[id](const auto& p){return p.id==id;});};
        auto found=findSource();
        const bool detach=pins->first<0;
        // Reserve before touching the callback so allocation failure cannot
        // leave the physical intent and saved graph disagreeing.
        if(!detach&&found==sources.end()) {
            try { sources.reserve(sources.size()+1); } catch(...) { return reply; }
            found=findSource();
        }
        if(!nativePublisher_.setPhysicalSource(ep,rev,id,
            pins->first,pins->second,stereo,&reply.sourceTicket))return reply;
        const bool changed=found==sources.end()?!detach:
            detach||found->inputL!=pins->first||found->inputR!=pins->second;
        if(changed)nativeAccepted_.graph.roster.rememberLiveSourceChange();
        if(detach) {
            if(found!=sources.end())sources.erase(found); // durable graph really has no source
        } else if(found==sources.end()) {
            sources.push_back({id,pins->first,pins->second,stereo});
        } else {
            found->inputL=pins->first;found->inputR=pins->second;
        }
        std::erase_if(waitingAsioInputs_,[id](const auto& pin){return pin.id==id;});
        if(logicalInputs_.assignedPort(id.value)){
            (void)logicalInputs_.assign(id.value,0);++logicalInputRevision_;
        }
        nativeStructureLive_=true;nativeControlDirty_=true;
        reply.accepted=true;reply.error="";return reply;
    }

    // Wire a verified physical capture pin to a dynamically CREATED input.
    // M4-owned CH1–10 keep the original device/VST continuity contract.
    // Prepared topology + lease revision is published once; never patch an
    // active callback's source vector or create an audio JS path.
    // One atomic source publication on the untouched starter only.
    // Select actual active physical ordinals, not guessed channel names.
    int seedStartupMonoInputs(bool verifiedMicOneOnly=false) {
        using namespace armix::mixer;
        if(!canReplacePristineStartupMixer())return 0;
        std::array<ChannelId,2> ids{};
        int found=0;
        for(const auto& row:nativeAccepted_.graph.roster.channels()){
            if(row.role!=ChannelRole::input)continue;
            ids[static_cast<std::size_t>(found++)]=row.id;
            if(found==2)break;
        }
        if(found==0)return 0;
        int first=-1,second=-1;
        const int count=portCount_.load(std::memory_order_acquire);
        for(int i=0;i<count;++i){
            const int pin=enabledPorts_[i].load(std::memory_order_relaxed);
            if(pin<0||pin==first||pin==second)continue;
            if(first<0||pin<first){second=first;first=pin;}
            else if(second<0||pin<second)second=pin;
        }
        if(first<0||(verifiedMicOneOnly&&first!=0))return 0;
        const bool pair=!verifiedMicOneOnly&&found==2&&second>=0;
        const auto result=patchNativeInputSource(epoch(),nativeAccepted_.pcmRevision,
            nativeAccepted_.graph.roster.revision(),ids[0],first,-1,false,true,{},0,{},
            pair?ids[1]:ChannelId{},pair?second:-1);
        return result.accepted?(pair?2:1):0;
    }
    NativeBusResult patchNativeInputSource(std::uint64_t expectedEpoch,
            std::uint64_t expectedPcmRevision,std::uint64_t expectedRosterRevision,
            armix::mixer::ChannelId channel,int physicalLeft,
            int physicalRight,bool stereo,bool outputsDisarmed=false,
            const std::function<bool()>& beforePublish={},
            std::uint64_t virtualDeckId=0,const std::function<bool()>& stillValid={},
            armix::mixer::ChannelId secondStartupChannel={},int secondStartupPhysical=-1) {
        using namespace armix::mixer;
        const bool musicPlayer=virtualDeckId!=0;
        NativeBusResult reply{};
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!outputsDisarmed&&!stillValid){reply.error="OUTPUT_MUST_BE_DISARMED";return reply;}
        if(!channelIdPhysicalPcmActive()||!ready()||
           expectedEpoch!=epoch()||nativeAccepted_.deviceEpoch!=expectedEpoch||
           !nativeAccepted_.fxOwners||
           expectedPcmRevision!=nativeAccepted_.pcmRevision||
           expectedRosterRevision!=nativeAccepted_.graph.roster.revision())
            return reply;
        const auto* target=nativeAccepted_.graph.roster.find(channel);
        if(!target||target->role!=ChannelRole::input){
            reply.error="NATIVE_INPUT_ID_UNAVAILABLE";return reply;
        }
        // PLAYER A is an internal stereo PCM decoder, NOT a device ordinal.
        // The one accepted ChannelId source transaction replaces (never
        // sums with) the physical source on the requested INPUT channel.
        const bool application=virtualDeckId==applicationPcmSourceId;
        if((virtualDeckId>armix::browser::sourceId&&!application) || (musicPlayer && (physicalLeft!=-1 || physicalRight!=-1 || !stereo))) {
            reply.error="PLAYER_SOURCE_REQUIRES_INTERNAL_STEREO";return reply;
        }
        const bool disconnect=!musicPlayer&&!stereo&&
            physicalLeft==-1&&physicalRight==-1;
        const auto pins=nativeInputPatchPins(expectedEpoch,expectedPcmRevision,
            expectedRosterRevision,channel,physicalLeft,physicalRight,stereo,musicPlayer);
        if(!pins){reply.error="INPUT_NOT_IN_VERIFIED_HARDWARE_MASK";return reply;}
        // A virtual source is a normal prepared source transition. Let the
        // existing publisher prove unchanged surviving lanes/PDC; if it
        // cannot, the existing late transition path owns recovery.
        const auto [l,r]=*pins;
        std::optional<std::pair<int,int>> secondPins;
        if(secondStartupPhysical>=0){
            if(!outputsDisarmed||musicPlayer||disconnect||stereo||
               secondStartupChannel==channel||secondStartupPhysical==physicalLeft||
               !canReplacePristineStartupMixer()){
                reply.error="STARTER_INPUT_PAIR_REJECTED";return reply;
            }
            secondPins=nativeInputPatchPins(expectedEpoch,expectedPcmRevision,
                expectedRosterRevision,secondStartupChannel,secondStartupPhysical,-1,false);
            if(!secondPins){reply.error="STARTER_INPUT_PAIR_UNAVAILABLE";return reply;}
        }
        try {
            auto request=nativeAccepted_.graph.request;
            auto& inputs=request.sources;
            const bool parkApplication=disconnect&&std::any_of(inputs.begin(),inputs.end(),
                [channel](const auto& p){
                    return p.id==channel&&p.kind==DynamicSourceKind::playerDeck&&
                           isEphemeralApplicationPcmSource(p.deckId);
                });
            // Browser and explicit app capture are exclusive; a live media
            // patch cannot silently steal another channel's virtual source.
            if(musicPlayer&&(application||virtualDeckId==armix::browser::sourceId||
                !outputsDisarmed||nativePlayerSource(applicationPcmSourceId)==channel)&&
                std::any_of(inputs.begin(),inputs.end(),[channel,virtualDeckId](const auto& p){
                    return p.id!=channel&&p.kind==DynamicSourceKind::playerDeck&&p.deckId==virtualDeckId;
                })){
                reply.error="INPUT_SOURCE_ALREADY_ASSIGNED";return reply;
            }
            inputs.erase(std::remove_if(inputs.begin(),inputs.end(),
                [channel,musicPlayer,virtualDeckId](const auto& p) {
                    // The decoder is pulled once per audio callback. Never
                    // leave a second PLAYER A source attached to MUSIC/MAIN.
                    return p.id==channel ||
                        (musicPlayer && p.kind==DynamicSourceKind::playerDeck &&
                         p.deckId==virtualDeckId);
                }),inputs.end());
            if(musicPlayer) {
                inputs.push_back({channel,-1,-1,true,
                    DynamicSourceKind::playerDeck,virtualDeckId});
            } else if(parkApplication) {
                // NONE parks only a runtime scheduling key. No packet uses
                // this key; the established graph/FX tails and PDC continue.
                inputs.push_back({channel,-1,-1,true,DynamicSourceKind::playerDeck,
                                  parkedApplicationPcmSourceId});
            } else if(!disconnect) {
                DynamicSourcePatch patch;
                patch.id=channel;patch.inputL=l;patch.inputR=stereo?r:-1;
                patch.stereo=stereo;inputs.push_back(patch);
            }
            if(secondPins){
                DynamicSourcePatch second;
                second.id=secondStartupChannel;second.inputL=secondPins->first;
                second.inputR=-1;second.stereo=false;inputs.push_back(second);
            }
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseRevision(
                    expectedEpoch,expectedPcmRevision+1,
                    *nativeAccepted_.fxOwners,bank)!=
                    DynamicChannelFxLeaseBank::Fault::none) {
                reply.error="NATIVE_FX_LEASE_REJECTED";return reply;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=expectedEpoch;fx.graphRevision=expectedPcmRevision+1;
            const bool live=!outputsDisarmed;
            if(live)fx.sourceJoin=channel;
            const auto published=nativePublisher_.commit(
                nativeAccepted_.graph.roster,request,expectedPcmRevision,
                expectedEpoch,epoch(),outputsDisarmed,std::move(fx),false,live,nullptr,nullptr,
                live,{},0,stillValid,false,false,false,RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(expectedEpoch));
            if(!published.ok()) {
                using Fault=DynamicNativeSessionPublisher::Fault;
                // Only a pre-publication continuity proof decline is eligible
                // for the common late gate; invalid graphs and stale devices
                // must not be retried as physical transitions.
                reply.error=live&&(published.fault==Fault::continuityUnavailable||
                                   published.fault==Fault::outputArmed)?
                    "NATIVE_SOURCE_LIVE_CONTINUITY_UNAVAILABLE":"NATIVE_INPUT_PCM_COMMIT_REJECTED";
                return reply;
            }
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            std::erase_if(waitingAsioInputs_,[channel](const auto& pin){return pin.id==channel;});
            // Explicit direct or PLAYER source replaces this channel's
            // logical reference only after the native publication succeeds.
            if(logicalInputs_.assignedPort(channel.value)){
                (void)logicalInputs_.assign(channel.value,0);++logicalInputRevision_;
            }
            nativeStructureLive_=true; // M4 source roster no longer authoritative
            nativeMeterEpoch_.store(0,std::memory_order_release);
            reply.accepted=true;reply.error="";
            reply.pcmRevision=published.revision;
            reply.rosterRevision=nativeAccepted_.graph.roster.revision();
            return reply;
        }catch(...){
            reply.error="NATIVE_SOURCE_PREPARE_FAILED";return reply;
        }
    }
    // Definitions are CONTROL metadata, not a physical source transaction.
    NativeBusResult editNativeLogicalInputDefinition(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,armix::session::LogicalInputProjection::Edit edit){
        using P=armix::session::LogicalInputProjection;
        NativeBusResult reply;reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_INPUT_DEFINITION_REJECTED";
        if(!P::definitionOnly(edit.operation)||!channelIdPhysicalPcmActive()||!ready()||
           !nativeAccepted_.fxOwners||!nativeLogicalEditMatches(ep,rev,roster,logical,false)||
           logicalInputRevision_==std::numeric_limits<std::uint64_t>::max())return reply;
        try{
            auto registry=logicalInputs_;
            if(edit.operation==P::Operation::add){
                if(edit.port)return reply;
                for(int i=0;i<8&&!edit.port;++i){
                    const auto id=static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64());
                    if(id&&!registry.find(id))edit.port=id;
                }
                if(!edit.port)return reply;
            }
            if(!P::editDefinition(registry,edit)||!nativeLogicalEditMatches(ep,rev,roster,logical,false))
                return reply;
            logicalInputs_=std::move(registry);
            ++logicalInputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            return reply;
        }catch(...){return reply;}
    }
    // Metadata-only edits do not rebuild PCM. A used port remap prepares
    // all ChannelId references and publishes through the existing owner once.
    NativeBusResult editNativeLogicalInput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t rosterRev,std::uint64_t logicalRev,
            armix::session::LogicalInputProjection::Edit edit,
            const armix::session::HardwareBinding& binding,
            const armix::device::JuceActivePortSnapshot& pins,
            const std::function<bool()>& beforePublish={}) {
        using namespace armix::mixer;
        using P=armix::session::LogicalInputProjection;
        using R=armix::device::LogicalInputRegistry;
        NativeBusResult reply;
        reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_INPUT_STALE_OR_UNAVAILABLE";
        if(!channelIdPhysicalPcmActive()||!ready()||!nativeAccepted_.fxOwners||
           ep!=epoch()||pins.epoch!=ep||!matchesSessionDevice(pins)||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||
           rosterRev!=reply.rosterRevision||logicalRev!=logicalInputRevision_||
           logicalInputRevision_==std::numeric_limits<std::uint64_t>::max())return reply;
        if(P::definitionOnly(edit.operation))
            return editNativeLogicalInputDefinition(ep,rev,rosterRev,logicalRev,std::move(edit));
        try{
            std::vector<R::Pin> inputPins;
            inputPins.reserve(static_cast<std::size_t>(pins.inputs.enabledCount));
            for(int i=0;i<pins.inputs.enabledCount;++i){
                const auto physical=pins.inputs.physicalIndex(i);
                auto name=binding.inputNames[physical];
                if(armix::device::uniqueNamedPin(binding.inputNames,name)!=physical)name.clear();
                inputPins.push_back({physical,i,name.toStdString()});
            }
            const R::Inventory live{{binding.backend.toStdString(),binding.capture.toStdString(),
                binding.playback.toStdString()},ep,inputPins,true};
            edit.binding.device=live.device;
            armix::session::MixerSessionDocument candidate;
            candidate.roster=nativeAccepted_.graph.roster;
            candidate.request=nativeAccepted_.graph.request;
            candidate.logicalInputs=logicalInputs_;
            candidate.waitingAsioInputs=waitingAsioInputs_;
            bool graphChanged=false;
            if(!P::edit(candidate,edit,live,graphChanged)){
                reply.error="LOGICAL_INPUT_EDIT_REJECTED";return reply;
            }
            if(!matchesSessionDevice(pins))return reply;
            const auto& currentSources=nativeAccepted_.graph.request.sources;
            std::vector<DynamicSourcePatch> changedSources;
            bool retainsTopology=graphChanged&&candidate.request.sources.size()==currentSources.size();
            if(retainsTopology){
                for(const auto& patch:candidate.request.sources){
                    const auto current=std::find_if(currentSources.begin(),currentSources.end(),
                        [&](const auto& p){return p.id==patch.id;});
                    if(current==currentSources.end()||current->kind!=patch.kind||
                       current->deckId!=patch.deckId||current->stereo!=patch.stereo){
                        retainsTopology=false;
                        break;
                    }
                    if(current->inputL!=patch.inputL||current->inputR!=patch.inputR)
                        changedSources.push_back(patch);
                }
            }
            // Reuse the current ChannelId graph, capture fades and FX/PDC
            // state. Only a real topology change needs the late output gate.
            const bool liveRetarget=retainsTopology&&
                (changedSources.empty()||nativePublisher_.setPhysicalSources(ep,rev,changedSources));
            if(graphChanged&&!liveRetarget){
                DynamicChannelFxLeaseBank bank;
                if(DynamicChannelFxLeaseBank::reuseRevision(ep,rev+1,*nativeAccepted_.fxOwners,bank)
                   !=DynamicChannelFxLeaseBank::Fault::none){
                    reply.error="NATIVE_FX_LEASE_REJECTED";return reply;
                }
                auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
                owner->bindGlobalRackOverride(&globalFxBypassed_);
                DynamicNativeSessionPublisher::FxPlan fx;
                fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=rev+1;
                fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
                fx.latency=+[](void* ctx,ChannelId id) noexcept{
                    return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
                };
                fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                    static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
                };
                const auto published=nativePublisher_.commit(nativeAccepted_.graph.roster,candidate.request,
                    rev,ep,epoch(),true,std::move(fx),false,false,nullptr,nullptr,
                    false,{},0,{},false,false,false,RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(ep));
                if(!published.ok()){reply.error="LOGICAL_INPUT_PCM_COMMIT_REJECTED";return reply;}
                nativeAccepted_.graph.request=std::move(candidate.request);
                waitingAsioInputs_=std::move(candidate.waitingAsioInputs);
                nativeAccepted_.fxOwners=std::move(owner);
                nativeAccepted_.pcmRevision=published.revision;
                nativeMeterEpoch_.store(0,std::memory_order_release);
                reapplyExternalOutputsSameEpoch();
            }else if(liveRetarget){
                if(!changedSources.empty())nativeAccepted_.graph.roster.rememberLiveSourceChange();
                nativeAccepted_.graph.request.sources=std::move(candidate.request.sources);
                waitingAsioInputs_=std::move(candidate.waitingAsioInputs);
            }
            logicalInputs_=std::move(candidate.logicalInputs);
            ++logicalInputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            reply.pcmRevision=nativeAccepted_.pcmRevision;
            return reply;
        }catch(...){reply.error="LOGICAL_INPUT_PREPARE_FAILED";return reply;}
    }
    std::uint64_t logicalInputRevision() const noexcept {return logicalInputRevision_;}
    std::uint64_t logicalOutputRevision() const noexcept {return logicalOutputRevision_;}
    bool captureIoPortLayout(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster,
            std::uint64_t inRev,std::uint64_t outRev,armix::session::IoPortLayout& out) const {
        if(!channelIdPhysicalPcmActive()||!nativeAccepted_.matches(nativePublisher_,ep,rev)||
           ep!=epoch()||roster!=nativeAccepted_.graph.roster.revision()||
           inRev!=logicalInputRevision_||outRev!=logicalOutputRevision_)return false;
        out=armix::session::IoPortLayout::capture(logicalInputs_,logicalOutputs_);
        return !out.empty();
    }
    bool installIoPortDefaults(const armix::session::IoPortLayout& layout,
            const armix::session::HardwareBinding& binding,
            const armix::device::JuceActivePortSnapshot& pins,bool disarmed){
        if(!disarmed||!canReplacePristineStartupMixer()||!matchesSessionDevice(pins)||
           !logicalInputs_.empty()||!logicalOutputs_.empty()||layout.empty()||!layout.definitionsOnly())return false;
        auto qualified=layout.qualify(binding,pins);
        if(qualified.inputs.ports().size()!=layout.inputs.ports().size()||
           qualified.outputs.ports().size()!=layout.outputs.ports().size()||
           !matchesSessionDevice(pins)||!canReplacePristineStartupMixer())return false;
        logicalInputs_=std::move(qualified.inputs);logicalOutputs_=std::move(qualified.outputs);
        ++logicalInputRevision_;++logicalOutputRevision_;
        // Authored metadata is durable, but no graph/FX/ARM state changes.
        nativeControlDirty_=true;nativeStructureLive_=true;
        return true;
    }
    // CONTROL only: exact accepted identity, without serializing the entire
    // diagnostics/device/FX projection on a matrix click.
    bool nativeLogicalEditMatches(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,bool output) const noexcept {
        return ep==epoch()&&nativeTopologyMatches(ep,rev)&&
            nativeAccepted_.graph.roster.revision()==roster&&
            logical==(output?logicalOutputRevision_:logicalInputRevision_);
    }
    bool externalLogicalOutputChannel(armix::mixer::ChannelId id) const noexcept {
        const auto* row=nativeAccepted_.graph.roster.find(id);
        using Role=armix::mixer::ChannelRole;
        return row&&(row->role==Role::input||row->role==Role::group||row->role==Role::fxReturn);
    }
    // Pure definitions are accepted CONTROL metadata, never an output
    // authorization. No physical inventory, render permit, graph swap or mute.
    NativeBusResult editNativeLogicalOutputDefinition(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,armix::session::LogicalOutputProjection::Edit edit){
        using P=armix::session::LogicalOutputProjection;
        NativeBusResult reply;reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_OUTPUT_DEFINITION_REJECTED";
        if(!P::definitionOnly(edit.operation)||!channelIdPhysicalPcmActive()||!ready()||
           !nativeAccepted_.fxOwners||!nativeLogicalEditMatches(ep,rev,roster,logical,true)||
           logicalOutputRevision_==std::numeric_limits<std::uint64_t>::max())return reply;
        try{
            auto registry=logicalOutputs_;
            if(edit.operation==P::Operation::add){
                if(edit.port)return reply;
                for(int i=0;i<8&&!edit.port;++i){
                    const auto id=static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64());
                    if(id&&!registry.find(id))edit.port=id;
                }
                if(!edit.port)return reply;
            }
            if(!P::editDefinition(registry,edit)||!nativeLogicalEditMatches(ep,rev,roster,logical,true))
                return reply;
            logicalOutputs_=std::move(registry);
            ++logicalOutputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            return reply;
        }catch(...){return reply;}
    }
    // A logical external CLEAR is a de-authorization, not a new physical
    // binding. Keep the same PCM graph, delays and FX owners; the existing
    // target fade owns the callback transition. Never re-project other ports.
    NativeBusResult clearExternalLogicalOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,std::uint64_t channel,bool confirmed) {
        NativeBusResult reply;reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_OUTPUT_CLEAR_REJECTED";
        const armix::mixer::ChannelId id{channel};
        if(!confirmed||!nativeLogicalEditMatches(ep,rev,roster,logical,true)||
           logicalOutputRevision_==std::numeric_limits<std::uint64_t>::max()||
           !externalLogicalOutputChannel(id))return reply;
        using Role=armix::device::LogicalOutputRegistry::Role;
        const auto& refs=logicalOutputs_.references();
        if(std::none_of(refs.begin(),refs.end(),[&](const auto& ref){
            return ref.channel==channel&&ref.role==Role::external;
        }))return reply;
        try{
            auto registry=logicalOutputs_;
            auto assignments=externalOutputAssignments_;
            auto verified=externalOutputVerified_;
            if(!registry.clear(channel))return reply;
            std::erase_if(assignments,[&](const auto& p){return p.channel==id;});
            std::erase(verified,channel);
            if(!nativePublisher_.setExternalOutput(ep,rev,id,-1,-1,nativeAccepted_.hardware.activeOutputChannels))
                return reply;
            // All potentially allocating preparation precedes the one atomic
            // target write. No driver readback, no rearm, no PCM publication.
            logicalOutputs_=std::move(registry);
            externalOutputAssignments_=std::move(assignments);
            externalOutputVerified_=std::move(verified);
            if(externalOutputVerified_.empty())externalOutputEpoch_=0;
            ++logicalOutputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            return reply;
        }catch(...){return reply;}
    }
    // External-only UNBIND is de-authorization, not a new pin claim.
    // Keep logical references, remove their binding and PCM targets atomically.
    NativeBusResult unbindLocalLogicalOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,std::uint64_t logical,const armix::session::LogicalOutputProjection::Edit& edit){
        using Op=armix::session::LogicalOutputProjection::Operation;
        NativeBusResult reply;reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_OUTPUT_UNBIND_REJECTED";
        if(edit.operation!=Op::unbind||!edit.confirmed||!localLogicalOutputEdit(edit)||
           !nativeLogicalEditMatches(ep,rev,roster,logical,true)||
           logicalOutputRevision_==std::numeric_limits<std::uint64_t>::max())return reply;
        try{
            auto registry=logicalOutputs_;
            if(!registry.unbind(edit.port))return reply;
            auto assignments=externalOutputAssignments_;
            auto verified=externalOutputVerified_;
            std::vector<armix::mixer::DynamicNativeSessionPublisher::InitialExternalTarget> targets;
            for(const auto& ref:logicalOutputs_.references())
                if(ref.port==edit.port){
                    const armix::mixer::ChannelId target{ref.channel};
                    targets.push_back({target,-1,-1});
                    std::erase_if(assignments,[&](const auto& p){return p.channel==target;});
                    std::erase(verified,target.value);
                }
            if(!nativeLogicalEditMatches(ep,rev,roster,logical,true))return reply;
            if(!targets.empty()&&!nativePublisher_.setExternalOutputs(ep,rev,targets,nativeAccepted_.hardware.activeOutputChannels))
                return reply;
            logicalOutputs_=std::move(registry);
            externalOutputAssignments_=std::move(assignments);
            externalOutputVerified_=std::move(verified);
            if(externalOutputVerified_.empty())externalOutputEpoch_=0;
            ++logicalOutputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";
            return reply;
        }catch(...){return reply;}
    }
    // External-only changes can use the coherent target batch. Physical
    // MAIN/MONITOR ownership still uses the verified disarmed transaction.
    bool localLogicalOutputEdit(const armix::session::LogicalOutputProjection::Edit& edit) const noexcept {
        using Op=armix::session::LogicalOutputProjection::Operation;
        using Role=armix::device::LogicalOutputRegistry::Role;
        if(edit.operation==Op::assign)return externalLogicalOutputChannel({edit.channel});
        if(edit.operation!=Op::bind&&edit.operation!=Op::unbind)return false;
        if(!logicalOutputs_.find(edit.port))return false;
        for(const auto& ref:logicalOutputs_.references())
            if(ref.port==edit.port&&ref.role!=Role::external)return false;
        return true;
    }
    // CONTROL only. MAIN/MONITOR aliases cannot move verified physical pairs.
    // Publish only explicitly affected external targets through their existing fade.
    NativeBusResult editNativeLogicalOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t rosterRev,std::uint64_t logicalRev,
            armix::session::LogicalOutputProjection::Edit edit,
            const armix::device::JuceActivePortSnapshot& pins){
        using namespace armix::mixer;
        using P=armix::session::LogicalOutputProjection;
        using R=armix::device::LogicalOutputRegistry;
        NativeBusResult reply;reply.pcmRevision=nativeAccepted_.pcmRevision;
        reply.rosterRevision=nativeAccepted_.graph.roster.revision();
        reply.error="LOGICAL_OUTPUT_STALE_OR_UNAVAILABLE";
        const bool local=localLogicalOutputEdit(edit);
        if(!channelIdPhysicalPcmActive()||!ready()||!nativeAccepted_.fxOwners||
           ep!=epoch()||pins.epoch!=ep||pins.typeName!="ASIO"||!matchesSessionDevice(pins)||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||rosterRev!=reply.rosterRevision||
           logicalRev!=logicalOutputRevision_||logicalOutputRevision_==std::numeric_limits<std::uint64_t>::max())return reply;
        if(P::definitionOnly(edit.operation))
            return editNativeLogicalOutputDefinition(ep,rev,rosterRev,logicalRev,std::move(edit));
        if(local&&edit.operation==P::Operation::unbind)
            return unbindLocalLogicalOutput(ep,rev,rosterRev,logicalRev,edit);
        try{
            std::vector<R::Pin> outputPins;
            outputPins.reserve(static_cast<std::size_t>(pins.outputCount));
            for(int i=0;i<pins.outputCount;++i){
                const int physical=pins.outputPhysicalPort(i);
                auto name=pins.outputNames[physical];
                if(armix::device::uniqueNamedPin(pins.outputNames,name)!=physical)name.clear();
                outputPins.push_back({physical,i,name.toStdString()});
            }
            const R::Inventory live{{pins.typeName.toStdString(),pins.deviceName.toStdString()},ep,outputPins,{},true};
            edit.binding.device=live.device;
            armix::session::MixerSessionDocument candidate;
            candidate.roster=nativeAccepted_.graph.roster;candidate.legacyIds=nativeAccepted_.graph.ids;
            candidate.outputs=nativeAccepted_.hardware;candidate.logicalOutputs=logicalOutputs_;
            candidate.externalOutputs=externalOutputAssignments_;
            bool graphChanged=false;
            if(!P::edit(candidate,edit,live,graphChanged)){
                reply.error="LOGICAL_OUTPUT_EDIT_REJECTED";return reply;
            }
            if(!matchesSessionDevice(pins)||!nativeLogicalEditMatches(ep,rev,rosterRev,logicalRev,true))return reply;
            {
                // Projection may recompute unrelated destinations. MAIN/MONITOR
                // references are metadata only (Projection validates exact pairs).
                // Only explicitly affected external channels may acquire authorization.
                std::vector<ChannelId> affected;
                if(edit.operation==P::Operation::assign||edit.operation==P::Operation::clear){
                    if(externalLogicalOutputChannel({edit.channel}))affected.push_back({edit.channel});
                }else for(const auto& ref:logicalOutputs_.references())
                    if(ref.port==edit.port&&ref.role==R::Role::external)affected.push_back({ref.channel});
                if(!affected.empty()){
                    auto amended=externalOutputAssignments_;
                    auto verified=externalOutputEpoch_==ep?externalOutputVerified_:std::vector<std::uint64_t>{};
                    std::vector<armix::mixer::DynamicNativeSessionPublisher::InitialExternalTarget> targets;
                    targets.reserve(affected.size());
                    for(const auto target:affected){
                        std::erase_if(amended,[&](const auto& p){return p.channel==target;});
                        std::erase(verified,target.value);
                        int left=-1,right=-1;
                        const auto found=std::find_if(candidate.externalOutputs.begin(),candidate.externalOutputs.end(),
                            [&](const auto& p){return p.channel==target;});
                        if(found!=candidate.externalOutputs.end()){
                            const auto& hw=nativeAccepted_.hardware;
                            const std::span<const int> callbackPins(pins.outputByCallback.data(),static_cast<std::size_t>(pins.outputCount));
                            if(!armix::session::MixerDeviceBindingPolicy::canRestoreExternalOutput(
                                *found,pins.deviceName,callbackPins,pins.outputNames,hw))return reply;
                            for(int i=0;i<pins.outputCount;++i){
                                if(pins.outputPhysicalPort(i)==found->left)left=i;
                                if(pins.outputPhysicalPort(i)==found->right)right=i;
                            }
                            if(left<0||right<0)return reply;
                            amended.push_back(*found);verified.push_back(target.value);
                        }
                        targets.push_back({target,left,right});
                    }
                    // All allocation/validation precedes batch publication.
                    // The callback adopts all changed targets together, or
                    // retains its last coherent plan. Existing local fades.
                    if(!matchesSessionDevice(pins)||!nativeLogicalEditMatches(ep,rev,rosterRev,logicalRev,true)||
                       !nativePublisher_.setExternalOutputs(ep,rev,targets,pins.outputCount))return reply;
                    externalOutputAssignments_=std::move(amended);
                    externalOutputVerified_=std::move(verified);
                    externalOutputEpoch_=externalOutputVerified_.empty()?0:ep;
                }
            }
            logicalOutputs_=std::move(candidate.logicalOutputs);++logicalOutputRevision_;
            nativeControlDirty_=true;nativeStructureLive_=true;
            reply.accepted=true;reply.error="";reply.pcmRevision=nativeAccepted_.pcmRevision;
            return reply;
        }catch(...){reply.error="LOGICAL_OUTPUT_PREPARE_FAILED";return reply;}
    }
    // CONTROL-only primary OUT/WIRE transaction: stable ChannelId routing,
    // native graph DAG validation and immutable PCM publication.
    NativeBusResult setNativePrimaryOutput(std::uint64_t ep,
            std::uint64_t expectedPcmRev,std::uint64_t expectedRosterRev,
            armix::mixer::ChannelId src,armix::mixer::ChannelId dst,
            bool outputsDisarmed=false) {
        using namespace armix::mixer;
        NativeBusResult r{};
        r.pcmRevision=nativeAccepted_.pcmRevision;
        r.rosterRevision=nativeAccepted_.graph.roster.revision();
        if(!outputsDisarmed){r.error="OUTPUT_MUST_BE_DISARMED";return r;}
        if(!nativeStructureLive_||!channelIdPhysicalPcmActive()||!ready()||
           ep!=epoch()||nativeAccepted_.deviceEpoch!=ep||
           !nativeAccepted_.fxOwners||
           expectedPcmRev!=nativeAccepted_.pcmRevision||
           expectedRosterRev!=nativeAccepted_.graph.roster.revision())return r;
        const auto* source=nativeAccepted_.graph.roster.find(src);
        const auto* target=nativeAccepted_.graph.roster.find(dst);
        if(!source||(source->role!=ChannelRole::input&&
                       source->role!=ChannelRole::group)||
           (dst.value&&(!target||(target->role!=ChannelRole::main&&
                                  target->role!=ChannelRole::group)))||src==dst){
            r.error="INVALID_NATIVE_WIRE_ENDPOINT";return r;
        }
        for(const auto id:nativeAccepted_.graph.ids.inputs)
            if(id==src){r.error="M4_INPUT_ROUTE_NOT_DYNAMIC";return r;}
        if(originalM4Aux(src)){r.error="M4_AUX_ROUTE_NOT_DYNAMIC";return r;}
        try {
            auto roster=nativeAccepted_.graph.roster;
            armix::mixer::ChannelEdit edit;
            edit.kind=armix::mixer::ChannelEdit::Kind::setPrimaryOutput;
            edit.id=src;edit.target=dst;
            if(!roster.edit(expectedRosterRev,
                           std::span<const armix::mixer::ChannelEdit>(&edit,1)).ok()){
                r.error="NATIVE_WIRE_ROUTE_REJECTED";return r;
            }
            DynamicChannelFxLeaseBank nextBank;
            if(DynamicChannelFxLeaseBank::reuseRevision(
                   ep,expectedPcmRev+1,*nativeAccepted_.fxOwners,nextBank)!=
                   DynamicChannelFxLeaseBank::Fault::none){
                r.error="NATIVE_WIRE_FX_LEASE_REJECTED";return r;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(nextBank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=ep;fx.graphRevision=expectedPcmRev+1;
            const auto published=nativePublisher_.commit(
                 roster,nativeAccepted_.graph.request,expectedPcmRev,
                 ep,epoch(),true,std::move(fx),false,false,nullptr,nullptr,false,{},0,{},false,false,false,
                 RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!published.ok()){
                r.error="NATIVE_WIRE_PCM_GRAPH_REJECTED";return r;
            }
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            nativeMeterEpoch_.store(0,std::memory_order_release);
            r.accepted=true;r.error="";
            r.pcmRevision=published.revision;
            r.rosterRevision=nativeAccepted_.graph.roster.revision();
            return r;
        }catch(...){
            r.error="NATIVE_WIRE_PREPARE_FAILED";return r;
        }
    }


    // Real installed ChannelId PCM transaction. No alternate router: compile
    // the accepted roster's SAME send inventory, lease the SAME native VST3
    // processors and publish once to the JUCE callback's existing publisher.
    // M4 cannot represent arbitrary WIRE afterwards; never downgrade it.
    // Novice-first starter: derive sources from the accepted MAIN primary
    // routes, not browser strip indexes. Do not duplicate upstream group
    // paths or overwrite any authored headphone sends.
    NativeBusResult seedIndependentMonitor(std::uint64_t ep,std::uint64_t rev,
                                          std::uint64_t rosterRev) {
        using namespace armix::mixer;
        NativeBusResult rejected;
        rejected.error="Headphone mix is not ready or already configured";
        const auto& graph=nativeAccepted_.graph;
        if(!ready()||!channelIdPhysicalPcmActive()||!nativeAccepted_.hardware.secondaryMain()||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||!nativeBusOutputObserved()||
           graph.roster.revision()!=rosterRev||!graph.ids.monitor.value||!graph.ids.main.value)
            return rejected;
        const auto changes=planHeadphoneStarter(graph.roster,graph.ids.main,graph.ids.monitor);
        if(changes.empty()){
            rejected.error="No eligible MAIN sources or headphone mix already configured";
            return rejected;
        }
        return applyNativeWireTransaction(ep,rev,rosterRev,changes);
    }

    NativeBusResult applyNativeWireTransaction(
            std::uint64_t ep,std::uint64_t expectedPcmRev,
            std::uint64_t expectedRosterRev,
            std::span<const armix::mixer::WireChange> changes,
            bool outputsDisarmed=false,const std::function<bool()>& stillValid={},
            armix::mixer::RetirementCommitMode retirementMode=armix::mixer::RetirementCommitMode::synchronous,
            const std::function<bool()>& beforePublish={}) {
        using namespace armix::mixer;
        NativeBusResult r{};
        r.pcmRevision=nativeAccepted_.pcmRevision;
        r.rosterRevision=nativeAccepted_.graph.roster.revision();
        // This method has NO physical request argument. Always publish
        // the previously accepted identical source/clock configuration.
        if(!channelIdPhysicalPcmActive()||!ready()||
           ep!=epoch()||nativeAccepted_.deviceEpoch!=ep||
           !nativeAccepted_.fxOwners||
           expectedPcmRev!=nativeAccepted_.pcmRevision||
           expectedRosterRev!=nativeAccepted_.graph.roster.revision()) {
            r.error="STALE_NATIVE_WIRE_GRAPH";return r;
        }
        if(changes.empty()||changes.size()>256){
            r.error="INVALID_NATIVE_WIRE_BATCH";return r;
        }
        try {
            auto roster=nativeAccepted_.graph.roster;
            const auto changed=roster.wireTransaction(expectedRosterRev,changes);
            if(!changed.ok()){
                r.error=changed.fault==ChannelEditFault::missingEdge
                    ?"NATIVE_WIRE_STALE_EDGE":
                    changed.fault==ChannelEditFault::duplicateSend
                    ?"NATIVE_WIRE_DUPLICATE_ROUTE":"NATIVE_WIRE_TRANSACTION_REJECTED";
                return r;
            }
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseRevision(
                    ep,expectedPcmRev+1,*nativeAccepted_.fxOwners,bank)!=
               DynamicChannelFxLeaseBank::Fault::none){
                r.error="NATIVE_WIRE_FX_LEASE_REJECTED";return r;
            }
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(owner);
            fx.context=owner.get();
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            fx.deviceEpoch=ep;
            fx.graphRevision=expectedPcmRev+1;
            // New parallel SENDs may inherit existing PCM history. Other
            // edits retain their established publication policy.
            const bool addition=std::all_of(changes.begin(),changes.end(),
                [](const auto& w){return w.kind==WireChange::Kind::connect;});
            const bool removal=std::all_of(changes.begin(),changes.end(),
                [](const auto& w){return w.kind==WireChange::Kind::remove;});
            const auto valid=[this,ep,expectedPcmRev,stillValid]{return ready()&&ep==epoch()&&nativeTopologyMatches(ep,expectedPcmRev)&&
                (!stillValid||stillValid());};
            if(!valid()){r.error="STALE_NATIVE_WIRE_GRAPH";return r;}
            // Stopped edits have no audible edge to fade or callback receipt
            // to wait for. Keep the same physical authorization check at
            // publication; do not force an artificial retirement timeout.
            auto published=outputsDisarmed?nativePublisher_.commit(
                roster,nativeAccepted_.graph.request,expectedPcmRev,
                ep,epoch(),true,fx,true,false,nullptr,nullptr,false,{},0,valid,false,false,false,
                RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(ep)):
                addition?nativePublisher_.commit(
                roster,nativeAccepted_.graph.request,expectedPcmRev,
                ep,epoch(),false,fx,true,false,nullptr,nullptr,false,{},0,valid,false,true,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep)):
                removal?nativePublisher_.commit(roster,nativeAccepted_.graph.request,expectedPcmRev,
                    ep,epoch(),false,fx,true,false,nullptr,nullptr,false,{},0,valid,false,false,true,retirementMode,{},sameEpochExternalCount(ep)):
                nativePublisher_.commit(roster,nativeAccepted_.graph.request,expectedPcmRev,
                ep,epoch(),false,fx,true,false,nullptr,nullptr,false,{},0,valid,false,false,false,
                RetirementCommitMode::synchronous,{},sameEpochExternalCount(ep));
            if(!published.ok()){
                r.error=published.graphError.fault==DynamicGraphFault::cycle
                    ?"NATIVE_WIRE_FEEDBACK_CYCLE":published.fault==DynamicNativeSessionPublisher::Fault::retirementPending?
                    "NATIVE_WIRE_RETIREMENT_PENDING":published.fault==DynamicNativeSessionPublisher::Fault::retirementCancelled?
                    "NATIVE_WIRE_RETIREMENT_CANCELLED":published.fault==DynamicNativeSessionPublisher::Fault::retirementTimeout?
                    "NATIVE_WIRE_FADE_NOT_CONFIRMED":(published.fault==DynamicNativeSessionPublisher::Fault::continuityUnavailable||
                    published.fault==DynamicNativeSessionPublisher::Fault::outputArmed)?
                    "NATIVE_WIRE_LIVE_CONTINUITY_UNAVAILABLE":"NATIVE_WIRE_PCM_GRAPH_REJECTED";
                return r;
            }
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=published.revision;
            reapplyExternalOutputsSameEpoch();
            nativeStructureLive_=true; // never fall back to incompatible M4
            nativeMeterEpoch_.store(0,std::memory_order_release);
            r.accepted=true;r.error="";
            r.pcmRevision=published.revision;
            r.rosterRevision=nativeAccepted_.graph.roster.revision();
            return r;
        }catch(...){
            r.error="NATIVE_WIRE_PREPARE_FAILED";return r;
        }
    }

    auto pollDeferredRetirement(){return nativePublisher_.pollDeferredRetirement();}
    void cancelDeferredRetirement() noexcept {nativePublisher_.cancelDeferredRetirement();}

    // E6: Original migrated CH1-10 AND added dynamic INPUTs are driven
    // by the same installed ChannelId publisher, callback and VST3 lease.
    // Identity/epoch/revision gates precede any audible DSP mutation.
    // CONTROL-only O(1) accepted roster lookup; no status serialization.
    std::optional<armix::midi::MixerScalar> nativeMidiScalar(armix::mixer::ChannelId id) const noexcept {
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        if(!nativeStructureLive_||!nativeTopologyMatches(ep,rev))return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);
        using Role=armix::mixer::ChannelRole;
        if(row&&row->role==Role::main){armix::midi::MixerScalar s{};s.epoch=ep;s.graph=rev;s.roster=nativeAccepted_.graph.roster.revision();s.mainHost=true;return s;}
        if(!row||(row->role!=Role::input&&row->role!=Role::group&&row->role!=Role::fxReturn)||
           (row->role!=Role::input&&originalM4Aux(id)))return {};
        armix::midi::MixerScalar s{ep,rev,nativeAccepted_.graph.roster.revision(),
            row->faderLinear,row->pan,row->role!=Role::input,row->mute,row->solo,
            nativeAccepted_.fxOwners!=nullptr,nativeAccepted_.fxOwners&&nativeAccepted_.fxOwners->rackBypassed(id)};
        s.trimAvailable=row->role==Role::input;s.trim=row->inputGainLinear;
        s.sumAvailable=true;s.sum=row->wireSumGainLinear;return s;
    }
    std::optional<armix::midi::MixerScalar> nativeMidiSendScalar(armix::mixer::ChannelId id,uint64_t edge,uint64_t dest)const noexcept{
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        if(!nativeStructureLive_||!nativeTopologyMatches(ep,rev)||!ready())return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);if(!row)return {};
        for(const auto& wire:row->sends)if(wire.edgeId==edge&&!wire.primaryOutput&&wire.destination.value==dest){
            armix::midi::MixerScalar s{};s.epoch=ep;s.graph=rev;s.roster=nativeAccepted_.graph.roster.revision();
            s.sendAvailable=true;s.sendLevel=wire.gain;s.sendOn=wire.enabled;return s;
        }
        return {};
    }
    // Exact current insert identity, resolved within its ChannelId at readback.
    // No slot ordinal is persisted. A missing owner never falls back to another FX.
    std::optional<armix::midi::MixerScalar> nativeMidiFxScalar(
            armix::mixer::ChannelId id,armix::midi::Param param,uint64_t insert) const noexcept {
        using namespace armix::midi;
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        if(!nativeStructureLive_||!nativeTopologyMatches(ep,rev)||!nativeAccepted_.fxOwners)return {};
        const auto* row=nativeAccepted_.graph.roster.find(id);
        using Role=armix::mixer::ChannelRole;
        if(!row||(row->role!=Role::input&&row->role!=Role::group&&row->role!=Role::fxReturn&&row->role!=Role::main))return {};
        MixerScalar s{};s.epoch=ep;s.graph=rev;s.roster=nativeAccepted_.graph.roster.revision();
        if(param==Param::globalFxBypass&&row->role==Role::main&&!insert){
            s.fxBypassAvailable=true;s.fxBypassed=globalFxBypassed();return s;
        }
        if(param!=Param::fxSlotBypass||!insert)return {};
        const auto token="g5c-"+juce::String(static_cast<juce::int64>(insert));
        const auto count=nativeAccepted_.fxOwners->insertCount(id);
        for(size_t slot=0;slot<count;++slot){
            const auto* owner=nativeAccepted_.fxOwners->ownerForControl(id,slot);
            if(owner&&*owner&&(*owner)->instanceId==token){
                s.fxBypassAvailable=true;s.fxBypassed=(*owner)->bypassRequested.load(std::memory_order_acquire);
                s.fxSlot=slot;return s;
            }
        }
        return {};
    }
    bool setNativeInputMix(std::uint64_t epochValue,std::uint64_t revision,
                           armix::mixer::ChannelId id,float gain,float pan) noexcept {
        if(!channelIdPhysicalPcmActive()||
           nativeAccepted_.deviceEpoch!=epochValue||
           epochValue!=epoch()||revision!=nativeAccepted_.pcmRevision||
           !std::isfinite(gain)||gain<0.f||gain>4.f||
           !std::isfinite(pan)||pan< -1.f||pan>1.f)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=armix::mixer::ChannelRole::input)return false;
        if(!nativePublisher_.setChannelMix(epochValue,revision,id,gain,pan))
            return false;
        if(!nativeAccepted_.graph.roster.rememberLiveMix(id,gain,pan)) {
            topologyFault_.store(true,std::memory_order_release);
            return false; // never ACK a rendered state missing from readback
        }
        nativeControlDirty_=true;
        return true;
    }
    // Real ChannelId pre-insert digital input trim. Safe 64-sample DSP ramp;
    // no new graph, callback, plugin instance or WIRE edit.
    bool setNativeInputGain(std::uint64_t epochValue,std::uint64_t revision,
                            armix::mixer::ChannelId id,float gain) noexcept {
        if(!channelIdPhysicalPcmActive()||
           nativeAccepted_.deviceEpoch!=epochValue||epochValue!=epoch()||
           revision!=nativeAccepted_.pcmRevision||
           !std::isfinite(gain)||gain<0.f||gain>16.f)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=armix::mixer::ChannelRole::input)return false;
        if(!nativePublisher_.setChannelInputGain(epochValue,revision,id,gain))return false;
        if(!nativeAccepted_.graph.roster.rememberLiveInputGain(id,gain)) {
            topologyFault_.store(true,std::memory_order_release);
            return false;
        }
        nativeControlDirty_=true;
        return true;
    }
    bool setNativeAuxOutputLimiter(std::uint64_t epochValue,std::uint64_t revision,
                                   armix::mixer::ChannelId id,bool enabled) noexcept {
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.deviceEpoch!=epochValue||
           epochValue!=epoch()||revision!=nativeAccepted_.pcmRevision)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=armix::mixer::ChannelRole::group||
           !nativePublisher_.setAuxOutputLimiter(epochValue,revision,id,enabled))return false;
        if(!nativeAccepted_.graph.roster.rememberLiveAuxOutputLimiter(id,enabled))return false;
        nativeControlDirty_=true;
        return true;
    }
    bool setNativeInputPolarity(std::uint64_t epochValue,std::uint64_t revision,
                                armix::mixer::ChannelId id,bool inverted) noexcept {
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.deviceEpoch!=epochValue||
           epochValue!=epoch()||revision!=nativeAccepted_.pcmRevision)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=armix::mixer::ChannelRole::input||
           !nativePublisher_.setChannelPolarity(epochValue,revision,id,inverted))return false;
        if(!nativeAccepted_.graph.roster.rememberLivePolarity(id,inverted)){
            topologyFault_.store(true,std::memory_order_release);
            return false;
        }
        nativeControlDirty_=true;
        return true;
    }
    bool setNativeWireSumGain(std::uint64_t epochValue,std::uint64_t revision,
                            armix::mixer::ChannelId id,float gain) noexcept {
        if(!channelIdPhysicalPcmActive()||
           nativeAccepted_.deviceEpoch!=epochValue||epochValue!=epoch()||
           revision!=nativeAccepted_.pcmRevision||
           !std::isfinite(gain)||gain<0.f||gain>2.f)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||(channel->role!=armix::mixer::ChannelRole::input && channel->role!=armix::mixer::ChannelRole::group && channel->role!=armix::mixer::ChannelRole::fxReturn))return false;
        if(!nativePublisher_.setChannelWireSumGain(epochValue,revision,id,gain))return false;
        if(!nativeAccepted_.graph.roster.rememberLiveWireSumGain(id,gain)) {
            topologyFault_.store(true,std::memory_order_release);
            return false;
        }
        nativeControlDirty_=true;
        return true;
    }
    bool setNativeInputMuteSolo(std::uint64_t epochValue,std::uint64_t revision,
                                armix::mixer::ChannelId id,
                                bool mute,bool solo) noexcept {
        if(!channelIdPhysicalPcmActive()||
           nativeAccepted_.deviceEpoch!=epochValue||
           epochValue!=epoch()||revision!=nativeAccepted_.pcmRevision)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel||channel->role!=armix::mixer::ChannelRole::input)return false;
        if(!nativePublisher_.setChannelMuteSolo(
                  epochValue,revision,id,mute,solo))return false;
        if(!nativeAccepted_.graph.roster.rememberLiveMuteSolo(id,mute,solo)) {
            topologyFault_.store(true,std::memory_order_release);
            return false;
        }
        nativeControlDirty_=true;
        return true;
    }

    bool nativeBusTopologyLive() const noexcept {
        return nativeStructureLive_ && channelIdPhysicalPcmActive();
    }
    // Live bus controls update only verified ChannelIds and their canonical
    // roster values. Group/FX RETURN faders are actual post-insert PCM,
    // not a browser-only knob or duplicated legacy M4 strip.
    bool setNativeBusMix(std::uint64_t epochAtEdit,
                         std::uint64_t expectedPcmRevision,
                         armix::mixer::ChannelId id,float gain,float pan) noexcept {
        if(!channelIdPhysicalPcmActive() || epochAtEdit!=epoch() ||
           expectedPcmRevision!=nativeAccepted_.pcmRevision)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel || (channel->role!=armix::mixer::ChannelRole::group &&
                        channel->role!=armix::mixer::ChannelRole::fxReturn) ||
           originalM4Aux(id))
            return false; // original AUX 1–4 belong to M4 control state
        if(!nativePublisher_.setChannelMix(
             epochAtEdit,expectedPcmRevision,id,gain,pan))return false;
        return nativeAccepted_.graph.roster.rememberLiveMix(id,gain,pan);
    }

    // Realtime GROUP/FX_RETURN mute and solo have the same verified
    // ChannelId PCM target as INPUT, but NEVER mutate an original M4 AUX.
    bool setNativeBusMuteSolo(std::uint64_t epochAtEdit,
                              std::uint64_t expectedPcmRevision,
                              armix::mixer::ChannelId id,
                              bool mute,bool solo) noexcept {
        if(!channelIdPhysicalPcmActive()||epochAtEdit!=epoch()||
           expectedPcmRevision!=nativeAccepted_.pcmRevision)return false;
        const auto* channel=nativeAccepted_.graph.roster.find(id);
        if(!channel || (channel->role!=armix::mixer::ChannelRole::group &&
                        channel->role!=armix::mixer::ChannelRole::fxReturn) ||
           originalM4Aux(id))return false;
        if(!nativePublisher_.setChannelMuteSolo(
             epochAtEdit,expectedPcmRevision,id,mute,solo))return false;
        if(!nativeAccepted_.graph.roster.rememberLiveMuteSolo(id,mute,solo)) {
            topologyFault_.store(true,std::memory_order_release);
            return false;
        }
        nativeControlDirty_=true;
        return true;
    }

    // EdgeId-keyed live SEND level: no graph compile, VST recreation or
    // callback handoff. Primary outputs retain their unity-gain contract.
    bool setNativeWireGain(std::uint64_t ep,std::uint64_t graphRev,
                           std::uint64_t rosterRev,armix::mixer::ChannelId source,
                           std::uint64_t edgeId,float gain) noexcept {
        if(!channelIdPhysicalPcmActive()||!ready()||ep!=epoch()||
           graphRev!=nativeAccepted_.pcmRevision||
           rosterRev!=nativeAccepted_.graph.roster.revision()||
           !std::isfinite(gain)||gain<0.f||gain>4.f)return false;
        const auto* row=nativeAccepted_.graph.roster.find(source);
        if(!row||!edgeId)return false;
        for(const auto& edge:row->sends)
            if(edge.edgeId==edgeId&&!edge.primaryOutput) {
                if(!nativePublisher_.setWireGain(ep,graphRev,source,edgeId,gain))return false;
                if(!nativeAccepted_.graph.roster.rememberLiveParallelSend(
                       source,edge.destination,edge.preFader,gain))return false;
                nativeControlDirty_=true;
                return true;
            }
        return false;
    }
    // SEND ON/OFF changes only the selected existing EdgeId audio gate.
    // A 64-sample PCM ramp preserves the saved level/tap/PAN and WIRE.
    bool setNativeWireEnabled(std::uint64_t ep,std::uint64_t graphRev,
                              std::uint64_t rosterRev,armix::mixer::ChannelId source,
                              std::uint64_t edgeId,bool enabled) noexcept {
        if(!channelIdPhysicalPcmActive()||!ready()||ep!=epoch()||
           graphRev!=nativeAccepted_.pcmRevision||
           rosterRev!=nativeAccepted_.graph.roster.revision())return false;
        const auto* row=nativeAccepted_.graph.roster.find(source);
        if(!row||!edgeId)return false;
        for(const auto& edge:row->sends)
            if(edge.edgeId==edgeId&&!edge.primaryOutput){
                if(!nativePublisher_.setWireEnabled(ep,graphRev,source,edgeId,enabled))
                    return false;
                if(!nativeAccepted_.graph.roster.rememberLiveSendEnabled(source,edgeId,enabled)){
                    topologyFault_.store(true,std::memory_order_release);
                    return false;
                }
                nativeControlDirty_=true;
                return true;
            }
        return false;
    }
    int nativePcmLatencySamples() const noexcept {
        return channelIdPhysicalPcmActive()?
            nativePublisher_.latencySamples(epoch(),nativeAccepted_.pcmRevision):0;
    }
    armix::mixer::DynamicPreparedMixerBlock::LatencyPlanSummary nativePcmLatencyPlan() const noexcept {
        return channelIdPhysicalPcmActive()?
            nativePublisher_.latencyPlanSummary(epoch(),nativeAccepted_.pcmRevision):
            armix::mixer::DynamicPreparedMixerBlock::LatencyPlanSummary{};
    }
    static juce::var performanceStats(const armix::rt::PerformanceObservation::Snapshot& s) {
        if(!s.coherent||!s.calls)return {};
        auto v=std::make_unique<juce::DynamicObject>();
        v->setProperty("calls",static_cast<double>(s.calls));v->setProperty("totalUs",s.totalNs/1000.);
        v->setProperty("budgetUs",s.budgetNs/1000.);v->setProperty("avgUs",s.totalNs/(1000.*s.calls));
        v->setProperty("frames",static_cast<double>(s.frames));
        if(s.calls>=20)v->setProperty("p95Us",s.p95Ns/1000.);
        if(s.calls>=100)v->setProperty("p99Us",s.p99Ns/1000.);
        v->setProperty("peakUs",s.peakNs/1000.);v->setProperty("over",static_cast<double>(s.over));
        return juce::var(v.release());
    }
    juce::var performanceRows(std::uint64_t ep,std::uint64_t rev,std::uint64_t token,bool paths=false) const {
        if(!nativeTopologyMatches(ep,rev)||renderedNativeRevision()!=rev||!nativeAccepted_.fxOwners)return {};
        const auto& bank=*nativeAccepted_.fxOwners;
        juce::Array<juce::var> rows,channels;juce::String identity;
        for(const auto& input:nativeAccepted_.graph.request.sources)
            identity<<juce::String(std::to_string(input.id.value))<<"/"<<input.inputL<<"/"<<input.inputR<<"/"<<juce::String(std::to_string(input.deckId))<<"\n";
        for(const auto& channel:nativeAccepted_.graph.roster.channels()){
            auto target=std::make_unique<juce::DynamicObject>();
            target->setProperty("id",juce::String(std::to_string(channel.id.value)));
            target->setProperty("name",juce::String(channel.name));channels.add(juce::var(target.release()));
            identity<<juce::String(std::to_string(channel.id.value))<<"/"<<juce::String(channel.name)<<"/"<<
                static_cast<int>(channel.role)<<"/"<<static_cast<int>(channel.format)<<"/"<<channel.inputGainLinear<<"/"<<static_cast<int>(channel.polarityInverted)<<"/"<<
                channel.wireSumGainLinear<<"/"<<channel.faderLinear<<"/"<<channel.pan<<"/"<<
                static_cast<int>(channel.mute)<<"/"<<static_cast<int>(channel.solo)<<"\n";
            if(channel.auxOutputLimiter)identity<<"aux-ext-limiter:on\n";
            for(const auto& edge:channel.sends)
                identity<<juce::String(std::to_string(edge.destination.value))<<"/"<<edge.gain<<"/"<<edge.pan<<"/"<<
                    static_cast<int>(edge.enabled)<<"/"<<static_cast<int>(edge.preFader)<<"\n";
            juce::var mainFirst,mainLast;
            if(paths&&bank.insertCount(channel.id)){
                for(const auto& path:nativePublisher_.latencyPaths(ep,rev,channel.id))
                    if(path.role==armix::mixer::ChannelRole::main&&!path.direct){
                        mainFirst=path.earliest.total();mainLast=path.latest.total();break;
                    }
            }
            for(std::size_t i=0;i<bank.insertCount(channel.id);++i){
                const auto* lease=bank.ownerForControl(channel.id,i);if(!lease||!*lease)continue;
                const auto& fx=**lease;
                const bool bypass=globalFxBypassed_.load(std::memory_order_acquire)||bank.rackBypassed(channel.id)||
                    fx.bypassRequested.load(std::memory_order_acquire);
                const bool fault=fx.processFaulted()||fx.latencyChanged.load(std::memory_order_acquire);
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("instance",fx.instanceId);row->setProperty("name",fx.name);
                row->setProperty("channel",juce::String(channel.name));
                row->setProperty("channelId",juce::String(std::to_string(channel.id.value)));
                row->setProperty("state",fault?"FAULT":bypass?"BYPASS_REQUESTED":fx.dspSleeping.load(std::memory_order_relaxed)?"IDLE":"ENABLED");
                row->setProperty("declaredSamples",fx.latencySamples);
                row->setProperty("stats",performanceStats(fx.performanceObservation.snapshot(token)));
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
                if(const auto* isolated=dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor*>(fx.processor.get())){
                    row->setProperty("isolated",true);
                    row->setProperty("workerStats",performanceStats(isolated->workerPerformance(token)));
                    row->setProperty("workerFault",static_cast<int>(isolated->fault()));
                    row->setProperty("workerRecoveryExhausted",isolated->recoveryExhaustedForControl());
                    if(isolated->runtimeUnavailableForControl())row->setProperty("state","FAULT");
                    identity<<"worker/"<<juce::String(std::to_string(isolated->workerPerformanceGeneration()))<<"/"<<static_cast<int>(isolated->fault())<<"/";
                }
#endif
                row->setProperty("hostScratchBytes",static_cast<double>((fx.dryLeft.capacity()+fx.dryRight.capacity())*sizeof(float)+fx.dryDelay.samples()*2*sizeof(float)));
                if(paths){row->setProperty("mainFirst",mainFirst);row->setProperty("mainLast",mainLast);}
                identity<<fx.instanceId<<"/"<<fx.catalogId<<"/"<<fx.latencySamples<<"/"<<static_cast<int>(bypass)<<"/"<<static_cast<int>(fault)<<";";
                rows.add(juce::var(row.release()));
            }
        }
        auto v=std::make_unique<juce::DynamicObject>();v->setProperty("rows",juce::var(rows));
        v->setProperty("channels",juce::var(channels));
        v->setProperty("identity",identity);v->setProperty("legacyExternalUnsupported",bank.externalChannel().value!=0);
        return juce::var(v.release());
    }
    juce::var latencyCheckGraph(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId source) const {
        using namespace armix::mixer;
        if(!nativeTopologyMatches(ep,rev)||renderedNativeRevision()!=rev)return {};
        const auto& roster=nativeAccepted_.graph.roster;
        const auto* row=roster.find(source);
        if(!row)return {};
        auto result=std::make_unique<juce::DynamicObject>();
        result->setProperty("channel",juce::String(row->name));
        const auto timing=nativePcmLatencyPlan();
        result->setProperty("policy",timing.hasMonitor&&timing.monitorPolicy==MonitorLatencyPolicy::aligned?
            "MAIN/MONITOR aligned":timing.hasMonitor&&timing.monitorPolicy==MonitorLatencyPolicy::monitorOnly?
            "LIVE MAIN · MONITOR aligned locally":timing.hasMonitor?"LIVE-FIRST · independent MONITOR":"LIVE-FIRST MAIN");
        juce::Array<juce::var> paths,sourceFx;
        const auto bank=nativeAccepted_.fxOwners;
        juce::String fingerprint;
        const auto id=[](ChannelId ch){return juce::String(std::to_string(ch.value));};
        for(const auto& input:nativeAccepted_.graph.request.sources)
            fingerprint<<id(input.id)<<"/"<<input.inputL<<"/"<<input.inputR<<"/"<<
                juce::String(std::to_string(input.deckId))<<"\n";
        for(const auto& channel:roster.channels()){
            fingerprint<<id(channel.id)<<"/"<<static_cast<int>(channel.role)<<"/"<<
                static_cast<int>(channel.format)<<"/"<<channel.inputGainLinear<<"/"<<static_cast<int>(channel.polarityInverted)<<"/"<<
                channel.wireSumGainLinear<<"/"<<channel.faderLinear<<"/"<<channel.pan<<"/"<<
                static_cast<int>(channel.mute)<<"/"<<static_cast<int>(channel.solo)<<"\n";
            if(channel.auxOutputLimiter)fingerprint<<"aux-ext-limiter:on\n";
            for(const auto& edge:channel.sends)
                fingerprint<<id(edge.destination)<<"/"<<edge.gain<<"/"<<edge.pan<<"/"<<
                    static_cast<int>(edge.enabled)<<"/"<<static_cast<int>(edge.preFader)<<"\n";
            if(!bank)continue;
            for(std::size_t i=0;i<bank->insertCount(channel.id);++i){
                const auto* lease=bank->ownerForControl(channel.id,i);
                if(!lease||!*lease)continue;
                if((*lease)->latencyChanged.load(std::memory_order_acquire))return {};
                const bool bypass=globalFxBypassed_.load(std::memory_order_acquire)||
                    bank->rackBypassed(channel.id)||(*lease)->bypassRequested.load(std::memory_order_acquire);
                fingerprint<<(*lease)->catalogId<<"/"<<(*lease)->latencySamples<<"/"<<static_cast<int>(bypass)<<"\n";
                if(channel.id==source){
                    auto effect=std::make_unique<juce::DynamicObject>();
                    effect->setProperty("name",(*lease)->name);
                    effect->setProperty("samples",(*lease)->latencySamples);
                    effect->setProperty("bypassed",bypass);
                    sourceFx.add(juce::var(effect.release()));
                }
            }
        }
        const auto describe=[&](const DynamicPreparedMixerBlock::PathDelay& delay){
            juce::Array<juce::var> steps;
            for(const auto& step:delay.steps){
                using Kind=DynamicPreparedMixerBlock::LatencyStep::Kind;
                auto entry=std::make_unique<juce::DynamicObject>();
                const auto* channel=roster.find(step.channel);
                entry->setProperty("channelId",id(step.channel));
                entry->setProperty("channel",channel?juce::String(channel->name):id(step.channel));
                entry->setProperty("kind",step.kind==Kind::rack?"RACK":step.kind==Kind::wire?"WIRE":
                    step.kind==Kind::direct?"DIRECT PAD":"TERMINAL PAD");
                if(step.edge)entry->setProperty("edgeId",juce::String(std::to_string(step.edge)));
                entry->setProperty("fx",step.fx);entry->setProperty("pdc",step.pdc);
                if(step.kind==Kind::rack){
                    juce::Array<juce::var> inserts;
                    int listed=0;
                    if(bank)for(std::size_t i=0;i<bank->insertCount(step.channel);++i){
                        const auto* lease=bank->ownerForControl(step.channel,i);
                        if(!lease||!*lease)continue;
                        const auto& fx=**lease;
                        if(fx.latencySamples<=0)continue;
                        auto item=std::make_unique<juce::DynamicObject>();
                        item->setProperty("name",fx.name);
                        item->setProperty("samples",fx.latencySamples);
                        item->setProperty("bypassed",globalFxBypassed_.load(std::memory_order_acquire)||
                            bank->rackBypassed(step.channel)||fx.bypassRequested.load(std::memory_order_acquire));
                        listed+=fx.latencySamples;
                        inserts.add(juce::var(item.release()));
                    }
                    entry->setProperty("inserts",juce::var(inserts));
                    entry->setProperty("unattributed",step.fx-listed);
                }
                steps.add(juce::var(entry.release()));
            }
            return juce::var(steps);
        };
        for(const auto& path:nativePublisher_.latencyPaths(ep,rev,source,true)){
            if(path.role==ChannelRole::monitor&&!nativeAccepted_.hardware.monitorEnabled)continue;
            const auto* target=roster.find(path.destination);
            if(!target)continue;
            auto entry=std::make_unique<juce::DynamicObject>();
            entry->setProperty("key",id(path.destination)+(path.direct?":out":""));
            entry->setProperty("name",(path.direct?juce::String("Direct OUT · "):juce::String{})+juce::String(target->name));
            entry->setProperty("role",path.direct?"DIRECT":path.role==ChannelRole::main?"MAIN":
                path.role==ChannelRole::monitor?"MONITOR":"BUS");
            entry->setProperty("first",path.earliest.total());
            entry->setProperty("last",path.latest.total());
            entry->setProperty("firstFx",path.earliest.fx);
            entry->setProperty("firstPdc",path.earliest.pdc);
            entry->setProperty("lastFx",path.latest.fx);
            entry->setProperty("lastPdc",path.latest.pdc);
            entry->setProperty("firstSteps",describe(path.earliest));
            entry->setProperty("lastSteps",describe(path.latest));
            paths.add(juce::var(entry.release()));
        }
        result->setProperty("paths",juce::var(paths));
        result->setProperty("rack",juce::var(sourceFx));
        result->setProperty("unreportedLegacyRack",bank&&bank->externalLeaseForControl()!=nullptr);
        result->setProperty("fingerprint",juce::SHA256(fingerprint.toRawUTF8(),
            fingerprint.getNumBytesAsUTF8()).toHexString());
        return juce::var(result.release());
    }
    auto& latencyObservation() noexcept {return nativePublisher_.latencyObservation();}
    // CONTROL snapshot: genuine stable ChannelIds from the SAME publisher
    // as physical PCM. No guessed IDs, synthetic UI routes or JS DSP.

    // Cooperative CONTROL capture of the exact detached FX bank. VST3 state
    // calls retain their message-thread affinity; each turn captures at most
    // one processor, without a wait/sleep loop or physical driver query.
    struct RetainedMixerCapture final {
        armix::session::MixerSessionDocument document;
        std::uint64_t dlmsDesignRevision=0;
        std::vector<armix::shows::BinaryState> states;
        std::shared_ptr<armix::mixer::DynamicChannelFxLeaseBank> owners;
        std::set<juce::String> hashes;
        std::uint64_t observedEpoch=0,ownerEpoch=0,revision=0;
        std::size_t channel=0,slot=0;
        juce::int64 total=0;
        // Opt-in only for the detached editable workspace, never live Apply
        // or ordinary session Save. Stale recovery bytes require review.
        bool allowRecoveryCheckpoint=false,usedRecoveryCheckpoint=false;
        // Explicit device Apply only: a failed isolated worker may supply its
        // own verified checkpoint, but its slot must remain held, not restart
        // the same failing owner as a prerequisite for audio.
        bool holdFaultedIsolatedForApply=false;
        std::set<juce::String> heldApplyInstances;
        bool hasUnavailableState=false; // editable detached document only
        std::optional<std::uint32_t> isolatedReceiptStarted;
        // Only an explicitly validated remove intent may omit its own state.
        struct RemoveTarget {armix::mixer::ChannelId channel;std::size_t slot;juce::String instanceId;};
        std::optional<RemoveTarget> removeTarget;
        unsigned nativeSettlementAttempts=0;
        // Optional existing verified checkpoint, by exact durable owner ID.
        std::function<bool(const juce::String&,const juce::String&,juce::MemoryBlock&)> recoveryCheckpoint;
    };
    bool retainedCaptureCurrent(const RetainedMixerCapture& c) const noexcept {
        return c.owners && hasRetainedNativeSession() && epoch()==c.observedEpoch &&
            nativeAccepted_.deviceEpoch==c.ownerEpoch &&
            nativeAccepted_.pcmRevision==c.revision &&
            dlmsDesignRevision_==c.dlmsDesignRevision &&
            (!c.document.acceptedRevision || nativeAccepted_.graph.roster.revision()==c.document.acceptedRevision) &&
            nativeAccepted_.fxOwners==c.owners &&
            c.owners->epoch()==c.ownerEpoch && c.owners->revision()==c.revision;
    }
    juce::String beginRetainedMixerCapture(RetainedMixerCapture& capture) {
        try {
            RetainedMixerCapture c;
            c.observedEpoch=epoch();
            c.ownerEpoch=nativeAccepted_.deviceEpoch;
            c.revision=nativeAccepted_.pcmRevision;
            c.dlmsDesignRevision=dlmsDesignRevision_;
            c.owners=nativeAccepted_.fxOwners;
            if(!retainedCaptureCurrent(c))return "No authoritative retained native mixer";
            if(c.owners->externalChannel().value)
                return "External CH1 FX owner cannot yet be serialized independently";
            auto& doc=c.document;
            doc.roster=nativeAccepted_.graph.roster;
            doc.acceptedRevision=doc.roster.revision();
            doc.legacyIds=nativeAccepted_.graph.ids;
            doc.legacyIds.forgetRetiredStrips(doc.roster);
            doc.outputs=nativeAccepted_.hardware;
            doc.request=nativeAccepted_.graph.request;
            std::erase_if(doc.request.sources,[](const auto& source){
                return source.kind==armix::mixer::DynamicSourceKind::playerDeck&&
                       armix::mixer::isEphemeralApplicationPcmSource(source.deckId);
            });
            doc.waitingAsioInputs=waitingAsioInputs_;
            doc.logicalInputs=logicalInputs_;
            doc.logicalOutputs=logicalOutputs_;
            doc.lmsDraft=dlmsDesign_;
            doc.externalOutputs=externalOutputAssignments_;
            for(const auto& channel:doc.roster.channels()) {
                if(c.owners->insertCount(channel.id)>static_cast<std::size_t>(FxGraph::maxInsertsPerStrip))
                    return "Native FX count exceeded per-channel rack";
                if(c.owners->rackBypassed(channel.id))doc.rackBypassed.push_back(channel.id);
            }
            capture=std::move(c);
            return {};
        } catch(...) {return "Retained mixer capture initialization failed";}
    }
    // The detached graph still owns its exact processor leases. Under both
    // exclusive render permits each native processor settles its OWN bounded
    // mailbox; no central catalog whitelist, fake audio block or live ACK.
    enum class DetachedMailbox { ready,retry,unsupported };
    static DetachedMailbox settleDetachedNativeFx(FxGraph::FxInstance& fx) {
        armix::rt::RealtimeRenderPermit processorPermit(fx.processing);
        if(!processorPermit)return DetachedMailbox::retry;
        if(fx.processFaulted())return DetachedMailbox::unsupported;
        if(!fx.nativeControl||fx.nativeControl->stateSnapshotQuiescent())
            return DetachedMailbox::ready;
        try {fx.nativeControl->settleDetachedStateStep();}
        catch(...) {return DetachedMailbox::unsupported;}
        return fx.nativeControl->stateSnapshotQuiescent()?
            DetachedMailbox::ready:DetachedMailbox::retry;
    }

    juce::String stepRetainedMixerCapture(RetainedMixerCapture& c,bool& done) {
        done=false;
        if(!retainedCaptureCurrent(c))return "Audio connection changed; retry offline FX";
        try {
            const auto& rows=c.document.roster.channels();
            while(c.channel<rows.size() && c.slot>=c.owners->insertCount(rows[c.channel].id)) {
                ++c.channel;c.slot=0;
            }
            if(c.channel==rows.size()){done=true;return {};}
            armix::rt::RealtimeRenderPermit permit(rendering_);
            if(!permit)return {}; // next CONTROL turn, never sleep
            const auto id=rows[c.channel].id;
            const auto* owner=c.owners->ownerForControl(id,c.slot);
            if(!owner||!*owner||!(*owner)->processor||(*owner)->catalogId.isEmpty())
                return "Native FX lease missing during capture";
            if(!retainedCaptureCurrent(c))return "Audio connection changed; retry offline FX";
            if(c.removeTarget&&c.removeTarget->channel==id&&c.removeTarget->slot==c.slot){
                if(c.removeTarget->instanceId!=(*owner)->instanceId)
                    return "Retained FX remove target changed";
                ++c.slot;c.nativeSettlementAttempts=0;c.isolatedReceiptStarted.reset();
                return {}; // no processor call, even when its state cannot be captured
            }
            juce::MemoryBlock bytes;
            bool unavailable=false;
            const auto quarantine=[&]{
                // Never invent a default or drop a rack slot. Only editable
                // detached capture may retain an explicit unavailable owner.
                if(!c.allowRecoveryCheckpoint||(*owner)->instanceId.isEmpty())return false;
                unavailable=true;c.hasUnavailableState=true;bytes.reset();return true;
            };
            const auto recover=[&]{
                if(!c.allowRecoveryCheckpoint||!c.recoveryCheckpoint||
                   !c.recoveryCheckpoint((*owner)->catalogId,(*owner)->instanceId,bytes))
                    return false;
                c.usedRecoveryCheckpoint=true;return true;
            };
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
            if(auto* isolated=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>((*owner)->processor.get())){
                // Both permits remain held across the receipt and binary
                // copy. Only this detached path may capture a latency-
                // revoked worker; live Save/Show still rejects its state.
                armix::rt::RealtimeRenderPermit processorPermit((*owner)->processing);
                using Fresh=armix::vst::RuntimeVst3GraphProcessor::FreshState;
                if(processorPermit&&c.holdFaultedIsolatedForApply&&
                   (*owner)->instanceId.isNotEmpty()&&
                   ((*owner)->processFaulted()||isolated->runtimeUnavailableForControl())&&
                   isolated->copyDetachedRecoveryCheckpoint(bytes)) {
                    c.heldApplyInstances.insert((*owner)->instanceId);
                }else if(!processorPermit){
                    if(!c.allowRecoveryCheckpoint||++c.nativeSettlementAttempts<64)return {};
                    // Metadata/checkpoint only; never touch a busy owner.
                    if(!recover()&&!quarantine())return "FX render owner unavailable: "+(*owner)->catalogId;
                }else if((*owner)->processFaulted()){
                    if(!recover()&&!quarantine())return "FX process faulted: "+(*owner)->catalogId;
                }else{
                    const auto state=isolated->captureDetachedState(bytes);
                    if(state==Fresh::pending){
                        if(!c.allowRecoveryCheckpoint)return {};
                        const auto now=juce::Time::getMillisecondCounter();
                        if(!c.isolatedReceiptStarted)c.isolatedReceiptStarted=now;
                        if(now-*c.isolatedReceiptStarted<2000U)return {};
                    }
                    if(state!=Fresh::ready){
                        if(!c.allowRecoveryCheckpoint||
                           (!isolated->copyDetachedRecoveryCheckpoint(bytes)&&!recover())){
                            if(!quarantine())return "FX state not safely quiescent: "+(*owner)->catalogId;
                        }
                        if(!unavailable)c.usedRecoveryCheckpoint=true;
                    }
                }
                if(!unavailable&&(bytes.isEmpty()||bytes.getSize()>8U*1024U*1024U))
                    if(!quarantine())return "FX state not safely quiescent: "+(*owner)->catalogId;
            }else
#endif
            {
                const auto settlement=settleDetachedNativeFx(**owner);
                if(settlement==DetachedMailbox::retry&&++c.nativeSettlementAttempts<64)
                    return {}; // bounded next CONTROL turn
                if(settlement!=DetachedMailbox::ready){
                    if(!recover()&&!quarantine())return "FX state not safely quiescent: "+(*owner)->catalogId;
                }else if(!(*owner)->tryCaptureState(bytes)||
                         ((*owner)->nativeControl&&bytes.isEmpty()&&
                          !(*owner)->nativeControl->preservesEmptyStateSnapshot())){
                    if(!recover()&&!quarantine())return "FX state not quiescent: "+(*owner)->catalogId;
                }
            }
            if(!retainedCaptureCurrent(c))return "Audio connection changed; retry offline FX";
            c.total+=static_cast<juce::int64>(bytes.getSize());
            if(c.total>128LL*1024LL*1024LL)return "Native mixer vendor-state budget exceeded";
            const auto hash=unavailable?juce::String{}:juce::SHA256(bytes).toHexString();
            c.document.inserts.push_back({id,c.slot,(*owner)->catalogId,
                {},hash,(*owner)->name,0,
                (*owner)->bypassRequested.load(std::memory_order_acquire),(*owner)->instanceId,unavailable});
            if(!unavailable&&c.hashes.insert(hash).second) {
                armix::shows::BinaryState state;
                state.sha256=hash;state.bytes=std::move(bytes);
                c.states.push_back(std::move(state));
            }
            ++c.slot;c.nativeSettlementAttempts=0;c.isolatedReceiptStarted.reset(); // exactly one vendor read per CONTROL turn
            return {};
        } catch(...) {return "Retained FX state capture failed";}
    }

    // CONTROL-only capture of the currently INSTALLED ChannelId PCM graph.
    // Fail closed if any vendor cannot supply a quiescent binary state.
    // CONTROL-owned accepted metadata only. Never acquire the render permit,
    // call a vendor processor, copy binary state or gate any physical output.
    // CONTROL-only session metadata. UI may edit without a driver call,
    // global render permit or output mute. The revision guards stale editors,
    // not ordinary mixer operations. This is not physical route admission.
    std::uint64_t dlmsDesignRevision() const noexcept {return dlmsDesignRevision_;}
    const std::optional<armix::lms::OfflineSpeakerDraft>& dlmsDesign() const noexcept {return dlmsDesign_;}
    bool replaceDlmsDesign(std::uint64_t expected,std::optional<armix::lms::OfflineSpeakerDraft> next) {
        if(expected!=dlmsDesignRevision_||
           (next&&!armix::lms::OfflineSpeakerDraftPolicy::valid(*next)))return false;
        // Offline session editing is independent of physical graph admission.
        // Never permit a live route edit without its accepted owner.
        if(!nativeAccepted_.fxOwners&&!dlmsStage_.routes().empty())return false;
        if(dlmsStage_.desiredEpoch()!=epoch())dlmsStage_.clear();
        if(next&&!dlmsStage_.updateDesign(*next))return false;
        if(!next)dlmsStage_.clear();
        dlmsDesign_=std::move(next);
        ++dlmsDesignRevision_;
        return true;
    }
    using DlmsStage=armix::lms::LiveSpeakerOutputStage;
    struct DlmsPort {int physical=-1,ordinal=-1;juce::String name;bool occupied=false,sharesExternal=false;};
    std::vector<DlmsPort> dlmsPorts(const juce::StringArray& names,const juce::String& shareAsioDevice={}) const {
        std::vector<DlmsPort> result;
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.deviceEpoch!=epoch())return result;
        const int count=callbackOutputCount_.load(std::memory_order_acquire);
        if(count<1||count>DlmsStage::maxPins)return result;
        DlmsStage::Occupied used;
        const auto sink=nativeAccepted_.hardware.sinkPlan();
        const auto reserved=sink.reserved();
        for(std::size_t i=0;i<sink.reservedCount();++i)
            if(reserved[i]>=0&&reserved[i]<count)used.set(static_cast<std::size_t>(reserved[i]));
        DlmsStage::Occupied canSum;
        const auto ep=epoch();
        for(const auto& row:nativeAccepted_.graph.roster.channels()){
            const auto pair=nativePublisher_.externalOutput(ep,nativeAccepted_.pcmRevision,row.id);
            // Only an accepted direct ASIO EXT is eligible; a logical alias
            // or an unknown occupant keeps exclusive ownership of its pins.
            const bool verified=shareAsioDevice.isNotEmpty()&&externalOutputEpoch_==ep&&
                !logicalOutputs_.assignedPort(row.id.value)&&
                std::find(externalOutputVerified_.begin(),externalOutputVerified_.end(),row.id.value)!=externalOutputVerified_.end();
            for(int ordinal:{pair.first,pair.second})if(ordinal>=0&&ordinal<count)
                (verified?canSum:used).set(static_cast<std::size_t>(ordinal));
        }
        result.reserve(static_cast<std::size_t>(count));
        for(int i=0;i<count;++i){
            const int physical=enabledOutputPorts_[i].load(std::memory_order_relaxed);
            if(physical<0||physical>=names.size())continue;
            const auto name=names[physical];
            if(name.isEmpty()||armix::device::uniqueNamedPin(names,name)!=physical)continue;
            const auto index=static_cast<std::size_t>(i);
            const bool occupied=used.test(index)||(shareAsioDevice.isNotEmpty()&&
                logicalOutputPairReserved(shareAsioDevice,physical,physical));
            result.push_back({physical,i,name,occupied,!occupied&&canSum.test(index)});
        }
        return result;
    }
    const std::vector<DlmsStage::Route>& dlmsRoutes() const noexcept {return dlmsStage_.routes();}
    DlmsStage::Readback dlmsReadback() const noexcept {return dlmsStage_.readback(epoch());}
    auto dlmsAfsReadback() const {return dlmsStage_.afsReadback();}
    auto dlmsPeqReadback()const{return dlmsStage_.peqReadback();}
    void setDlmsPeqTap(int pin)noexcept{dlmsStage_.setPeqTap(pin);}
    void setDlmsLimiterTap(int pin)noexcept{dlmsStage_.setLimiterTap(pin);}
    void setDlmsAfsSpectrum(armix::lms::afs::Runtime::Source s) noexcept {dlmsStage_.setAfsSpectrum(s);}
    std::uint64_t dlmsAfsScope() const noexcept {return dlmsStage_.afsScope();}
    bool setDlmsAfsMode(armix::lms::afs::Runtime::Mode m) noexcept {return dlmsStage_.setAfsMode(m);}
    bool editDlmsAfs(armix::lms::afs::Edit e,int slot,std::uint64_t gen) noexcept {
        if(!gen&&e==armix::lms::afs::Edit::remove&&dlmsDesign_&&slot>=0&&slot<12){
            auto& fixed=dlmsDesign_->afsSettings.fixed;
            if(fixed[std::size_t(slot)].hz==0.)return false;
            fixed[std::size_t(slot)]={};dlmsStage_.syncAfsFixed(fixed);++dlmsDesignRevision_;return true;
        }
        return dlmsStage_.editAfs(e,slot,gen);
    }
    bool setDlmsAfsOptions(armix::lms::afs::Options options) noexcept {
        if(!dlmsDesign_||!options.valid())return false;
        if(dlmsDesign_->afsSettings.options!=options){dlmsDesign_->afsSettings.options=options;dlmsStage_.setAfsOptions(options);++dlmsDesignRevision_;}
        return true;
    }
    // Route authority is an explicit selection against the current named device
    // inventory. Design and ordinary controls do not requery or reopen the driver.
    bool setDlmsRoute(std::uint64_t expected,const armix::device::JuceActivePortSnapshot& pins,
                      double rate,const std::string& id,int physical,const juce::String& name,bool muted=true,bool explicitPatch=false){
        if(expected!=dlmsDesignRevision_||!dlmsDesign_||!channelIdPhysicalPcmActive()||
           !matchesSessionDevice(pins)||pins.epoch!=nativeAccepted_.deviceEpoch)return false;
        auto routes=dlmsStage_.desiredEpoch()==pins.epoch?dlmsStage_.routes():std::vector<DlmsStage::Route>{};
        std::erase_if(routes,[&](const auto& r){return r.outputId==id;});
        const auto ports=dlmsPorts(pins.outputNames,explicitPatch&&pins.typeName=="ASIO"?pins.deviceName:juce::String{});
        const auto it=std::find_if(ports.begin(),ports.end(),[&](const auto& p){
            return p.physical==physical&&p.name==name&&!p.occupied&&std::none_of(routes.begin(),routes.end(),[&](const auto& r){return r.ordinal==p.ordinal;});
        });
        if(it==ports.end())return false;
        const auto identity=(pins.typeName+"|"+pins.deviceName+"|"+name+"|"+juce::String(physical)).toStdString();
        routes.push_back({id,identity,it->ordinal,muted}); // preserve the selecting strip’s mute intent
        if(!dlmsStage_.submit(pins.epoch,rate,nativeAccepted_.graph.request.maxFrames,pins.outputCount,
            *dlmsDesign_,std::move(routes),true,it->sharesExternal?it->ordinal:-1))return false;
        if(it->sharesExternal){
            for(auto& patch:externalOutputAssignments_)
                if(patch.playbackDevice==pins.deviceName&&(patch.left==physical||patch.right==physical)&&
                   std::find(externalOutputVerified_.begin(),externalOutputVerified_.end(),patch.channel.value)!=externalOutputVerified_.end())
                    patch.speakerProtected=true;
            nativeControlDirty_=true;
        }
        return true;
    }
    int dlmsAuxFirstOrdinal() const noexcept {
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.deviceEpoch!=epoch())return -1;
        const int physical=callbackOutputCount_.load(std::memory_order_acquire);
        return physical>0&&DlmsStage::destinationCount(physical)>physical?physical:-1;
    }
    bool setDlmsAuxRoute(std::uint64_t expected,std::uint64_t ep,double rate,const std::string& id,
                         int lane,const std::string& identity,bool muted,std::uint64_t speakerStamp,
                         std::span<const int> refreshedLanes={}){
        const auto first=dlmsAuxFirstOrdinal();
        if(first<0||lane<0||first+lane>=DlmsStage::destinationCount(first)||ep!=epoch()||
           expected!=dlmsDesignRevision_||!dlmsDesign_)return false;
        const auto ordinal=first+lane;
        auto routes=dlmsStage_.desiredEpoch()==ep?dlmsStage_.routes():std::vector<DlmsStage::Route>{};
        std::erase_if(routes,[&](const auto& r){return r.outputId==id;});
        if(std::any_of(routes.begin(),routes.end(),[&](const auto& r){return r.ordinal==ordinal;}))return false;
        for(auto& route:routes)if(route.ordinal>=first&&
            std::find(refreshedLanes.begin(),refreshedLanes.end(),route.ordinal-first)!=refreshedLanes.end())
            route.speakerStamp=speakerStamp;
        routes.push_back({id,identity,ordinal,muted,speakerStamp});
        return dlmsStage_.submit(ep,rate,nativeAccepted_.graph.request.maxFrames,first,*dlmsDesign_,
                                 std::move(routes),true);
    }
    bool setDlmsRouteMute(std::uint64_t expected,const std::string& id,bool mute){
        if(expected!=dlmsDesignRevision_||!dlmsDesign_||dlmsStage_.desiredEpoch()!=epoch())return false;
        auto routes=dlmsStage_.routes();
        auto it=std::find_if(routes.begin(),routes.end(),[&](const auto& p){return p.outputId==id;});
        if(it==routes.end())return false;
        it->mute=mute;return dlmsStage_.updateRoutes(*dlmsDesign_,std::move(routes));
    }
    bool removeDlmsRoute(std::uint64_t expected,const std::string& id){
        if(expected!=dlmsDesignRevision_||!dlmsDesign_)return false;
        if(dlmsStage_.desiredEpoch()!=epoch()){dlmsStage_.clear();return true;}
        auto routes=dlmsStage_.routes();
        std::erase_if(routes,[&](const auto& p){return p.outputId==id;});
        return dlmsStage_.updateRoutes(*dlmsDesign_,std::move(routes));
    }
    void clearDlmsRoutes() noexcept {dlmsStage_.clear();}
    juce::String captureLiveMixerControls(armix::session::MixerSessionDocument& document) const {
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        const auto owners=nativeAccepted_.fxOwners;
        if(!channelIdPhysicalPcmActive()||!owners||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||owners->externalChannel().value)
            return "Live checkpoint requires an authoritative native mixer";
        armix::session::MixerSessionDocument draft;
        draft.roster=nativeAccepted_.graph.roster;
        draft.acceptedRevision=draft.roster.revision();
        draft.legacyIds=nativeAccepted_.graph.ids;
        draft.legacyIds.forgetRetiredStrips(draft.roster);
        draft.outputs=nativeAccepted_.hardware;
        draft.request=nativeAccepted_.graph.request;
        std::erase_if(draft.request.sources,[](const auto& source){
            return source.kind==armix::mixer::DynamicSourceKind::playerDeck&&
                   armix::mixer::isEphemeralApplicationPcmSource(source.deckId);
        });
        draft.waitingAsioInputs=waitingAsioInputs_;
        draft.logicalInputs=logicalInputs_;
        draft.logicalOutputs=logicalOutputs_;
        draft.lmsDraft=dlmsDesign_;
        draft.externalOutputs=externalOutputAssignments_;
        for(const auto& row:draft.roster.channels()) {
            const auto count=owners->insertCount(row.id);
            if(count>static_cast<std::size_t>(FxGraph::maxInsertsPerStrip))
                return "Live checkpoint FX count exceeded";
            if(owners->rackBypassed(row.id))draft.rackBypassed.push_back(row.id);
            for(std::size_t slot=0;slot<count;++slot) {
                const auto* owner=owners->ownerForControl(row.id,slot);
                if(!owner||!*owner||(*owner)->instanceId.isEmpty()||(*owner)->catalogId.isEmpty())
                    return "Live checkpoint FX identity unavailable";
                draft.inserts.push_back({row.id,slot,(*owner)->catalogId,{}, {},(*owner)->name,0,
                    (*owner)->bypassRequested.load(std::memory_order_acquire),(*owner)->instanceId});
            }
        }
        if(epoch()!=ep||nativeAccepted_.fxOwners!=owners||
           !nativeAccepted_.matches(nativePublisher_,ep,rev))
            return "Live mixer changed during metadata capture";
        document=std::move(draft);
        return {};
    }

    // Automatic and explicit Save may consume the same isolated worker's
    // fresh immutable receipt. Legacy/in-process vendor capture is NOT live-safe.
    static bool supportsSessionLiveCapture(
            const armix::mixer::LiveChannelFxGraph::FxInstance& fx,
            bool /*explicitPortable*/) noexcept {
        if(fx.processFaulted())return false;
        if(fx.supportsLiveStateSnapshot())return true;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        return dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor*>(fx.processor.get())!=nullptr;
#else
        return false;
#endif
    }

    static bool captureAcceptedLiveFxState(armix::mixer::LiveChannelFxGraph::FxInstance& fx,
                                          juce::MemoryBlock& bytes,bool /*explicitPortable*/) {
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        if(auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>(fx.processor.get()))
            // No vendor call, IPC wait, render permit or FxInstance process lock.
            return proxy->captureQualifiedSessionState(bytes)&&!fx.processFaulted();
#endif
        return fx.captureLiveState(bytes);
    }

    // Project Save uses an independent per-lease collection, not an
    // all-rack simultaneous idle gate. Each state is captured at or after
    // the request; edits after that slot's snapshot belong to the next Save.
    // No vendor call, render permit, audio mute or stale recovery checkpoint.
    juce::String captureLiveSessionBatch(armix::session::MixerSessionDocument& document,
            std::vector<armix::shows::BinaryState>& blobs,LiveSessionFxBatch& batch,
            bool explicitPortable) {
        armix::session::MixerSessionDocument draft;
        auto error=captureLiveMixerControls(draft);
        if(error.isNotEmpty())return error;
        const auto ep=epoch(),rev=nativeAccepted_.pcmRevision;
        const auto owners=nativeAccepted_.fxOwners;
        batch.bind(ep,rev,owners.get());
        bool pending=false;
        for(auto& slot:draft.inserts){
            const auto* owner=owners->ownerForControl(slot.channel,slot.slot);
            if(!owner||!*owner||(*owner)->instanceId!=slot.instanceId||
               (*owner)->catalogId!=slot.catalogId||!supportsSessionLiveCapture(**owner,explicitPortable))
                return "FX owner changed during session capture: "+slot.catalogId;
            const auto* key=owner->get();
            if(const auto* saved=batch.find(key)){slot.sha256=saved->sha256;continue;}
            juce::MemoryBlock bytes;
            bool captured=false;
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
            if(auto* isolated=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>((*owner)->processor.get())){
                using Fresh=armix::vst::RuntimeVst3GraphProcessor::FreshState;
                const auto result=isolated->captureProjectSnapshot(batch.ticket(),bytes);
                if(result==Fresh::rejected)
                    return "Isolated VST3 state unavailable: "+slot.catalogId;
                captured=result==Fresh::ready;
            }else
#endif
                captured=(*owner)->captureLiveSessionState(bytes);
            if(!captured){pending=true;continue;}
            const auto size=bytes.getSize();
            armix::shows::BinaryState state;
            state.sha256=juce::SHA256(bytes).toHexString();
            slot.sha256=state.sha256;state.bytes=std::move(bytes);
            if(!batch.put(key,std::move(state),size))
                return "Native mixer vendor-state budget exceeded";
        }
        if(epoch()!=ep||nativeAccepted_.fxOwners!=owners||
           !nativeAccepted_.matches(nativePublisher_,ep,rev))
            return "Native graph changed during FX snapshot";
        if(pending)return "RUNTIME_VST3_STATE_PENDING"; // also native mailbox; CONTROL retries
        std::vector<armix::shows::BinaryState> staged;
        std::set<juce::String> hashes;
        for(auto& [key,state]:batch.take()){
            (void)key;
            if(hashes.insert(state.sha256).second)staged.push_back(std::move(state));
        }
        document=std::move(draft);
        blobs=std::move(staged);
        return {};
    }

    juce::String captureNativeMixerSession(
            armix::session::MixerSessionDocument& document,
            std::vector<armix::shows::BinaryState>& blobs,
            bool retained=false,bool live=false,bool explicitPortable=false,
            LiveSessionFxBatch* batch=nullptr) noexcept {
        if(live&&batch&&!retained){
            try{return captureLiveSessionBatch(document,blobs,*batch,explicitPortable);}
            catch(...){return "Native graph/VST3 state capture failed";}
        }
        using namespace armix::mixer;
        const auto observedEpoch=epoch();
        const auto documentEpoch=retained?nativeAccepted_.deviceEpoch:observedEpoch;
        const auto retainedOwners=nativeAccepted_.fxOwners;
        // On physical STOP the callback publisher may already have retired
        // its routing generation, but the exact immutable accepted FX lease
        // bank and authored roster are still retained by the CONTROL owner.
        // This permits a detached binary snapshot, NOT a physical edit.
        const bool offlineSource=retained && hasRetainedNativeSession() &&
            documentEpoch!=0 && nativeAccepted_.pcmRevision!=0 &&
            retainedOwners &&
            retainedOwners->epoch()==documentEpoch &&
            retainedOwners->revision()==nativeAccepted_.pcmRevision;
        if((!retained && (!channelIdPhysicalPcmActive() ||
               !nativeAccepted_.matches(nativePublisher_,documentEpoch,
                                        nativeAccepted_.pcmRevision))) ||
           (retained && !offlineSource))
            return "No authoritative native ChannelId graph";
        if(nativeAccepted_.fxOwners->externalChannel().value)
            return "External CH1 FX owner cannot yet be serialized independently";
        // Live mode is explicitly opt-in per accepted processor. It must
        // never take the global render permit or the per-FX process gate.
        if(live&&(retained||!allAcceptedOwnedFx([explicitPortable](const auto& fx){
            return supportsSessionLiveCapture(fx,explicitPortable);
        })))return "Mixer contains FX requiring offline state capture";
        std::optional<armix::rt::RealtimeRenderPermit> renderPermit;
        if(!live){
            // Legacy/vendor state capture: caller has disarmed all outputs.
            for(int attempt=0;attempt<50;++attempt) {
                renderPermit.emplace(rendering_);
                if(*renderPermit)break;
                juce::Thread::sleep(1);
            }
            if(!*renderPermit)return "Audio callback did not quiesce for mixer capture";
        }
        try {
            armix::session::MixerSessionDocument draft;
            draft.roster=nativeAccepted_.graph.roster;
            draft.acceptedRevision=draft.roster.revision();
            draft.legacyIds=nativeAccepted_.graph.ids;
            draft.legacyIds.forgetRetiredStrips(draft.roster);
            draft.outputs=nativeAccepted_.hardware;
            draft.request=nativeAccepted_.graph.request;
            std::erase_if(draft.request.sources,[](const auto& source){
                return source.kind==armix::mixer::DynamicSourceKind::playerDeck&&
                       armix::mixer::isEphemeralApplicationPcmSource(source.deckId);
            });
            draft.waitingAsioInputs=waitingAsioInputs_;
            draft.logicalInputs=logicalInputs_;
            draft.logicalOutputs=logicalOutputs_;
            draft.lmsDraft=dlmsDesign_;
            draft.externalOutputs=externalOutputAssignments_;
            std::vector<armix::shows::BinaryState> staged;
            std::set<juce::String> hashes;
            juce::int64 total=0;
            for(const auto& channel:draft.roster.channels()) {
                const auto count=nativeAccepted_.fxOwners->insertCount(channel.id);
                if(count>static_cast<std::size_t>(FxGraph::maxInsertsPerStrip))
                    return "Native FX count exceeded per-channel rack";
                if(nativeAccepted_.fxOwners->rackBypassed(channel.id))
                    draft.rackBypassed.push_back(channel.id);
                for(std::size_t slot=0;slot<count;++slot) {
                    const auto* owner=nativeAccepted_.fxOwners->ownerForControl(channel.id,slot);
                    if(!owner||!*owner||!(*owner)->processor||
                       (*owner)->catalogId.isEmpty())
                        return "Native FX lease missing during capture";
                    juce::MemoryBlock bytes;
                    const bool captured=live?captureAcceptedLiveFxState(**owner,bytes,explicitPortable):
                                             (*owner)->tryCaptureState(bytes);
                    if(!captured)
                        return "FX state not quiescent: "+(*owner)->catalogId;
                    total+=static_cast<juce::int64>(bytes.getSize());
                    if(total>128LL*1024LL*1024LL)
                        return "Native mixer vendor-state budget exceeded";
                    const auto hash=juce::SHA256(bytes).toHexString();
                    draft.inserts.push_back({channel.id,slot,(*owner)->catalogId,
                        {},hash,(*owner)->name,0,
                        (*owner)->bypassRequested.load(std::memory_order_acquire),
                        (*owner)->instanceId});
                    if(hashes.insert(hash).second) {
                        armix::shows::BinaryState entry;
                        entry.sha256=hash;entry.bytes=std::move(bytes);
                        staged.push_back(std::move(entry));
                    }
                }
            }
            if(epoch()!=observedEpoch || nativeAccepted_.fxOwners!=retainedOwners ||
               nativeAccepted_.deviceEpoch!=documentEpoch ||
               (!retained && !nativeAccepted_.matches(nativePublisher_,
                                      documentEpoch,nativeAccepted_.pcmRevision)) ||
               (retained && (!hasRetainedNativeSession() ||
                   retainedOwners->revision()!=nativeAccepted_.pcmRevision)))
                return "Native graph changed during FX snapshot";
            document=std::move(draft);
            blobs=std::move(staged);
            return {};
        } catch(...) {return "Native graph/VST3 state capture failed";}
    }

    // O1 CONTROL: true ASIO physical pin identity -> packed callback ordinal.
    // No OUT reconfiguration is allowed to steal MAIN or MONITOR. Every edit
    // preserves the existing internal WIRE graph and FX lease.
    juce::String setExternalOutput(
            armix::mixer::ChannelId channel,std::uint64_t expectedEpoch,
            std::uint64_t expectedRevision,int physicalLeft,int physicalRight,
            bool confirmed,const armix::device::JuceActivePortSnapshot* pins) {
        using namespace armix::mixer;
        const bool none=physicalLeft==-1 && physicalRight==-1;
        if(!channelIdPhysicalPcmActive() || !ready() ||
           !nativeAccepted_.matches(nativePublisher_,expectedEpoch,expectedRevision))
            return "EXTERNAL OUT: stale ASIO device, epoch or PCM revision";
        // Only adding/retargeting a physical destination requires a fresh
        // driver inventory. Removing one can never energize new pins->
        if(!none&&(!pins||!matchesSessionDevice(*pins)||pins->epoch!=expectedEpoch||
                   pins->typeName!="ASIO"))
            return "EXTERNAL OUT: stale ASIO device, epoch or PCM revision";
        const auto* row=nativeAccepted_.graph.roster.find(channel);
        if(!row || (row->role!=ChannelRole::input &&
                    row->role!=ChannelRole::group &&
                    row->role!=ChannelRole::fxReturn))
            return "EXTERNAL OUT: select a live INPUT, GROUP or FX RETURN";
        if(logicalOutputs_.assignedPort(channel.value))
            return "EXTERNAL OUT: channel owns a logical output; edit its logical reference";
        int left=-1,right=-1;
        bool sharedLeft=false,sharedRight=false;
        armix::session::StoredExternalOutput candidate;
        candidate.channel=channel;
        if(!none) {
            if(physicalLeft<0 || physicalLeft%2!=0 ||
               physicalRight!=physicalLeft+1 ||
               physicalRight>=pins->outputNames.size() ||
               armix::device::uniqueNamedPin(pins->outputNames,pins->outputNames[physicalLeft])!=physicalLeft ||
               armix::device::uniqueNamedPin(pins->outputNames,pins->outputNames[physicalRight])!=physicalRight)
                return "EXTERNAL OUT: invalid or unnamed stereo physical pins";
            for(int i=0;i<pins->outputCount;++i) {
                if(pins->outputPhysicalPort(i)==physicalLeft)left=i;
                if(pins->outputPhysicalPort(i)==physicalRight)right=i;
            }
            if(left<0 || right<0 || left==right)
                return "EXTERNAL OUT: selected pair is not active in the ASIO mask";
            const auto& hw=nativeAccepted_.hardware;
            if(left==hw.mainL || left==hw.mainR ||
               right==hw.mainL || right==hw.mainR)
                return "EXTERNAL OUT: this stereo pair belongs to MAIN";
            if(hw.monitorEnabled && (left==hw.monitorL || left==hw.monitorR ||
               right==hw.monitorL || right==hw.monitorR))
                return "EXTERNAL OUT: this stereo pair belongs to MONITOR";
            // New amplifier pins must be confirmed by the operator, even
            // when a UI dropdown was populated from a real device snapshot.
            if(logicalOutputPairReserved(pins->deviceName,physicalLeft,physicalRight))
                return "EXTERNAL OUT: physical pair reserved by logical output";
            if(!confirmed)return "EXTERNAL OUT: confirm the exact physical pair";
            const auto dlmsOwns=[&](int pin){
                if(dlmsStage_.desiredEpoch()!=expectedEpoch)return false;
                const auto& routes=dlmsStage_.routes();
                return std::any_of(routes.begin(),routes.end(),[&](const auto& route){return route.ordinal==pin;});
            };
            sharedLeft=dlmsOwns(left);sharedRight=dlmsOwns(right);
            if((!sharedLeft&&dlmsStage_.externalPinProtected(expectedEpoch,left))||
               (!sharedRight&&dlmsStage_.externalPinProtected(expectedEpoch,right)))
                return "EXTERNAL OUT: confirm speaker routing in DLMS or choose another output pair";
            candidate.speakerProtected=sharedLeft||sharedRight;
            candidate.left=physicalLeft;candidate.right=physicalRight;
            candidate.leftName=pins->outputNames[physicalLeft];
            candidate.rightName=pins->outputNames[physicalRight];
            candidate.playbackDevice=pins->deviceName; // confirmed provenance
        } else if(physicalLeft!=-1 || physicalRight!=-1)
            return "EXTERNAL OUT: malformed NONE pair";
        auto amended=externalOutputAssignments_; // CONTROL only; may allocate
        amended.erase(std::remove_if(amended.begin(),amended.end(),
            [channel](const auto& p){return p.channel==channel;}),amended.end());
        if(!none)amended.push_back(candidate);
        // Per-ChannelId authorization: remapping ONE channel on a new device
        // never re-arms other saved amplifiers at matching old port numbers.
        auto verified=externalOutputEpoch_==expectedEpoch?
            externalOutputVerified_:std::vector<std::uint64_t>{};
        std::erase(verified,channel.value);
        if(!none)verified.push_back(channel.value);
        const auto outputCount=none?nativeAccepted_.hardware.activeOutputChannels:pins->outputCount;
        // Publish the guard BEFORE the graph can observe the new pair.
        if(sharedLeft)dlmsStage_.protectExternalPin(expectedEpoch,left);
        if(sharedRight)dlmsStage_.protectExternalPin(expectedEpoch,right);
        if(!nativePublisher_.setExternalOutput(expectedEpoch,expectedRevision,
                channel,left,right,outputCount))
            return "EXTERNAL OUT: native graph rejected; previous sound retained";
        externalOutputAssignments_=std::move(amended);
        externalOutputVerified_=std::move(verified);
        externalOutputEpoch_=expectedEpoch;
        // A destination is authored session content even before any source.
        nativeControlDirty_=true;
        return {};
    }

    // The accepted graph can be rebuilt for a WIRE/FX edit in the SAME
    // verified epoch. Reinstall only existing known pins: never auto-arm
    // stale destinations after a device restart or a different ASIO device.
    int sameEpochExternalCount(std::uint64_t ep) const noexcept {
        if(ep!=epoch()||ep!=nativeAccepted_.deviceEpoch||ep!=externalOutputEpoch_||
           externalOutputVerified_.empty())return 0;
        return nativeAccepted_.hardware.activeOutputChannels;
    }
    void reapplyExternalOutputsSameEpoch() noexcept {
        // Prune orphan references without erasing the named output port.
        for(std::size_t i=logicalOutputs_.references().size();i>0;--i){
            const auto id=logicalOutputs_.references()[i-1].channel;
            if(!nativeAccepted_.graph.roster.find({id})&&logicalOutputs_.clear(id))++logicalOutputRevision_;
        }
        // Remove deleted ChannelIds BEFORE saving an updated .smix.
        std::erase_if(externalOutputAssignments_,[&](const auto& p){
            return nativeAccepted_.graph.roster.find(p.channel)==nullptr;
        });
        std::erase_if(externalOutputVerified_,[&](const auto id){
            return nativeAccepted_.graph.roster.find(armix::mixer::ChannelId{id})==nullptr;
        });
        if(externalOutputEpoch_!=nativeAccepted_.deviceEpoch)return;
        for(const auto& p:externalOutputAssignments_) {
            if(std::find(externalOutputVerified_.begin(),
                 externalOutputVerified_.end(),p.channel.value)==
                 externalOutputVerified_.end())continue;
            int left=-1,right=-1;
            const int count=callbackOutputCount_.load(std::memory_order_acquire);
            for(int i=0;i<count;++i) {
                const int physical=enabledOutputPorts_[i].load(std::memory_order_relaxed);
                if(physical==p.left)left=i;
                if(physical==p.right)right=i;
            }
            const auto& hw=nativeAccepted_.hardware;
            if(left<0 || right<0 || left==right ||
               left==hw.mainL || right==hw.mainR || left==hw.mainR ||
               right==hw.mainL || (hw.monitorEnabled &&
               (left==hw.monitorL || left==hw.monitorR ||
                right==hw.monitorL || right==hw.monitorR)))continue;
            (void)nativePublisher_.setExternalOutput(nativeAccepted_.deviceEpoch,
                nativeAccepted_.pcmRevision,p.channel,left,right,count);
        }
    }

    // Explicit two-pin ASIO sink transaction. Never repurpose a live pair.
    // Legacy explicit split may start empty; smart split seeds a new MONITOR atomically.
    juce::String patchDmxSplitOutput(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t rosterRev,bool enable,
            const armix::device::JuceActivePortSnapshot& pins,bool outputsDisarmed,
            bool seedStarter=false) {
        using namespace armix::mixer;
        if(!outputsDisarmed)return "DMX: both outputs must be disarmed";
        if(!ready()||!channelIdPhysicalPcmActive()||pins.epoch!=ep||
           pins.typeName!="ASIO"||pins.outputCount!=2||!matchesSessionDevice(pins)||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||
           !nativeBusOutputObserved()||nativeAccepted_.graph.roster.revision()!=rosterRev)
            return "DMX: stale or unobserved two-output ASIO mapping";
        const auto old=nativeAccepted_.hardware;
        if(!old.valid()||old.activeOutputChannels!=2||old.secondaryMain()==enable)
            return "DMX: requested output mode is unchanged or unavailable";
        // Do not steal a saved amplifier or logical output binding. The
        // operator must explicitly clear those intentions first.
        if(!externalOutputAssignments_.empty()||!logicalOutputs_.references().empty()||
           std::any_of(logicalOutputs_.ports().begin(),logicalOutputs_.ports().end(),
               [](const auto& port){return port.binding.has_value();}))
            return "DMX: clear existing external/logical output bindings first";
        for(int i=0;i<2;++i){
            const int pin=pins.outputPhysicalPort(i);
            if(pin<0||pin>=pins.outputNames.size()||
               armix::device::uniqueNamedPin(pins.outputNames,pins.outputNames[pin])!=pin)
                return "DMX: both ASIO pin names must be verified";
        }
        try {
            auto roster=nativeAccepted_.graph.roster;
            auto monitor=nativeAccepted_.graph.ids.monitor;
            VerifiedNativeOutputs next{};
            if(enable){
                if(old.monitorEnabled)return "DMX: existing physical MONITOR is reserved";
                if(!monitor.value){
                    armix::mixer::ChannelEdit edit;edit.kind=armix::mixer::ChannelEdit::Kind::add;
                    edit.position=roster.channels().size();edit.role=ChannelRole::monitor;
                    edit.format=ProcessingFormat::stereo;edit.text="MONITOR";
                    const auto changed=roster.edit(rosterRev,std::span<const armix::mixer::ChannelEdit>(&edit,1));
                    if(!changed.ok()||changed.createdIds.size()!=1)return "DMX: MONITOR creation rejected";
                    monitor=changed.createdIds.front();
                    if(seedStarter) {
                        const auto changes=planHeadphoneStarter(roster,nativeAccepted_.graph.ids.main,monitor);
                        if(changes.empty()||!roster.wireTransaction(roster.revision(),changes).ok())
                            return "DMX: no eligible MAIN sources for a safe headphone mix";
                    }
                }
                const auto* row=roster.find(monitor);
                if(!row||row->role!=ChannelRole::monitor)return "DMX: invalid MONITOR identity";
                next={2,-1,-1,old.mainL,old.mainR,true};
            }else{
                const auto* row=roster.find(monitor);
                if(!row||row->role!=ChannelRole::monitor)return "DMX: invalid MONITOR identity";
                // Same mix is a physical destination choice, not a delete.
                // Retain the entire headphone graph and FX lease; its sink
                // is intentionally unbound until Separate is selected again.
                next={2,old.monitorL,old.monitorR,-1,-1,false};
            }
            if(!next.valid()||!matchesSessionDevice(pins))return "DMX: device changed";
            DynamicChannelFxLeaseBank bank;
            if(DynamicChannelFxLeaseBank::reuseRevision(ep,rev+1,*nativeAccepted_.fxOwners,bank)
                !=DynamicChannelFxLeaseBank::Fault::none)return "DMX: FX lease rejected";
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>(std::move(bank));
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=rev+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            auto request=nativeAccepted_.graph.request;
            // A dormant MONITOR must not keep independent physical timing.
            // Preserve its authored sends and FX, not the temporary timing policy.
            if(!enable){
                request.monitorLatencyPolicy=MonitorLatencyPolicy::aligned;
                request.alignLiveMonitor=false;
            }
            const auto committed=nativePublisher_.commit(roster,request,
                rev,ep,epoch(),true,std::move(fx));
            if(!committed.ok())return "DMX: PCM graph rejected";
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.graph.roster=std::move(roster);
            nativeAccepted_.graph.ids.monitor=monitor;
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=committed.revision;
            nativeAccepted_.hardware=next;
            nativeStructureLive_=true;nativeControlDirty_=true;
            busPatchEpoch_=ep;
            installNativeHardware(ep,next,nativeAccepted_.graph.request.maxFrames);
            return {};
        }catch(...){return "DMX: output transaction failed";}
    }

    // CONTROL only, exact device and transition authorized by LiveAudioEngine.
    // Only the hardware destination changes. Logical MAIN/MONITOR and FX
    // owners, pin masks, callback quantum and graph revision are unchanged.
    juce::String patchNativeBusOutput(std::uint64_t ep,std::uint64_t rev,
            bool monitor,std::array<int,2> expected,std::array<int,2> wanted,
            const juce::String& leftName,const juce::String& rightName,
            const armix::device::JuceActivePortSnapshot& pins,bool validateOnly=false) {
        using armix::io::OutputBusPatch;
        if(!ready()||!nativeAccepted_.matches(nativePublisher_,ep,rev)||
           !channelIdPhysicalPcmActive()||pins.epoch!=ep||pins.typeName!="ASIO"||
           !matchesSessionDevice(pins)||!nativeBusOutputObserved())
            return "BUS OUTPUT: stale or unobserved native mapping";
        // A MAIN-only remap leaves the exact MONITOR routing and PDC intact.
        // Keep the existing admission requirement for replacing MONITOR itself.
        if(monitor&&nativeAccepted_.graph.request.monitorLatencyPolicy!=armix::mixer::MonitorLatencyPolicy::aligned)
            return "BUS OUTPUT: restore Aligned MONITOR timing before changing its physical pair";
        if(wanted[0]<0||wanted[1]<0||wanted[0]>=pins.outputNames.size()||
           wanted[1]>=pins.outputNames.size()||leftName.isEmpty()||rightName.isEmpty()||
           armix::device::uniqueNamedPin(pins.outputNames,leftName)!=wanted[0]||
           armix::device::uniqueNamedPin(pins.outputNames,rightName)!=wanted[1])
            return "BUS OUTPUT: physical pin identity changed";
        const auto owner=monitor?nativeAccepted_.graph.ids.monitor:nativeAccepted_.graph.ids.main;
        if(logicalOutputs_.assignedPort(owner.value))
            return "BUS OUTPUT: bus owns a logical output; edit its logical reference";
        if(logicalOutputPairReserved(pins.deviceName,wanted[0],wanted[1]))
            return "BUS OUTPUT: pair reserved by logical output";
        const auto& hw=nativeAccepted_.hardware;
        if(hw.secondaryMain())return "BUS OUTPUT: use explicit DMX mode change before repatching";
        if(!hw.valid()||hw.activeOutputChannels!=pins.outputCount)
            return "BUS OUTPUT: installed hardware unavailable";
        std::vector<int> reserved;
        reserved.reserve(externalOutputAssignments_.size()*2);
        // Preserve even saved/disarmed EXTERNAL intentions on the same
        // driver. No implicit unpatch or amplifier reassignment.
        for(const auto& p:externalOutputAssignments_){
            if(p.playbackDevice!=pins.deviceName)continue;
            reserved.push_back(p.left);reserved.push_back(p.right);
        }
        const auto plan=OutputBusPatch::plan(
            {pins.outputByCallback.data(),static_cast<std::size_t>(pins.outputCount)},
            {hw.mainL,hw.mainR},{hw.monitorL,hw.monitorR},monitor,expected,wanted,reserved);
        if(!plan)return "BUS OUTPUT: stale, inactive or reserved stereo pair";
        auto next=hw;
        next.mainL=plan->main[0];next.mainR=plan->main[1];
        next.monitorL=plan->monitor[0];next.monitorR=plan->monitor[1];
        if(!next.valid()||!matchesSessionDevice(pins))
            return "BUS OUTPUT: device changed during validation";
        if(validateOnly)return {};
        nativeAccepted_.hardware=next;
        nativeControlDirty_=true;
        busPatchEpoch_=ep;
        installNativeHardware(ep,next,nativeAccepted_.graph.request.maxFrames,!monitor);
        return {};
    }
    bool nativeBusOutputObserved() const noexcept {
        return nativeMeterEpoch_.load(std::memory_order_acquire)==epoch()&&
            nativeMeterRevision_.load(std::memory_order_acquire)==nativeAccepted_.pcmRevision&&
            nativeHardwareObserved_.load(std::memory_order_acquire)==
            nativeHardware_.load(std::memory_order_acquire);
    }
    // AUDIO readback of the completed outer callback, never CONTROL roster.
    std::uint64_t renderedNativeRevision() const noexcept {
        return nativeMeterEpoch_.load(std::memory_order_acquire)==epoch()?
            nativeMeterRevision_.load(std::memory_order_acquire):0;
    }
    // Session-local timing policy. No processor preparation, no routing or
    // physical pin changes. Retain exact FX leases and all fan-in PDC.
    juce::String setMonitorTimingPolicy(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t rosterRev,armix::mixer::MonitorLatencyPolicy wanted,
            std::array<int,2> expectedMain,std::array<int,2> expectedMonitor,
            const armix::device::JuceActivePortSnapshot& pins,bool disarmed,
            const std::function<bool()>& beforePublish={}) {
        using namespace armix::mixer;
        if((!disarmed&&!beforePublish)||!ready()||!channelIdPhysicalPcmActive()||
           !nativeAccepted_.matches(nativePublisher_,ep,rev)||!nativeAccepted_.fxOwners||
           nativeAccepted_.graph.roster.revision()!=rosterRev||
           pins.epoch!=ep||pins.typeName!="ASIO"||!matchesSessionDevice(pins))
            return "MONITOR timing: stale native graph or output armed";
        const auto& hw=nativeAccepted_.hardware;
        const auto& old=nativeAccepted_.graph.request;
        if(!hw.valid()||hw.activeOutputChannels!=pins.outputCount||
           !MonitorTimingEdit::allowed(disarmed||static_cast<bool>(beforePublish),nativeBusOutputObserved(),hw.monitorEnabled,
              nativePcmLatencyPlan().monitorPolicy,wanted,
              {pins.outputByCallback.data(),static_cast<std::size_t>(pins.outputCount)},
              {hw.mainL,hw.mainR},{hw.monitorL,hw.monitorR},expectedMain,expectedMonitor))
            return "MONITOR timing: distinct callback-observed MAIN/MONITOR pairs required";
        for(int pin:{expectedMain[0],expectedMain[1],expectedMonitor[0],expectedMonitor[1]}){
            if(pin<0||pin>=pins.outputNames.size()||pins.outputNames[pin].isEmpty()||
               armix::device::uniqueNamedPin(pins.outputNames,pins.outputNames[pin])!=pin)
                return "MONITOR timing: unique physical pin labels required";
        }
        try{
            auto request=old;
            request.monitorLatencyPolicy=wanted==MonitorLatencyPolicy::monitorOnly?wanted:MonitorLatencyPolicy::aligned;
            request.alignLiveMonitor=wanted==MonitorLatencyPolicy::aligned;
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>();
            if(DynamicChannelFxLeaseBank::reuseRevision(ep,rev+1,*nativeAccepted_.fxOwners,*owner)
                !=DynamicChannelFxLeaseBank::Fault::none)return "MONITOR timing: FX lease rejected";
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();fx.deviceEpoch=ep;fx.graphRevision=rev+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* p,ChannelId id) noexcept{
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            if(!matchesSessionDevice(pins)||!nativeAccepted_.matches(nativePublisher_,ep,rev))
                return "MONITOR timing: device changed";
            const auto committed=nativePublisher_.commit(nativeAccepted_.graph.roster,request,
                rev,ep,epoch(),true,std::move(fx),false,false,nullptr,nullptr,false,{},0,{},false,false,false,
                RetirementCommitMode::synchronous,beforePublish,sameEpochExternalCount(ep));
            if(!committed.ok()){
                if(committed.graphError.fault==DynamicGraphFault::invalidMonitorLatencyPolicy)
                    return "MONITOR only: align or separate the mixed feeder before applying this mode";
                return "MONITOR timing: PCM publication rejected";
            }
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.fxOwners=std::move(owner);
            nativeAccepted_.pcmRevision=committed.revision;
            reapplyExternalOutputsSameEpoch();
            nativeControlDirty_=true;nativeStructureLive_=true;
            busPatchEpoch_=ep; // MAIN/STREAM must wait for callback readback
            nativeMeterEpoch_.store(0,std::memory_order_release);
            return {};
        }catch(...){return "MONITOR timing: preparation failed; previous policy retained";}
    }
    bool nativeBusPatchAwaitingCallback() const noexcept {
        return busPatchEpoch_!=0&&busPatchEpoch_==epoch()&&
            channelIdPhysicalPcmActive()&&!nativeBusOutputObserved();
    }
    // AUDIO: capture the destination before the outer output-arm decision.
    // A block with an old arm decision must never read a newly assigned pair.
    struct NativeOutputLease {std::uint64_t epoch=0,packed=0;};
    NativeOutputLease captureNativeOutputLease() const noexcept {
        const auto ep=channelIdPcmEpoch_.load(std::memory_order_acquire);
        const auto packed=nativeHardware_.load(std::memory_order_acquire);
        return ep!=0&&ep==channelIdPcmEpoch_.load(std::memory_order_acquire)
            ?NativeOutputLease{ep,packed}:NativeOutputLease{};
    }

    bool describeRetainedAsioSession(armix::session::MixerSessionDocument& document) const {
        if(!hasRetainedNativeSession() ||
           !nativeAccepted_.matches(nativePublisher_,nativeAccepted_.deviceEpoch,
                                    nativeAccepted_.pcmRevision))return false;
        document.roster=nativeAccepted_.graph.roster;
        document.request=nativeAccepted_.graph.request;
        document.legacyIds=nativeAccepted_.graph.ids;
        document.legacyIds.forgetRetiredStrips(document.roster);
        document.outputs=nativeAccepted_.hardware;
        document.waitingAsioInputs=waitingAsioInputs_;
        document.logicalInputs=logicalInputs_;
        armix::session::LogicalInputProjection::strip(document);
        document.externalOutputs=externalOutputAssignments_;
        document.logicalOutputs=logicalOutputs_;
        armix::session::LogicalOutputProjection::strip(document);
        return true;
    }

    // Inspect exact retained leases, not a projected catalog name. No
    // callback work and no vendor calls; shared by format and capture guards.
    template<class Predicate>
    bool allAcceptedOwnedFx(Predicate&& accept) const {
        const auto& owners=nativeAccepted_.fxOwners;
        if(!owners||owners->externalChannel().value)return false;
        for(const auto& row:nativeAccepted_.graph.roster.channels())
            for(std::size_t slot=0;slot<owners->insertCount(row.id);++slot){
                const auto* owner=owners->ownerForControl(row.id,slot);
                if(!owner||!*owner||!(*owner)->processor||!accept(**owner))return false;
            }
        return true;
    }
    bool acceptsRetainedRuntimeQuantum(int frames) const {
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
        const auto& owners=nativeAccepted_.fxOwners;
        if(!owners)return true;
        // The borrowed legacy CH1 graph is not an isolated worker owner.
        for(const auto& row:nativeAccepted_.graph.roster.channels())
            for(std::size_t slot=0;slot<owners->insertCount(row.id);++slot){
                const auto* owner=owners->ownerForControl(row.id,slot);
                if(owner&&*owner)
                    if(auto* proxy=dynamic_cast<armix::vst::RuntimeVst3GraphProcessor*>((*owner)->processor.get());
                       proxy&&!proxy->preparedQuantumMatches(frames))return false;
            }
#else
        (void)frames;
#endif
        return true;
    }
    bool rebindRetainedAsioSession(armix::session::MixerSessionDocument document,
            const armix::device::JuceActivePortSnapshot& pins,int deviceFrames) {
        const auto next=nativeGraphRevisionForRestore();
        const auto previous=document.request.maxFrames;
        if(!acceptsRetainedRuntimeQuantum(deviceFrames))return false;
        // Existing processors can still use their prepared quantum. Larger
        // device blocks are split by the same render path used before reset.
        document.request.maxFrames=armix::device::retainedMixerQuantum(previous,
            deviceFrames,Block::hardFrameLimit,false,true);
        if(!next || !document.request.maxFrames || !hasRetainedNativeSession())return false;
        auto bank=std::make_shared<armix::mixer::DynamicChannelFxLeaseBank>();
        if(armix::mixer::DynamicChannelFxLeaseBank::rebindSameFormat(
               pins.epoch,next,*nativeAccepted_.fxOwners,*bank)!=
           armix::mixer::DynamicChannelFxLeaseBank::Fault::none)return false;
        return restoreNativeMixerSession(std::move(document),std::move(bank),pins,true).isEmpty();
    }

    // Match CONTROL's live device readback to the masks registered for the
    // actual callback epoch. Neither a saved document nor an M4 graph
    // attests which physical pins the current callback can address.
    bool matchesSessionDevice(const armix::device::JuceActivePortSnapshot& pins) const noexcept {
        if(!registryValid_.load(std::memory_order_acquire) ||
           topologyFault_.load(std::memory_order_acquire) ||
           !pins.matchesCallback(epoch(),callbackInputCount_.load(std::memory_order_acquire),
                                  callbackOutputCount_.load(std::memory_order_acquire)))
            return false;
        for(int i=0;i<pins.inputs.enabledCount;++i)
            if(pins.inputs.physicalIndex(i)!=enabledPorts_[i].load(std::memory_order_relaxed))
                return false;
        for(int i=0;i<pins.outputCount;++i)
            if(pins.outputPhysicalPort(i)!=enabledOutputPorts_[i].load(std::memory_order_relaxed))
                return false;
        return pins.epoch==epoch() && registryValid_.load(std::memory_order_acquire);
    }

    // The saved roster and freshly prepared FX publish through the same
    // ChannelId owner used by ordinary native edits.
    juce::String restoreNativeMixerSession(
            armix::session::MixerSessionDocument document,
            std::shared_ptr<armix::mixer::DynamicChannelFxLeaseBank> bank,
            const armix::device::JuceActivePortSnapshot& pins,
            bool outputsDisarmed,bool replaceActive=false,bool keepVerifiedMain=false) {
        using namespace armix::mixer;
        if(document.lmsDraft&&!armix::lms::OfflineSpeakerDraftPolicy::valid(*document.lmsDraft))
            return "Invalid disconnected DLMS design";
        if(keepVerifiedMain&&(!replaceActive||!matchesNativeMixerOutputs(document.outputs)||
           document.outputs.monitorEnabled||document.outputs.secondaryMain()||
           !externalOutputVerified_.empty()||!document.externalOutputs.empty()||
           !document.logicalInputs.references().empty()||!document.logicalOutputs.references().empty()||
           std::any_of(document.logicalInputs.ports().begin(),document.logicalInputs.ports().end(),
                       [](const auto& port){return port.binding.has_value();})||
           std::any_of(document.logicalOutputs.ports().begin(),document.logicalOutputs.ports().end(),
                       [](const auto& port){return port.binding.has_value();})))
            return "New Project cannot keep the current output mapping; previous mixer retained";
        if((!outputsDisarmed&&!keepVerifiedMain) || (!replaceActive && channelIdPhysicalPcmActive()) || !bank)
            return "Restore requires a muted device";
        const auto generation=pins.epoch;
        if(!matchesSessionDevice(pins) || bank->epoch()!=generation ||
           document.request.physicalInputs!=pins.inputs.enabledCount ||
           document.outputs.activeOutputChannels!=pins.outputCount ||
           !document.outputs.valid())
            return "NEEDS_REMAP: verified callback layout changed";
        if(document.outputs.secondaryMain()){
            const auto* monitor=document.roster.find(document.legacyIds.monitor);
            if(pins.typeName!="ASIO"||document.binding.backend!="ASIO"||
               pins.deviceName!=document.binding.playback||
               pins.outputNames!=document.binding.outputNames||
               !monitor||monitor->role!=ChannelRole::monitor)
                return "NEEDS_REMAP: split MAIN/MONITOR requires exact named ASIO binding";
        }
        if(document.request.maxFrames<32 || document.request.maxFrames>Block::hardFrameLimit)
            return "Invalid native mixer quantum";
        try {
            // Explicit alignment is scoped to the verified hardware session.
            // Restore and remap start with independent live channels.
            document.request.monitorLatencyPolicy=MonitorLatencyPolicy::aligned;
            document.request.alignLiveMonitor=false;
            // The outer device binding policy and native snapshot attest
            // the exact current layout. Resolve logical inputs before the
            // single existing native graph publication, never on AUDIO.
            if(!document.logicalInputs.empty()){
                using R=armix::device::LogicalInputRegistry;
                std::vector<R::Pin> inputPins;
                inputPins.reserve(static_cast<std::size_t>(pins.inputs.enabledCount));
                for(int i=0;i<pins.inputs.enabledCount;++i){
                    const auto physical=pins.inputs.physicalIndex(i);
                    auto name=document.binding.inputNames[physical];
                    if(armix::device::uniqueNamedPin(document.binding.inputNames,name)!=physical)name.clear();
                    inputPins.push_back({physical,i,name.toStdString()});
                }
                const R::Inventory live{{document.binding.backend.toStdString(),
                    document.binding.capture.toStdString(),document.binding.playback.toStdString()},
                    generation,inputPins,true};
                if(!armix::session::LogicalInputProjection::prepare(document,live))
                    return "NEEDS_REMAP: conflicting logical input references";
            }
            if(!document.logicalOutputs.empty()){
                using R=armix::device::LogicalOutputRegistry;
                std::vector<R::Pin> outputPins;
                outputPins.reserve(static_cast<std::size_t>(pins.outputCount));
                for(int i=0;i<pins.outputCount;++i){
                    const int physical=pins.outputPhysicalPort(i);
                    auto name=pins.outputNames[physical];
                    if(armix::device::uniqueNamedPin(pins.outputNames,name)!=physical)name.clear();
                    outputPins.push_back({physical,i,name.toStdString()});
                }
                const R::Inventory live{{pins.typeName.toStdString(),pins.deviceName.toStdString()},
                    generation,outputPins,{},true};
                if(!armix::session::LogicalOutputProjection::prepare(document,live))
                    return "NEEDS_REMAP: logical MAIN/MONITOR or conflicting output references";
            }
            document.request.maxScratchBytes=32U*1024U*1024U;
            const auto previous=nativePublisher_.acceptedRevision();
            bank->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=std::static_pointer_cast<void>(bank);
            fx.context=bank.get();
            fx.deviceEpoch=generation;fx.graphRevision=previous+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* p,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(p)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            // Resolve durable external intentions before publishing the new
            // graph. No per-channel post-publication target updates on restore.
            std::vector<DynamicNativeSessionPublisher::InitialExternalTarget> externalTargets;
            std::vector<std::uint64_t> verifiedExternal;
            const auto reserved=document.outputs.sinkPlan().reserved();
            if(pins.typeName=="ASIO"&&pins.deviceName==document.binding.playback){
                const std::span<const int> callbackPins(pins.outputByCallback.data(),
                    static_cast<std::size_t>(pins.outputCount));
                externalTargets.reserve(document.externalOutputs.size());
                verifiedExternal.reserve(document.externalOutputs.size());
                for(const auto& patch:document.externalOutputs){
                    if(!armix::session::MixerDeviceBindingPolicy::canRestoreExternalOutput(
                        patch,pins.deviceName,callbackPins,pins.outputNames,document.outputs))continue;
                    int left=-1,right=-1;
                    for(int i=0;i<pins.outputCount;++i){
                        if(pins.outputPhysicalPort(i)==patch.left)left=i;
                        if(pins.outputPhysicalPort(i)==patch.right)right=i;
                    }
                    externalTargets.push_back({patch.channel,left,right});
                    verifiedExternal.push_back(patch.channel.value);
                }
            }
            const DynamicNativeSessionPublisher::InitialExternalPlan externalPlan{
                pins.outputCount,{reserved.data(),document.outputs.sinkPlan().reservedCount()},externalTargets};
            const auto stillVerified=[&]{
                return generation==epoch()&&matchesSessionDevice(pins)&&
                       matchesNativeMixerOutputs(document.outputs);
            };
            const auto published=keepVerifiedMain&&!outputsDisarmed?
                nativePublisher_.commitSilentWorkspace(document.roster,document.request,previous,
                    generation,std::move(fx),externalPlan,stillVerified):
                nativePublisher_.commit(document.roster,document.request,previous,generation,epoch(),
                    true,std::move(fx),false,false,nullptr,&externalPlan);
            if(!published.ok())
                return "Native ChannelId PCM rejected persisted topology: "+
                    juce::String(static_cast<int>(published.fault));
            programmeWorkspace_.fetch_add(1,std::memory_order_release);
            nativeAccepted_.graph.roster=std::move(document.roster);
            nativeAccepted_.graph.request=std::move(document.request);
            nativeAccepted_.graph.ids=document.legacyIds;
            waitingAsioInputs_=std::move(document.waitingAsioInputs);
            logicalInputs_=std::move(document.logicalInputs);
            logicalOutputs_=std::move(document.logicalOutputs);
            dlmsStage_.clear();
            dlmsDesign_=std::move(document.lmsDraft);
            ++dlmsDesignRevision_;
            ++logicalOutputRevision_;++logicalInputRevision_;
            nativeAccepted_.graph.revision=nativeAccepted_.graph.roster.revision();
            nativeAccepted_.hardware=document.outputs;
            // Restored physical intentions are inert until exact ASIO identity,
            // both labeled pins and current MAIN/MONITOR ownership match.
            externalOutputAssignments_=std::move(document.externalOutputs);
            externalOutputVerified_=std::move(verifiedExternal);
            externalOutputEpoch_=externalOutputVerified_.empty()?0:generation;
            nativeAccepted_.fxOwners=std::move(bank);
            nativeAccepted_.deviceEpoch=generation;
            nativeAccepted_.pcmRevision=published.revision;
            nativeStructureLive_=true;
            nativeControlDirty_=true;
            publishedEpoch_.store(0,std::memory_order_release);
            publisher_.unpublish();
            nativeMeterEpoch_.store(0,std::memory_order_release);
            // New Workspace never changes the already published MAIN pins
            // or their callback gate. Other restores keep the explicit arm policy.
            if(!keepVerifiedMain)installNativeHardware(generation,nativeAccepted_.hardware,
                                  nativeAccepted_.graph.request.maxFrames);
            return channelIdPhysicalPcmActive()?juce::String{}:
                juce::String("NEEDS_REMAP: device changed during native publication");
        }catch(...) {return "Native session restore exception";}
    }

    bool matchesNativeMixerOutputs(const armix::mixer::VerifiedNativeOutputs& outputs) const noexcept {
        return channelIdPhysicalPcmActive() &&
            armix::session::MixerDeviceBindingPolicy::sameOutputs(nativeAccepted_.hardware,outputs);
    }

    std::uint64_t nativeGraphRevisionForRestore() const noexcept {
        const auto current=nativePublisher_.acceptedRevision();
        return current==std::numeric_limits<std::uint64_t>::max()?0:current+1;
    }

    juce::var nativeBusStatus(bool retained=false,
                             const armix::rt::StandbyMeterMailbox::Frame* standby=nullptr) const {
        if(!nativeAccepted_.fxOwners ||
           (!retained && !channelIdPhysicalPcmActive()))return {};
        const auto* routing=nativePublisher_.acceptedRouting(
            nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision);
        if(!routing)return {};
        auto state=std::make_unique<juce::DynamicObject>();
        state->setProperty("graphRevision",juce::String(
            std::to_string(nativeAccepted_.pcmRevision)));
        state->setProperty("rosterRevision",juce::String(
            std::to_string(routing->rosterRevision)));
        state->setProperty("structural",nativeStructureLive_);
        if(!retained)
            state->setProperty("latencySamples",nativePublisher_.latencySamples(epoch(),nativeAccepted_.pcmRevision));
        juce::Array<juce::var> allowed;
        // Only expose operations backed by a real DSP lease. The Add FX
        // Return workflow prepares its wet-only owner before publication.
        if(!retained)
          for(const char* op: {"NATIVE_CREATE_GROUP_SELECTED",
                             "NATIVE_REMOVE_BUS","NATIVE_SET_BUS_MIX",
                             "NATIVE_CREATE_CHANNEL","NATIVE_DELETE_CHANNEL","NATIVE_PATCH_CHANNEL",
                             "NATIVE_SET_PRIMARY_OUT",
                             "NATIVE_APPLY_WIRE_TRANSACTION",
                             "NATIVE_SET_WIRE_GAIN",
                             "NATIVE_SET_SEND_ENABLED",
                             "NATIVE_SET_PROCESSING_FORMAT",
                             "NATIVE_SET_CHANNEL_MIX",
                             "NATIVE_SET_INPUT_GAIN","NATIVE_SET_INPUT_POLARITY",
                             "NATIVE_SET_WIRE_SUM_GAIN",
                             "NATIVE_SET_CHANNEL_MUTE_SOLO",
                             "NATIVE_SET_BUS_MUTE_SOLO",
                             "NATIVE_LOAD_INSERT","NATIVE_REMOVE_INSERT","NATIVE_MOVE_INSERT","NATIVE_CONVERT_REVERB_RETURN",
                             "NATIVE_SET_INSERT_BYPASS",
                             "NATIVE_OPEN_INSERT_EDITOR"})
            allowed.add(juce::var(juce::String(op)));
        state->setProperty("supportedOps",juce::var(allowed));
        // Index once per CONTROL status snapshot, not once per channel.
        const armix::mixer::NativeSourceStatusIndex sourceIndex(nativeAccepted_.graph.request.sources);
        const auto logicalInputState=[&](armix::mixer::ChannelId channel) {
            if(retained||!sourceIndex.hasPhysical(channel))return "NEEDS_REMAP";
            const auto requested=nativePublisher_.requestedPhysicalSourceTicket(
                nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,channel);
            return requested&&requested!=nativePublisher_.appliedPhysicalSourceTicket(
                nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,channel)?"PENDING":"RESOLVED";
        };
        if(!retained){
            auto logical=std::make_unique<juce::DynamicObject>();
            logical->setProperty("revision",juce::String(std::to_string(logicalInputRevision_)));
            juce::Array<juce::var> ports,refs;
            for(const auto& p:logicalInputs_.ports()){
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("id",juce::String(std::to_string(p.id)));
                row->setProperty("name",juce::String(p.name));
                row->setProperty("format",p.format==armix::device::LogicalInputRegistry::Format::mono?"MONO":"STEREO");
                row->setProperty("bound",p.binding.has_value());
                if(p.binding){
                    row->setProperty("left",p.binding->left);row->setProperty("right",p.binding->right);
                    row->setProperty("leftName",juce::String(p.binding->leftName));
                    row->setProperty("rightName",juce::String(p.binding->rightName));
                    row->setProperty("capture",juce::String(p.binding->device.capture));
                    row->setProperty("backend",juce::String(p.binding->device.backend));
                    row->setProperty("playback",juce::String(p.binding->device.playback));
                }
                ports.add(juce::var(row.release()));
            }
            for(const auto& ref:logicalInputs_.references()){
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("channelId",juce::String(std::to_string(ref.channel)));
                row->setProperty("portId",juce::String(std::to_string(ref.port)));
                row->setProperty("state",logicalInputState({ref.channel}));
                refs.add(juce::var(row.release()));
            }
            logical->setProperty("ports",juce::var(ports));logical->setProperty("references",juce::var(refs));
            state->setProperty("logicalInputRegistry",juce::var(logical.release()));
            using R=armix::device::LogicalOutputRegistry;
            auto output=std::make_unique<juce::DynamicObject>();
            output->setProperty("revision",juce::String(std::to_string(logicalOutputRevision_)));
            juce::Array<juce::var> outputPorts,outputRefs;
            for(const auto& p:logicalOutputs_.ports()){
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("id",juce::String(std::to_string(p.id)));
                row->setProperty("name",juce::String(p.name));row->setProperty("format","STEREO");
                row->setProperty("bound",p.binding.has_value());
                if(p.binding){
                    row->setProperty("backend",juce::String(p.binding->device.backend));
                    row->setProperty("playback",juce::String(p.binding->device.playback));
                    row->setProperty("left",p.binding->left);row->setProperty("right",p.binding->right);
                    row->setProperty("leftName",juce::String(p.binding->leftName));
                    row->setProperty("rightName",juce::String(p.binding->rightName));
                }
                outputPorts.add(juce::var(row.release()));
            }
            for(const auto& ref:logicalOutputs_.references()){
                auto row=std::make_unique<juce::DynamicObject>();
                row->setProperty("channelId",juce::String(std::to_string(ref.channel)));
                row->setProperty("portId",juce::String(std::to_string(ref.port)));
                row->setProperty("role",ref.role==R::Role::main?"MAIN":ref.role==R::Role::monitor?"MONITOR":"EXTERNAL");
                const char* status="NEEDS_REMAP";
                if(ref.role==R::Role::external){
                    const auto target=nativePublisher_.externalOutput(nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,{ref.channel});
                    const auto applied=nativePublisher_.appliedExternalOutput(nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,{ref.channel});
                    if(target.first>=0)status=(target==applied||
                        nativePublisher_.externalOutputDormant(nativeAccepted_.deviceEpoch,
                            nativeAccepted_.pcmRevision,{ref.channel}))?"RESOLVED":"PENDING";
                }else if(ref.role!=R::Role::monitor||nativeAccepted_.hardware.monitorEnabled)
                    status=nativeBusOutputObserved()?"RESOLVED":"PENDING";
                // Dormant MONITOR retains NEEDS_REMAP even when MAIN is observed.
                row->setProperty("state",status);outputRefs.add(juce::var(row.release()));
            }
            output->setProperty("ports",juce::var(outputPorts));output->setProperty("references",juce::var(outputRefs));
            state->setProperty("logicalOutputRegistry",juce::var(output.release()));
        }
        juce::Array<juce::var> rows;
        rows.ensureStorageAllocated(static_cast<int>(routing->channels.size()));
        // Meter taps come from the SAME realtime ChannelId renderer, in
        // accepted roster order. No JS guesses or second DSP render.
        const bool pcmMeterValid=!retained &&
            nativeMeterEpoch_.load(std::memory_order_acquire)==epoch()&&
            nativeMeterRevision_.load(std::memory_order_acquire)==nativeAccepted_.pcmRevision;
        // Zero-filled placeholders are not measured silence. Only the
        // callback-observed graph revision authorizes operator diagnosis.
        if(pcmMeterValid)state->setProperty("meterGraphRevision",
            juce::String(std::to_string(nativeAccepted_.pcmRevision)));
        const bool standbyMeterValid=retained&&standby&&
            standby->epoch==nativeAccepted_.deviceEpoch&&
            standby->revision==nativeAccepted_.pcmRevision&&
            !routing->channels.empty()&&standby->count==routing->channels.size();
        if(standbyMeterValid)state->setProperty("standbyMeterGraphRevision",
            juce::String(std::to_string(standby->revision)));
        std::size_t meterIndex=0;
        for(const auto& ch:routing->channels) {
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("id",juce::String(std::to_string(ch.id.value)));
            const char* role=ch.role==armix::mixer::ChannelRole::input?"INPUT":
                             ch.role==armix::mixer::ChannelRole::group?"GROUP":
                             ch.role==armix::mixer::ChannelRole::fxReturn?"FX_RETURN":
                             ch.role==armix::mixer::ChannelRole::main?"MAIN":"MONITOR";
            row->setProperty("role",role);
            // Only E3-created BUSes can be edited here. The original AUX
            // 1–4 have FX_RETURN roles too, but are still M4-owned lanes.
            row->setProperty("nativeManaged",
                (ch.role==armix::mixer::ChannelRole::group ||
                 ch.role==armix::mixer::ChannelRole::fxReturn) &&
                !originalM4Aux(ch.id));
            row->setProperty("name",juce::String(ch.name));
            row->setProperty("format",ch.format==armix::mixer::ProcessingFormat::stereo
                ?"STEREO":"MONO");
            if(const auto* accepted=nativeAccepted_.graph.roster.find(ch.id)) {
                row->setProperty("fader",static_cast<double>(accepted->faderLinear));
                row->setProperty("inputGain",static_cast<double>(accepted->inputGainLinear));
                if(ch.role==armix::mixer::ChannelRole::input)
                    row->setProperty("polarityInverted",accepted->polarityInverted);
                if(ch.role==armix::mixer::ChannelRole::group)
                    row->setProperty("auxOutputLimiter",accepted->auxOutputLimiter);
                row->setProperty("wireSumGain",static_cast<double>(accepted->wireSumGainLinear));
                row->setProperty("pan",static_cast<double>(accepted->pan));
                row->setProperty("mute",accepted->mute);
                row->setProperty("solo",accepted->solo);
            }
            row->setProperty("primaryOutput",
                juce::String(std::to_string(ch.primaryOutput.value)));
            juce::Array<juce::var> liveInserts;
            const auto fxCount=nativeAccepted_.fxOwners->insertCount(ch.id);
            liveInserts.ensureStorageAllocated(static_cast<int>(fxCount));
            for(std::size_t slot=0;slot<fxCount;++slot) {
                const auto* lease=nativeAccepted_.fxOwners->ownerForControl(
                    ch.id,slot);
                if(!lease||!*lease)continue;
                auto item=std::make_unique<juce::DynamicObject>();
                item->setProperty("instanceId",(*lease)->instanceId);
                item->setProperty("id",(*lease)->catalogId);
                item->setProperty("name",(*lease)->name);
                item->setProperty("latencySamples",(*lease)->latencySamples);
                item->setProperty("latencyChanged",(*lease)->latencyChanged.load(std::memory_order_acquire));
                // Exact owner health on CONTROL; no vendor call or mutation
                // of the operator's remembered bypass preference.
                bool runtimeFaulted=(*lease)->processFaulted();
#if defined(_WIN32) && JUCE_PLUGINHOST_VST3
                if(const auto* isolated=dynamic_cast<const armix::vst::RuntimeVst3GraphProcessor*>((*lease)->processor.get())){
                    using Fault=armix::vst::RuntimeVst3GraphProcessor::Host::Fault;
                    const auto fault=isolated->fault();
                    const bool exhausted=isolated->recoveryExhaustedForControl();
                    // Timing / PDC transition is not a confirmed vendor error.
                    runtimeFaulted=runtimeFaulted||fault==Fault::workerFailure||fault==Fault::invalidPcm||exhausted;
                    item->setProperty("workerFault",static_cast<int>(fault));
                    item->setProperty("workerRecoveryExhausted",exhausted);
                    item->setProperty("runtimeRecovering",isolated->runtimeUnavailableForControl()&&!runtimeFaulted);
                    item->setProperty("editorFaulted",isolated->editorFaultedForControl());
                }
#endif
                item->setProperty("runtimeFaulted",runtimeFaulted);
                if(const auto* control=(*lease)->nativeControl;control&&control->restoreHeldForControl())
                    item->setProperty("restoreHeld",true);
                const auto timing=(*lease)->processTiming.snapshot();
                item->setProperty("processTimingSamples",static_cast<juce::int64>(timing.samples));
                item->setProperty("processTimingFrames",static_cast<juce::int64>(timing.frames));
                item->setProperty("processTimingMeanUs",timing.samples?double(timing.totalNs)/timing.samples/1000.:-1.);
                item->setProperty("processTimingMaxUs",timing.samples?double(timing.maxNs)/1000.:-1.);
                item->setProperty("processTimingLastUs",timing.samples?double(timing.lastNs)/1000.:-1.);
                item->setProperty("processTimingFullyBypassedSamples",static_cast<juce::int64>(timing.fullyBypassed));
                const auto workload=(*lease)->workloadEvidence.snapshot();
                item->setProperty("workloadBudgetValid",!retained&&workload.validRate&&workload.calls>0);
                item->setProperty("workloadObservedCalls",static_cast<double>(workload.calls));
                item->setProperty("workloadOverBudgetCalls",static_cast<double>(workload.overBudget));
                item->setProperty("workloadWorstPermille",static_cast<double>(workload.worstPermille));
                item->setProperty("workloadSilenceObserved",static_cast<double>(workload.silenceObserved));
                item->setProperty("workloadSilentInOut",static_cast<double>(workload.silentInOut));
                item->setProperty("workloadWindowValid",!retained&&workload.validRate&&workload.lastWindow.valid);
                item->setProperty("workloadWindowMeanPermille",static_cast<int>(workload.lastWindow.meanPermille));
                item->setProperty("workloadWindowPeakPermille",static_cast<int>(workload.lastWindow.peakPermille));
                item->setProperty("workloadWindowOverBudget",static_cast<int>(workload.lastWindow.overBudget));
                item->setProperty("processContentionCount",static_cast<juce::int64>((*lease)->contention.load(std::memory_order_relaxed)));
                item->setProperty("processExceptionCount",static_cast<juce::int64>((*lease)->exceptions.load(std::memory_order_relaxed)));
                item->setProperty("invalidPcm",(*lease)->invalidPcm.load(std::memory_order_acquire));
                // CONTROL readback of the exact admitted ChannelId/instance.
                // Retained unbound rows must not claim a live processing state.
                item->setProperty("dspTelemetryLive",!retained);
                item->setProperty("dspIdleSupported",(*lease)->immerseIdleAdmitted||(*lease)->nativeExactIdleAdmitted);
                item->setProperty("dspIdlePolicy",(*lease)->nativeExactIdleAdmitted?"NATIVE_EXACT_STATE":
                    (*lease)->immerseIdleAdmitted?"IMMERSIB_QUALIFIED_TAIL":"CONSERVATIVE");
                item->setProperty("dspSleeping",!retained && (*lease)->dspSleeping.load(std::memory_order_relaxed));
                item->setProperty("dspLastUs",retained?juce::var():juce::var(static_cast<double>((*lease)->dspLastUs.load(std::memory_order_relaxed))));
                item->setProperty("dspWorstUs",static_cast<double>((*lease)->dspWorstUs.load(std::memory_order_relaxed)));
                item->setProperty("dspProcessedBlocks",static_cast<double>((*lease)->dspProcessedBlocks.load(std::memory_order_relaxed)));
                item->setProperty("dspSleepBlocks",static_cast<double>((*lease)->dspSleepBlocks.load(std::memory_order_relaxed)));
                item->setProperty("dspParkedBypassBlocks",static_cast<double>((*lease)->dspParkedBypassBlocks.load(std::memory_order_relaxed)));
                // Independently sampled lifetime totals, not an atomic snapshot.
                item->setProperty("dspTotalUs",static_cast<double>((*lease)->dspTotalUs.load(std::memory_order_relaxed)));
                item->setProperty("dspProcessedFrames",static_cast<double>((*lease)->dspProcessedFrames.load(std::memory_order_relaxed)));
                item->setProperty("dspSleepFrames",static_cast<double>((*lease)->dspSleepFrames.load(std::memory_order_relaxed)));
                item->setProperty("bypassed",(*lease)->bypassRequested.load(
                    std::memory_order_relaxed));
                liveInserts.add(juce::var(item.release()));
            }
            row->setProperty("inserts",juce::var(liveInserts));
            row->setProperty("fxRackBypassed",
                nativeAccepted_.fxOwners->rackBypassed(ch.id));
            if(pcmMeterValid && meterIndex<nativeMeterCapacity) {
                row->setProperty("peakL",static_cast<double>(
                    nativeMeterPeaksL_[meterIndex].load(std::memory_order_relaxed)));
                row->setProperty("peakR",static_cast<double>(
                    nativeMeterPeaksR_[meterIndex].load(std::memory_order_relaxed)));
            } else if(standbyMeterValid) {
                row->setProperty("peakL",static_cast<double>(standby->left[meterIndex]));
                row->setProperty("peakR",static_cast<double>(standby->right[meterIndex]));
            } else {
                row->setProperty("peakL",0.);
                row->setProperty("peakR",0.);
            }
            ++meterIndex;
            // Actual committed physical patches. Expose the verified original
            // physical pin, not the reordered callback ordinal.
            if(const auto* visibleSource=sourceIndex.visible(ch.id)) {
                const auto& source=*visibleSource;
                auto physical=std::make_unique<juce::DynamicObject>();
                if(retained)physical->setProperty("bindingState","NEEDS_REMAP");
                if(!retained && source.inputL>=0 &&
                   source.inputL<portCount_.load(std::memory_order_acquire)) {
                    const auto pin=enabledPorts_[source.inputL].load(std::memory_order_relaxed);
                    physical->setProperty("portId","in:"+juce::String(pin));
                }
                // Preserve BOTH actual physical pins on native readback, not
                // just the left pin. The GUI may not invent the right channel.
                if(!retained && source.stereo && source.inputR>=0 &&
                   source.inputR<portCount_.load(std::memory_order_acquire)) {
                    const auto right=enabledPorts_[source.inputR].load(std::memory_order_relaxed);
                    physical->setProperty("portIdRight","in:"+juce::String(right));
                }
                if(source.kind==armix::mixer::DynamicSourceKind::playerDeck) {
                    // Never mislabel an internal PCM decoder as physical
                    // STEREO with no pin. The browser must verify deck ID.
                    const bool browserSource=source.deckId==armix::browser::sourceId;
                    const bool applicationSource=source.deckId==armix::mixer::applicationPcmSourceId;
                    physical->setProperty("sourceFormat",applicationSource?"APPLICATION":browserSource?"BROWSER":"PLAYER");
                    physical->setProperty((browserSource||applicationSource)?"sourceId":"playerDeckId",
                        juce::String(std::to_string(source.deckId)));
                } else physical->setProperty(
                    "sourceFormat",source.stereo?"STEREO":"MONO");
                if(!retained&&source.kind==armix::mixer::DynamicSourceKind::physical) {
                    const auto requested=nativePublisher_.requestedPhysicalSourceTicket(
                        nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,ch.id);
                    if(requested)physical->setProperty("requestedSwitchTicket",
                        juce::String(std::to_string(requested)));
                    const auto ticket=nativePublisher_.appliedPhysicalSourceTicket(
                        nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,ch.id);
                    if(ticket)physical->setProperty("appliedSwitchTicket",
                        juce::String(std::to_string(ticket)));
                }
                row->setProperty("source",juce::var(physical.release()));
            }
            // The canonical source is absent after a fast detach; project
            // its bounded RT ticket only as an explicit NONE receipt.
            if(!retained&&ch.role==armix::mixer::ChannelRole::input&&
               !row->hasProperty("source")) {
                const auto requested=nativePublisher_.requestedPhysicalSourceTicket(
                    nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,ch.id);
                if(requested){
                    auto detached=std::make_unique<juce::DynamicObject>();
                    detached->setProperty("sourceFormat","NONE");
                    detached->setProperty("requestedSwitchTicket",juce::String(std::to_string(requested)));
                    const auto applied=nativePublisher_.appliedPhysicalSourceTicket(
                        nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,ch.id);
                    if(applied)detached->setProperty("appliedSwitchTicket",juce::String(std::to_string(applied)));
                    row->setProperty("source",juce::var(detached.release()));
                }
            }
            if(const auto port=logicalInputs_.assignedPort(ch.id.value)){
                row->setProperty("logicalInputPortId",juce::String(std::to_string(port)));
                const auto* logical=logicalInputs_.find(port);
                if(logical)row->setProperty("logicalInputName",juce::String(logical->name));
                row->setProperty("logicalInputState",logicalInputState(ch.id));
            }
            juce::Array<juce::var> sends;
            sends.ensureStorageAllocated(static_cast<int>(ch.parallelSends.size()));
            for(const auto& send:ch.parallelSends) {
                auto edge=std::make_unique<juce::DynamicObject>();
                edge->setProperty("target",juce::String(
                    std::to_string(send.destination.value)));
                edge->setProperty("preFader",send.preFader);
                edge->setProperty("gain",static_cast<double>(send.gain));
                edge->setProperty("enabled",send.enabled);
                edge->setProperty("pan",static_cast<double>(send.pan));
                sends.add(juce::var(edge.release()));
            }
            row->setProperty("parallelSends",juce::var(sends));
            rows.add(juce::var(row.release()));
        }
        state->setProperty("channels",juce::var(rows));
        juce::Array<juce::var> edges;
        edges.ensureStorageAllocated(static_cast<int>(routing->edges.size()));
        for(const auto& accepted:routing->edges) {
            auto edge=std::make_unique<juce::DynamicObject>();
            edge->setProperty("edgeId",juce::String(
                std::to_string(accepted.edgeId)));
            edge->setProperty("from",juce::String(
                std::to_string(accepted.from.value)));
            edge->setProperty("to",juce::String(
                std::to_string(accepted.to.value)));
            edge->setProperty("gainLinear",
                static_cast<double>(accepted.gainLinear));
            edge->setProperty("tap",accepted.preFader?"PRE_FADER":"POST_FADER");
            edge->setProperty("primaryOutput",accepted.primaryOutput);
            edge->setProperty("enabled",accepted.enabled);
            edges.add(juce::var(edge.release()));
        }
        state->setProperty("edges",juce::var(edges));
        return juce::var(state.release());
    }


    void revokeChannelIdPcm() noexcept {
        channelIdPcmEpoch_.store(0,std::memory_order_release);
        // Neither a structural BUS nor a native-owned fader/mute/pan may
        // silently resume on the out-of-date legacy M4 PCM renderer.
        if(nativeStructureLive_ || nativeControlDirty_)
            topologyFault_.store(true,std::memory_order_release);
    }
    void rejectedNativeMirror() noexcept {
        // A failed AUX/mirror after any native-owned fader gesture must not
        // reactivate stale legacy M4 controls on the original channels.
        if(nativeStructureLive_ || nativeControlDirty_)
            topologyFault_.store(true,std::memory_order_release);
        else channelIdPcmEpoch_.store(0,std::memory_order_release);
    }
    // Native PCM identity is not the M4 compatibility control revision.
    // A pristine ChannelId starter can be admitted before its first edit.
    bool nativeTopologyMatches(std::uint64_t ep,std::uint64_t rev) const noexcept {
        return ready()&&channelIdPhysicalPcmActive()&&
            nativeAccepted_.matches(nativePublisher_,ep,rev);
    }
    bool nativeTopologyMatches(std::uint64_t ep,std::uint64_t rev,std::uint64_t roster) const noexcept {
        return nativeTopologyMatches(ep,rev)&&nativeAccepted_.graph.roster.revision()==roster;
    }
    // CONTROL only: source binding follows a stable ChannelId within one
    // workspace, not the current graph revision or a strip ordinal.
    std::uint64_t programmeWorkspace() const noexcept {
        return programmeWorkspace_.load(std::memory_order_acquire);
    }
    bool programmeSourceEligible(armix::mixer::ChannelId id) const noexcept {
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.hardware.secondaryMain())return false;
        const auto* row=nativeAccepted_.graph.roster.find(id);
        return row&&armix::mixer::DynamicProgrammeTap::eligible(row->role);
    }
    bool nativeExtTopologyReady() const noexcept {
        return nativeTopologyMatches(epoch(),nativeAccepted_.pcmRevision);
    }
    bool wasapiExtIntentEligible(armix::mixer::ChannelId id) const noexcept {
        const auto* row=nativeAccepted_.graph.roster.find(id);
        return row&&armix::mixer::DynamicProgrammeTap::eligible(row->role)&&
            !logicalOutputs_.assignedPort(id.value)&&
            std::none_of(externalOutputAssignments_.begin(),externalOutputAssignments_.end(),
                [id](const auto& output){return output.channel==id;});
    }
    std::pair<int,int> assignedAsioExtPair(armix::mixer::ChannelId id) const noexcept {
        for(const auto& route:externalOutputAssignments_)
            if(route.channel==id)return {route.left,route.right};
        return {-1,-1};
    }
    bool wasapiExtSourceEligible(armix::mixer::ChannelId id,bool replacingAsio=false) const noexcept {
        if(!channelIdPhysicalPcmActive()||nativeAccepted_.hardware.secondaryMain())return false;
        if(!replacingAsio)return wasapiExtIntentEligible(id);
        const auto* row=nativeAccepted_.graph.roster.find(id);
        return row&&armix::mixer::DynamicProgrammeTap::eligible(row->role)&&
            !logicalOutputs_.assignedPort(id.value);
    }
    bool programmeSourceRequestMatches(std::uint64_t ep,std::uint64_t rev,
            std::uint64_t roster,armix::mixer::ChannelId id) const noexcept {
        return nativeTopologyMatches(ep,rev)&&nativeAccepted_.graph.roster.revision()==roster&&
            (!id.value||programmeSourceEligible(id));
    }
    bool nativeStripDormant(std::uint64_t ep,std::uint64_t rev,armix::mixer::ChannelId id) const noexcept {
        return nativeTopologyMatches(ep,rev)&&nativePublisher_.externalOutputDormant(ep,rev,id);
    }
    std::uint64_t sessionLiveControlRevision() const noexcept {
        return nativeAccepted_.graph.roster.liveStateRevision();
    }
    std::uint64_t controlRevision() const noexcept {
        return channelIdPhysicalPcmActive() && nativeStructureLive_
            ?nativeAccepted_.pcmRevision:revision();
    }
    // The first accepted SOURCE NONE ChannelId graph is a disposable
    // bootstrap topology, not an authored Show. A persisted .smix may replace
    // it once on cold start; any accepted FX, control, WIRE, BUS or source
    // mutation immediately makes that replacement unsafe.
    // CONTROL THREAD ONLY: hasAuthoredMixerContent traverses roster/FX.
    bool canReplacePristineStartupMixer() const noexcept {
        return channelIdPhysicalPcmActive() && sourceTemplate_.isObject() &&
               !acceptedRoute_.isObject() && !nativeStructureLive_ &&
               !nativeControlDirty_ && nativeAccepted_.fxOwners &&
               nativeAccepted_.graph.request.sources.empty() &&
               !hasAuthoredMixerContent();
    }
    std::span<const armix::session::WaitingAsioInput> waitingAsioInputs() const noexcept {return waitingAsioInputs_;}
    int waitingAsioInputCount() const noexcept {return static_cast<int>(waitingAsioInputs_.size());}
    bool hasVerifiedNativeSources() const noexcept {
        return channelIdPhysicalPcmActive() && !nativeAccepted_.graph.request.sources.empty();
    }
    bool channelIdPhysicalPcmActive() const noexcept {
        const auto active=channelIdPcmEpoch_.load(std::memory_order_acquire);
        return active!=0 && active==epoch() && registryValid_.load(std::memory_order_acquire) &&
               !topologyFault_.load(std::memory_order_acquire);
    }

    void disable() noexcept {
        programmeWorkspace_.fetch_add(1,std::memory_order_release);
        channelIdPcmEpoch_.store(0,std::memory_order_release);
        nativeMeterEpoch_.store(0,std::memory_order_release);
        nativeStructureLive_=false;
        nativeControlDirty_=false;
        nativePublisher_.unpublish(); // CONTROL-only; audio lease retires safely
        nativeAccepted_=armix::mixer::UnifiedLegacyAccepted{};
        waitingAsioInputs_.clear();
        logicalInputs_={};
        logicalOutputs_={};
        dlmsStage_.clear();dlmsDesign_.reset();++dlmsDesignRevision_;
        externalOutputAssignments_.clear();
        externalOutputVerified_.clear();
        externalOutputEpoch_=0;
        logicalInputRevision_=1;logicalOutputRevision_=1;
        userPatched_.store(false,std::memory_order_release);
        enabled_.store(false,std::memory_order_release);
        publishedEpoch_.store(0,std::memory_order_release);
        publisher_.unpublish(); // control thread only
        peakL_.store(0.f,std::memory_order_relaxed);
        peakR_.store(0.f,std::memory_order_relaxed);
        sendCount_.store(0,std::memory_order_relaxed);
        fxCount_.store(0,std::memory_order_relaxed);
        fxReused_.store(0,std::memory_order_relaxed);
        acceptedRoute_=juce::var(); // control-thread STOP only
        sourceTemplate_=juce::var();
        acceptedFxSelections_=FxSelections{};
        for(auto& n:auxFxNames_)n.clear();
        for(auto& p:channelPeaks_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksL_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksR_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:auxPeaks_)p.store(0.f,std::memory_order_relaxed);
    }
    void poll() noexcept {
        publisher_.pollRetirement();
        nativePublisher_.pollRetirement();
        dlmsStage_.poll(epoch());
        // Session owns only acknowledged fixed specifications, never live slots or armed mode.
        if(dlmsDesign_&&dlmsStage_.desiredEpoch()==epoch())try{
            if(const auto a=dlmsStage_.afsReadback();a&&a->revision){
                const auto fixed=armix::lms::afs::fixedSpecs(a->captured);
                if(dlmsDesign_->afsSettings.fixed!=fixed){dlmsDesign_->afsSettings.fixed=fixed;dlmsStage_.syncAfsFixed(fixed);++dlmsDesignRevision_;}
            }
        }catch(...){ /* retain last accepted session metadata */ }
        // A completed physical bus change is terminal. Do not resurrect
        // its old transaction when an unrelated graph revision later
        // invalidates meter evidence, or when the device has changed.
        if(busPatchEpoch_&&(busPatchEpoch_!=epoch()||nativeBusOutputObserved()))
            busPatchEpoch_=0;
    } // message thread only, reclaim both graph generations
    bool active() const noexcept {return enabled_.load(std::memory_order_acquire);}
    float peakLeft() const noexcept {return peakL_.load(std::memory_order_relaxed);}
    float peakRight() const noexcept {return peakR_.load(std::memory_order_relaxed);}
    // CONTROL ONLY: hardware loss makes ready() false but does not erase
    // authored values, FX identity, GROUP/FX_RETURN buses or accepted WIREs.
    // Never downgrade this dynamic document to the fixed 10CH/4AUX schema.
    std::uint64_t retainedNativeEpoch() const noexcept {
        return hasRetainedNativeSession()?nativeAccepted_.deviceEpoch:0;
    }
    struct DiscardSession {
        std::uint64_t epoch{},revision{};
        bool padRouted=false,fxSafe=false;
        explicit operator bool() const noexcept {return epoch&&revision;}
    };
    using DiscardScratch=armix::mixer::DynamicNativeSessionPublisher::DiscardScratch;
    DiscardSession discardSession(int frames,std::uint64_t padDeck) const noexcept {
        // Never run the original CH1 loan or a vendor processor from this
        // worker. START is free to prepare device/legacy state immediately.
        if(channelIdPhysicalPcmActive()||!nativeAccepted_.fxOwners)return {};
        const bool fxSafe=allAcceptedOwnedFx([](const auto& fx) noexcept {
            return fx.supportsLiveStateSnapshot()&&!fx.processFaulted();
        });
        const auto ep=nativeAccepted_.deviceEpoch,rev=nativeAccepted_.pcmRevision;
        if(!nativePublisher_.canRenderDiscard(ep,rev,frames))return {};
        const bool padRouted=std::any_of(nativeAccepted_.graph.request.sources.begin(),
            nativeAccepted_.graph.request.sources.end(),[&](const auto& source){
                return source.kind==armix::mixer::DynamicSourceKind::playerDeck&&source.deckId==padDeck;
            });
        return {ep,rev,padRouted,fxSafe};
    }
    bool renderDiscard(DiscardSession session,int frames,DiscardScratch& scratch,
                       std::span<const armix::mixer::DynamicPlayerPcmBlock> padPcm,
                       armix::rt::StandbyMeterMailbox::Frame& meter) noexcept {
        // Only lease-scoped SoundPad PCM is admitted. Browser, application
        // capture and Player retain their separate JUCE lifecycle fences.
        return nativePublisher_.renderDiscardOnly(session.epoch,session.revision,frames,scratch,padPcm,
           [](armix::mixer::ChannelId,float*,float*,int) noexcept {},session.fxSafe,
           meter.left,meter.right,&meter.count);
    }
    bool hasRetainedNativeSession() const noexcept {
        return !channelIdPhysicalPcmActive() && nativeAccepted_.fxOwners && hasAuthoredMixerContent();
    }
    bool hasAuthoredMixerContent() const noexcept {
        if(acceptedRoute_.isObject() || nativeStructureLive_ || nativeControlDirty_ || dlmsDesign_)
            return true;
        for(const auto& lane:acceptedFxSelections_)
            for(const auto& fx:lane)
                if(fx.id.isNotEmpty())return true;
        if(nativeAccepted_.fxOwners)
            for(const auto& channel:nativeAccepted_.graph.roster.channels())
                if(nativeAccepted_.fxOwners->insertCount(channel.id)>0)
                    return true;
        return false;
    }
    // A pristine SOURCE NONE mixer must not disappear when an ASIO callback
    // stops/restarts. It contains no authored FX, WIRE, source or fader edit;
    // rebuilding it is safe only on CONTROL after verifying the same device.
    bool hasPristineSilentMixerAwaitingDevice() const noexcept {
        return active() && sourceTemplate_.isObject() &&
            !acceptedRoute_.isObject() && !nativeStructureLive_ &&
            !nativeControlDirty_ && !channelIdPhysicalPcmActive() &&
            !hasAuthoredMixerContent();
    }
    // CONTROL only. The verified profile proves identical port ordinals.
    // Rebuild DSP scratch/PDC while retaining the accepted document and
    // compatible processors. Never re-use a processor at a different rate.
    bool rebindVerifiedDevice(std::uint64_t priorEpoch,std::uint64_t newEpoch,
                              int deviceFrames,bool rateChanged) {
        using namespace armix::mixer;
        if(!priorEpoch || newEpoch<=priorEpoch || newEpoch!=epoch() ||
           !active() || !registryValid_.load(std::memory_order_acquire) ||
           topologyFault_.load(std::memory_order_acquire))return false;
        if(nativeAccepted_.matches(nativePublisher_,priorEpoch,nativeAccepted_.pcmRevision)) {
            const auto revision=nativeAccepted_.pcmRevision;
            const auto& hardware=nativeAccepted_.hardware;
            if(nativeAccepted_.graph.request.physicalInputs!=
                   callbackInputCount_.load(std::memory_order_acquire) ||
               hardware.activeOutputChannels!=callbackOutputCount_.load(std::memory_order_acquire))
                return false;
            bool hasEffects=nativeAccepted_.fxOwners->externalChannel().value!=0;
            for(const auto& row:nativeAccepted_.graph.roster.channels())
                if(nativeAccepted_.fxOwners->insertCount(row.id)>0){hasEffects=true;break;}
            auto request=nativeAccepted_.graph.request;
            if(!acceptsRetainedRuntimeQuantum(deviceFrames))return false;
            request.maxFrames=armix::device::retainedMixerQuantum(
                request.maxFrames,deviceFrames,Block::hardFrameLimit,rateChanged,hasEffects);
            if(request.maxFrames==0)return false;
            auto owner=std::make_shared<DynamicChannelFxLeaseBank>();
            if(DynamicChannelFxLeaseBank::rebindSameFormat(
                   newEpoch,revision+1,*nativeAccepted_.fxOwners,*owner)!=
               DynamicChannelFxLeaseBank::Fault::none)return false;
            owner->bindGlobalRackOverride(&globalFxBypassed_);
            DynamicNativeSessionPublisher::FxPlan fx;
            fx.owner=owner;fx.context=owner.get();
            fx.deviceEpoch=newEpoch;fx.graphRevision=revision+1;
            fx.renderForRole=&DynamicChannelFxLeaseBank::renderForRole;
            fx.latency=+[](void* ctx,ChannelId id) noexcept {
                return static_cast<DynamicChannelFxLeaseBank*>(ctx)->latencySamples(id);
            };
            fx.sidechains=+[](void* p,std::vector<DynamicSidechainDependency>& routes){
                static_cast<DynamicChannelFxLeaseBank*>(p)->collectPostFaderSidechains(routes);
            };
            const auto applied=nativePublisher_.commit(nativeAccepted_.graph.roster,request,
                revision,newEpoch,epoch(),true,std::move(fx));
            if(!applied.ok())return false;
            nativeAccepted_.graph.request=std::move(request);
            nativeAccepted_.deviceEpoch=newEpoch;
            nativeAccepted_.pcmRevision=applied.revision;
            reapplyExternalOutputsSameEpoch();
            nativeAccepted_.fxOwners=std::move(owner);
            nativeControlDirty_=true;
            installNativeHardware(newEpoch,hardware,nativeAccepted_.graph.request.maxFrames);
            return channelIdPhysicalPcmActive();
        }
        if(nativeStructureLive_ || nativeControlDirty_ || publishedEpoch_.load(
               std::memory_order_acquire)!=priorEpoch || !acceptedRoute_.isObject())return false;
        const auto* compatibility=publisher_.controlPrepared(priorEpoch,revision());
        if(!compatibility)return false;
        bool hasEffects=false;
        if(rateChanged)
            for(int lane=0;lane<fxSlots && !hasEffects;++lane)
                hasEffects=compatibility->insertsOn(lane)>0;
        const int quantum=armix::device::retainedMixerQuantum(
            std::min(compatibility->maxFramesPerPlugin(),reboundQuantum_.load(std::memory_order_acquire)),
            deviceFrames,Block::hardFrameLimit,rateChanged,hasEffects);
        if(!quantum || !publisher_.rebindQuiescent(priorEpoch,newEpoch,[&]() noexcept {
                return newEpoch==epoch();
            }))return false;
        reboundQuantum_.store(quantum,std::memory_order_release);
        publishedEpoch_.store(newEpoch,std::memory_order_release);
        userPatched_.store(true,std::memory_order_release);
        return newEpoch==epoch() && ready();
    }
    bool ready() const noexcept {
        return active() && !topologyFault_.load(std::memory_order_acquire)
            && (channelIdPhysicalPcmActive() ||
                publishedEpoch_.load(std::memory_order_acquire)==epoch());
    }
    // Status / control thread only. An empty prepared graph is ready, but
    // cannot be advertised as a LIVE patched route or a savable Show.
    bool hasExplicitRoute() const noexcept {
        return channelIdPhysicalPcmActive() || (ready() && acceptedRoute_.isObject());
    }
    // CONTROL thread: authorization intent for at least one external ASIO
    // pair on THIS device epoch. Do not demand applied PCM here: the first
    // callback/readback needs output enabled before it can prove LIVE.
    bool hasVerifiedExternalOutputIntent() const noexcept {
        if(!channelIdPhysicalPcmActive() ||
           externalOutputEpoch_!=epoch() || externalOutputVerified_.empty())
            return false;
        return std::any_of(externalOutputAssignments_.begin(),
                           externalOutputAssignments_.end(),[this](const auto& patch) {
            return std::find(externalOutputVerified_.begin(),
                             externalOutputVerified_.end(),patch.channel.value)
                   !=externalOutputVerified_.end();
        });
    }
    std::uint64_t epoch() const noexcept {
        return deviceEpoch_.load(std::memory_order_acquire);
    }
    std::uint64_t revision() const noexcept {return publisher_.lastRevision();} // control only

    // Control thread only. The test uses the exact pair the current mixer
    // owns, including non-contiguous physical pins mapped to compact indices.
    std::array<int,2> acceptedMainCallbackPair() const noexcept {
        if(!ready())return {{-1,-1}};
        if(channelIdPhysicalPcmActive())
            return {{nativeAccepted_.hardware.mainL,nativeAccepted_.hardware.mainR}};
        if(const auto* graph=publisher_.controlPrepared(epoch(),revision()))
            return {{graph->mainOutputLeft(),graph->mainOutputRight()}};
        return {{-1,-1}};
    }

    bool loopbackInputUnpatched(int ordinal) const noexcept {
        if (!channelIdPhysicalPcmActive() || !ready() || ordinal < 0)
            return false;
        const auto& sources = nativeAccepted_.graph.request.sources;
        return std::none_of(sources.begin(), sources.end(), [ordinal](const auto& source) {
            return source.kind == armix::mixer::DynamicSourceKind::physical &&
                (source.inputL == ordinal || (source.stereo && source.inputR == ordinal));
        });
    }

    // JUCE render callback, with a verified single-clock device. Routing
    // publishes at the BLOCK boundary. Missing/stale ports output SILENCE.
    // A failed run never falls through to an unrelated microphone/plugin path.
    bool process(const float* const* inputs,int inputCount,
                 float* const* outputs,int outputCount,int frames,
                 float masterGain,bool masterMuted,
                 void* externalContext=nullptr,
                 FxGraph::ExternalStripFx externalFx=nullptr,
                 bool masterMono=false,
                 std::array<int,2>* actualOutputPair=nullptr,
                 std::array<int,2>* actualMonitorPair=nullptr,
                 bool allowMutedMetering=false,
                 std::span<const armix::mixer::DynamicPlayerPcmBlock> playerPcm={},
                 bool mainOnlyMuted=false,
                 const NativeOutputLease* outputLease=nullptr,bool privateCueAllowed=false,
                 std::array<float*,2>* secondaryMainTap=nullptr,
                 armix::mixer::DynamicProgrammeBlock* programme=nullptr,
                 bool separateMainCopy=false,std::uint64_t secondaryPflTicket=0,
                 std::array<float*,2>* secondaryPflTap=nullptr,
                 bool secondaryUsesProgramme=false,bool dlmsHardwareAllowed=false,
                 armix::editor::LogicalMainTap* recorderMainTap=nullptr,
                 bool* editorMainReady=nullptr,
                 const std::array<float*,DlmsStage::extraChannels>& dlmsAuxiliary={},
                 armix::mixer::ExternalStereoMix::Block* wasapiExt=nullptr,
                 bool* extGraphComplete=nullptr,std::uint64_t protectedMonitorTicket=0,
                 bool (*monitorTicketCurrent)(const void*,std::uint64_t)noexcept=nullptr,
                 const void* monitorTicketOwner=nullptr) noexcept {
        if(extGraphComplete)*extGraphComplete=false;
        if(editorMainReady)*editorMainReady=false;
        if(recorderMainTap)*recorderMainTap={};
        if(secondaryPflTap)*secondaryPflTap={{nullptr,nullptr}};
        if(programme)programme->reset();
        if(secondaryMainTap)*secondaryMainTap={{nullptr,nullptr}};
        if(actualOutputPair)*actualOutputPair={{-1,-1}};
        if(actualMonitorPair)*actualMonitorPair={{-1,-1}};
        if(!active())return false;
        // The real JUCE M4 callback owns one mutable DSP scratch/fade state.
        // A broken backend overlapping two process() calls must never run
        // two VST chains against the same prepared buffers. Fail SILENT,
        // do not spin or take a lock on the host-owned realtime callback.
        armix::rt::RealtimeRenderPermit exclusive{rendering_};
        if(!exclusive) {
            renderAudit_.deniedOverlap();
            if(outputs && frames>0 && frames<=Block::hardFrameLimit)
                for(int c=0;c<outputCount;++c)
                    if(outputs[c])juce::FloatVectorOperations::clear(outputs[c],frames);
            return false;
        }
        struct AfsEarlyExit {
            DlmsStage& stage;std::uint64_t epoch;bool handled=false;
            ~AfsEarlyExit(){if(!handled)stage.suspendAfs(epoch);}
        } afsEarly{dlmsStage_,epoch()};
        for(auto& p:channelPeaks_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksL_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:channelPeaksR_)p.store(0.f,std::memory_order_relaxed);
        for(auto& p:auxPeaks_)p.store(0.f,std::memory_order_relaxed);
        // Stale meters must never survive a failed device/epoch mapping.
        peakL_.store(0.f,std::memory_order_relaxed);
        peakR_.store(0.f,std::memory_order_relaxed);
        monitorPeakL_.store(0.f,std::memory_order_relaxed);
        monitorPeakR_.store(0.f,std::memory_order_relaxed);
        if(frames<=0)return true;
        // Defer physical output writes until all capture pointers have been
        // read into the preallocated native graph. Clearing outputs here can
        // erase aliased JUCE/driver input PCM before the CH strips consume it.
        // Every failed/unpatched/MUTED route still uses this fail-silent gate.
        const auto silence=[&]() noexcept {
            // Revoke callback-local receipts too, not just driver samples.
            // A rejected native render must not appear as an applied pair
            // or let the secondary producer consume a partial MAIN block.
            if(actualOutputPair)*actualOutputPair={{-1,-1}};
            if(actualMonitorPair)*actualMonitorPair={{-1,-1}};
            if(secondaryMainTap)*secondaryMainTap={{nullptr,nullptr}};
            if(secondaryPflTap)*secondaryPflTap={{nullptr,nullptr}};
            if(programme)programme->reset();
            if(recorderMainTap)*recorderMainTap={};
            nativePublisher_.revokePfl();
            nativeMeterEpoch_.store(0,std::memory_order_release);
            if(!outputs)return;
            for(int c=0;c<outputCount;++c)
                if(outputs[c])juce::FloatVectorOperations::clear(outputs[c],frames);
        };
        // Do not require callback ports 0/1 to be writable when MAIN is
        // actually routed to another verified pair. Validate the selected
        // destinations against the leased graph below.
        if(!outputs||outputCount<2 ||
           outputCount!=callbackOutputCount_.load(std::memory_order_acquire) ||
           inputCount<0 || inputCount>armix::device::LiveInputPortRegistry::limit) {
            topologyFault_.store(true,std::memory_order_release);
            silence();return true;
        }
        if(topologyFault_.load(std::memory_order_acquire) ||
           playerPcm.size()>armix::mixer::maxVirtualPcmSources) {
            silence();return true; // bounded callback input frame views
        }
        if(inputCount!=callbackInputCount_.load(std::memory_order_acquire)) {
            topologyFault_.store(true,std::memory_order_release);
            silence();return true;
        }
        // A prepared graph does NOT authorize physical inputs: skip ALL
        // channel, AUX and MASTER vendor processing until explicit native ACK.
        // One atomic read; outputs are cleared by the fail-silent gate above.
        if(!userPatched_.load(std::memory_order_acquire)) {
            renderAudit_.unpatched();
            fadeRemaining_=0;
            lastOutputL_=lastOutputR_=0.f;
            silence();return true;
        }
        const auto generation=epoch();
        const bool channelIdRender=generation!=0 &&
            channelIdPcmEpoch_.load(std::memory_order_acquire)==generation;
        // Native hardware destinations are published before native admission.
        // The compatibility lease is only required by its own render path.
        auto lease=publisher_.acquire(channelIdRender);
        const auto* snapshot=lease.get(generation);
        if(!channelIdRender && (!snapshot || !snapshot->prepared)) {
            silence();return true;
        }
        if(channelIdRender&&outputLease&&outputLease->epoch!=generation){
            silence();return true;
        }
        const auto native=channelIdRender?
            (outputLease?outputLease->packed:nativeHardware_.load(std::memory_order_acquire)):0;
        const int outLeft=channelIdRender?nativePin(native,0):snapshot->prepared->mainOutputLeft();
        const int outRight=channelIdRender?nativePin(native,1):snapshot->prepared->mainOutputRight();
        if(epoch()!=generation || (channelIdRender &&
           channelIdPcmEpoch_.load(std::memory_order_acquire)!=generation)) {
            silence();return true;
        }
        const bool splitMain=channelIdRender&&armix::mixer::DmxOutputSinkPlan{
            outputCount,{outLeft,outRight},{nativePin(native,2),nativePin(native,3)},true}.secondaryMain();
        if(!splitMain&&(outLeft<0||outRight<0||outLeft==outRight||
           outLeft>=outputCount||outRight>=outputCount)){
            topologyFault_.store(true,std::memory_order_release);
            silence();return true;
        }
        float* const physicalMainL=splitMain?nullptr:outputs[outLeft];
        float* const physicalMainR=splitMain?nullptr:outputs[outRight];
        const bool missingMain=!splitMain&&(!physicalMainL||!physicalMainR);
        if(missingMain)physicalMainReturnRemaining_=armix::dsp::RealtimeSlew64::samples;
        else if(splitMain||frames>Block::hardFrameLimit||audioEpoch_!=generation)
            physicalMainReturnRemaining_=0;
        const bool returningMain=!splitMain&&!missingMain&&physicalMainReturnRemaining_>0;
        const bool remappingMain=channelIdRender&&separateMainCopy&&!splitMain;
        const bool internalMain=splitMain||missingMain||returningMain||remappingMain;
        if(internalMain&&frames>Block::hardFrameLimit){
            // Oversized call cannot expose a complete scratch tap.
            silence();return true;
        }
        // When MAIN uses scratch, its physical pins remain reserved. Check
        // their actual storage before masking them from native EXTERNAL taps.
        if(internalMain&&!splitMain)for(int c=0;c<outputCount;++c){
            if(!outputs[c])continue;
            if((c!=outLeft&&outputs[c]==physicalMainL)||
               (c!=outRight&&outputs[c]==physicalMainR)){
                topologyFault_.store(true,std::memory_order_release);
                silence();return true;
            }
        }
        mainOutputUnavailable_.store(missingMain,std::memory_order_relaxed);
        float* const mainL=internalMain?secondaryMainPcm_[0].data():physicalMainL;
        float* const mainR=internalMain?secondaryMainPcm_[1].data():physicalMainR;
        float* monitorL=nullptr;
        float* monitorR=nullptr;
        const int monitorLeft=channelIdRender?nativePin(native,2):
            snapshot->prepared->monitorOutputLeft();
        bool missingMonitor=false;
        if(channelIdRender?monitorLeft>=0:snapshot->prepared->monitorEnabled()) {
            using Sink=armix::mixer::DmxOutputSinkPlan;
            const int l=monitorLeft;
            const int r=channelIdRender?nativePin(native,3):snapshot->prepared->monitorOutputRight();
            const auto state=Sink::monitorBuffers(outputs,outputCount,
                {outLeft,outRight},{l,r},physicalMainL,physicalMainR);
            if(state==Sink::MonitorBufferState::conflicting){
                topologyFault_.store(true,std::memory_order_release);
                silence();return true;
            }
            missingMonitor=state==Sink::MonitorBufferState::missing;
            if(!missingMonitor){
                monitorL=outputs[l];monitorR=outputs[r];
                if(actualMonitorPair)*actualMonitorPair={{l,r}};
            }
        }
        monitorOutputUnavailable_.store(missingMonitor,std::memory_order_relaxed);
        // Native ChannelId owns its own sink-return fade and delay history.
        // M4 needs only a local amplitude ramp; MAIN must not re-prime.
        if(channelIdRender)legacyMonitorReturnRemaining_=0;
        else if(missingMonitor)legacyMonitorReturnRemaining_=armix::dsp::RealtimeSlew64::samples;
        else if(!monitorL)legacyMonitorReturnRemaining_=0;
        // Return the callback indices from THIS leased prepared graph.
        // The post-render FX transition and meters must not re-read a
        // potentially newer route or assume hardware channels 0/1.
        if(actualOutputPair && !masterMuted && !splitMain && !missingMain)*actualOutputPair={{outLeft,outRight}};
        if(masterMuted && actualMonitorPair)*actualMonitorPair={{-1,-1}};
        const auto renderRevision=channelIdRender?0:snapshot->graphRevision;
        if(renderRevision!=audioRevision_ || generation!=audioEpoch_) {
            audioRevision_=renderRevision;
            audioEpoch_=generation;
            fadeRemaining_=rampFrames;
            fadeFromL_=lastOutputL_;
            fadeFromR_=lastOutputR_;
        }
        // Muted native metering uses scratch and keeps the output ramp at zero.
        const bool meterOnly=masterMuted && allowMutedMetering && channelIdRender;
        const bool captureLogicalMain=recorderMainTap&&channelIdRender&&frames<=Block::hardFrameLimit;
        if(masterMuted) {
            // True device disarm primes the next MAIN state without output blips.
            mainOnlyMuteSlew_.reset(mainOnlyMuted);
            masterMonoPolicy_.primeWhileMuted(masterMono);
            fadeRemaining_=rampFrames;
            fadeFromL_=fadeFromR_=0.f;
            lastOutputL_=lastOutputR_=0.f;
            if(!meterOnly){
                renderAudit_.muted();
                silence();return true;
            }
        }
        // Large/variable JUCE quantum is chunked using stack pointer views;
        // no heap allocation or new processing object inside callback.
        std::array<const float*,armix::device::LiveInputPortRegistry::limit> shifted{};
        std::array<float*,armix::device::LiveInputPortRegistry::limit> outputSlices{};
        int max=channelIdRender?nativeFrames(native):
            std::min(snapshot->prepared->maxFramesPerPlugin(),
                     reboundQuantum_.load(std::memory_order_acquire));
        if(meterOnly)max=std::min(max,mutedMeterFrames);
        if(max<=0) {
            topologyFault_.store(true,std::memory_order_release);
            silence();return true;
        }
        // Optional programme capture follows the same native render and
        // only publishes a whole callback from one device/graph generation.
        const bool captureProgramme=programme&&channelIdRender&&!masterMuted&&
            programme->begin(generation,frames);
        // One attempt per outer JUCE callback; a 64/256/1024-frame chunk
        // loop still owns exactly ONE native or compatibility DSP pass.
        const auto auditPath=channelIdRender?
            armix::rt::ProductionRenderAudit::Path::channelId:
            armix::rt::ProductionRenderAudit::Path::compatibilityM4;
        renderAudit_.started(auditPath);
        float peakL=0.f,peakR=0.f,monitorPeakL=0.f,monitorPeakR=0.f;
        std::array<float,count> perChannelPeaks{};
        std::array<float,count> perChannelPeaksL{},perChannelPeaksR{};
        // Bounded realtime meter scratch for all accepted ChannelIds, not
        // only the original ten. No allocation or graph iteration on AUDIO.
        std::array<float,nativeMeterCapacity> nativeMaxL{},nativeMaxR{};
        std::array<float,auxCount> perAuxPeaks{};
        std::uint64_t completedNativeRevision=0;
        std::size_t completedMeterCount=0;
        bool mixedNativeRevisions=false;
        // Pin native PCM, FX, input map and render permit for the WHOLE
        // hardware callback, not each processing slice. CONTROL can publish
        // the successor; AUDIO adopts it at the next callback boundary.
        std::optional<armix::mixer::DynamicNativeSessionPublisher::CallbackRender> nativeCallback;
        if(channelIdRender)nativeCallback.emplace(nativePublisher_);
        DlmsStage::Render dlmsRender(dlmsStage_,generation,channelIdRender&&dlmsHardwareAllowed&&!masterMuted);
        afsEarly.handled=true;
        const auto secondaryRoute=channelIdRender&&!masterMuted&&secondaryPflTap&&
            frames<=armix::mixer::DynamicPflCapture::capacity?
            armix::mixer::NativePflMonitor::secondaryRoute(secondaryPflTicket,splitMain):0;
        const bool secondaryPflBlock=secondaryRoute&&nativePublisher_.beginSecondaryPfl(
            *nativeCallback,generation,secondaryRoute,frames);
        const auto secondaryPflChannel=secondaryPflBlock?
            nativePublisher_.secondaryPflChannel(*nativeCallback):armix::mixer::ChannelId{};
        bool secondaryPflValid=true;
        for(int offset=0;offset<frames;offset+=max) {
            const int n=std::min(max,frames-offset);
            for(int c=0;c<inputCount;++c)
                shifted[c]=inputs&&inputs[c]?inputs[c]+offset:nullptr;
            if(channelIdRender && !meterOnly)
                for(int c=0;c<outputCount;++c){
                    const bool heldMain=internalMain&&!splitMain&&(c==outLeft||c==outRight);
                    outputSlices[c]=outputs[c]&&!heldMain?outputs[c]+offset:nullptr;
                }
            DlmsStage::Occupied occupied;
            armix::mixer::RenderLevels level;
            bool processed=false;
            if(channelIdRender) {
                // The current M4 import is at most 10+4+MAIN+MONITOR.
                // Meter sources are the ACTUAL ChannelId PCM POST-fader
                // lanes, not another mixer pass or reused M4 peak values.
                // process() initializes only the actual leased roster prefix.
                std::array<float,nativeMeterCapacity> tapsL,tapsR;
                // One source block is read from each native player FIFO by
                // the HOST before calling process(). This existing ChannelId
                // renderer performs all FX/WIRE/MAIN mixing; no second audio
                // device or per-channel FIFO consumption is permitted.
                std::array<armix::mixer::DynamicPlayerPcmBlock,armix::mixer::maxVirtualPcmSources> slice{};
                for(std::size_t i=0;i<playerPcm.size();++i) {
                    const auto& source=playerPcm[i];
                    slice[i]={source.deckId,
                              source.left?source.left+offset:nullptr,
                              source.right?source.right+offset:nullptr};
                }
                const auto noExtraFx=[](armix::mixer::ChannelId,float*,float*,int) noexcept {};
                std::uint64_t sliceRevision=0;
                std::size_t sliceMeterCount=0;
                // A pinned graph is not permission to outlive a revoked device.
                if(epoch()!=generation||channelIdPcmEpoch_.load(std::memory_order_acquire)!=generation){
                    renderAudit_.failed(auditPath);silence();return true;
                }
                secondaryPflSlice_.requested=secondaryPflChannel;
                processed=nativePublisher_.render(
                    generation,shifted.data(),inputCount,
                    meterOnly?mutedMain_[0].data():mainL+offset,
                    meterOnly?mutedMain_[1].data():mainR+offset,n,false,noExtraFx,
                    monitorL?(meterOnly?mutedMonitor_[0].data():monitorL+offset):nullptr,
                    monitorR?(meterOnly?mutedMonitor_[1].data():monitorR+offset):nullptr,
                    tapsL,tapsR,
                    std::span<const armix::mixer::DynamicPlayerPcmBlock>(
                        slice.data(),playerPcm.size()),
                     meterOnly?nullptr:outputSlices.data(),
                     meterOnly?0:outputCount,{},
                     0, // legacy separate FX cue no longer used by product
                     &sliceRevision,&sliceMeterCount,
                     missingMonitor||(!splitMain&&!monitorL&&nativePin(native,2)<0&&
                         nativePin(native,3)<0&&(native&nativeDormantMonitorBit)!=0),
                     secondaryPflChannel.value?&secondaryPflSlice_:nullptr,
                     privateCueAllowed&&(!internalMain||splitMain||remappingMain)&&!masterMuted&&monitorL&&monitorR?privateMonitorKey(native):0,
                     captureProgramme?programme->slice():nullptr,&*nativeCallback,
                     &occupied,
                     wasapiExt?wasapiExt->slice(offset,n):armix::mixer::ChannelPostFaderTap{},
                     auxLimiterRelease_.load(std::memory_order_acquire));
                if(processed) {
                    if(secondaryPflChannel.value)
                        secondaryPflValid=nativePublisher_.appendSecondaryPfl(
                            *nativeCallback,secondaryPflSlice_,offset,n)&&secondaryPflValid;
                    if(captureProgramme)
                        programme->append(offset,n,generation,sliceRevision);
                    if(completedNativeRevision&&(completedNativeRevision!=sliceRevision||
                       completedMeterCount!=sliceMeterCount))mixedNativeRevisions=true;
                    completedNativeRevision=sliceRevision;completedMeterCount=sliceMeterCount;
                    for(std::size_t ch=0;ch<sliceMeterCount;++ch) {
                        nativeMaxL[ch]=std::max(nativeMaxL[ch],tapsL[ch]);
                        nativeMaxR[ch]=std::max(nativeMaxR[ch],tapsR[ch]);
                    }
                    for(int ch=0;ch<count;++ch) {
                        if(static_cast<std::size_t>(ch)<sliceMeterCount){
                            level.channelPeakL[ch]=tapsL[ch];level.channelPeakR[ch]=tapsR[ch];
                            level.channelPeak[ch]=std::max(tapsL[ch],tapsR[ch]);
                        }
                    }
                    for(int b=0;b<auxCount;++b)
                        if(static_cast<std::size_t>(count+b)<sliceMeterCount)
                            level.auxPeak[b]=std::max(tapsL[count+b],tapsR[count+b]);
                }
            } else {
                processed=snapshot->prepared->process(
                    shifted.data(),inputCount,mainL+offset,mainR+offset,n,
                    &level,externalContext,externalFx,
                    monitorL?monitorL+offset:nullptr,
                    monitorR?monitorR+offset:nullptr,missingMonitor);
            }
            if(!processed) {
                // A failed DSP pass must never leak partially rendered
                // MAIN/MONITOR PCM into an armed physical output.
                // A native publication can briefly contend with a reader.
                // The epoch/pin checks above own sticky topology faults.
                if(!channelIdRender)topologyFault_.store(true,std::memory_order_release);
                renderAudit_.failed(auditPath);
                silence();return true;
            }
            for(int ch=0;ch<count;++ch) {
                perChannelPeaks[ch]=std::max(perChannelPeaks[ch],level.channelPeak[ch]);
                perChannelPeaksL[ch]=std::max(perChannelPeaksL[ch],level.channelPeakL[ch]);
                perChannelPeaksR[ch]=std::max(perChannelPeaksR[ch],level.channelPeakR[ch]);
            }
            for(int b=0;b<auxCount;++b)
                perAuxPeaks[b]=std::max(perAuxPeaks[b],level.auxPeak[b]);
            if(meterOnly){
                if(captureLogicalMain)
                    armix::editor::copyDisarmedLogicalMain(mutedMain_[0].data(),mutedMain_[1].data(),
                        recorderMainPcm_[0].data()+offset,recorderMainPcm_[1].data()+offset,
                        n,masterGain,mainOnlyMuted,masterMono);
                continue;
            }
            const float g=std::clamp(masterGain,0.f,2.f);
            for(int i=0;i<n;++i) {
                float l=mainL[offset+i]*g;
                float r=mainR[offset+i]*g;
                // Both physical buses must prime from SILENCE on global
                // output unmute. MONITOR deliberately has no master gain,
                // but shares the same 256-sample startup de-click ramp.
                float busRamp=1.f;
                if(fadeRemaining_>0) {
                    busRamp=1.f-static_cast<float>(fadeRemaining_-1)/
                                          static_cast<float>(rampFrames);
                    l=fadeFromL_+(l-fadeFromL_)*busRamp;
                    r=fadeFromR_+(r-fadeFromR_)*busRamp;
                    --fadeRemaining_;
                }
                if(captureProgramme)programme->scale(offset+i,busRamp);
                // Mute only MAIN: BUS/EXTERNAL PCM remains live post-FX.
                if(channelIdRender) {
                    const float mainGain=mainOnlyMuteSlew_.next(mainOnlyMuted);
                    l*=mainGain;
                    r*=mainGain;
                }
                // Sample-smoothed, zero-heap dual-mono MASTER output policy.
                masterMonoPolicy_.process(masterMono,l,r);
                mainL[offset+i]=l;
                mainR[offset+i]=r;
                lastOutputL_=l;
                lastOutputR_=r;
                peakL=std::max(peakL,std::abs(l));
                peakR=std::max(peakR,std::abs(r));
                if(monitorL) {
                    const float monitorRamp=legacyMonitorReturnRemaining_>0?
                        1.f-static_cast<float>(--legacyMonitorReturnRemaining_)/
                            armix::dsp::RealtimeSlew64::samples:1.f;
                    const float ml=monitorL[offset+i]*busRamp*monitorRamp;
                    const float mr=monitorR[offset+i]*busRamp*monitorRamp;
                    monitorL[offset+i]=ml;
                    monitorR[offset+i]=mr;
                    monitorPeakL=std::max(monitorPeakL,std::abs(ml));
                    monitorPeakR=std::max(monitorPeakR,std::abs(mr));
                }
            }
            // The single leased graph has completed this slice, including
            // EXTERNAL fade ownership and MAIN gain/mute/mono. No output can
            // be stolen from MAIN/MONITOR, even if their PCM lives in scratch.
            auto shared=dlmsStage_.sharedExternalPins(generation,outputCount,occupied);
            for(int i=0;i<4;++i){const int pin=nativePin(native,i);
                if(pin>=0&&pin<outputCount){
                    occupied.set(static_cast<std::size_t>(pin));
                    shared.reset(static_cast<std::size_t>(pin));
                }
            }
            DlmsStage::Occupied written;
            if(dlmsRender.active()&&epoch()==generation){
                if(captureProgramme&&wasapiExt&&protectedMonitorTicket&&monitorTicketCurrent&&
                   wasapiExt->usesProtectedMonitor(protectedMonitorTicket)&&
                   monitorTicketCurrent(monitorTicketOwner,protectedMonitorTicket)){
                    const auto pcm=programme->renderedSlice(offset,n);
                    wasapiExt->addProtectedMonitor(protectedMonitorTicket,offset,n,pcm[0],pcm[1]);
                }
                std::array<float*,DlmsStage::extraChannels> dest{};
                std::array<const float*,DlmsStage::extraChannels> auxFeed{};
                DlmsStage::LaneStamps stamps{};
                if(wasapiExt)for(unsigned lane=0;lane<dest.size();++lane)if(dlmsAuxiliary[lane]){
                    dest[lane]=dlmsAuxiliary[lane]+offset;
                    auxFeed[lane]=wasapiExt->speakerLaneFeed(lane,offset,n);
                    stamps[lane]=wasapiExt->laneStamp(lane);
                }
                const auto feed=dlmsStage_.authorizedExternalFeed(generation,outputCount,shared);
                written=dlmsRender.process(mainL+offset,mainR+offset,outputSlices.data(),outputCount,n,
                                           occupied&~shared,dest,feed,auxFeed,stamps);
            }
            if(wasapiExt&&wasapiExt->hasSpeakers()){
                std::array<const float*,DlmsStage::extraChannels> processed{};
                for(int lane=0;lane<DlmsStage::extraChannels;++lane)
                    if(outputCount+lane<DlmsStage::maxPins&&written.test(static_cast<std::size_t>(outputCount+lane))&&dlmsAuxiliary[lane])
                        processed[lane]=dlmsAuxiliary[lane]+offset;
                wasapiExt->installSpeakerLanes(offset,n,processed);
            }
            // The borrowed hardware slice held EXT PCM only until DLMS consumed it.
            // Never let it reach the speaker raw if the plan is missing/muted/stale.
            DlmsStage::suppressUnprocessedExternal(outputSlices.data(),outputCount,n,shared,written);
        }
        if(channelIdRender&&(epoch()!=generation||channelIdPcmEpoch_.load(std::memory_order_acquire)!=generation)){
            renderAudit_.failed(auditPath);silence();return true;
        }
        // Capture from the completed logical producer, BEFORE any physical
        // sink copy/ramp/diagnostic override. Meter-only already used private
        // scratch above; do not change hardware authorization to record.
        if(captureLogicalMain&&!mixedNativeRevisions&&epoch()==generation&&
           channelIdPcmEpoch_.load(std::memory_order_acquire)==generation){
            if(!meterOnly){
                std::copy_n(mainL,frames,recorderMainPcm_[0].data());
                std::copy_n(mainR,frames,recorderMainPcm_[1].data());
            }
            *recorderMainTap={recorderMainPcm_[0].data(),recorderMainPcm_[1].data(),generation,frames};
        }
        // All input PCM has been staged/processed by the native graph.
        // Only now silence unselected physical ports; do not clobber an
        // aliased MAIN/MONITOR destination reported twice by a driver.
        if(!channelIdRender || meterOnly)
            for(int c=0;c<outputCount;++c)
                if(outputs[c] && (meterOnly || (outputs[c]!=mainL && outputs[c]!=mainR &&
                   outputs[c]!=monitorL && outputs[c]!=monitorR)))
                    juce::FloatVectorOperations::clear(outputs[c],frames);
        if(missingMain){
            // Do not leave a half-stereo frame from the driver or prev block.
            if(physicalMainL)juce::FloatVectorOperations::clear(physicalMainL,frames);
            if(physicalMainR)juce::FloatVectorOperations::clear(physicalMainR,frames);
        }else if((returningMain||remappingMain)&&!masterMuted){
            // Ramp only the hardware copy. STREAM gets the same unbroken
            // logical MAIN PCM from the callback-local scratch below.
            for(int i=0;i<frames;++i){
                const float gain=physicalMainReturnRemaining_>0?
                    1.f-static_cast<float>(--physicalMainReturnRemaining_)/
                        armix::dsp::RealtimeSlew64::samples:1.f;
                physicalMainL[i]=mainL[i]*gain;
                physicalMainR[i]=mainR[i]*gain;
            }
        }
        monitorPeakL_.store(monitorPeakL,std::memory_order_relaxed);
        monitorPeakR_.store(monitorPeakR,std::memory_order_relaxed);
        peakL_.store(peakL,std::memory_order_relaxed);
        peakR_.store(peakR,std::memory_order_relaxed);
        for(int ch=0;ch<count;++ch) {
            channelPeaks_[ch].store(perChannelPeaks[ch],std::memory_order_relaxed);
            channelPeaksL_[ch].store(perChannelPeaksL[ch],std::memory_order_relaxed);
            channelPeaksR_[ch].store(perChannelPeaksR[ch],std::memory_order_relaxed);
        }
        for(int b=0;b<auxCount;++b)
            auxPeaks_[b].store(perAuxPeaks[b],std::memory_order_relaxed);
        if(channelIdRender) {
            if(!mixedNativeRevisions)
                for(std::size_t ch=0;ch<completedMeterCount;++ch) {
                    nativeMeterPeaksL_[ch].store(nativeMaxL[ch],std::memory_order_relaxed);
                    nativeMeterPeaksR_[ch].store(nativeMaxR[ch],std::memory_order_relaxed);
                }
            if(nativeHardwareObserved_.load(std::memory_order_relaxed)!=native)
                nativeHardwareObserved_.store(native,std::memory_order_release);
            nativeMeterRevision_.store(mixedNativeRevisions?0:completedNativeRevision,std::memory_order_relaxed);
            nativeMeterEpoch_.store(generation,std::memory_order_release);
        } else nativeMeterEpoch_.store(0,std::memory_order_release);
        // Only completed PCM may escape. The tap is callback-local and
        // never survives a rejected render, epoch, or muted meter pass.
        if(internalMain&&!masterMuted&&secondaryMainTap)*secondaryMainTap={{mainL,mainR}};
        if(captureProgramme){
            if(mixedNativeRevisions||!channelIdPhysicalPcmActive())programme->reset();
            else programme->finish(epoch());
        }
        // PFL overrides ONLY the selected MON endpoint. Preserve normal
        // MAIN/EXT and the authored secondary programme, including OFF
        // restoration. The extra copy exists only for an active transition.
        if(secondaryPflBlock){
            const auto base=secondaryUsesProgramme?
                (captureProgramme?programme->pcm():std::array<float*,2>{nullptr,nullptr}):
                std::array<float*,2>{mainL,mainR};
            auto* l=secondaryPflPcm_[0].data();auto* r=secondaryPflPcm_[1].data();
            if(base[0]&&base[1]){
                std::copy_n(base[0],frames,l);std::copy_n(base[1],frames,r);
            }else{std::fill_n(l,frames,0.f);std::fill_n(r,frames,0.f);}
            if(nativePublisher_.finishSecondaryPfl(*nativeCallback,
                secondaryPflValid&&!mixedNativeRevisions,l,r,frames))
                *secondaryPflTap={{l,r}};
        }
        // A preview may only follow a completed live native render of the
        // already-assigned physical MAIN. It never acquires a device or pin.
        if(editorMainReady&&channelIdRender&&!masterMuted&&!splitMain&&!missingMain&&
           !mixedNativeRevisions&&completedNativeRevision&&epoch()==generation)
            *editorMainReady=true;
        if(extGraphComplete)*extGraphComplete=channelIdRender&&completedNativeRevision&&
            !meterOnly&&!mixedNativeRevisions&&epoch()==generation;
        renderAudit_.completed(auditPath);
        return true;
    }

    juce::var status(juce::AudioIODevice* device,
                     const armix::rt::StandbyMeterMailbox::Frame* standby=nullptr) const {
        auto out=std::make_unique<juce::DynamicObject>();
        out->setProperty("active",active());
        out->setProperty("topologyFault",topologyFault_.load(std::memory_order_acquire));
        out->setProperty("monitorOutputUnavailable",monitorOutputUnavailable_.load(std::memory_order_relaxed));
        out->setProperty("mainOutputUnavailable",mainOutputUnavailable_.load(std::memory_order_relaxed));
        out->setProperty("ready",ready());
        out->setProperty("hasAcceptedRoute",hasExplicitRoute());
        const bool nativePcm=channelIdPhysicalPcmActive();
        out->setProperty("nativeChannelIdPcmActive",nativePcm);
        // Exact attempted PCM producers, not an optimistic GUI/admission
        // indicator. Allocations are CONTROL-only in status(), never render().
        const auto evidence=renderAudit_.snapshot();
        auto audit=std::make_unique<juce::DynamicObject>();
        audit->setProperty("nativeStarted",static_cast<juce::int64>(evidence.nativeStarted));
        audit->setProperty("nativeCompleted",static_cast<juce::int64>(evidence.nativeCompleted));
        audit->setProperty("nativeFailed",static_cast<juce::int64>(evidence.nativeFailed));
        audit->setProperty("m4Started",static_cast<juce::int64>(evidence.m4Started));
        audit->setProperty("m4Completed",static_cast<juce::int64>(evidence.m4Completed));
        audit->setProperty("m4Failed",static_cast<juce::int64>(evidence.m4Failed));
        audit->setProperty("overlapDenied",static_cast<juce::int64>(evidence.overlapDenied));
        audit->setProperty("unpatchedSilent",static_cast<juce::int64>(evidence.unpatchedSilent));
        audit->setProperty("mutedNoRender",static_cast<juce::int64>(evidence.mutedNoRender));
        out->setProperty("renderAudit",juce::var(audit.release()));
        // ShowV2 and the legacy M4 route cannot serialize extra ChannelId
        // GROUP/FX RETURN buses. This stays visible even after DSP faults
        // silent so SAVE/RECALL cannot silently discard audible topology.
        out->setProperty("nativeBusStructural",nativeStructureLive_);
        if(nativePcm)out->setProperty("nativeBus",nativeBusStatus());
        else if(hasAuthoredMixerContent()) {
            auto retained=nativeBusStatus(true,standby);
            if(retained.isObject())
                out->setProperty("retainedNativeBus",std::move(retained));
        }
        // This exact original vendor Graph owner is retained by the native
        // accepted snapshot, NOT merely a catalog name or M4 CH1 label.
        // Message-thread diagnostic only; no false universal capabilities.
        out->setProperty("originalCh1GraphLeased",
            nativePcm && nativeAccepted_.fxOwners && nativeAccepted_.graph.ids.inputs[0].value &&
            nativeAccepted_.fxOwners->externalChannel()==
                nativeAccepted_.graph.ids.inputs[0]);
        out->setProperty("epoch",static_cast<juce::int64>(epoch()));
        out->setProperty("dmxDeviceEpoch",juce::String(std::to_string(epoch())));
        out->setProperty("revision",static_cast<juce::int64>(controlRevision()));
        out->setProperty("peakL",peakL_.load(std::memory_order_relaxed));
        out->setProperty("peakR",peakR_.load(std::memory_order_relaxed));
        out->setProperty("monitorPeakL",monitorPeakL_.load(std::memory_order_relaxed));
        out->setProperty("monitorPeakR",monitorPeakR_.load(std::memory_order_relaxed));
        out->setProperty("sendCount",sendCount_.load(std::memory_order_relaxed));
        out->setProperty("fxCount",fxCount_.load(std::memory_order_relaxed));
        out->setProperty("auxCount",auxCountActive_.load(std::memory_order_relaxed));
        out->setProperty("auxSendCount",auxSendCount_.load(std::memory_order_relaxed));
        juce::Array<juce::var> auxNames,auxPeaks;
        for(int b=0;b<auxCount;++b){
            auxNames.add(auxFxNames_[b]);
            auxPeaks.add(auxPeaks_[b].load(std::memory_order_relaxed));
        }
        out->setProperty("auxFxNames",juce::var(auxNames));
        out->setProperty("auxPeaks",juce::var(auxPeaks));
        out->setProperty("fxReused",fxReused_.load(std::memory_order_relaxed));
        // Control-thread snapshot; the existing channelControls property
        // below is the single authoritative atomic-target readback, while
        // acceptedRoute remains the immutable topology of the same revision.
        if(active() && ready())out->setProperty("acceptedRoute",acceptedRoute_);
        // A fresh device starts with a REAL native silent prepared topology.
        // Expose it to the Console so IN can be selected directly, without
        // inventing ten browser channels or an APPLY ROUTING prerequisite.
        if(active() && ready() && !hasExplicitRoute() && sourceTemplate_.isObject())
            out->setProperty("preparedM4Route",sourceTemplate_);
        juce::Array<juce::var> liveFxInstances;
        const auto* prepared=hasExplicitRoute()
            ?publisher_.controlPrepared(epoch(),revision()):nullptr;
        for(int lane=0;lane<fxSlots;++lane) {
            juce::Array<juce::var> slots;
            if(prepared)for(int slot=0;slot<prepared->insertsOn(lane);++slot) {
                auto item=std::make_unique<juce::DynamicObject>();
                item->setProperty("instanceId",prepared->insertInstanceId(lane,slot));
                item->setProperty("catalogId",prepared->insertId(lane,slot));
                item->setProperty("bypassed",prepared->insertBypassed(lane,slot));
                slots.add(juce::var(item.release()));
            }
            liveFxInstances.add(juce::var(slots));
        }
        out->setProperty("fxInstances",juce::var(liveFxInstances));
        juce::Array<juce::var> rackFlags;
        for(int lane=0;lane<fxSlots;++lane)
            rackFlags.add(prepared?prepared->rackBypassed(lane):false);
        out->setProperty("fxRackBypassed",juce::var(rackFlags));
        juce::Array<juce::var> controls,fxNames;
        for(int i=0;i<count;++i) {
            const auto& st=channelEdits_[i];
            auto obj=std::make_unique<juce::DynamicObject>();
            obj->setProperty("db",st.linear>0.f?20.f*std::log10(st.linear):-60.f);
            obj->setProperty("linear",st.linear); // exact, including hard -infinity mute
            obj->setProperty("pan",st.pan*100.f);
            obj->setProperty("mute",st.mute);
            obj->setProperty("solo",st.solo);
            controls.add(juce::var(obj.release()));
            fxNames.add(channelFxNames_[i]);
        }
        out->setProperty("channelControls",juce::var(controls));
        out->setProperty("channelFxNames",juce::var(fxNames));
        juce::Array<juce::var> levels;
        for(const auto& p:channelPeaks_)levels.add(p.load(std::memory_order_relaxed));
        out->setProperty("channelPeaks",juce::var(levels));
        // Native 10-channel source is already post-fader; stereo meters
        // must never duplicate its aggregated max onto both L/R LEDs.
        juce::Array<juce::var> leftLevels,rightLevels;
        for(const auto& p:channelPeaksL_)leftLevels.add(p.load(std::memory_order_relaxed));
        for(const auto& p:channelPeaksR_)rightLevels.add(p.load(std::memory_order_relaxed));
        out->setProperty("channelPeaksL",juce::var(leftLevels));
        out->setProperty("channelPeaksR",juce::var(rightLevels));
        juce::Array<juce::var> ports;
        if(device && registryValid_.load(std::memory_order_acquire)) {
            const auto generation=epoch();
            const int countNow=portCount_.load(std::memory_order_acquire);
            const auto names=device->getInputChannelNames();
            for(int i=0;i<countNow &&
                       i<armix::device::LiveInputPortRegistry::limit;++i){
                const int physical=enabledPorts_[i].load(std::memory_order_relaxed);
                auto p=std::make_unique<juce::DynamicObject>();
                p->setProperty("port",physical);
                p->setProperty("callback",i);
                p->setProperty("label",physical<names.size()
                    ?names[physical]:juce::String("Input ")+juce::String(physical+1));
                ports.add(juce::var(p.release()));
            }
            // Device may restart while a status report is constructed.
            if(epoch()!=generation ||
               !registryValid_.load(std::memory_order_acquire))
                ports.clear();
        }
        out->setProperty("ports",juce::var(ports));
        juce::Array<juce::var> outputPorts;
        if(registryValid_.load(std::memory_order_acquire)) {
            const int outputs=callbackOutputCount_.load(std::memory_order_acquire);
            for(int i=0;i<outputs && i<armix::device::LiveInputPortRegistry::limit;++i)
                outputPorts.add(enabledOutputPorts_[i].load(std::memory_order_relaxed));
        }
        out->setProperty("outputPorts",juce::var(outputPorts));
        juce::Array<juce::var> liveMain,liveMonitor,liveMonitorSends;
        const auto* mainGraph=publisher_.controlPrepared(epoch(),revision());
        const auto addPair=[&](juce::Array<juce::var>& pair,int left,int right) {
            const int n=callbackOutputCount_.load(std::memory_order_acquire);
            if(left<0 || right<0 || left>=n || right>=n)return;
            pair.add(enabledOutputPorts_[left].load(std::memory_order_relaxed));
            pair.add(enabledOutputPorts_[right].load(std::memory_order_relaxed));
        };
        if(nativePcm) {
            const auto& hw=nativeAccepted_.hardware;
            addPair(liveMain,hw.mainL,hw.mainR);
            if(hw.monitorEnabled)addPair(liveMonitor,hw.monitorL,hw.monitorR);
        } else if(mainGraph && ready() && registryValid_.load(std::memory_order_acquire)) {
            addPair(liveMain,mainGraph->mainOutputLeft(),mainGraph->mainOutputRight());
            if(mainGraph->monitorEnabled())
                addPair(liveMonitor,mainGraph->monitorOutputLeft(),mainGraph->monitorOutputRight());
        }
        if(mainGraph && !liveMonitor.isEmpty())
            for(float gain:mainGraph->monitorGains())liveMonitorSends.add(gain);
        out->setProperty("secondaryMainOnly",nativePcm&&nativeAccepted_.hardware.secondaryMain());
        out->setProperty("mainOutputs",juce::var(liveMain));
        out->setProperty("monitorOutputs",juce::var(liveMonitor));
        out->setProperty("busOutputObserved",nativePcm&&nativeBusOutputObserved());
        // Actual outstanding bus mutation, not absence of an AUDIO receipt
        // while MAIN is muted or the graph has no scheduled signal.
        out->setProperty("busPatchPending",nativeBusPatchAwaitingCallback());
        out->setProperty("monitorSends",juce::var(liveMonitorSends));
        juce::Array<juce::var> external;
        std::optional<DlmsStage::Readback> sharedReadback;
        for(const auto& patch:externalOutputAssignments_) {
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("channelId",juce::String(std::to_string(patch.channel.value)));
            row->setProperty("physicalLeft",patch.left);
            row->setProperty("physicalRight",patch.right);
            row->setProperty("leftName",patch.leftName);
            row->setProperty("rightName",patch.rightName);
            row->setProperty("speakerProtected",patch.speakerProtected);
            const auto live=nativePublisher_.externalOutput(
                nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,patch.channel);
            const auto applied=nativePublisher_.appliedExternalOutput(
                nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,patch.channel);
            const bool verified=nativePcm && externalOutputEpoch_==epoch() &&
                live.first>=0 && live.second>=0 &&
                live.first<callbackOutputCount_.load(std::memory_order_acquire) &&
                live.second<callbackOutputCount_.load(std::memory_order_acquire) &&
                enabledOutputPorts_[live.first].load(std::memory_order_relaxed)==patch.left &&
                enabledOutputPorts_[live.second].load(std::memory_order_relaxed)==patch.right;
            bool suspended=false,speakerSilent=false,speakerPending=false;
            if(verified&&patch.speakerProtected){
                if(!sharedReadback)sharedReadback=dlmsStage_.readback(epoch());
                for(int pin:{live.first,live.second})if(dlmsStage_.externalPinProtected(epoch(),pin)){
                    suspended|=!dlmsStage_.externalShareAuthorized(epoch(),pin);
                    const auto state=sharedReadback->status[static_cast<std::size_t>(pin)];
                    speakerSilent|=state==DlmsStage::Status::muted;
                    speakerPending|=state!=DlmsStage::Status::live||sharedReadback->pending;
                }
            }
            const bool silent=verified&&nativePublisher_.externalOutputDormant(
                nativeAccepted_.deviceEpoch,nativeAccepted_.pcmRevision,patch.channel);
            // Label shared EXT as live only after the speaker render accepts it.
            row->setProperty("status",suspended?"NEEDS_REMAP":(silent||speakerSilent)?"ASSIGNED_SILENT":
                verified?(applied==live&&!speakerPending?"LIVE":"PENDING"):"NEEDS_REMAP");
            external.add(juce::var(row.release()));
        }
        out->setProperty("externalOutputs",juce::var(external));
        out->setProperty("note","Native 10CH+4AUX production mixer; unpatched startup is SILENT. Explicit input assignment/ACK required. Hardware FAT unqualified.");
        return juce::var(out.release());
    }
private:
    // Never heap/lock in RT; every prepared graph references this same stable
    // scalar. OFF means bypass all FX, while per-rack/slot states are untouched.
    std::atomic<bool> globalFxBypassed_{false};
    std::vector<armix::session::WaitingAsioInput> waitingAsioInputs_;
    armix::device::LogicalInputRegistry logicalInputs_; // CONTROL only
    armix::device::LogicalOutputRegistry logicalOutputs_; // CONTROL only
    DlmsStage dlmsStage_;
    std::optional<armix::lms::OfflineSpeakerDraft> dlmsDesign_; // same session CONTROL owner, never read on AUDIO
    std::uint64_t dlmsDesignRevision_=1;
    bool logicalOutputPairReserved(const juce::String& playback,int left,int right) const{
        return logicalOutputs_.reservesPair({"ASIO",playback.toStdString()},left,right);
    }
    std::uint64_t logicalInputRevision_=1,logicalOutputRevision_=1;
    std::vector<armix::session::StoredExternalOutput> externalOutputAssignments_;
    std::vector<std::uint64_t> externalOutputVerified_; // per amplifier, CONTROL only
    std::uint64_t externalOutputEpoch_=0; // CONTROL only, never callback state
    // Four 9-bit callback indices (0 means absent), quantum, and a high
    // bit authorizing an intentionally unbound logical MONITOR. One atomic
    // read gives AUDIO a coherent destination/quantum contract.
    std::atomic<std::uint64_t> nativeHardware_{0},nativeHardwareObserved_{0};
    std::uint64_t busPatchEpoch_=0; // CONTROL-only, arm awaits exact callback map
    static constexpr std::uint64_t nativeDormantMonitorBit=std::uint64_t{1}<<63;
    static int nativeFrames(std::uint64_t hardware) noexcept {
        return static_cast<int>((hardware&~nativeDormantMonitorBit)>>36);
    }
    static int nativePin(std::uint64_t hardware,int index) noexcept {
        return static_cast<int>((hardware>>(index*9))&511U)-1;
    }
    static constexpr std::uint64_t privateMonitorKey(std::uint64_t packed) noexcept {
        return packed&~((std::uint64_t{1}<<18)-1); // exclude only MAIN pin identities
    }
    bool privateMonitorObserved() const noexcept {
        return nativeMeterEpoch_.load(std::memory_order_acquire)==epoch()&&
            nativeMeterRevision_.load(std::memory_order_acquire)==nativeAccepted_.pcmRevision&&
            privateMonitorKey(nativeHardwareObserved_.load(std::memory_order_acquire))==
            privateMonitorKey(nativeHardware_.load(std::memory_order_acquire));
    }
    void installNativeHardware(std::uint64_t generation,
            const armix::mixer::VerifiedNativeOutputs& hw,int frames,
            bool keepMonitor=false) noexcept {
        if(!keepMonitor){
            nativePublisher_.revokePfl();
        }
        const auto dormant=nativeAccepted_.graph.ids.monitor.value&&!hw.monitorEnabled&&
            !hw.secondaryMain()?nativeDormantMonitorBit:std::uint64_t{0};
        nativeHardware_.store(dormant | (static_cast<std::uint64_t>(frames)<<36) |
            (static_cast<std::uint64_t>(hw.monitorR+1)<<27) |
            (static_cast<std::uint64_t>(hw.monitorL+1)<<18) |
            (static_cast<std::uint64_t>(hw.mainR+1)<<9) |
             static_cast<std::uint64_t>(hw.mainL+1),std::memory_order_release);
        enabled_.store(true,std::memory_order_release);
        if(!keepMonitor)nativeMeterEpoch_.store(0,std::memory_order_release);
        channelIdPcmEpoch_.store(generation,std::memory_order_release);
        userPatched_.store(true,std::memory_order_release);
    }
    static constexpr int mutedMeterFrames=512;
    std::array<std::array<float,mutedMeterFrames>,2> mutedMain_{},mutedMonitor_{};
    std::array<std::array<float,Block::hardFrameLimit>,2> secondaryMainPcm_{};
    std::array<std::array<float,Block::hardFrameLimit>,2> recorderMainPcm_{}; // primary callback only
    armix::mixer::DynamicPflCapture secondaryPflSlice_{};
    std::array<std::array<float,armix::mixer::DynamicPflCapture::capacity>,2> secondaryPflPcm_{};
    std::atomic<std::uint64_t> programmeWorkspace_{1};
    std::atomic_flag rendering_=ATOMIC_FLAG_INIT; // one AUDIO producer
    armix::rt::ProductionRenderAudit renderAudit_; // per-process, RT-only writers
    Publisher publisher_;
    armix::mixer::DynamicNativeSessionPublisher nativePublisher_{armix::mixer::MainLatencyPolicy::independentChannels};
    armix::mixer::UnifiedLegacyAccepted nativeAccepted_;
    std::atomic<std::uint64_t> channelIdPcmEpoch_{0};
    bool nativeStructureLive_=false; // CONTROL only; never read by callback
    bool nativeControlDirty_=false; // Native edit cannot fall back to stale M4 PCM
    std::atomic<float> auxLimiterRelease_{.000115734f}; // written on verified device preparation, read by AUDIO
    std::atomic<float> monitorPeakL_{0.f},monitorPeakR_{0.f};
    armix::dsp::MasterOutputMonoPolicy masterMonoPolicy_; // audio thread only
    std::array<ChannelEdit,count> channelEdits_{}; // JUCE message thread only
    std::array<juce::String,count> channelFxNames_{}; // status/control thread only
    std::array<juce::String,auxCount> auxFxNames_{}; // dedicated bus FX
    std::array<std::atomic<float>,auxCount> auxPeaks_{};
    std::atomic<int> auxCountActive_{0},auxSendCount_{0};
    juce::var acceptedRoute_; // native ACK only, no UI preview/localStorage truth
    juce::var sourceTemplate_; // last prepared M4 template, including SILENT/NONE startup
    FxSelections acceptedFxSelections_{}; // CONTROL ONLY: original VST3 identity for FX reuse
    // All data shared between JUCE device lifecycle and GUI/control reads
    // are atomic; the callback never enumerates masks or channel names.
    std::array<std::atomic<int>,armix::device::LiveInputPortRegistry::limit> enabledPorts_{};
    std::array<std::atomic<int>,armix::device::LiveInputPortRegistry::limit> enabledOutputPorts_{};
    std::atomic<int> portCount_{0};
    std::atomic<bool> registryValid_{false};
    std::atomic<bool> topologyFault_{false};
    std::atomic<std::uint64_t> deviceEpoch_{0};
    std::atomic<std::uint64_t> publishedEpoch_{0};
    std::atomic<int> reboundQuantum_{Block::hardFrameLimit};
    std::atomic<int> callbackInputCount_{-1};
    std::atomic<int> callbackOutputCount_{-1};
    std::atomic<bool> enabled_{false};
    std::atomic<bool> userPatched_{false}; // RT authorization, not graph readiness
    std::atomic<float> peakL_{0.f},peakR_{0.f};
    std::atomic<int> sendCount_{0};
    std::atomic<int> fxCount_{0};
    std::atomic<int> fxReused_{0};
    std::array<std::atomic<float>,count> channelPeaks_{};
    std::array<std::atomic<float>,count> channelPeaksL_{},channelPeaksR_{};
    // Constant-memory native post-fader meters; capacity affects only
    // telemetry, not how many channels the audio graph can admit.
    static constexpr std::size_t nativeMeterCapacity=128;
    std::array<std::atomic<float>,nativeMeterCapacity> nativeMeterPeaksL_{},nativeMeterPeaksR_{};
    std::atomic<std::uint64_t> nativeMeterEpoch_{0},nativeMeterRevision_{0};
    // Exclusive render-producer state. Bounded fade starts from the exact
    // previously output sample, preventing a topology switch discontinuity.
    static constexpr int rampFrames=256;
    int fadeRemaining_=0;
    int legacyMonitorReturnRemaining_=0;
    int physicalMainReturnRemaining_=0;
    std::atomic<bool> mainOutputUnavailable_{false};
    std::atomic<bool> monitorOutputUnavailable_{false};
    std::uint64_t audioRevision_=0,audioEpoch_=0;
    float fadeFromL_=0.f,fadeFromR_=0.f;
    float lastOutputL_=0.f,lastOutputR_=0.f;
    armix::mixer::MainOnlyMuteSlew mainOnlyMuteSlew_{};
};
