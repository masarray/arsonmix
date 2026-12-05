// SPDX-License-Identifier: AGPL-3.0-only
// Isolated Windows qualification: no vendor execution in ordinary CTest/build.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../src/VstBusLayout.h"
#include "../engine/core/DynamicChannelFxLeaseBank.h"
#include "../engine/core/DynamicNativeSessionPublisher.h"
#include "../src/NativeFxRackArchive.h"
#include <windows.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>
#include <string_view>

namespace {
int fail(const char* reason) { std::cerr << "FACTORYFX_HOST_REJECTED " << reason << "\n"; return 1; }

// The module is already loaded by JUCE. Query its actual VST3 factory,
// not moduleinfo.json, without a second InitDll or independent audio host.
// Windows TUID layout follows the SDK's COM-compatible INLINE_UID order.
juce::String runtimeClassId(const juce::File& module, const juce::PluginDescription& desc) {
    const auto binary = module.getChildFile("Contents/x86_64-win").getChildFile(module.getFileName());
    auto handle = GetModuleHandleW(binary.getFullPathName().toWideCharPointer());
    if (!handle) return {};
    using FactoryProc = Steinberg::IPluginFactory* (PLUGIN_API*)();
    auto proc = reinterpret_cast<FactoryProc>(GetProcAddress(handle, "GetPluginFactory"));
    if (!proc) return {};
    auto* factory = proc();
    if (!factory) return {};
    struct Release { Steinberg::IPluginFactory* p; ~Release() { p->release(); } } release{factory};
    const auto count = factory->countClasses();
    if (count < 1 || count > 256) return {};
    juce::String result;
    for (int i = 0; i < count; ++i) {
        Steinberg::PClassInfo info{};
        if (factory->getClassInfo(i, &info) != Steinberg::kResultOk) return {};
        if (std::strncmp(info.category, "Audio Module Class", sizeof(info.category)) != 0) continue;
        if (std::memchr(info.name, 0, sizeof(info.name)) == nullptr) return {};
        if (juce::String::fromUTF8(info.name).trim() != desc.name) continue;
        constexpr std::array<int,16> order{3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
        std::uint32_t hash = 0, word = 0;
        juce::String cid;
        for (int n = 0; n < 16; ++n) {
            const auto byte = static_cast<unsigned char>(info.cid[order[n]]);
            cid += juce::String::toHexString(static_cast<int>(byte)).paddedLeft('0', 2);
            word = (word << 8) | byte;
            if (n % 4 == 3) { hash = hash * 31u + word; word = 0; }
        }
        if (std::bit_cast<std::int32_t>(hash) != desc.uniqueId) continue;
        if (result.isNotEmpty()) return {}; // ambiguous runtime identity
        result = cid.toUpperCase();
    }
    return result;
}
struct Render {
    bool valid = true;
    double energy = 0., delta = 0., peak = 0.;
};
Render render(juce::AudioPluginInstance& p, double rate, int frames, bool mono, bool bypass) {
    Render result;
    juce::AudioBuffer<float> pcm(2, frames);
    juce::MidiBuffer midi;
    const int blocks = juce::jmax(192, static_cast<int>(rate / frames));
    for (int block=0; block<blocks; ++block) {
        pcm.clear(); midi.clear();
        for (int i=0; i<frames; ++i) {
            const double t = (block * frames + i) / rate;
            const float left = static_cast<float>(0.15 * std::sin(t * 6283.185307179586) + 0.07 * std::sin(t * 1256.637061435917));
            const float right = mono ? left : static_cast<float>(0.12 * std::sin(t * 4404.513) + 0.06 * std::sin(t * 1884.955592));
            pcm.setSample(0,i,left); pcm.setSample(1,i,right);
        }
        if (bypass) p.processBlockBypassed(pcm,midi);
        else p.processBlock(pcm,midi);
        for (int i=0; i<frames; ++i) {
            const double t = (block * frames + i) / rate;
            const double dryL=0.15*std::sin(t*6283.185307179586)+0.07*std::sin(t*1256.637061435917);
            const double dryR=mono?dryL:0.12*std::sin(t*4404.513)+0.06*std::sin(t*1884.955592);
            for (int ch=0; ch<2; ++ch) {
                const double v=pcm.getSample(ch,i);
                if (!std::isfinite(v)) { result.valid=false; return result; }
                const double d=v-(ch==0?dryL:dryR);
                result.energy+=v*v; result.delta+=d*d;
                result.peak=juce::jmax(result.peak,std::abs(v));
            }
        }
    }
    result.valid=result.energy>1.e-12 && result.peak<32.;
    return result;
}
bool prepare(juce::AudioPluginInstance& p,double rate,int frames) {
    const auto layoutError=armix::vst::prepareStereoEffectLayout(p);
    if(layoutError.isNotEmpty()) { std::cerr<<layoutError<<"\n"; return false; }
    if(p.getTotalNumInputChannels()!=2 || p.getTotalNumOutputChannels()!=2) return false;
    p.setRateAndBufferSizeDetails(rate,frames);
    p.prepareToPlay(rate,frames);
    return true;
}
juce::AudioProcessorParameter* findParam(juce::AudioPluginInstance& p,const juce::String& name) {
    for(auto* v:p.getParameters()) if(v->getName(128).trim().equalsIgnoreCase(name)&&v->isAutomatable()) return v;
    return nullptr;
}
bool set(juce::AudioProcessorParameter* p,float value) {
    if(!p) return false;
    p->beginChangeGesture(); p->setValueNotifyingHost(value); p->endChangeGesture();
    return std::isfinite(p->getValue()) && std::abs(p->getValue()-value)<.025f;
}

// Actual vendor instances in the production ChannelId/EdgeId PCM publisher,
// not a second mixer or a mock AudioProcessor. The direct and parallel AUX
// paths reconverge at MAIN; the two leases contribute their real latency.
bool qualifyGraph(std::unique_ptr<juce::AudioPluginInstance> first,
                  std::unique_ptr<juce::AudioPluginInstance> second,
                  const juce::PluginDescription& desc,
                  const juce::String& parameter, float value,
                  juce::DynamicObject& receipt) {
    using namespace armix::mixer;
    using Bank = DynamicChannelFxLeaseBank;
    constexpr int frames=128;
    constexpr std::uint64_t epoch=991;
    if (!prepare(*first,48000.,frames)||!prepare(*second,48000.,frames)) return false;
    DynamicChannelRoster roster;
    std::array<ChannelEdit,3> adds{};
    for (int i=0;i<3;++i) {
        adds[i].kind=ChannelEdit::Kind::add;
        adds[i].position=static_cast<std::size_t>(i);
        adds[i].role=i==0?ChannelRole::input:i==1?ChannelRole::fxReturn:ChannelRole::main;
        adds[i].format=i==0?ProcessingFormat::mono:ProcessingFormat::stereo;
        adds[i].text=i==0?"CH1":i==1?"AUX RETURN":"MAIN";
    }
    const auto created=roster.edit(0,adds);
    if (!created.ok()||created.createdIds.size()!=3) return false;
    const auto ch=created.createdIds[0],aux=created.createdIds[1],main=created.createdIds[2];
    std::array<ChannelEdit,3> routes{};
    for (auto& op:routes) op.kind=ChannelEdit::Kind::addSendReference;
    routes[0].id=ch;routes[0].target=main;routes[0].primaryOutput=true;routes[0].value=1.f;
    routes[1].id=ch;routes[1].target=aux;routes[1].value=.5f;
    routes[2].id=aux;routes[2].target=main;routes[2].primaryOutput=true;routes[2].value=1.f;
    if (!roster.edit(roster.revision(),routes).ok()) return false;

    const auto catalog=juce::String("qualification-vst3-")+juce::String(desc.uniqueId);
    auto voice=std::make_shared<LiveChannelFxGraph::FxInstance>(std::move(first),catalog,desc.name,frames);
    auto ret=std::make_shared<LiveChannelFxGraph::FxInstance>(std::move(second),catalog,desc.name,frames);
    Bank::Assignment v,a;
    v.id=ch;v.format=ProcessingFormat::mono;v.inserts={voice};
    a.id=aux;a.format=ProcessingFormat::stereo;a.inserts={ret};
    std::array<Bank::Assignment,2> assignments{v,a};
    auto bank=std::make_shared<Bank>();
    if (Bank::prepare(epoch,1,assignments,*bank)!=Bank::Fault::none) return false;
    DynamicNativeSessionPublisher::FxPlan plan;
    plan.owner=bank;plan.context=bank.get();plan.deviceEpoch=epoch;plan.graphRevision=1;
    plan.render=+[](void* p,ChannelId id,float* l,float* r,int n) noexcept {
        (*static_cast<Bank*>(p))(id,l,r,n);
    };
    plan.latency=+[](void* p,ChannelId id) noexcept {
        return static_cast<Bank*>(p)->latencySamples(id);
    };
    DynamicGraphRequest request;
    request.physicalInputs=1;request.maxFrames=frames;request.sources={{ch,0,-1,false}};
    DynamicNativeSessionPublisher pub;
    if (!pub.commit(roster,request,0,epoch,epoch,true,plan).ok()) return false;
    const int latency=voice->latencySamples+ret->latencySamples;
    if (pub.latencySamples(epoch,1)!=latency) return false;
    std::array<float,frames> in{},l{},r{};
    const float* pins[]{in.data()};
    int fallback=0;
    const auto renderBlock=[&](bool muted=false) {
        return pub.render(epoch,pins,1,l.data(),r.data(),frames,muted,
            [&](ChannelId,float*,float*,int) noexcept { ++fallback; });
    };
    double energy=0.;
    const auto beforeVoice=voice->dspProcessedBlocks.load();
    const auto beforeReturn=ret->dspProcessedBlocks.load();
    for (int b=0;b<256;++b) {
        for (int i=0;i<frames;++i) {
            const double t=(b*frames+i)/48000.;
            in[i]=static_cast<float>(.12*std::sin(t*6283.185307179586)+.04*std::sin(t*1256.637061435917));
        }
        if (!renderBlock()) return false;
        for (int i=0;i<frames;++i) {
            if (!std::isfinite(l[i])||!std::isfinite(r[i])||
                std::abs(l[i])>32.f||std::abs(r[i])>32.f) return false;
            energy+=static_cast<double>(l[i])*l[i]+static_cast<double>(r[i])*r[i];
        }
    }
    if (energy<=1.e-9||fallback!=0||voice->processFaulted()||ret->processFaulted()||
        voice->latencyChanged.load()||ret->latencyChanged.load()||
        voice->dspProcessedBlocks.load()-beforeVoice!=256||
        ret->dspProcessedBlocks.load()-beforeReturn!=256) return false;

    // Use the actual CONTROL capture and hashed rack codec, then recall the
    // opaque vendor state into the other real instance. Corrupt bytes must
    // not produce a replacement rack. This is rack recall, not a full Show.
    armix::storage::FxState state;
    state.name=desc.name;state.catalogId=catalog;state.path=desc.fileOrIdentifier;state.uid=desc.uniqueId;
    if (!voice->tryCaptureState(state.binary)||state.binary.getSize()==0) return false;
    armix::storage::FxRackFile rack,decoded;
    rack.single=true;rack.effects.push_back(state);
    juce::MemoryBlock bytes;
    if (armix::storage::NativeFxRackArchive::encode(rack,bytes).isNotEmpty()||
        armix::storage::NativeFxRackArchive::decode(bytes,decoded).isNotEmpty()||
        decoded.effects.size()!=1||decoded.effects[0].uid!=desc.uniqueId||
        decoded.effects[0].catalogId!=catalog||decoded.effects[0].binary!=state.binary) return false;
    auto damaged=bytes;
    static_cast<char*>(damaged.getData())[0]^=1;
    armix::storage::FxRackFile rejected;
    if (armix::storage::NativeFxRackArchive::decode(damaged,rejected).isEmpty()||
        !rejected.effects.empty()) return false;
    auto* other=dynamic_cast<juce::AudioPluginInstance*>(ret->processor.get());
    if (!other) return false;
    auto* control=findParam(*other,parameter);
    if (!set(control,value<.55f?.78f:.22f)) return false;
    other->setStateInformation(decoded.effects[0].binary.getData(),
                               static_cast<int>(decoded.effects[0].binary.getSize()));
    control=findParam(*other,parameter);
    if (!control||std::abs(control->getValue()-value)>.025f) return false;

    if (bank->setInsertBypass(epoch,0,ch,0,voice->instanceId,true)||
        !bank->setInsertBypass(epoch,1,ch,0,voice->instanceId,true)||
        !bank->setInsertBypass(epoch,1,aux,0,ret->instanceId,true)) return false;
    // Drain bypass envelope and all compensation histories, then measure
    // the actual aligned direct+AUX impulse, not merely reported latency.
    in.fill(0.f);
    for (int b=0;b<64+latency/frames;++b) if (!renderBlock()) return false;
    const auto parkedVoice=voice->dspProcessedBlocks.load();
    const auto parkedReturn=ret->dspProcessedBlocks.load();
    int impulse=-1;
    for (int b=0;b<4+latency/frames;++b) {
        in.fill(0.f);if (b==0) in[0]=.1f;
        if (!renderBlock()) return false;
        for (int i=0;i<frames;++i) {
            if (!std::isfinite(l[i])||!std::isfinite(r[i])) return false;
            if (std::abs(l[i])>1.e-5f||std::abs(r[i])>1.e-5f) {
                if (impulse!=-1) return false;
                impulse=b*frames+i;
            }
        }
    }
    if (impulse!=latency||voice->dspProcessedBlocks.load()!=parkedVoice||
        ret->dspProcessedBlocks.load()!=parkedReturn||fallback!=0) return false;
    // Reject an invalid candidate without replacing the accepted route.
    auto bad=plan;bad.graphRevision=2;bad.context=nullptr;
    if (pub.commit(roster,request,1,epoch,epoch,true,bad).ok()||
        pub.acceptedRevision()!=1) return false;
    in.fill(.1f);
    if (!renderBlock(true)) {
        // Muted render may report false; silence is the invariant.
    }
    for (int i=0;i<frames;++i) if (l[i]!=0.f||r[i]!=0.f) return false;
    receipt.setProperty("graphChannelAuxMain",true);
    receipt.setProperty("graphLatencySamples",latency);
    receipt.setProperty("graphBypassedImpulseSample",impulse);
    receipt.setProperty("graphWetEnergy",energy);
    receipt.setProperty("graphRenderBlocksPerLease",256);
    receipt.setProperty("graphRackStateRecall",true);
    receipt.setProperty("graphRejectedCandidatePreservedRevision",true);
    return true;
}
#if defined(RAPPSON_M5_SESSION_PROBE)
// Test-only fixture for pinned JUCE VST3 host state envelope. Preserve the
// actual component bytes and JUCE private trailer, change only RappSon's
// application session prefix, and exercise the real loaded component.
bool rappsonComponentState(const juce::MemoryBlock& state,juce::MemoryBlock& raw){
    auto xml=juce::AudioProcessor::getXmlFromBinary(state.getData(),static_cast<int>(state.getSize()));
    if(!xml||!xml->hasTagName("VST3PluginState"))return false;
    auto* component=xml->getChildByName("IComponent");
    return component&&raw.fromBase64Encoding(component->getAllSubText());
}
bool rappsonProfileState(const juce::MemoryBlock& legacy,unsigned id,juce::MemoryBlock& result){
    if(id>7)return false;
    auto xml=juce::AudioProcessor::getXmlFromBinary(legacy.getData(),static_cast<int>(legacy.getSize()));
    juce::MemoryBlock raw;
    if(!xml||!rappsonComponentState(legacy,raw))return false;
    const std::string_view bytes(static_cast<const char*>(raw.getData()),raw.getSize());
    if(!bytes.starts_with("RAPPSON_STATE_1\n"))return false;
    juce::MemoryBlock next;
    if(id){
        const auto header=std::string("RAPPSON_SESSION_2\nprofile=")+std::to_string(id)+"\n";
        next.append(header.data(),header.size());
    }
    next.append(raw.getData(),raw.getSize());
    auto* component=xml->getChildByName("IComponent");
    if(!component)return false;
    component->deleteAllChildElements();component->addTextElement(next.toBase64Encoding());
    juce::AudioProcessor::copyXmlToBinary(*xml,result);return true;
}
bool rappsonRequested(juce::AudioPluginInstance& p,unsigned id){
    juce::MemoryBlock state,raw;p.getStateInformation(state);
    if(!rappsonComponentState(state,raw))return false;
    const std::string_view bytes(static_cast<const char*>(raw.getData()),raw.getSize());
    if(!id)return bytes.starts_with("RAPPSON_STATE_1\n");
    return bytes.starts_with(std::string("RAPPSON_SESSION_2\nprofile=")+std::to_string(id)+"\nRAPPSON_STATE_1\n");
}
bool qualifyRappSonSession(juce::AudioPluginInstance& p,juce::AudioPluginInstance& other,juce::DynamicObject& receipt){
    const auto reject=[](int line){std::cerr<<"RAPPSON_M5_SESSION_BINARY_FAIL line="<<line<<std::endl;return false;};
    juce::MemoryBlock original;p.getStateInformation(original);
    if(!set(findParam(p,"global.bypass"),1.f))return reject(__LINE__);
    juce::MemoryBlock legacy;p.getStateInformation(legacy);
    constexpr std::array<int,8> ms{32,32,20,20,12,12,48,48};
    auto impulse=[&](int delay){
        if(p.getLatencySamples()!=delay){
            std::cerr<<"RAPPSON_M5_PDC expected="<<delay<<" actual="<<p.getLatencySamples()<<std::endl;return false;
        }
        constexpr int frames=127;juce::AudioBuffer<float> pcm(2,frames);juce::MidiBuffer midi;
        for(int b=0;b<(delay+frames*3)/frames;++b){
            pcm.clear();if(!b){pcm.setSample(0,0,.25f);pcm.setSample(1,0,-.125f);}
            p.processBlock(pcm,midi);
            for(int i=0;i<frames;++i){
                const bool hit=b*frames+i==delay;
                if(pcm.getSample(0,i)!=(hit?.25f:0.f)||pcm.getSample(1,i)!=(hit?-.125f:0.f))return false;
            }
        }
        return true;
    };
    for(unsigned id=0;id<ms.size();++id){
        juce::MemoryBlock state;if(!rappsonProfileState(legacy,id,state))return reject(__LINE__);
        for(double rate:{32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
            p.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
            if(!rappsonRequested(p,id)||!rappsonRequested(other,0)||!prepare(p,rate,127))return reject(__LINE__);
            if(!impulse(static_cast<int>(std::lround(rate*ms[id]*.001))))return reject(__LINE__);
            p.releaseResources();
        }
    }
    p.setStateInformation(legacy.getData(),static_cast<int>(legacy.getSize()));
    if(!prepare(p,48000.,127))return reject(__LINE__);
    juce::MemoryBlock fast;if(!rappsonProfileState(legacy,5,fast))return reject(__LINE__);
    p.setStateInformation(fast.getData(),static_cast<int>(fast.getSize()));
    if(!rappsonRequested(p,5)||!impulse(1536))return reject(__LINE__);
    p.releaseResources();
    if(!prepare(p,48000.,127)||!impulse(576))return reject(__LINE__);
    p.releaseResources();
    // A second loaded component must accept the exact state emitted by
    // the first, not just the synthetic test envelope.
    juce::MemoryBlock recalled;p.getStateInformation(recalled);
    juce::MemoryBlock otherOriginal;other.getStateInformation(otherOriginal);
    other.setStateInformation(recalled.getData(),static_cast<int>(recalled.getSize()));
    if(!rappsonRequested(other,5)||!prepare(other,48000.,127)||other.getLatencySamples()!=576)return reject(__LINE__);
    other.releaseResources();
    p.setStateInformation(original.getData(),static_cast<int>(original.getSize()));
    other.setStateInformation(otherOriginal.getData(),static_cast<int>(otherOriginal.getSize()));
    if(!rappsonRequested(p,0)||!rappsonRequested(other,0))return reject(__LINE__);
    receipt.setProperty("rappsonM5ActualVst3ProfileImpulseCases",56);
    receipt.setProperty("rappsonM5LateRecallPending",true);
    receipt.setProperty("rappsonM5ProfileStateIsolation",true);
    std::cout<<"RAPPSON_M5_SESSION_BINARY_PASS exact_impulse_cases=56 late_recall=PASS state_isolation=PASS"<<std::endl;
    return true;
}
#endif

// RappSon-specific binary contract. The generic factory graph probe below
// remains unchanged for its original four products.
bool qualifyRappSon(juce::AudioPluginInstance& p,juce::AudioPluginInstance& other,juce::DynamicObject& receipt){
    // JUCE's VST3 client exposes a program-change parameter only for
    // >1 programs. Its host syncProgramNames() returns early without that
    // parameter, so a valid singleton IUnitInfo list is not host-enumerated.
    // The mandatory Steinberg SDK Scan Programs gate separately checks
    // the underlying singleton and its exact name.
    const int hostPrograms=p.getNumPrograms();
    if(hostPrograms<0||hostPrograms>1||
       (hostPrograms==1&&p.getProgramName(0)!="Default")){
        std::cerr<<"RAPPSON_HOST_PROGRAM_CONTRACT_FAIL count="<<hostPrograms<<std::endl;return false;
    }
    receipt.setProperty("rappsonHostExposedProgramCount",hostPrograms);
    receipt.setProperty("rappsonHostProgramName",hostPrograms==1?p.getProgramName(0):juce::String{});
    receipt.setProperty("rappsonProgramListAuthority","Steinberg SDK IUnitInfo");
    const auto reject=[](int line){std::cerr<<"RAPPSON_BINARY_CONTRACT_FAIL line="<<line<<std::endl;return false;};
    const auto setNamed=[&](const char* name,float v){return set(findParam(p,name),v);};
    if(!setNamed("global.bypass",1.f))return reject(__LINE__);
    // Exact impulse on both channels, across the real VST3 component and
    // controller at every supported sample rate. No PDC claim from metadata.
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        for(bool mono:{false,true}){
            auto layout=p.getBusesLayout();
            layout.inputBuses.set(0,mono?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());
            layout.outputBuses.set(0,mono?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo());
            if(!p.setBusesLayout(layout))return reject(__LINE__);
            constexpr int frames=127;
            p.setRateAndBufferSizeDetails(rate,frames);p.prepareToPlay(rate,frames);
            const int latency=p.getLatencySamples();
            if(latency!=static_cast<int>(std::lround(rate*.032)))return reject(__LINE__);
            juce::AudioBuffer<float> pcm(mono?1:2,frames);juce::MidiBuffer midi;
            int seen=0;
            for(int b=0;b<(latency+frames*3)/frames;++b){
                pcm.clear();if(!b){pcm.setSample(0,0,.25f);if(!mono)pcm.setSample(1,0,-.125f);}
                p.processBlock(pcm,midi);
                for(int i=0;i<frames;++i){
                    const bool impulse=b*frames+i==latency;
                    if(pcm.getSample(0,i)!=(impulse?.25f:0.f))return reject(__LINE__);
                    if(!mono&&pcm.getSample(1,i)!=(impulse?-.125f:0.f))return reject(__LINE__);
                    seen+=impulse?1:0;
                }
            }
            if(seen!=1)return reject(__LINE__);
            p.releaseResources();
        }
    }
    if(!prepare(p,48000.,128)||!prepare(other,48000.,128))return reject(__LINE__);
    if(!setNamed("global.bypass",0.f)||!setNamed("global.mix",0.f)||
       !setNamed("global.output",.5f))return reject(__LINE__); // -6 dB in [-24,+12]
    auto steady=[&](juce::AudioPluginInstance& a){
        juce::AudioBuffer<float> x(2,128);juce::MidiBuffer m;
        for(int block=0;block<160;++block){
            for(int i=0;i<128;++i){x.setSample(0,i,.2f);x.setSample(1,i,-.1f);}
            a.processBlock(x,m);
        }
        return x.getSample(0,127);
    };
    if(std::abs(steady(p)-.2f*std::pow(10.f,-.3f))>.0005f)return reject(__LINE__);
    juce::MemoryBlock state;p.getStateInformation(state);
    if(state.getSize()==0||state.getSize()>65536)return reject(__LINE__);
    other.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    if(std::abs(steady(other)-.2f*std::pow(10.f,-.3f))>.0005f)return reject(__LINE__);
    if(!setNamed("global.output",2.f/3.f)||std::abs(steady(p)-.2f)>.0005f||
       std::abs(steady(other)-.2f*std::pow(10.f,-.3f))>.0005f)return reject(__LINE__);
    // Loaded controller key/scale and note override travel through VST3.
    if(!setNamed("tune.key",0.f)||!setNamed("tune.scale",.5f)||
       !setNamed("scale.cs override",1.f))return reject(__LINE__);
    p.getStateInformation(state);other.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    auto* note=findParam(other,"scale.cs override");
    if(!note||note->getValue()<.5f)return reject(__LINE__);
    // MIDI note-on at offset 63 must be accepted by the loaded component.
    // Compare an armed MIDI-triggered Motion render against no MIDI, with
    // all other processing disabled. Host may translate note messages.
    p.releaseResources();other.releaseResources();
    if(!setNamed("global.mix",1.f)||!setNamed("global.output",2.f/3.f)||
       !setNamed("fx.enabled",0.f)||!setNamed("tune.enabled",0.f)||
       !setNamed("motion.trigger",.5f)||!setNamed("motion.play",1.f)||
       !setNamed("motion.scale_lock",0.f)||!setNamed("motion.step1",19.f/24.f)||
       !setNamed("motion.gate",1.f)||!setNamed("motion.rate",0.f))return reject(__LINE__);
    p.getStateInformation(state);other.setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    if(!prepare(p,48000.,128)||!prepare(other,48000.,128))return reject(__LINE__);
    juce::AudioBuffer<float> a(2,128),b(2,128);juce::MidiBuffer ma,mb;
    double difference=0,energy=0;
    for(int block=0;block<240;++block){
        for(int i=0;i<128;++i){const float x=.18f*std::sin(static_cast<float>((block*128+i)*2.*3.141592653589793*220./48000.));a.setSample(0,i,x);a.setSample(1,i,x);}
        b.makeCopyOf(a,true);ma.clear();mb.clear();
        if(block==20)ma.addEvent(juce::MidiMessage::noteOn(1,60,static_cast<juce::uint8>(100)),63);
        p.processBlock(a,ma);other.processBlock(b,mb);
        for(int i=0;i<128;++i){
            const auto x=a.getSample(0,i),y=b.getSample(0,i);
            if(!std::isfinite(x)||!std::isfinite(y))return reject(__LINE__);
            if(block>=40){difference+=(x-y)*(x-y);energy+=x*x;}
        }
    }
    if(difference<1.||energy<1.)return reject(__LINE__);
    receipt.setProperty("rappsonExactImpulseProfiles",10);
    receipt.setProperty("rappsonStateIsolation",true);
    receipt.setProperty("rappsonNoteOverrideRecall",true);
    receipt.setProperty("rappsonMidiMotionDifferenceEnergy",difference);
    p.releaseResources();other.releaseResources();return true;
}
}
int main(int argc,char** argv) {
    if(argc!=3&&argc!=4) return 2;
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File module(juce::String::fromUTF8(argv[1])), receipt(juce::String::fromUTF8(argv[2]));
    if(!module.isDirectory()||!module.hasFileExtension("vst3")||receipt.exists()) return 2;
    juce::AudioPluginFormatManager formats;
    auto format=std::make_unique<juce::VST3PluginFormat>();
    juce::OwnedArray<juce::PluginDescription> types;
    format->findAllTypesForFile(types,module.getFullPathName());
    formats.addFormat(std::move(format));
    if(types.size()!=1||types[0]->isInstrument||types[0]->uniqueId==0) return fail("discovery");
    const auto& d=*types[0];
    juce::String error;
    auto first=formats.createPluginInstance(d,48000.,128,error);
    auto second=formats.createPluginInstance(d,48000.,128,error);
    if(!first||!second) return fail("two-instance-load");
    const auto loaded=first->getPluginDescription(), loaded2=second->getPluginDescription();
    if(loaded.uniqueId!=d.uniqueId||loaded2.uniqueId!=d.uniqueId||loaded.name!=d.name||loaded.version!=d.version)
        return fail("loaded-description-mismatch");
    const auto cid=runtimeClassId(module,loaded);
    if(cid.length()!=32) return fail("actual-factory-cid");
    // Optional side-by-side admission test for the new focused product.
    // Keep the original vendor component loaded through Smart graph testing.
    std::unique_ptr<juce::AudioPluginInstance> compatibility;
    juce::MemoryBlock compatibilityState;
    juce::String compatibilityCid;
    if(argc==4){
        if(d.name!="RappSon Smart")return fail("smart-coexistence-product");
        const juce::File oldModule(juce::String::fromUTF8(argv[3]));
        juce::VST3PluginFormat oldFormat;
        juce::OwnedArray<juce::PluginDescription> oldTypes;
        oldFormat.findAllTypesForFile(oldTypes,oldModule.getFullPathName());
        if(oldTypes.size()!=1||oldTypes[0]->name!="RappSon"||oldTypes[0]->uniqueId==d.uniqueId)
            return fail("distinct-compatibility-identity");
        compatibility=formats.createPluginInstance(*oldTypes[0],48000.,128,error);
        if(!compatibility)return fail("compatibility-coexistence-load");
        compatibilityCid=runtimeClassId(oldModule,compatibility->getPluginDescription());
        if(compatibilityCid.length()!=32||compatibilityCid==cid)return fail("distinct-factory-cids");
        if(!prepare(*compatibility,48000.,128)||!render(*compatibility,48000.,128,false,false).valid)
            return fail("compatibility-coexistence-pcm");
        compatibility->getStateInformation(compatibilityState);
        if(compatibilityState.getSize()==0)return fail("compatibility-state");
        compatibility->releaseResources();
    }
    if(!prepare(*first,48000.,128)||!prepare(*second,48000.,128)) return fail("production-stereo-layout");
    auto before=render(*first,48000.,128,false,false);
    if(!before.valid) return fail("baseline-pcm");
    juce::AudioProcessorParameter* parameter=nullptr;
    if(d.name=="RappSon"||d.name=="RappSon Smart") parameter=findParam(*first,"global.output");
    else if(d.name=="ArSonEQ") {
        if(!set(findParam(*first,"Band 1 Enabled"),1.f)) return fail("eq-band-enable");
        parameter=findParam(*first,"Band 1 Gain");
    } else if(d.name=="ArSonComp") parameter=findParam(*first,"Makeup");
    else if(d.name=="ArSonVerb") parameter=findParam(*first,"Mix");
    else if(d.name=="ArSonKuPik") {
        for(const auto* name:{"Output Gain","Output","Master Gain","Makeup","Mix","Intensity","Amount"}) {
            parameter=findParam(*first,name);
            if(parameter&&!parameter->isDiscrete()) break;
            parameter=nullptr;
        }
        // Only automate a normal continuous DSP control; never touch licence,
        // activation, preset, update or payment operations.
        if(!parameter) for(auto* p:first->getParameters()) {
            const auto name=p->getName(128).toLowerCase();
            if(p->isAutomatable()&&!p->isDiscrete()&&!p->isMetaParameter()&&
                (name.contains("gain")||name.contains("mix")||name.contains("amount")||
                 name.contains("intensity")||name.contains("level"))&&
                !name.contains("match")&&!name.contains("auto")&&!name.contains("license")&&
                !name.contains("activat")&&!name.contains("payment")&&!name.contains("update")) {
                parameter=p; break;
            }
        }
    }
    if(!parameter) return fail("known-dsp-automation-control");
    const auto paramName=parameter->getName(128);
    const auto initial=parameter->getValue();
    const float changed=initial<.55f?.78f:.22f;
    if(!set(parameter,changed)) return fail("automation-readback");
    const auto wet=render(*first,48000.,128,false,false);
    if(!wet.valid||wet.delta<1.e-6) return fail("active-dsp-pcm");
    juce::MemoryBlock state;
    first->getStateInformation(state);
    if(state.getSize()==0||state.getSize()>64u*1024u*1024u) return fail("state-bound");
    second->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    auto* recalled=findParam(*second,paramName);
    if(!recalled||std::abs(recalled->getValue()-parameter->getValue())>.025f)
        return fail("state-parameter-recall");
    if(d.name=="ArSonEQ") {
        const auto* enabled=findParam(*second,"Band 1 Enabled");
        if(!enabled||enabled->getValue()<.5f) return fail("eq-enabled-recall");
    }
    const auto bypass=render(*first,48000.,128,false,true);
    if(!bypass.valid) return fail("bypass-pcm");
    first->releaseResources(); second->releaseResources();
    juce::Array<juce::var> profiles;
    for(const auto rate:{44100.,48000.,96000.}) for(const auto frames:{64,128,256}) {
        if(!prepare(*first,rate,frames)||!prepare(*second,rate,frames)) return fail("multirate-layout");
        const auto stereo=render(*first,rate,frames,false,false);
        const auto mono=render(*second,rate,frames,true,false);
        if(!stereo.valid||!mono.valid) return fail("multirate-pcm");
        auto row=std::make_unique<juce::DynamicObject>();
        row->setProperty("sampleRate",rate); row->setProperty("buffer",frames);
        row->setProperty("latencySamples",first->getLatencySamples());
        row->setProperty("stereoPeak",stereo.peak); row->setProperty("monoAdaptedPeak",mono.peak);
        profiles.add(juce::var(row.release()));
        first->releaseResources(); second->releaseResources();
    }
    if(!prepare(*first,48000.,128)) return fail("editor-prepare");
    if(!first->hasEditor()) return fail("editor-unavailable");
    for(int i=0;i<2;++i) {
        std::unique_ptr<juce::AudioProcessorEditor> editor(first->createEditorIfNeeded());
        if(!editor) return fail("editor-create-reopen");
    }
    first->releaseResources();
    auto row=std::make_unique<juce::DynamicObject>();
    row->setProperty("hostUniqueId",d.uniqueId); row->setProperty("runtimeClassId",cid);
    row->setProperty("name",d.name); row->setProperty("version",d.version);
    row->setProperty("automationParameter",paramName); row->setProperty("automationValue",changed);
    row->setProperty("stateBytes",static_cast<int>(state.getSize()));
    row->setProperty("wetDifferenceEnergy",wet.delta); row->setProperty("bypassPeak",bypass.peak);
    row->setProperty("editorCreated",true); row->setProperty("editorReopened",true);
    row->setProperty("profiles",juce::var(profiles));
    if(d.name=="RappSon"){
        first->releaseResources();second->releaseResources();
        if(!qualifyRappSon(*first,*second,*row))return fail("rappson-binary-contract");
#if defined(RAPPSON_M5_SESSION_PROBE)
        if(!qualifyRappSonSession(*first,*second,*row))return fail("rappson-m5-session-binary-contract");
#endif
        if(!prepare(*first,48000.,128)||!prepare(*second,48000.,128))return fail("rappson-graph-prepare");
        if(!set(findParam(*first,paramName),changed))return fail("rappson-graph-automation");
    }
    if (!qualifyGraph(std::move(first),std::move(second),d,paramName,changed,*row)) return fail("production-channel-aux-main-graph");
    if(compatibility){
        juce::MemoryBlock after;compatibility->getStateInformation(after);
        if(after!=compatibilityState)return fail("compatibility-state-isolation");
        row->setProperty("compatibilityRuntimeClassId",compatibilityCid);
        row->setProperty("smartCompatibilityCoexistence",true);
    }
    row->setProperty("scope","actual-factory-cid-production-stereo-layout-two-instance-automation-state-pcm-bypass-9-profiles-mono-adapted-editor-reopen; production ChannelId graph with CH/AUX/MAIN, PDC impulse, rack recall, rollback; no physical IO or full application UI/Show qualification");
    return receipt.replaceWithText(juce::JSON::toString(juce::var(row.release())))?0:9;
}
