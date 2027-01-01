// SPDX-License-Identifier: AGPL-3.0-only
#if defined(NDEBUG)
#undef NDEBUG
#endif
#include "../src/NativeBuiltInFx.h"
#include "../src/native_mixer/AssistantKaraokeRecipe.h"
#include "../engine/builtin_fx/KeyControlProcessor.h"
#include "../src/NativeFxControlRequest.h"
#include "../src/DeEzzerNativeBridgeContract.h"
#include "../src/EnhancerNativeBridgeContract.h"
#include "../engine/core/LiveChannelFxGraph.h"
#include "../engine/core/RealtimeRenderPermit.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>

// M4: a future native FX must extend the real host registry, not require
// new branches in Main, the route graph, WebView or the JUCE callback.
class FixtureGainFx final : public juce::AudioProcessor {
public:
    inline static int constructed=0; // CONTROL-only fixture
    FixtureGainFx():juce::AudioProcessor(BusesProperties()
        .withInput("Main",juce::AudioChannelSet::stereo(),true)
        .withOutput("Main",juce::AudioChannelSet::stereo(),true)){++constructed;}
    const juce::String getName() const override {return "Fixture Gain";}
    void prepareToPlay(double rate,int frames) override {
        ready_=(rate>=8000. && frames>=32);
    }
    void releaseResources() override {ready_=false;}
    bool isReady() const noexcept {return ready_;}
    bool restoreUnpublishedState(const void* data,int bytes) noexcept {
        if(!data || bytes!=static_cast<int>(sizeof(float)))return false;
        float candidate=0.f;
        std::memcpy(&candidate,data,sizeof(candidate));
        if(!std::isfinite(candidate)||candidate<0.f||candidate>4.f)return false;
        gain_=candidate;
        return true;
    }
    void processBlock(juce::AudioBuffer<float>& pcm,juce::MidiBuffer&) override {
        pcm.applyGain(gain_);
    }
    double getTailLengthSeconds() const override {return 0.;}
    bool acceptsMidi() const override {return false;}
    bool producesMidi() const override {return false;}
    juce::AudioProcessorEditor* createEditor() override {return nullptr;}
    bool hasEditor() const override {return false;}
    int getNumPrograms() override {return 1;}
    int getCurrentProgram() override {return 0;}
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override {return {};}
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& dest) override {
        dest.append(&gain_,sizeof(gain_));
    }
    void setStateInformation(const void* data,int bytes) override {
        restoreUnpublishedState(data,bytes);
    }
private:
    float gain_=1.f;
    bool ready_=false;
};

using Entry=armix::builtin_fx::NativeBuiltInFx;
using armix::builtin_fx::prepareNativeBuiltInFx;
using armix::builtin_fx::validNativeBuiltInFxCatalog;
using armix::builtin_fx::findNativeBuiltInFxIn;

constexpr Entry fixture{
    "armix.test.fixture-gain.v1","Fixture Gain","Test",false,
    8000.,192000.,
    "UNAVAILABLE","DEVICE_CHANGED","FORMAT_REJECTED",
    "PREPARE_REJECTED","PREPARE_EXCEPTION","RESTORE_REJECTED",
    prepareNativeBuiltInFx<FixtureGainFx>
};
constexpr std::array<Entry,1> injected{fixture};
constexpr std::array<Entry,2> duplicate{fixture,fixture};
static_assert(validNativeBuiltInFxCatalog(injected));
static_assert(!validNativeBuiltInFxCatalog(duplicate));
static_assert(validNativeBuiltInFxCatalog(armix::builtin_fx::nativeBuiltInFx));
static_assert(std::is_same_v<Entry::Prepare,std::remove_cv_t<decltype(fixture.prepare)>>);

static void verifySharedNativeFxControlRequest() {
    // Same lease/epoch/revision envelope across all four built-in FX editors.
    auto request=std::make_unique<juce::DynamicObject>();
    request->setProperty("channelId","9007199254740993"); // exact >JS-safe uint64
    request->setProperty("deviceEpoch","12");
    request->setProperty("graphRevision","19");
    request->setProperty("instanceId","g5c-707");
    request->setProperty("slot",3);
    request->setProperty("requestId","comp-1844674407370955161");
    juce::var source(request.release());
    using Target=armix::builtin_fx::NativeFxControlRequest;
    const auto good=Target::parse(source,8);
    assert(good.valid && !good.unbound && good.channel==9007199254740993ULL);
    assert(good.epoch==12 && good.revision==19 && good.slot==3);
    assert(good.sequence("comp-")==1844674407370955161ULL);
    assert(good.sequence("harm-")==0 && good.sequence("throw-")==0);
    auto alter=[](const juce::var& before,const char* name,juce::var value) {
        auto copy=juce::JSON::parse(juce::JSON::toString(before));
        copy.getDynamicObject()->setProperty(name,value);
        return copy;
    };
    assert(!Target::parse(alter(source,"channelId",juce::var(9007199254740993.0)),8).valid);
    assert(!Target::parse(alter(source,"channelId",juce::var("00")),8).valid);
    assert(!Target::parse(alter(source,"deviceEpoch",juce::var("0")),8).valid);
    assert(!Target::parse(alter(source,"graphRevision",juce::var("18446744073709551616")),8).valid);
    assert(!Target::parse(alter(source,"instanceId",juce::var("")),8).valid);
    assert(!Target::parse(alter(source,"instanceId",juce::var(1)),8).valid);
    assert(!Target::parse(alter(source,"slot",juce::var(8)),8).valid);
    assert(!Target::parse(alter(source,"slot",juce::var(-1)),8).valid);
    // A native editor slot is an integer JSON value, not a coercible string,
    // floating-point value, bool or 64-bit guest pointer/index.
    for(const auto& invalid: {juce::var("3"),juce::var(3.5),juce::var(3.0),
                               juce::var(true),juce::var(static_cast<juce::int64>(3))}) {
        const auto bad=Target::parse(alter(source,"slot",invalid),8);
        assert(!bad.valid && bad.slot==-1);
    }
    assert(!Target::parse(source,0).valid);
    assert(!Target::parse(source,-1).valid);
    assert(!Target::parse(alter(source,"requestId",juce::var(12345)),8).valid);
    assert(!Target::parse(alter(source,"requestId",juce::var(true)),8).valid);
    // A foreign/non-string workspace token must never select a logical
    // authority path or silently fall into an installed processor lease.
    for(const auto& invalid: {juce::var(1),juce::var(true),
                               juce::var(2.5),juce::var(juce::Array<juce::var>{})}) {
        const auto bad=Target::parse(alter(source,"workspaceToken",invalid),8);
        assert(!bad.valid && !bad.unbound);
    }
    // Device epoch "0" is intentional when the *separate* saved logical
    // workspace owns the FX. It is NOT a valid LIVE device identity; its
    // mailbox sequence still serves offline EQ/COMP/Harmony/Throw edits.
    auto logicalArgs=alter(source,"deviceEpoch",juce::var("0"));
    logicalArgs.getDynamicObject()->setProperty("workspaceToken","saved-mixer");
    const auto unbound=Target::parse(logicalArgs,8);
    assert(!unbound.valid && unbound.unbound);
    assert(unbound.sequence("comp-")==good.sequence("comp-"));
    // Harmonice's new user-preset command reuses the SAME host target
    // envelope, but must never be interpreted as a realtime DSP mailbox.
    const auto preset=Target::parse(alter(source,"requestId",
        juce::var("hpres-1844674407370955161-7")),8);
    assert(preset.valid && !preset.unbound && preset.sequence("harm-")==0);
    assert(!Target::parse(alter(source,"requestId",juce::var("")),8).valid);
    assert(!Target::parse(alter(source,"requestId",juce::var(juce::String::repeatedString("a",73))),8).valid);
    const auto logical=Target::parse(alter(source,"workspaceToken",juce::var("persisted-mixer")),8);
    assert(logical.valid && logical.unbound && logical.sequence("comp-")==good.sequence("comp-"));
    for(const auto& id:{"eq-1","harm-17","throw-99","comp-0008"}) {
        const auto candidate=Target::parse(alter(source,"requestId",juce::var(id)),8);
        assert(candidate.valid);
        assert(candidate.sequence(juce::String(id).upToFirstOccurrenceOf("-",true,false).toRawUTF8())>0);
    }
    for(const auto& id:{"comp-","comp--1","comp-1x","comp-1.0",
                          "comp-12345678901234567890","comp-0000000000000000000"}) {
        const auto candidate=Target::parse(alter(source,"requestId",juce::var(id)),8);
        assert(candidate.sequence("comp-")==0);
    }
    const auto max19=Target::parse(alter(source,"requestId",
        juce::var("comp-9999999999999999999")),8);
    assert(max19.valid && max19.sequence("comp-")==9999999999999999999ULL);
}

static void verifyFirstSoundGuitarProcessor() {
    // This is the REAL production native registry path, not a fixture
    // or browser mock. The resulting processor is inserted as one FxInstance.
    const auto* guitar=armix::builtin_fx::findNativeBuiltInFx(
        armix::builtin_fx::GuitarRigProcessor::catalogIdentity);
    assert(guitar && guitar->showInPicker);
    assert(juce::String(guitar->category)=="Guitar");
    assert(!guitar->prepare(16000.,128,nullptr,0));
    auto live=guitar->prepare(48000.,128,nullptr,0);
    assert(live && live->getName()=="Guitar FX Rig");
    assert(live->getLatencySamples()==48);
    auto* guitarTyped=dynamic_cast<armix::builtin_fx::GuitarRigProcessor*>(live.get());
    assert(guitarTyped && guitarTyped->isReady());
    juce::MemoryBlock snapshot;
    live->getStateInformation(snapshot);
    assert(snapshot.getSize()==16u+2u*4u+2u*4u*44u); // two durable banks
    auto restored=guitar->prepare(44100.,128,
        snapshot.getData(),static_cast<int>(snapshot.getSize()));
    assert(restored && restored->getLatencySamples()==48);
    auto broken=snapshot;
    // Corrupt active-bank index; the whole restore must fail closed.
    broken[8]=0xff;broken[9]=0xff;broken[10]=0xff;broken[11]=0xff;
    assert(!guitar->prepare(48000.,128,broken.getData(),
        static_cast<int>(broken.getSize())));
    assert(!guitar->prepare(48000.,128,
        snapshot.getData(),static_cast<int>(snapshot.getSize())-1));

    auto badSecondBank=snapshot;
    // v4: 16-byte header + countA + 4*44-byte A + countB.
    // Set Bank B's first block identity to zero, preserving exact length.
    constexpr std::size_t secondBankFirstId=16u+4u+4u*44u+4u;
    for(std::size_t i=0;i<4;++i)badSecondBank[secondBankFirstId+i]=0;
    assert(!guitar->prepare(48000.,128,badSecondBank.getData(),
        static_cast<int>(badSecondBank.getSize())));
    // GRX1 v1 single-program snapshots remain loadable, migrated to both
    // bank slots without changing the approved tone or DSP.
    juce::MemoryBlock legacy;
    juce::MemoryOutputStream legacyWriter(legacy,false);
    legacyWriter.writeInt(static_cast<int>(
        armix::builtin_fx::GuitarRigProcessor::stateMagic));
    legacyWriter.writeInt(1);
    const auto legacyTone=armix::guitarfx::factoryTone(2);
    legacyWriter.writeInt(static_cast<int>(legacyTone.count));
    for(std::size_t i=0;i<legacyTone.count;++i){
        const auto& block=legacyTone.blocks[i];
        legacyWriter.writeInt(static_cast<int>(block.id));
        legacyWriter.writeInt(static_cast<int>(block.module));
        legacyWriter.writeInt(block.enabled?1:0);
        for(const float v:block.values)legacyWriter.writeFloat(v);
    }
    // JUCE MemoryOutputStream reserves spare capacity in MemoryBlock until
    // flush/destruction; getSize() is NOT the encoded payload length yet.
    // This previously failed on MSVC after 91/92 other CTests passed.
    assert(legacyWriter.getDataSize()==12u+4u*44u);
    legacyWriter.flush();
    assert(legacy.getSize()==12u+4u*44u);
    auto legacyRestored=guitar->prepare(48000.,128,
        legacy.getData(),static_cast<int>(legacy.getSize()));
    auto* legacyRig=dynamic_cast<armix::builtin_fx::GuitarRigProcessor*>(
        legacyRestored.get());
    assert(legacyRig && legacyRig->activeBank()==0);
    assert(armix::guitarfx::sameTone(legacyRig->acceptedBankProgram(0),legacyTone));
    assert(armix::guitarfx::sameTone(legacyRig->acceptedBankProgram(1),legacyTone));

    juce::AudioBuffer<float> pcm(2,1024);
    for(int i=0;i<pcm.getNumSamples();++i) {
        const float source=0.12f*std::sin(2.f*3.14159265358979323846f*
                                         330.f*static_cast<float>(i)/48000.f);
        pcm.setSample(0,i,source);
        pcm.setSample(1,i,source);
    }
    juce::MidiBuffer midi;
    live->processBlock(pcm,midi);
    double outputEnergy=0.,difference=0.;
    for(int i=0;i<pcm.getNumSamples();++i){
        const float source=0.12f*std::sin(2.f*3.14159265358979323846f*
                                         330.f*static_cast<float>(i)/48000.f);
        const float result=pcm.getSample(0,i);
        assert(std::isfinite(result));
        assert(std::fabs(result-pcm.getSample(1,i))<0.00001f);
        outputEnergy+=static_cast<double>(result)*result;
        difference+=std::fabs(result-source);
    }
    assert(outputEnergy>0.00001 && difference>0.01);
    assert(guitarTyped->observedBlockSerial()==1);
    assert(guitarTyped->observedOutputPeak()>0.f);
    assert(guitarTyped->hasEditor()); // same generic routed editor host
    // Active and fully bypassed rack paths share an authenticated mailbox.
    // No PCM processing is necessary to acknowledge edits at full bypass:
    // the existing FxInstance fast path calls consumeRealtimeEdits().
    auto bypassed=guitar->prepare(48000.,128,nullptr,0);
    auto* bypassRig=dynamic_cast<armix::builtin_fx::GuitarRigProcessor*>(
        bypassed.get());
    assert(bypassRig && bypassRig->observedBlockSerial()==0);
    auto bypassTone=armix::guitarfx::factoryTone(1);
    assert(bypassRig->queueProgram(bypassTone,99,0));
    assert(!bypassRig->stateSnapshotQuiescent());
    bypassRig->consumeRealtimeEdits(); // same callback hook as host bypass
    assert(bypassRig->stateSnapshotQuiescent());
    assert(bypassRig->lastCompletion().requestId==99);
    assert(armix::guitarfx::sameTone(bypassRig->acceptedProgram(),bypassTone));
    assert(bypassRig->observedBlockSerial()==0); // no fake wet PCM claim
    // A second adjustment while fully bypassed must ACK on the next native
    // host callback, even though processBlock is not invoked at all.
    bypassRig->onRealtimeBypass(true,true);
    auto secondBypassTone=armix::guitarfx::factoryTone(3);
    assert(bypassRig->queueProgram(secondBypassTone,100,1));
    bypassRig->consumeRealtimeEdits();
    assert(bypassRig->stateSnapshotQuiescent());
    assert(bypassRig->activeBank()==1);
    assert(bypassRig->pendingProgramChanges()==0);
    assert(bypassRig->observedBlockSerial()==0);
    assert(armix::guitarfx::sameTone(
        bypassRig->acceptedBankProgram(0),bypassTone));
    assert(armix::guitarfx::sameTone(
        bypassRig->acceptedBankProgram(1),secondBypassTone));
    // More severe: wet output starts transitioning, then the host becomes
    // fully bypassed before all 128 crossfade samples have been rendered.
    // Its next tone MUST NOT wait forever for skipped wet samples.
    auto partiallyWet=guitar->prepare(48000.,128,nullptr,0);
    auto* partiallyWetRig=dynamic_cast<
        armix::builtin_fx::GuitarRigProcessor*>(partiallyWet.get());
    assert(partiallyWetRig);
    juce::AudioBuffer<float> tiny(2,32);
    tiny.clear();
    juce::MidiBuffer tinyMidi;
    assert(partiallyWetRig->queueProgram(bypassTone,1,0));
    partiallyWet->processBlock(tiny,tinyMidi); // 96 samples of fade remain
    assert(partiallyWetRig->stateSnapshotQuiescent());
    partiallyWetRig->onRealtimeBypass(true,true);
    assert(partiallyWetRig->queueProgram(secondBypassTone,2,1));
    partiallyWetRig->consumeRealtimeEdits();
    assert(partiallyWetRig->stateSnapshotQuiescent());
    assert(partiallyWetRig->activeBank()==1);
    assert(partiallyWetRig->lastCompletion().requestId==2);
    // Wet reactivation never resurrects an old transition or fake meter.
    partiallyWetRig->onRealtimeBypass(false,false);
    tiny.clear();
    partiallyWet->processBlock(tiny,tinyMidi);
    assert(partiallyWetRig->pendingProgramChanges()==0);
    // Cabinet impulse history must not leak after the 128-frame host
    // rack-bypass envelope reaches fully dry. No old note on wet return.
    auto noTail=guitar->prepare(48000.,128,nullptr,0);
    auto* noTailRig=dynamic_cast<
        armix::builtin_fx::GuitarRigProcessor*>(noTail.get());
    assert(noTailRig);
    tiny.clear();
    tiny.setSample(0,0,0.6f);
    tiny.setSample(1,0,0.6f);
    noTail->processBlock(tiny,tinyMidi); // populate FIR's 32-sample history
    noTailRig->onRealtimeBypass(true,true);
    noTailRig->onRealtimeBypass(false,false);
    tiny.clear();
    noTail->processBlock(tiny,tinyMidi);
    for(int i=0;i<tiny.getNumSamples();++i){
        assert(tiny.getSample(0,i)==0.f);
        assert(tiny.getSample(1,i)==0.f);
    }
    auto edit=guitarTyped->acceptedProgram();
    edit.blocks[2].values[0]=0.78f;
    edit.blocks[1].enabled=true;
    edit.blocks[1].values[0]=0.64f;
    assert(guitarTyped->queueProgram(edit,101));
    // A queued GUI intent is NOT durable/accepted until audio callback ACK.
    assert(guitarTyped->acceptedProgram().blocks[2].values[0]!=0.78f);
    assert(!guitarTyped->stateSnapshotQuiescent());
    assert(guitarTyped->pendingProgramChanges()==1);
    pcm.clear();
    pcm.setSample(0,0,0.15f);
    pcm.setSample(1,0,0.15f);
    live->processBlock(pcm,midi); // LIVE block drains edit and crossfades
    assert(guitarTyped->stateSnapshotQuiescent());
    assert(guitarTyped->pendingProgramChanges()==0);
    assert(guitarTyped->acceptedProgram().blocks[2].values[0]==0.78f);
    assert(guitarTyped->lastCompletion().requestId==101);
    assert(guitarTyped->lastCompletion().applied);
    juce::MemoryBlock acceptedBytes;
    live->getStateInformation(acceptedBytes);
    auto acceptedRestore=guitar->prepare(96000.,128,
        acceptedBytes.getData(),static_cast<int>(acceptedBytes.getSize()));
    assert(acceptedRestore);
    auto* acceptedGuitar=dynamic_cast<
        armix::builtin_fx::GuitarRigProcessor*>(acceptedRestore.get());
    assert(acceptedGuitar && acceptedGuitar->acceptedProgram().blocks[2].values[0]==0.78f);
    edit.blocks[2].id=0;
    assert(!guitarTyped->queueProgram(edit,102)); // invalid ID -> no graph edit
    edit=guitarTyped->acceptedProgram();
    edit.blocks[2].values[0]=0.49f;
    assert(guitarTyped->queueProgram(edit,103));
    assert(guitarTyped->pendingProgramChanges()==1);
    // Device rate changes cancel stale prepared packets and preserve last
    // applied program; a 48kHz FIR must never be applied to a 44.1k graph.
    live->prepareToPlay(44100.,128);
    assert(guitarTyped->stateSnapshotQuiescent());
    assert(guitarTyped->lastCompletion().requestId==103);
    assert(!guitarTyped->lastCompletion().applied);
    assert(guitarTyped->pendingProgramChanges()==0);
    assert(guitarTyped->acceptedProgram().blocks[2].values[0]==0.78f);
    assert(guitarTyped->getLatencySamples()==48);

    // Two accepted live edits must never interrupt a 128-frame crossfade:
    // a second intent waits in the queue until the first transition ends.
    auto first=guitarTyped->acceptedProgram();
    first.blocks[2].values[0]=0.33f;
    auto second=first;
    second.blocks[2].values[0]=0.62f;
    assert(guitarTyped->queueProgram(first,105));
    juce::AudioBuffer<float> shortBlock(2,32);
    shortBlock.clear();
    shortBlock.setSample(0,0,0.25f);
    shortBlock.setSample(1,0,0.25f);
    live->processBlock(shortBlock,midi); // first intent becomes audio-owned
    assert(guitarTyped->queueProgram(second,106));
    assert(guitarTyped->pendingProgramChanges()==2);
    // Save must be blocked while the second edit waits and the first ACK
    // has not yet been consumed on CONTROL.
    assert(!guitarTyped->stateSnapshotQuiescent());
    for(int block=0;block<3;++block){
        shortBlock.clear();
        live->processBlock(shortBlock,midi);
    }
    assert(guitarTyped->pendingProgramChanges()==1);
    assert(!guitarTyped->stateSnapshotQuiescent());
    shortBlock.clear();
    live->processBlock(shortBlock,midi); // now the next block starts second fade
    assert(guitarTyped->stateSnapshotQuiescent());
    assert(guitarTyped->pendingProgramChanges()==0);
    assert(guitarTyped->lastCompletion().requestId==106);
    assert(guitarTyped->acceptedProgram().blocks[2].values[0]==0.62f);
    // Helix-style live A/B comparison is not a second processor/FX slot.
    // Bank A retains the accepted 0.62 tone. Applying B changes only its
    // own bank and persists both choices through the exact same .smix blob.
    auto alternate=armix::guitarfx::factoryTone(3);
    assert(guitarTyped->queueProgram(alternate,107,1));
    for(int block=0;block<8 && guitarTyped->pendingProgramChanges();++block){
        shortBlock.clear();
        live->processBlock(shortBlock,midi); // previous fade then Bank B
    }
    assert(guitarTyped->stateSnapshotQuiescent());
    assert(guitarTyped->lastCompletion().requestId==107);
    assert(guitarTyped->lastCompletion().bank==1);
    assert(guitarTyped->activeBank()==1);
    assert(guitarTyped->acceptedBankProgram(0).blocks[2].values[0]==0.62f);
    assert(armix::guitarfx::sameTone(
        guitarTyped->acceptedBankProgram(1),alternate));
    assert(!guitarTyped->queueProgram(alternate,108,3)); // invalid bank
    juce::MemoryBlock banksSaved;
    live->getStateInformation(banksSaved);
    auto twoBanks=guitar->prepare(48000.,128,
        banksSaved.getData(),static_cast<int>(banksSaved.getSize()));
    auto* twoBankRig=dynamic_cast<armix::builtin_fx::GuitarRigProcessor*>(
        twoBanks.get());
    assert(twoBankRig && twoBankRig->activeBank()==1);
    assert(twoBankRig->acceptedBankProgram(0).blocks[2].values[0]==0.62f);
    assert(armix::guitarfx::sameTone(
        twoBankRig->acceptedBankProgram(1),alternate));
    // State captured before publication is a reliable round-trip.
    juce::MemoryBlock roundtrip;
    restored->getStateInformation(roundtrip);
    assert(roundtrip==snapshot);
    guitarTyped->sealForRealtime();
    assert(!guitarTyped->restoreUnpublishedState(snapshot.getData(),
        static_cast<int>(snapshot.getSize())));
}


static void verifyGraphicEq31Processor() {
    const auto* descriptor=armix::builtin_fx::findNativeBuiltInFx(
        armix::builtin_fx::GraphicEq31Processor::catalogIdentity);
    assert(descriptor && descriptor->showInPicker);
    assert(juce::String(descriptor->name)=="Graphic EQ 31");
    auto processor=descriptor->prepare(48000.,128,nullptr,0);
    assert(processor && processor->getLatencySamples()==0);
    auto* geq=dynamic_cast<armix::builtin_fx::GraphicEq31Processor*>(processor.get());
    assert(geq && geq->isReady());
    geq->setBandFromUi(17,6.f);
    assert(geq->parameters().getParameter("levelDb")!=nullptr);
    assert(geq->parameters().getParameter("inputDb")==nullptr);
    assert(geq->parameters().getParameter("outputDb")==nullptr);
    juce::MemoryBlock state;
    processor->getStateInformation(state);
    assert(state.getSize()==8u+32u*4u); // GEQ1 v4, 31 bands + explicit level

    // Historic v1/v2 trims are validated and discarded, and old band-only
    // v3 always restores Output Level at 0 dB. v4 has a genuine level value.
    auto makeLegacy=[&](int version) {
        juce::MemoryBlock legacy;
        juce::MemoryOutputStream out(legacy,false);
        out.writeInt(armix::builtin_fx::GraphicEq31Processor::stateMagic);
        out.writeInt(version);
        out.write(static_cast<const char*>(state.getData())+8,31u*4u);
        if(version==1||version==2)out.writeFloat(6.5f); // old input
        if(version==1)out.writeFloat(9.5f); // old output
        out.flush();
        return legacy;
    };
    for(const int version:{1,2,3}) {
        auto legacy=makeLegacy(version);
        assert(legacy.getSize()==8u+31u*4u+
               (version==1?8u:version==2?4u:0u));
        auto migrated=descriptor->prepare(48000.,128,
            legacy.getData(),static_cast<int>(legacy.getSize()));
        assert(migrated);
        auto* old=dynamic_cast<armix::builtin_fx::GraphicEq31Processor*>(
            migrated.get());
        assert(old&&old->acceptedLevelDb()==0.f);
        juce::MemoryBlock converted;
        migrated->getStateInformation(converted);
        assert(converted==state);
        if(version==3)continue;
        auto badLegacy=legacy;
        const float invalid=std::numeric_limits<float>::quiet_NaN();
        std::memcpy(static_cast<char*>(badLegacy.getData())+8+31*4,
            &invalid,sizeof(invalid));
        assert(!descriptor->prepare(48000.,128,badLegacy.getData(),
            static_cast<int>(badLegacy.getSize())));
        if(version==1) {
            auto badOutput=legacy;
            std::memcpy(static_cast<char*>(badOutput.getData())+8+32*4,
                &invalid,sizeof(invalid));
            assert(!descriptor->prepare(48000.,128,badOutput.getData(),
                static_cast<int>(badOutput.getSize())));
        }
    }
    geq->setLevelFromUi(-9.f);
    assert(geq->acceptedLevelDb()==-9.f);
    juce::MemoryBlock adjusted;
    geq->getStateInformation(adjusted);
    auto restored=descriptor->prepare(44100.,256,
        adjusted.getData(),static_cast<int>(adjusted.getSize()));
    auto* restoredGeq=dynamic_cast<armix::builtin_fx::GraphicEq31Processor*>(
        restored.get());
    assert(restoredGeq&&std::abs(restoredGeq->acceptedLevelDb()+9.f)<.06f);
    juce::MemoryBlock roundtrip;
    restored->getStateInformation(roundtrip);
    assert(roundtrip==adjusted);

    // Reject malformed v4 level before mutating any of the 31 bands.
    for(float invalid:{-24.1f,6.1f,
                       std::numeric_limits<float>::quiet_NaN()}) {
        auto bad=adjusted;
        std::memcpy(static_cast<char*>(bad.getData())+8+31*4,
                    &invalid,sizeof(invalid));
        assert(!descriptor->prepare(48000.,128,bad.getData(),
            static_cast<int>(bad.getSize())));
    }

    // Actual PCM test: -6 dB Output Level attenuates by ~0.5 after a
    // 15ms smoothing ramp, without a new graph or latency.
    auto unity=descriptor->prepare(48000.,2048,nullptr,0);
    auto lower=descriptor->prepare(48000.,2048,nullptr,0);
    auto* atten=dynamic_cast<armix::builtin_fx::GraphicEq31Processor*>(lower.get());
    assert(atten&&atten->getLatencySamples()==0);
    atten->setLevelFromUi(-6.f);
    juce::AudioBuffer<float> a(2,2048),b(2,2048);
    for(int n=0;n<2048;++n) {
        const auto sample=.08f*std::sin(
            2.f*3.14159265358979323846f*440.f*static_cast<float>(n)/48000.f);
        for(int ch=0;ch<2;++ch) {
            a.setSample(ch,n,sample);b.setSample(ch,n,sample);
        }
    }
    juce::MidiBuffer midi;
    unity->processBlock(a,midi);
    lower->processBlock(b,midi);
    double numerator=0.,denominator=0.;
    for(int n=1550;n<2048;++n) {
        const auto v=a.getSample(0,n),o=b.getSample(0,n);
        assert(std::isfinite(v)&&std::isfinite(o));
        denominator+=std::abs(v);numerator+=std::abs(o);
    }
    assert(denominator>.01);
    const auto ratio=numerator/denominator;
    assert(ratio>.47&&ratio<.54);

    auto malformed=adjusted;
    malformed[0]=0;
    assert(!descriptor->prepare(48000.,128,malformed.getData(),
        static_cast<int>(malformed.getSize())));
    assert(!descriptor->prepare(48000.,128,adjusted.getData(),
        static_cast<int>(adjusted.getSize()-1)));
    geq->sealForRealtime();
    assert(!geq->restoreUnpublishedState(adjusted.getData(),
        static_cast<int>(adjusted.getSize())));
}

static void verifyEnhancerNativeInsert() {
    using namespace armix::builtin_fx;
    const auto* d=findNativeBuiltInFx(EnhancerProcessor::catalogIdentity);
    const auto* v2=findNativeBuiltInFx(EnhancerV2Processor::catalogIdentity);
    assert(d&&d->showInPicker&&v2&&v2->showInPicker&&d!=v2);
    assert(std::string_view(d->name)=="Enhancer"&&std::string_view(v2->name)=="Enhancer V2");
    auto newer=v2->prepare(48000.,128,nullptr,0);
    assert(newer&&dynamic_cast<EnhancerV2Processor*>(newer.get())&&newer->getLatencySamples()==0);
    // A missing legacy ID must not claim a later durable owner's token.
    using Lease=armix::mixer::LiveChannelFxGraph::FxInstance;
    const auto durable="g5c-"+juce::String(static_cast<juce::int64>(Lease::nextId.load()));
    Lease::reserveRestoredInstanceId(durable);
    Lease legacy(d->prepare(48000.,128,nullptr,0),d->id,d->name,128);
    Lease restored(d->prepare(48000.,128,nullptr,0),d->id,d->name,128,durable);
    assert(legacy.instanceId!=restored.instanceId&&restored.instanceId==durable);
    assert(!d->prepare(32000.,128,nullptr,0));
    assert(!d->prepare(48000.,15,nullptr,0));
    for(double rate:{44100.,48000.,96000.,192000.}){
        auto processor=d->prepare(rate,128,nullptr,0);
        assert(processor&&processor->getLatencySamples()==0);
        auto* typed=dynamic_cast<EnhancerProcessor*>(processor.get());assert(typed&&typed->isReady());
        armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(processor),d->id,d->name,128);
        assert(fx.nativeControl&&fx.continuousBypassProcessing&&fx.supportsLiveStateSnapshot());
        enhancer::LegacyCore reference;assert(reference.prepare(rate,2));
        std::array<float,128> l{},r{},a{},b{};
        for(int j=0;j<128;++j){l[j]=.15f*std::sin(float(j)*.12f);r[j]=-.1f*std::cos(float(j)*.14f);}
        a=l;b=r;typed->requestObservation();assert(reference.process(a.data(),b.data(),a.size()));
        fx.render(l.data(),r.data(),128);assert(l==a&&r==b);
        enhancer::Insert::Observation o;assert(typed->pollObservation(o)&&o.peakL>0&&!o.bypassed);
        auto cmd=std::make_unique<juce::DynamicObject>();
        cmd->setProperty("instance",enhancer::bridge::decimal(typed->instance()));
        cmd->setProperty("epoch",enhancer::bridge::decimal(typed->epoch()));
        cmd->setProperty("baseRevision","0");
        cmd->setProperty("params",enhancer::bridge::encode(enhancer::Parameters::neutral()));
        const juce::var packet(cmd.release());
        enhancer::Control::Command parsed{};
        assert(enhancer::bridge::decodeCommand(juce::JSON::parse(juce::JSON::toString(packet)),*typed,parsed));
        packet.getDynamicObject()->setProperty("baseRevision","18446744073709551616");
        assert(!enhancer::bridge::decodeCommand(packet,*typed,parsed));
        assert(typed->queue(parsed));
        juce::MemoryBlock state;assert(!fx.captureLiveState(state));
        fx.bypassFade.prepare(true,rate,0);fx.bypassRequested.store(true,std::memory_order_relaxed);
        l.fill(.2f);r.fill(-.2f);a=l;b=r;typed->requestObservation();fx.render(l.data(),r.data(),128);
        assert(l==a&&r==b&&typed->pollObservation(o)&&o.bypassed&&o.peakL==0);
        assert(!fx.captureLiveState(state));
        enhancer::Control::Ack ack;assert(typed->pollAck(ack)&&ack.applied&&!typed->pollAck(ack));
        assert(fx.captureLiveState(state)&&state.getSize()==32);
        auto restored=d->prepare(rate,128,state.getData(),static_cast<int>(state.getSize()));assert(restored);
        juce::MemoryBlock rt;restored->getStateInformation(rt);assert(rt==state);
        assert(!typed->restoreUnpublishedState(state.getData(),static_cast<int>(state.getSize())));
    }
}

static void verifyDeEzzerNativeInsert() {
    using namespace armix::builtin_fx;
    using namespace armix::builtin_fx::de_ezzer;
    const auto* descriptor=findNativeBuiltInFx(DeEzzerProcessor::catalogIdentity);
    assert(descriptor&&descriptor->showInPicker);
    assert(!descriptor->prepare(32000.,128,nullptr,0));
    assert(!descriptor->prepare(192000.,128,nullptr,0));
    assert(!descriptor->prepare(48000.,4097,nullptr,0));
    for(double rate:{44100.,48000.,88200.,96000.}) {
        auto processor=descriptor->prepare(rate,128,nullptr,0);
        assert(processor&&processor->getLatencySamples()==0&&processor->getSampleRate()==rate);
        auto* typed=dynamic_cast<DeEzzerProcessor*>(processor.get());
        assert(typed&&typed->isReady());
        armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(processor),
            descriptor->id,descriptor->name,128);
        assert(fx.nativeControl&&fx.continuousBypassProcessing);
        Core reference;assert(reference.prepare(rate,2));
        std::array<float,128> l{},r{},a{},b{};
        for(int block=0;block<80;++block) {
            for(int j=0;j<128;++j) {
                const double t=(block*128+j)/rate;
                l[j]=static_cast<float>(.12*std::sin(2*std::numbers::pi*800*t)+.25*std::sin(2*std::numbers::pi*7200*t));
                r[j]=-l[j];
            }
            a=l;b=r;reference.process(a.data(),b.data(),128);
            fx.render(l.data(),r.data(),128);
            assert(l==a&&r==b);
        }
        const auto initial=typed->readback();
        assert(initial.frames>0&&initial.id.instance!=0);
        Settings settings=initial.settings;settings.amount=.25f;settings.shape=Shape::Focused;
        auto obj=std::make_unique<juce::DynamicObject>();
        obj->setProperty("id",bridge::encode(initial.id));
        obj->setProperty("sequence","9007199254740993");
        obj->setProperty("settings",bridge::encode(settings));
        obj->setProperty("audition","Normal");
        const juce::var packet(obj.release());
        Command command;
        assert(bridge::decode(juce::JSON::parse(juce::JSON::toString(packet)),command));
        assert(command.sequence==9007199254740993ULL&&command.id==initial.id);
        packet.getDynamicObject()->setProperty("audition","Delta");
        Command invalid;assert(!bridge::decode(packet,invalid));
        packet.getDynamicObject()->setProperty("audition","Normal");
        packet.getDynamicObject()->setProperty("sequence","18446744073709551616");
        assert(!bridge::decode(packet,invalid));
        assert(typed->queue(command));
        juce::MemoryBlock captured;
        assert(!fx.tryCaptureState(captured)); // pending command blocks Show capture
        assert(!fx.captureLiveState(captured));
        fx.bypassFade.prepare(true,rate,0);
        fx.bypassRequested.store(true,std::memory_order_relaxed);
        l.fill(.125f);r.fill(-.125f);a=l;b=r;
        fx.render(l.data(),r.data(),128);
        assert(l==a&&r==b); // audience dry even with continuous detector processing
        assert(!fx.tryCaptureState(captured)); // pending ACK still blocks capture
        assert(!fx.captureLiveState(captured));
        Ack ack;assert(typed->pollAck(ack)&&ack.code==AckCode::Applied&&ack.sequence==command.sequence);
        assert(!typed->pollAck(ack)); // bypass hook and processBlock never double-consume
        assert(fx.tryCaptureState(captured)&&captured.getSize()==StateCodec::Bytes{}.size());
        {armix::rt::RealtimeRenderPermit held(fx.processing);assert(held);
         juce::MemoryBlock live;assert(fx.captureLiveState(live)&&live==captured);}
        auto restored=descriptor->prepare(rate,128,captured.getData(),static_cast<int>(captured.getSize()));
        assert(restored);
        juce::MemoryBlock roundtrip;restored->getStateInformation(roundtrip);
        assert(captured==roundtrip);
        assert(!typed->restoreUnpublishedState(captured.getData(),static_cast<int>(captured.getSize())));
    }
}

static void verifyVocalDelayNativeInsert() {
    namespace vd=armix::builtin_fx::vocal_delay;
    using armix::builtin_fx::findNativeBuiltInFx;
    const auto* descriptor=findNativeBuiltInFx(vd::JuceVocalDelayProcessor::catalogIdentity);
    const auto* legacy=findNativeBuiltInFx(armix::builtin_fx::VocalThrowProcessor::catalogIdentity);
    assert(descriptor&&descriptor->showInPicker&&legacy&&legacy->showInPicker);
    assert(!descriptor->prepare(384000.,128,nullptr,0));
    assert(!descriptor->prepare(48000.,15,nullptr,0));
    vd::State old{};old.kind=vd::State::Kind::legacyThrow;
    vd::StateCodec::Bytes oldBytes{};assert(vd::StateCodec::encode(old,oldBytes));
    assert(legacy->prepare(48000.,128,oldBytes.data(),48));
    assert(!descriptor->prepare(48000.,128,oldBytes.data(),48));
    vd::State state{};auto& p=state.continuous;p.timeMs=20;p.feedback=0;
    p.echo=.5f;p.duck=0;p.highPassHz=p.lowPassHz=0;
    vd::StateCodec::Bytes bytes{};assert(vd::StateCodec::encode(state,bytes));
    assert(!legacy->prepare(48000.,128,bytes.data(),48));
    auto processor=descriptor->prepare(48000.,128,bytes.data(),48);
    auto* typed=dynamic_cast<vd::JuceVocalDelayProcessor*>(processor.get());
    assert(typed&&typed->isReady()&&typed->getSampleRate()==48000.&&typed->isDetached());
    armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(processor),descriptor->id,descriptor->name,128);
    assert(fx.nativeControl&&!typed->isDetached()&&fx.latencySamples==0);
    juce::MemoryBlock captured;assert(fx.tryCaptureState(captured)&&captured.getSize()==48);
    std::array<float,128> l{},r{};float echo=0;
    for(int block=0;block<9;++block){
        l.fill(0);r.fill(0);if(block==0)l[0]=r[0]=.8f;
        fx.render(l.data(),r.data(),128);
        if(block==0)assert(l[0]==.8f&&r[0]==.8f);
        if(block==7)echo=l[64];
    }
    assert(std::abs(echo-.4f)<1.e-6f);
    assert(typed->beginSingerEditor());auto next=typed->singerDisplay();next.echo=.33f;
    assert(typed->offerSinger(next));typed->serviceSingerControl();
    assert(!fx.tryCaptureState(captured));
    // Project persistence is validated authored intent, not a false DSP ACK.
    juce::MemoryBlock project;
    {armix::rt::RealtimeRenderPermit held(fx.processing);assert(held);
     assert(fx.captureLiveSessionState(project)&&project.getSize()==48);}
    vd::State projectSettings{};
    assert(vd::StateCodec::decode(project.getData(),project.getSize(),projectSettings)&&projectSettings.continuous.echo==next.echo);
    assert(descriptor->prepare(48000.,128,project.getData(),48));
    assert(!fx.tryCaptureState(captured));
    fx.bypassFade.prepare(true,48000.,0);fx.bypassRequested.store(true);
    l.fill(.1f);r.fill(-.1f);fx.render(l.data(),r.data(),128);
    assert(l[0]==.1f&&r[0]==-.1f&&!fx.tryCaptureState(captured));
    typed->serviceSingerControl();typed->endSingerEditor();
    assert(fx.tryCaptureState(captured)&&captured.getSize()==48);
    {armix::rt::RealtimeRenderPermit held(fx.processing);assert(held);
     juce::MemoryBlock live;assert(fx.captureLiveState(live)&&live==captured);}
    auto detached=descriptor->prepare(48000.,128,captured.getData(),48);
    auto* editorOwner=dynamic_cast<vd::JuceVocalDelayProcessor*>(detached.get());
    assert(editorOwner&&editorOwner->isDetached()&&editorOwner->beginSingerEditor());
    auto offline=editorOwner->singerDisplay();offline.echo=.21f;
    assert(editorOwner->offerSinger(offline)&&!editorOwner->singerPending());
    editorOwner->endSingerEditor();juce::MemoryBlock offlineBytes;
    detached->getStateInformation(offlineBytes);vd::State restored{};
    assert(vd::StateCodec::decode(offlineBytes.getData(),offlineBytes.getSize(),restored)&&restored.continuous.echo==.21f);
}

static void verifyAutoDuckerProcessor() {
    using D=armix::builtin_fx::AutoDuckerProcessor;
    const auto* fx=armix::builtin_fx::findNativeBuiltInFx(D::catalogIdentity);
    assert(fx&&juce::String(fx->name)=="Auto Ducker"&&fx->showInPicker);
    auto p=fx->prepare(48000.,128,nullptr,0);
    auto* d=dynamic_cast<D*>(p.get());assert(d&&d->getLatencySamples()==0);
    D::Settings s{};s.sources[0]=7;s.sources[1]=9007199254740993ULL;s.count=2;
    assert(d->setUnpublishedSettings(s));
    juce::MemoryBlock bytes;d->getStateInformation(bytes);
    auto restored=fx->prepare(48000.,128,bytes.getData(),static_cast<int>(bytes.getSize()));
    auto* other=dynamic_cast<D*>(restored.get());assert(other);
    assert(other->acceptedSettings().sources==s.sources&&other->acceptedSettings().count==2);
    juce::MemoryBlock again;other->getStateInformation(again);assert(again==bytes);
    assert(!fx->prepare(48000.,128,bytes.getData(),static_cast<int>(bytes.getSize()-1)));
    auto invalid=s;invalid.sources[1]=7;assert(!other->setUnpublishedSettings(invalid));
    juce::MemoryBlock v1;
    {juce::MemoryOutputStream old(v1,false);
     old.writeInt(0x41445543);old.writeInt(1);old.writeInt64(19);
     for(float v:{-34.f,12.f,18.f,220.f,480.f,5.f,120.f,5000.f})old.writeFloat(v);}
    auto migrated=fx->prepare(48000.,128,v1.getData(),static_cast<int>(v1.getSize()));
    auto* legacy=dynamic_cast<D*>(migrated.get());
    assert(legacy&&legacy->acceptedSettings().count==1&&legacy->acceptedSettings().sources[0]==19);
    other->sealForRealtime();assert(!other->setUnpublishedSettings(s));
    auto newRoute=s;newRoute.sources[0]=8;assert(!other->queueSettings(newRoute,9));
    auto tweak=s;tweak.dynamics.depthDb=6;assert(other->queueSettings(tweak,10));
    std::array<float,128> key{};key.fill(.1f);
    std::array<armix::mixer::AutoDuckerKeyEntry,1> entries{{{7,0,{key.data(),nullptr}}}};
    juce::AudioBuffer<float> pcm(2,128);pcm.clear();juce::MidiBuffer midi;
    {armix::mixer::AutoDuckerKeyScope scope({},99,128,entries);other->processBlock(pcm,midi);}
    D::Completion ack{};assert(other->pollCompletion(ack)&&ack.applied&&ack.requestId==10);
    assert(other->acceptedSettings().dynamics.depthDb==6.f&&other->observedKeyValid());
    D::Meter meter{};assert(other->readMeter(meter)&&meter.serial>0);
    assert(meter.ids[0]==7&&meter.available[0]&&meter.ids[1]==9007199254740993ULL&&!meter.available[1]);
    assert(meter.gain<=1.f&&meter.gain>=0.f&&other->stateSnapshotQuiescent());
    // Exercise full -> short -> empty -> full publication without exposing
    // stale tail IDs, powers or availability from an earlier graph lease.
    std::array<std::uint64_t,32> full{};
    for(std::size_t k=0;k<full.size();++k)full[k]=k+1;
    const auto verifyFrame=[&](std::span<const std::uint64_t> ids){
        armix::builtin_fx::AutoDuckerSelectionScope selection(ids);
        armix::mixer::AutoDuckerKeyScope scope({},99,128,entries);
        other->processBlock(pcm,midi);
        assert(other->readMeter(meter));
        for(std::size_t k=0;k<meter.ids.size();++k){
            assert(meter.ids[k]==(k<ids.size()?ids[k]:0));
            if(k>=ids.size())assert(meter.power[k]==0.f&&!meter.available[k]);
        }
    };
    verifyFrame(full);verifyFrame(std::span<const std::uint64_t>(full).subspan(6,1));
    verifyFrame({});verifyFrame(full);
}
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
static void verifyNativeLimiterRegistry(){
    using P=armix::builtin_fx::LimiterProcessor;
    const auto* descriptor=armix::builtin_fx::findNativeBuiltInFx(P::catalogIdentity);
    assert(descriptor&&descriptor->showInPicker&&juce::String(descriptor->category)=="Dynamics");
    for(double rate:{44100.,48000.,88200.,96000.,176400.,192000.}){
        auto prepared=descriptor->prepare(rate,128,nullptr,0);
        auto* p=dynamic_cast<P*>(prepared.get());assert(p&&p->isReady()&&p->getLatencySamples()==0);
        auto next=p->accepted();next.settings.ceilingDb=-6;next.settings.gainDb=3;next.preset=-1;
        assert(p->submit(next,false)==P::Submit::applied);
        auto d=p->delivery();d.profile=5;d.customDbtp=-2;d.customLufs=-18;d.outputLock=true;assert(p->setDelivery(d));
        juce::MemoryBlock state;p->getStateInformation(state);assert(state.getSize()==48);
        auto cold=descriptor->prepare(rate,128,state.getData(),static_cast<int>(state.getSize()));
        auto* restored=dynamic_cast<P*>(cold.get());assert(restored&&restored->accepted()==next);
        assert(restored->delivery().outputLock&&restored->target().lufs==-18&&restored->target().dbtp==-2);
        auto bad=state;bad[0]^=0xff;assert(!descriptor->prepare(rate,128,bad.getData(),48));
        assert(!descriptor->prepare(rate,128,state.getData(),47));
        armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(cold),P::catalogIdentity,"Limiter",128);
        std::array<float,128> l{},rr{};l[0]=2;rr[0]=-1;
        fx.render(l.data(),rr.data(),128);
        const auto ceiling=armix::builtin_fx::limiter::Prepared::make(next.settings,rate)->ceiling();
        assert(l[0]>0&&l[0]<=ceiling&&rr[0]==-.5f*l[0]&&l[1]==0);
        juce::MemoryBlock accepted;assert(fx.tryCaptureState(accepted)&&accepted==state);
    }
    assert(!descriptor->prepare(384000.,128,nullptr,0));
}
#endif
static void verifyKeyControlCandidateLease() {
    using K=armix::builtin_fx::KeyControlProcessor;
    using Lease=armix::mixer::LiveChannelFxGraph::FxInstance;
    K offline;juce::MemoryBlock offlineBytes;
    assert(!offline.isReady()&&offline.setUnpublishedKey(-5)&&!offline.setUnpublishedKey(7));
    offline.getStateInformation(offlineBytes);assert(offlineBytes.getSize()==8);
    K reopened;assert(reopened.restoreUnpublishedState(offlineBytes.getData(),int(offlineBytes.getSize())));
    assert(reopened.acceptedKey()==-5&&!reopened.isReady());
    reopened.sealForRealtime();assert(!reopened.setUnpublishedKey(1));
    // Test through the real prepared host lease without production admission.
#if defined(ARMIX_NATIVE_KEYCONTROL_CANDIDATE)
    const auto* descriptor=armix::builtin_fx::findNativeBuiltInFx(K::catalogIdentity);
    assert(descriptor&&descriptor->showInPicker&&descriptor->minimumLiveRate==44100.);
#else
    assert(!armix::builtin_fx::findNativeBuiltInFx(K::catalogIdentity));
#endif
    assert(!prepareNativeBuiltInFx<K>(32000.,128,nullptr,0));
    constexpr int block=128,rate=48000;
    auto p=prepareNativeBuiltInFx<K>(rate,block,nullptr,0);
    auto* k=dynamic_cast<K*>(p.get());assert(k&&k->isReady());
    const int delay=k->getLatencySamples();assert(delay>0);
    juce::MemoryBlock initial;k->getStateInformation(initial);assert(initial.getSize()==8);
    Lease lease(std::move(p),K::catalogIdentity,"KeyControl test candidate",block);
    assert(lease.continuousBypassProcessing&&lease.latencySamples==delay);
    assert(!k->restoreUnpublishedState(initial.getData(),int(initial.getSize())));
    std::array<float,block> l{},r{};
    // Neutral PCM and host declared latency must agree exactly, not twice.
    for(int pos=0;pos<delay+block;pos+=block){
        l.fill(0);r.fill(0);if(pos==0){l[0]=.25f;r[0]=-.125f;}
        lease.render(l.data(),r.data(),block);
        for(int i=0;i<block;++i){
            assert(l[i]==(pos+i==delay?.25f:0.f));
            assert(r[i]==(pos+i==delay?-.125f:0.f));
        }
    }
    K::Completion ack;
    juce::MemoryBlock saved;
    assert(!k->queueKey(7,1)&&!k->queueKey(2,0));
    assert(k->queueKey(3,1)&&!k->queueKey(4,2));
    assert(k->acceptedKey()==0&&!lease.tryCaptureState(saved));
    l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block);
    assert(k->pollCompletion(ack)&&ack.requestId==1&&ack.applied&&ack.semitones==3);
    assert(k->acceptedKey()==3&&k->acceptedRevision()==1&&lease.tryCaptureState(saved)&&saved.getSize()==8);
    auto restored=prepareNativeBuiltInFx<K>(rate,block,saved.getData(),int(saved.getSize()));
    auto* restoredK=dynamic_cast<K*>(restored.get());
    assert(restoredK&&restoredK->acceptedKey()==3);
    assert(!prepareNativeBuiltInFx<K>(rate,block,saved.getData(),7));
    juce::MemoryBlock roundTrip;restoredK->getStateInformation(roundTrip);assert(saved==roundTrip);
    // Settle bypass, then test a queued edit and the host's aligned dry path.
    for(int pos=0;pos<rate/4;pos+=block){l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);}
    assert(k->queueKey(-4,2));
    l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);
    assert(k->pollCompletion(ack)&&ack.requestId==2&&ack.applied&&ack.semitones==-4);
    // MIDI uses the real prepared native lease and the same callback ACK.
    auto fence=std::make_shared<std::atomic<std::uint64_t>>(1);
    assert(k->queueMidiKey(-3,fence,1)&&k->queueMidiKey(-2,fence,1));
    auto queued=k->midiReceipt();assert(queued.accepted==-4&&queued.pending==-2&&queued.pendingTicket);
    assert(!k->queueKey(0,10)&&!lease.tryCaptureState(saved));
    l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);k->serviceMidiKey();
    auto intermediate=k->midiReceipt();assert(intermediate.accepted==-3&&intermediate.pendingTicket==queued.pendingTicket);
    l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);k->serviceMidiKey();
    auto done=k->midiReceipt();assert(done.accepted==-2&&!done.pendingTicket&&done.settledTicket==queued.pendingTicket&&done.settledOk);
    assert(k->queueMidiKey(5,fence,1));auto stale=k->midiReceipt();fence->store(2);
    l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);k->serviceMidiKey();
    done=k->midiReceipt();assert(done.accepted==-2&&!done.pendingTicket&&done.settledTicket==stale.pendingTicket&&!done.settledOk);
    assert(k->queueKey(-4,3));l.fill(0);r.fill(0);lease.render(l.data(),r.data(),block,true);
    assert(k->pollCompletion(ack)&&ack.applied&&k->acceptedKey()==-4);
    for(int pos=0;pos<delay+block;pos+=block){
        l.fill(0);r.fill(0);if(pos==0){l[0]=.125f;r[0]=-.25f;}
        lease.render(l.data(),r.data(),block,true);
        for(int i=0;i<block;++i){
            assert(l[i]==(pos+i==delay?.125f:0.f));
            assert(r[i]==(pos+i==delay?-.25f:0.f));
        }
    }
    assert(k->getLatencySamples()==delay&&!k->faulted());
}

// Same real host lease, including bypassed callback mailbox. Multiple
// parameters must retain independent receipts and preserve unrelated settings.
template<class P> static void verifyNativeMidiScalarLease(const char* id1,const char* id2){
    using namespace armix::builtin_fx;
    constexpr int frames=128;
    const auto* descriptor=findNativeBuiltInFx(P::catalogIdentity);assert(descriptor);
    auto prepared=descriptor->prepare(48000.,frames,nullptr,0);
    auto* p=dynamic_cast<P*>(prepared.get());assert(p&&p->isReady());
    armix::mixer::LiveChannelFxGraph::FxInstance lease(std::move(prepared),P::catalogIdentity,"MIDI native",frames);
    auto a=p->midiIndex(id1,false),b=p->midiIndex(id2,false);assert(a&&b&&*a!=*b);
    auto fence=std::make_shared<std::atomic<uint64_t>>(1);
    auto prior=p->midiRead(*a);assert(prior);
    assert(p->queueMidiScalar(*a,.25,fence,1)&&p->queueMidiScalar(*b,.65,fence,1)&&p->queueMidiScalar(*a,.75,fence,1));
    auto ap=p->midiRead(*a),bp=p->midiRead(*b);assert(ap&&bp&&ap->pendingTicket&&bp->pendingTicket&&ap->pendingTicket!=bp->pendingTicket);
    assert(ap->value==prior->value);
    juce::MemoryBlock state;assert(!lease.tryCaptureState(state));
    std::array<float,frames> l{},rr{};
    for(int i=0;i<8&&p->midiPending();++i){lease.render(l.data(),rr.data(),frames,true);p->serviceMidiScalar();}
    auto av=p->midiRead(*a),bv=p->midiRead(*b);
    assert(av&&bv&&!p->midiPending()&&av->settledOk&&bv->settledOk&&av->settledTicket==ap->pendingTicket&&bv->settledTicket==bp->pendingTicket);
    assert(std::abs(av->value-.75)<1e-6&&std::abs(bv->value-.65)<1e-6&&lease.tryCaptureState(state));
    assert(p->queueMidiScalar(*a,.15,fence,1)&&p->queueMidiScalar(*b,.35,fence,1));
    fence->store(2);lease.render(l.data(),rr.data(),frames,true);p->serviceMidiScalar();
    av=p->midiRead(*a);bv=p->midiRead(*b);
    assert(av&&bv&&!p->midiPending()&&!av->settledOk&&!bv->settledOk&&std::abs(av->value-.75)<1e-6&&std::abs(bv->value-.65)<1e-6);
}
static void verifyPerformanceLease(){
    using armix::rt::PerformanceObservation;
    using Lease=armix::mixer::LiveChannelFxGraph::FxInstance;
    constexpr int frames=128;
    const float gain=.5f;
    auto make=[&](){return fixture.prepare(48000.,frames,&gain,sizeof(gain));};
    Lease a(make(),fixture.id,"Profile fixture A",frames);
    Lease b(make(),fixture.id,"Profile fixture B",frames);
    std::array<float,frames> l{},r{},refL{},refR{};
    l.fill(.25f);r.fill(-.25f);refL=l;refR=r;
    b.render(refL.data(),refR.data(),frames);
    const auto token=PerformanceObservation::begin();
    a.render(l.data(),r.data(),frames);
    PerformanceObservation::stop(token);
    const auto snap=a.performanceObservation.snapshot(token);
    assert(l==refL&&r==refR&&snap.calls==1&&snap.budgetNs>0);
    assert(b.performanceObservation.snapshot(token).calls==0);
    for(int i=0;i<16;++i)a.render(l.data(),r.data(),frames,true);
    const auto next=PerformanceObservation::begin();
    a.render(l.data(),r.data(),frames,true);
    assert(a.performanceObservation.snapshot(next).calls==0);
    a.render(l.data(),r.data(),frames,false);
    PerformanceObservation::stop(next);
    assert(a.performanceObservation.snapshot(next).calls==1);
    assert(b.performanceObservation.snapshot(next).calls==0);
    // Paired actual prepared FX lease-chain workload, variable 32/64/128 frames.
    // Diagnostic fixture, not a hardware callback or full graph benchmark.
    using Clock=std::chrono::steady_clock;
    Lease benchA(make(),fixture.id,"Profile benchmark A",frames),benchB(make(),fixture.id,"Profile benchmark B",frames);
    std::array<double,2048> durations{};
    auto run=[&](bool enabled){
        const auto t=enabled?PerformanceObservation::begin():0;
        if(enabled)assert(t);
        double totalSeconds=0.,budgetSeconds=0.;
        for(std::size_t i=0;i<durations.size();++i){
            const int n=32<<static_cast<int>(i%3);
            l.fill(.25f);r.fill(-.25f);const auto start=Clock::now();
            {PerformanceObservation::CallbackScope scope(true,n);
             benchA.render(l.data(),r.data(),n);benchB.render(l.data(),r.data(),n);scope.complete();}
            const auto elapsed=std::chrono::duration<double>(Clock::now()-start).count();
            const auto budget=n/48000.;totalSeconds+=elapsed;budgetSeconds+=budget;
            durations[i]=100.*elapsed/budget;
            for(int j=0;j<n;++j)assert(l[j]==.0625f&&r[j]==-.0625f);
        }
        if(t){PerformanceObservation::stop(t);assert(benchA.performanceObservation.snapshot(t).calls==durations.size());assert(benchB.performanceObservation.snapshot(t).calls==durations.size());}
        std::sort(durations.begin(),durations.end());
        std::printf("PERF_LEASE_PAIR %s avg_budget_pct=%.6f p99_budget_pct=%.6f peak_budget_pct=%.6f\n",enabled?"ON":"OFF",100.*totalSeconds/budgetSeconds,durations[2027],durations.back());
    };
    for(int i=0;i<3;++i){if(i%2){run(true);run(false);}else{run(false);run(true);}}
}
// Native factory validation: the authored per-effect settings must decode
// and prepare on the selected device rate, not just parse in the UI.
static void verifyPortableAssistantRecipe(){
    using namespace armix::native_mixer;
    bool allPrepared=true;
    for(double rate:{44100.,48000.}){
        unsigned prepared=0;
        for(unsigned i=0;i<static_cast<unsigned>(GuidedVocalFx::done);++i){
            const auto step=static_cast<GuidedVocalFx>(i);
            if(!guidedGoalVocalEffect(true,GuidedVocalSource::mono,step))continue;
            const auto* factory=armix::builtin_fx::findNativeBuiltInFx(guidedVocalCatalog[i]);
            if(!factory)continue; // optional/private FX are not in all test profiles
            auto state=assistant_recipe::localState(step,101,207);
            assert(!state.empty());
            auto effect=factory->prepare(rate,128,state.data(),static_cast<int>(state.size()));
            if(!effect){
                const auto defaultEffect=factory->prepare(rate,128,nullptr,0);
                std::fprintf(stderr,"RECIPE_PREPARE_FAIL %s %.0f bytes=%zu defaultReady=%d\n",factory->id,rate,state.size(),int(bool(defaultEffect)));
                allPrepared=false;
                continue;
            }
            std::printf("RECIPE_PREPARED %s %.0f\n",factory->id,rate);
            ++prepared;
        }
        constexpr unsigned expected=9
#if defined(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
            +1
#endif
#if defined(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
            +1
#endif
#if defined(ARMIX_NATIVE_ENHANCER_CANDIDATE)
            +1
#endif
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
            +1
#endif
            ;
        if(prepared!=expected){std::fprintf(stderr,"RECIPE_COUNT_FAIL %.0f got=%u expected=%u\n",rate,prepared,expected);allPrepared=false;}
        else std::printf("ASSISTANT_PORTABLE_RECIPE_PASS %.0f %u\n",rate,prepared);
    }
    assert(allPrepared);
}
int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    if(argc==2&&std::string_view(argv[1])=="--assistant-recipe"){
        verifyPortableAssistantRecipe();return 0;
    }
    verifyPortableAssistantRecipe();
    verifyPerformanceLease();
    verifyKeyControlCandidateLease();
    verifyNativeMidiScalarLease<armix::builtin_fx::ChannelCompressorProcessor>("threshold","ratio");
    verifyNativeMidiScalarLease<armix::builtin_fx::ChannelEqProcessor>("peq-1.frequency","peq-1.gain");
    verifyNativeMidiScalarLease<armix::builtin_fx::AutoDuckerProcessor>("threshold","depth");
    verifyNativeMidiScalarLease<armix::builtin_fx::ChannelHarmonyProcessor>("wet","space");
    verifyNativeMidiScalarLease<armix::builtin_fx::VocalThrowProcessor>("wet","ducking");
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
    verifyNativeMidiScalarLease<armix::builtin_fx::LimiterProcessor>("gain","ceiling");
#endif
    verifyAutoDuckerProcessor();
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
    verifyNativeLimiterRegistry();
#endif
    verifyNativeMidiScalarLease<armix::builtin_fx::AntiNoizProcessor>("clean","silence");
    verifyNativeMidiScalarLease<armix::builtin_fx::DeEzzerProcessor>("amount","sensitivity");
#if defined(ARMIX_NATIVE_ENHANCER_CANDIDATE)
    verifyNativeMidiScalarLease<armix::builtin_fx::EnhancerProcessor>("amount","bass");
#endif
    verifyNativeMidiScalarLease<armix::builtin_fx::GraphicEq31Processor>("band0","band1");
    verifyNativeMidiScalarLease<armix::builtin_fx::vocal_delay::JuceVocalDelayProcessor>("echo","duck");
    // Spatial PCM owners are exact-source pinned. Do not expose direct
    // MIDI scalar mappings by modifying the accepted DSP implementation.
    // A separate control adapter must qualify before these targets appear.
    static_assert(!std::is_base_of_v<armix::builtin_fx::NativeMidiScalarOwner,armix::builtin_fx::SonKuSpatialProcessor>);
#if defined(ARMIX_IMMERSIB_RELEASE_CANDIDATE) && ARMIX_IMMERSIB_RELEASE_CANDIDATE
    static_assert(!std::is_base_of_v<armix::builtin_fx::NativeMidiScalarOwner,armix::builtin_fx::ImerSipP92Processor>);
#endif
    verifyNativeMidiScalarLease<armix::builtin_fx::GuitarRigProcessor>("gate.threshold","amp.gain");
    // Reverb stable IDs come directly from the vendor parameter descriptor.
    verifyNativeMidiScalarLease<armix::builtin_fx::VocalReverbProcessor>(
        arverb::parameterInfo(arverb::Parameter::Mix).id,arverb::parameterInfo(arverb::Parameter::Size).id);
    verifyVocalDelayNativeInsert();
    verifyDeEzzerNativeInsert();
    // The previously unsupported native FX (including wet delay return)
    // must support complete live Save. The processing flag simulates the
    // active audio owner and proves state capture cannot gate the callback.
    for(const auto& descriptor:armix::builtin_fx::nativeBuiltInFx){
        const std::string_view id=descriptor.id;
        using namespace armix::builtin_fx;
        if(id!=DeEzzerProcessor::catalogIdentity&&id!=GuitarRigProcessor::catalogIdentity&&
           id!=vocal_delay::JuceVocalDelayProcessor::catalogIdentity&&
           id!=vocal_delay::JuceVocalDelayProcessor::wetReturnIdentity)continue;
        auto processor=descriptor.prepare(48000.,128,nullptr,0);assert(processor);
        armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(processor),descriptor.id,descriptor.name,128);
        juce::MemoryBlock bytes;
        {armix::rt::RealtimeRenderPermit held(fx.processing);assert(held);
         assert(fx.supportsLiveStateSnapshot()&&fx.captureLiveState(bytes)&&!bytes.isEmpty());}
        auto reopened=descriptor.prepare(48000.,128,bytes.getData(),static_cast<int>(bytes.getSize()));
        assert(reopened);
        juce::MemoryBlock restored;reopened->getStateInformation(restored);
        assert(restored==bytes);
    }
    // Audit every enabled registry identity, including derived processors,
    // using the exact project persistence entry point and cold restore.
    for(const auto& descriptor:armix::builtin_fx::nativeBuiltInFx){
        auto processor=descriptor.prepare(48000.,128,nullptr,0);assert(processor);
        armix::mixer::LiveChannelFxGraph::FxInstance fx(std::move(processor),descriptor.id,descriptor.name,128);
        juce::MemoryBlock bytes;
        {armix::rt::RealtimeRenderPermit audioOwns(fx.processing);assert(audioOwns);
         if(!fx.captureLiveSessionState(bytes)||bytes.isEmpty()){
            std::cerr<<"PROJECT_SAVE_FX_CAPTURE_FAILED "<<descriptor.id<<"\n";assert(false);
         }}
        auto reopened=descriptor.prepare(48000.,128,bytes.getData(),static_cast<int>(bytes.getSize()));
        if(!reopened){std::cerr<<"PROJECT_SAVE_FX_RESTORE_FAILED "<<descriptor.id<<"\n";assert(false);}
    }
#if defined(ARMIX_NATIVE_ENHANCER_CANDIDATE)
    verifyEnhancerNativeInsert();
#else
    assert(!armix::builtin_fx::findNativeBuiltInFx(armix::builtin_fx::EnhancerProcessor::catalogIdentity));
#endif
    verifyGraphicEq31Processor();
    verifySharedNativeFxControlRequest(); 
    verifyFirstSoundGuitarProcessor();
    const auto* found=findNativeBuiltInFxIn(injected,"armix.test.fixture-gain.v1");
    assert(found==&injected[0]);
    assert(!findNativeBuiltInFxIn(injected,""));
    assert(!findNativeBuiltInFxIn(injected,"armix.test.fixture-gain.v2"));
    // Production IDs still resolve through the exact SAME lookup implementation.
    for(const auto& production:armix::builtin_fx::nativeBuiltInFx)
        assert(armix::builtin_fx::findNativeBuiltInFx(production.id)==&production);

    constexpr float gain=1.5f;
    // M4: malformed device rate/quantum must fail before even creating a
    // processor. This prevents huge DSP buffers or bad fractional clocks
    // from a corrupted saved Show/driver request.
    const int beforeInvalid=FixtureGainFx::constructed;
    for(const double rate:{
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(),
        0.,7999.,384001.}) {
        assert(!found->prepare(rate,128,&gain,sizeof(gain)));
    }
    for(int frames:{-1,0,1,15,8193,std::numeric_limits<int>::max()}) {
        assert(!found->prepare(48000.,frames,&gain,sizeof(gain)));
    }
    assert(!found->prepare(48000.,128,nullptr,1));
    assert(!found->prepare(48000.,128,&gain,-1));
    assert(!found->prepare(48000.,128,&gain,8*1024*1024+1));
    assert(FixtureGainFx::constructed==beforeInvalid);
    // Host accepts the minimum legitimate 16-frame boundary. The fixture
    // itself deliberately asks for >=32 and may reject after construction.
    assert(!found->prepare(48000.,16,&gain,sizeof(gain)));
    assert(FixtureGainFx::constructed==beforeInvalid+1);
    auto prepared=found->prepare(48000.,128,&gain,sizeof(gain));
    assert(prepared!=nullptr);
    assert(prepared->getLatencySamples()==0);
    juce::AudioBuffer<float> stereo(2,32);
    stereo.clear();
    stereo.setSample(0,0,0.6f);
    stereo.setSample(1,0,-0.4f);
    juce::MidiBuffer midi;
    prepared->processBlock(stereo,midi);
    assert(std::abs(stereo.getSample(0,0)-0.9f)<0.00001f);
    assert(std::abs(stereo.getSample(1,0)+0.6f)<0.00001f);

    const float bad=std::numeric_limits<float>::quiet_NaN();
    assert(!found->prepare(48000.,128,&bad,sizeof(bad)));
    assert(!found->prepare(48000.,128,&gain,0));
    assert(!found->prepare(48000.,128,nullptr,sizeof(gain)));
    // A new type is registered by adding a descriptor only: the production
    // graph's FX lease, bypass and VST3 editor lifetime remain untouched.
    return 0;
}
