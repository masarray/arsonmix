// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "../engine/builtin_fx/ChannelEqProcessor.h"
#include "../engine/builtin_fx/ChannelCompressorProcessor.h"
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
#include "../engine/builtin_fx/LimiterProcessor.h"
#endif
#include "../engine/builtin_fx/AutoDuckerProcessor.h"
#include "../engine/builtin_fx/AntiNoizProcessor.h"
#include "../engine/builtin_fx/GraphicEq31Processor.h"
#if defined(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
#include "../engine/builtin_fx/DynamicEqProcessor.h"
#endif
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#if defined(ARMIX_NATIVE_BENDER_CANDIDATE)
#include "../engine/builtin_fx/BenderProcessor.h"
#endif
#if defined(ARMIX_NATIVE_OPTIC_CANDIDATE)
#include "../engine/builtin_fx/OpticProcessor.h"
#endif
#if defined(ARMIX_NATIVE_MULTIBAND_CANDIDATE)
#include "../engine/builtin_fx/MultibandProcessor.h"
#endif
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
#include "../engine/builtin_fx/RappSonProcessor.h"
#endif
#if defined(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
#include "../engine/builtin_fx/AntiValsProcessor.h"
#endif
#include "../engine/builtin_fx/harmony_v2/HarmonyV2Processor.h"
#include "../engine/builtin_fx/VocalThrowProcessor.h"
#include "../engine/builtin_fx/vocal_delay/JuceVocalDelayProcessor.h"
#include "../engine/builtin_fx/VocalReverbProcessor.h"
#include "../engine/builtin_fx/GuitarRigEditor.h"
#include "../engine/builtin_fx/SonKuSpatialProcessor.h"
#include "../engine/builtin_fx/DeEzzerProcessor.h"
#include "../engine/builtin_fx/EnhancerProcessor.h"
#include "../engine/builtin_fx/KeyControlProcessor.h"
#if defined(ARMIX_IMMERSIB_RELEASE_CANDIDATE) && ARMIX_IMMERSIB_RELEASE_CANDIDATE
#include "../engine/builtin_fx/ImerSipP92Processor.h"
#endif
#include "../engine/core/PreparedMixerBlock.h"
#include <array>
#include <cmath>
#include <memory>
#include <span>
#include <string_view>

namespace armix::builtin_fx {
// Control-side registration shared by live insert, offline edit and restore.
// The descriptor does not own a processor, callback, editor or render graph.
struct NativeBuiltInFx {
    using Prepare=std::unique_ptr<juce::AudioProcessor>(*)(double,int,const void*,int);
    const char* id;
    const char* name;
    const char* category;
    bool showInPicker;
    double minimumLiveRate;
    double maximumLiveRate;
    const char* hostUnavailable;
    const char* deviceChanged;
    const char* unsupportedFormat;
    const char* prepareRejected;
    const char* prepareException;
    const char* restoreRejected;
    Prepare prepare;
};

template<class Processor>
std::unique_ptr<juce::AudioProcessor> prepareNativeBuiltInFx(
        double rate,int frames,const void* state,int bytes) {
    // State bytes are CONTROL-only. A missing pointer with a positive size
    // must never be mistaken for a valid default, especially during restore.
    // Reject malformed device formats BEFORE constructing any DSP/hosted
    // processor. This is shared by EQ, Compressor, Harmonice, Vocal Delay,
    // offline .smix restore and future built-in catalog entries. A corrupt
    // rate/quantum must not cause extreme allocation inside prepareToPlay.
    // 16-frame ASIO is deliberately valid at the universal host boundary;
    // a processor may impose stricter limits via its own isReady() policy.
    if(!std::isfinite(rate) || rate<8000. || rate>384000. ||
       frames<16 || frames>armix::mixer::PreparedMixerBlock::hardFrameLimit ||
       bytes<0 || bytes>8*1024*1024 ||
       (state==nullptr && bytes!=0) || (state!=nullptr && bytes==0))
        return {};
    auto processor=std::make_unique<Processor>();
    // Direct native construction does not pass through JUCE's plug-in
    // format wrapper. Some processors implement prepareToPlay without
    // publishing base metadata; the host must supply the verified rate.
    // Used by the shared bypass envelope and normalized workload budget.
    processor->setRateAndBufferSizeDetails(rate,frames);
    processor->prepareToPlay(rate,frames);
    if(!processor->isReady() || (state && !processor->restoreUnpublishedState(state,bytes)))
        return {};
    if constexpr(requires(Processor& p,typename Processor::Completion& receipt){
        p.pollCompletion(receipt);
        p.template bindDetachedReceiptAdapter<Processor>();
    })processor->template bindDetachedReceiptAdapter<Processor>();
    return processor;
}

// ArSonVerb P8 first-callback safety: unlike historical generic adapters,
// restore preset targets BEFORE Engine::prepare() precomputes coefficients.
// This function runs on CONTROL, never the primary ASIO callback.
inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalReverbMode(
        double rate,int frames,const void* state,int bytes,bool wetReturn,bool alosis=false) {
    if(!std::isfinite(rate)||rate<8000.||rate>192000.||
       frames<16||frames>armix::mixer::PreparedMixerBlock::hardFrameLimit||
       bytes<0||bytes>8*1024*1024||
       (state==nullptr&&bytes!=0)||(state!=nullptr&&bytes==0))
        return {};
    auto p=std::make_unique<VocalReverbProcessor>(wetReturn,alosis);
    if(state&&!p->restoreUnpublishedState(state,bytes))return {};
    p->prepareToPlay(rate,frames);
    if(!p->isReady())return {};
    return p;
}

inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalReverb(
        double rate,int frames,const void* state,int bytes) {
    return prepareNativeVocalReverbMode(rate,frames,state,bytes,false);
}
inline std::unique_ptr<juce::AudioProcessor> prepareNativeAlosisReverb(
        double rate,int frames,const void* state,int bytes) {
    return prepareNativeVocalReverbMode(rate,frames,state,bytes,false,true);
}
inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalReverbReturn(
        double rate,int frames,const void* state,int bytes) {
    return prepareNativeVocalReverbMode(rate,frames,state,bytes,true);
}

// Continuous delay is a distinct catalog identity; old Vocal Throw remains
// hidden and restores its original AVTH v1 semantics without any type cast.
inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalDelayMode(
        double rate,int frames,const void* state,int bytes,bool wetOnly) {
    if(!vocal_delay::validRate(rate)||frames<16||
       frames>armix::mixer::PreparedMixerBlock::hardFrameLimit||
       (state==nullptr?bytes!=0:bytes!=48))return {};
    auto p=std::make_unique<vocal_delay::JuceVocalDelayProcessor>(wetOnly);
    if(!p->useHostLocalMailbox()||(state&&!p->restoreUnpublishedState(state,bytes)))return {};
    p->prepareToPlay(rate,frames);
    if(!p->isReady())return {};
    return p;
}

inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalDelay(
        double rate,int frames,const void* state,int bytes) {
    return prepareNativeVocalDelayMode(rate,frames,state,bytes,false);
}
inline std::unique_ptr<juce::AudioProcessor> prepareNativeVocalDelayReturn(
        double rate,int frames,const void* state,int bytes) {
    return prepareNativeVocalDelayMode(rate,frames,state,bytes,true);
}

inline constexpr std::array nativeBuiltInFx{
#if defined(ARMIX_NATIVE_KEYCONTROL_CANDIDATE)
    NativeBuiltInFx{KeyControlProcessor::catalogIdentity,"KeyControl","Utility",true,44100.,96000.,
        "NATIVE_KEYCONTROL_HOST_UNAVAILABLE","NATIVE_KEYCONTROL_DEVICE_CHANGED",
        "NATIVE_KEYCONTROL_UNSUPPORTED_AUDIO_FORMAT","NATIVE_KEYCONTROL_PREPARE_OR_PDC_REJECTED",
        "NATIVE_KEYCONTROL_PREPARE_EXCEPTION","Saved KeyControl state rejected; graph unchanged",
        prepareNativeBuiltInFx<KeyControlProcessor>},
#endif
    NativeBuiltInFx{ChannelEqProcessor::catalogIdentity,"Parametric EQ","EQ",true,8000.,384000.,
        "NATIVE_EQ_HOST_UNAVAILABLE","NATIVE_EQ_DEVICE_CHANGED",
        "NATIVE_EQ_UNSUPPORTED_AUDIO_FORMAT","NATIVE_EQ_PREPARE_REJECTED",
        "NATIVE_EQ_PREPARE_EXCEPTION","Saved native EQ state rejected; graph unchanged",
        prepareNativeBuiltInFx<ChannelEqProcessor>},
#if defined(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
    NativeBuiltInFx{DynamicEqProcessor::catalogIdentity,"Dynamic EQ","EQ",true,8000.,384000.,
        "NATIVE_DEQ_HOST_UNAVAILABLE","NATIVE_DEQ_DEVICE_CHANGED",
        "NATIVE_DEQ_UNSUPPORTED_AUDIO_FORMAT","NATIVE_DEQ_PREPARE_REJECTED",
        "NATIVE_DEQ_PREPARE_EXCEPTION","Saved Dynamic EQ state rejected; graph unchanged",
        prepareNativeBuiltInFx<DynamicEqProcessor>},
#endif
    NativeBuiltInFx{GraphicEq31Processor::catalogIdentity,"Graphic EQ 31","EQ",true,8000.,384000.,
        "NATIVE_GEQ31_HOST_UNAVAILABLE","NATIVE_GEQ31_DEVICE_CHANGED",
        "NATIVE_GEQ31_UNSUPPORTED_AUDIO_FORMAT","NATIVE_GEQ31_PREPARE_REJECTED",
        "NATIVE_GEQ31_PREPARE_EXCEPTION","Saved Graphic EQ 31 state rejected; graph unchanged",
        prepareNativeBuiltInFx<GraphicEq31Processor>},
    NativeBuiltInFx{ChannelCompressorProcessor::catalogIdentity,"Compressor","Dynamics",true,8000.,384000.,
        "NATIVE_COMP_HOST_UNAVAILABLE","NATIVE_COMP_DEVICE_CHANGED",
        "NATIVE_COMP_UNSUPPORTED_AUDIO_FORMAT","NATIVE_COMP_PREPARE_REJECTED",
        "NATIVE_COMP_PREPARE_EXCEPTION","Saved native Compressor state rejected; graph unchanged",
        prepareNativeBuiltInFx<ChannelCompressorProcessor>},
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
    NativeBuiltInFx{LimiterProcessor::catalogIdentity,"Limiter","Dynamics",true,8000.,192000.,
        "NATIVE_LIMITER_HOST_UNAVAILABLE","NATIVE_LIMITER_DEVICE_CHANGED",
        "NATIVE_LIMITER_UNSUPPORTED_AUDIO_FORMAT","NATIVE_LIMITER_PREPARE_REJECTED",
        "NATIVE_LIMITER_PREPARE_EXCEPTION","Saved native Limiter state rejected; graph unchanged",
        prepareNativeBuiltInFx<LimiterProcessor>},
#endif
    NativeBuiltInFx{AutoDuckerProcessor::catalogIdentity,"Auto Ducker","Dynamics",true,8000.,384000.,
        "NATIVE_DUCKER_HOST_UNAVAILABLE","NATIVE_DUCKER_DEVICE_CHANGED",
        "NATIVE_DUCKER_UNSUPPORTED_AUDIO_FORMAT","NATIVE_DUCKER_PREPARE_REJECTED",
        "NATIVE_DUCKER_PREPARE_EXCEPTION","Saved Auto Ducker state rejected; graph unchanged",
        prepareNativeBuiltInFx<AutoDuckerProcessor>},
    NativeBuiltInFx{AntiNoizProcessor::catalogIdentity,"Anti Noiz","Dynamics",true,44100.,96000.,
        "NATIVE_AN_HOST_UNAVAILABLE","NATIVE_AN_DEVICE_CHANGED",
        "NATIVE_AN_UNSUPPORTED_AUDIO_FORMAT","NATIVE_AN_PREPARE_OR_PDC_REJECTED",
        "NATIVE_AN_PREPARE_EXCEPTION","Saved Anti Noiz state rejected; graph unchanged",
        prepareNativeBuiltInFx<AntiNoizProcessor>},
#if defined(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
    NativeBuiltInFx{AntiValsProcessor::catalogIdentity,"AntiVals","Utility",true,44100.,96000.,
        "NATIVE_AV_HOST_UNAVAILABLE","NATIVE_AV_DEVICE_CHANGED",
        "NATIVE_AV_UNSUPPORTED_AUDIO_FORMAT","NATIVE_AV_PREPARE_REJECTED",
        "NATIVE_AV_PREPARE_EXCEPTION","Saved AntiVals state rejected; graph unchanged",
        prepareNativeBuiltInFx<AntiValsProcessor>},
#endif
#if defined(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    NativeBuiltInFx{RappSonProcessor::catalogIdentity,"RappSon Smart","Utility",true,32000.,192000.,
        "NATIVE_RAPPSON_HOST_UNAVAILABLE","NATIVE_RAPPSON_DEVICE_CHANGED",
        "NATIVE_RAPPSON_UNSUPPORTED_AUDIO_FORMAT","NATIVE_RAPPSON_PREPARE_OR_PDC_REJECTED",
        "NATIVE_RAPPSON_PREPARE_EXCEPTION","Saved RappSon state rejected; graph unchanged",
        prepareNativeBuiltInFx<RappSonProcessor>},
#endif
#if defined(ARMIX_NATIVE_BENDER_CANDIDATE)
    NativeBuiltInFx{BenderProcessor::catalogIdentity,"ArSon Bender FLUX","Utility",true,44100.,96000.,
        "NATIVE_BENDER_HOST_UNAVAILABLE","NATIVE_BENDER_DEVICE_CHANGED",
        "NATIVE_BENDER_UNSUPPORTED_AUDIO_FORMAT","NATIVE_BENDER_PREPARE_OR_PDC_REJECTED",
        "NATIVE_BENDER_PREPARE_EXCEPTION","Saved FLUX state rejected; graph unchanged",
        prepareNativeBuiltInFx<BenderProcessor>},
#endif
#if defined(ARMIX_NATIVE_OPTIC_CANDIDATE)
    NativeBuiltInFx{OpticProcessor::catalogIdentity,"Voice Changer","Utility",true,32000.,192000.,
        "NATIVE_OPTIC_HOST_UNAVAILABLE","NATIVE_OPTIC_DEVICE_CHANGED",
        "NATIVE_OPTIC_UNSUPPORTED_AUDIO_FORMAT","NATIVE_OPTIC_PREPARE_OR_PDC_REJECTED",
        "NATIVE_OPTIC_PREPARE_EXCEPTION","Saved Voice Changer state rejected; graph unchanged",
        prepareNativeBuiltInFx<OpticProcessor>},
#endif
#if defined(ARMIX_NATIVE_MULTIBAND_CANDIDATE)
    NativeBuiltInFx{MultibandProcessor::catalogIdentity,"Multiband Dynamics","Dynamics",true,32000.,192000.,
        "NATIVE_MULTIBAND_HOST_UNAVAILABLE","NATIVE_MULTIBAND_DEVICE_CHANGED",
        "NATIVE_MULTIBAND_UNSUPPORTED_AUDIO_FORMAT","NATIVE_MULTIBAND_PREPARE_OR_PDC_REJECTED",
        "NATIVE_MULTIBAND_PREPARE_EXCEPTION","Saved Multiband Dynamics state rejected; graph unchanged",
        prepareNativeBuiltInFx<MultibandProcessor>},
#endif
    NativeBuiltInFx{ChannelHarmonyProcessor::catalogIdentity,"Harmonice","Utility",true,32000.,192000.,
        "NATIVE_HARMONY_HOST_UNAVAILABLE","NATIVE_HARMONY_DEVICE_CHANGED",
        "NATIVE_HARMONY_UNSUPPORTED_AUDIO_FORMAT","NATIVE_HARMONY_PREPARE_OR_PDC_REJECTED",
        "NATIVE_HARMONY_PREPARE_EXCEPTION","Saved native Harmony state rejected; graph unchanged",
        prepareNativeBuiltInFx<ChannelHarmonyProcessor>},
#if defined(ARMIX_NATIVE_HARMONY_V2_CANDIDATE)
    NativeBuiltInFx{arsonmix::harmony_v2::HarmonyV2Processor::catalogIdentity,
        "Harmony V2","Utility",
#if defined(ARMIX_HARMONY_V2_NATIVE_EDITOR)
        true,
#else
        false,
#endif
        32000.,192000.,
        "NATIVE_HARMONY_V2_HOST_UNAVAILABLE","NATIVE_HARMONY_V2_DEVICE_CHANGED",
        "NATIVE_HARMONY_V2_UNSUPPORTED_AUDIO_FORMAT","NATIVE_HARMONY_V2_PREPARE_REJECTED",
        "NATIVE_HARMONY_V2_PREPARE_EXCEPTION","Saved Harmony V2 state rejected; graph unchanged",
        prepareNativeBuiltInFx<arsonmix::harmony_v2::HarmonyV2Processor>},
#endif
    NativeBuiltInFx{VocalThrowProcessor::catalogIdentity,"Vocal Throw","Utility",true,8000.,192000.,
        "NATIVE_THROW_HOST_UNAVAILABLE","NATIVE_THROW_DEVICE_CHANGED",
        "NATIVE_THROW_UNSUPPORTED_AUDIO_FORMAT","NATIVE_THROW_PREPARE_REJECTED",
        "NATIVE_THROW_PREPARE_EXCEPTION","Saved native Vocal Throw state rejected; graph unchanged",
        prepareNativeBuiltInFx<VocalThrowProcessor>},
    NativeBuiltInFx{vocal_delay::JuceVocalDelayProcessor::catalogIdentity,"Vocal Delay","Utility",true,8000.,192000.,
        "NATIVE_VD_HOST_UNAVAILABLE","NATIVE_VD_DEVICE_CHANGED",
        "NATIVE_VD_UNSUPPORTED_AUDIO_FORMAT","NATIVE_VD_PREPARE_REJECTED",
        "NATIVE_VD_PREPARE_EXCEPTION","Saved continuous Vocal Delay state rejected; graph unchanged",
        prepareNativeVocalDelay},
    NativeBuiltInFx{vocal_delay::JuceVocalDelayProcessor::wetReturnIdentity,"Vocal Delay Return","Utility",true,8000.,192000.,
        "NATIVE_VD_RETURN_HOST_UNAVAILABLE","NATIVE_VD_RETURN_DEVICE_CHANGED",
        "NATIVE_VD_RETURN_UNSUPPORTED_AUDIO_FORMAT","NATIVE_VD_RETURN_PREPARE_REJECTED",
        "NATIVE_VD_RETURN_PREPARE_EXCEPTION","Saved Vocal Delay Return rejected; graph unchanged",
        prepareNativeVocalDelayReturn},
    NativeBuiltInFx{VocalReverbProcessor::catalogIdentity,"Reverb-Sis","Reverb",true,8000.,192000.,
        "NATIVE_VREV_HOST_UNAVAILABLE","NATIVE_VREV_DEVICE_CHANGED",
        "NATIVE_VREV_UNSUPPORTED_AUDIO_FORMAT","NATIVE_VREV_PREPARE_REJECTED",
        "NATIVE_VREV_PREPARE_EXCEPTION","Saved Reverb-Sis state rejected; graph unchanged",
        prepareNativeVocalReverb},
    NativeBuiltInFx{VocalReverbProcessor::alosisIdentity,"Alosis Reverb","Reverb",true,8000.,192000.,
        "NATIVE_ALOSIS_HOST_UNAVAILABLE","NATIVE_ALOSIS_DEVICE_CHANGED",
        "NATIVE_ALOSIS_UNSUPPORTED_AUDIO_FORMAT","NATIVE_ALOSIS_PREPARE_REJECTED",
        "NATIVE_ALOSIS_PREPARE_EXCEPTION","Saved Alosis Reverb state rejected; graph unchanged",
        prepareNativeAlosisReverb},
    NativeBuiltInFx{VocalReverbProcessor::wetReturnIdentity,"Reverb-Sis Return","Reverb",false,8000.,192000.,
        "NATIVE_VREV_RETURN_HOST_UNAVAILABLE","NATIVE_VREV_RETURN_DEVICE_CHANGED",
        "NATIVE_VREV_RETURN_UNSUPPORTED_AUDIO_FORMAT","NATIVE_VREV_RETURN_PREPARE_REJECTED",
        "NATIVE_VREV_RETURN_PREPARE_EXCEPTION","Saved Reverb-Sis Return rejected; graph unchanged",
        prepareNativeVocalReverbReturn},
    NativeBuiltInFx{SonKuSpatialProcessor::catalogIdentity,"8D-SonKu","Spatial",true,44100.,48000.,
        "NATIVE_SONKU_HOST_UNAVAILABLE","NATIVE_SONKU_DEVICE_CHANGED",
        "NATIVE_SONKU_UNSUPPORTED_AUDIO_FORMAT","NATIVE_SONKU_PREPARE_REJECTED",
        "NATIVE_SONKU_PREPARE_EXCEPTION","Saved 8D-SonKu state rejected; graph unchanged",
        prepareNativeBuiltInFx<SonKuSpatialProcessor>},
#if defined(ARMIX_IMMERSIB_RELEASE_CANDIDATE) && ARMIX_IMMERSIB_RELEASE_CANDIDATE
    NativeBuiltInFx{ImerSipP92Processor::catalogIdentity,
        ImerSipP92Processor::productDisplayName,"Spatial",true,44100.,48000.,
        "NATIVE_IMERSIP_HOST_UNAVAILABLE","NATIVE_IMERSIP_DEVICE_CHANGED",
        "NATIVE_IMERSIP_UNSUPPORTED_AUDIO_FORMAT","NATIVE_IMERSIP_PREPARE_REJECTED",
        "NATIVE_IMERSIP_PREPARE_EXCEPTION",
        "Saved ImmerSIB IMRS state rejected; graph unchanged",
        prepareNativeBuiltInFx<ImerSipP92Processor>},
#endif
    NativeBuiltInFx{GuitarRigProcessor::catalogIdentity,"Guitar FX Rig","Guitar",true,32000.,192000.,
        "NATIVE_GFX_HOST_UNAVAILABLE","NATIVE_GFX_DEVICE_CHANGED",
        "NATIVE_GFX_UNSUPPORTED_AUDIO_FORMAT","NATIVE_GFX_PREPARE_REJECTED",
        "NATIVE_GFX_PREPARE_EXCEPTION","Saved Guitar FX Rig state rejected; graph unchanged",
        prepareNativeBuiltInFx<GuitarRigProcessor>},
    NativeBuiltInFx{DeEzzerProcessor::catalogIdentity,"de-Ezzer","Dynamics",true,44100.,96000.,
        "NATIVE_DEZ_HOST_UNAVAILABLE","NATIVE_DEZ_DEVICE_CHANGED",
        "NATIVE_DEZ_UNSUPPORTED_AUDIO_FORMAT","NATIVE_DEZ_PREPARE_REJECTED",
        "NATIVE_DEZ_PREPARE_EXCEPTION","Saved de-Ezzer state rejected; graph unchanged",
        prepareNativeBuiltInFx<DeEzzerProcessor>},
#if defined(ARMIX_NATIVE_ENHANCER_CANDIDATE)
    // Private FIELD listening candidate; not yet publicly admitted.
    NativeBuiltInFx{EnhancerProcessor::catalogIdentity,"Enhancer","Utility",true,44100.,192000.,
        "NATIVE_ENHANCER_HOST_UNAVAILABLE","NATIVE_ENHANCER_DEVICE_CHANGED",
        "NATIVE_ENHANCER_UNSUPPORTED_AUDIO_FORMAT","NATIVE_ENHANCER_PREPARE_REJECTED",
        "NATIVE_ENHANCER_PREPARE_EXCEPTION","Saved Enhancer state rejected; graph unchanged",
        prepareNativeBuiltInFx<EnhancerProcessor>},
    NativeBuiltInFx{EnhancerV2Processor::catalogIdentity,"Enhancer V2","Utility",true,44100.,192000.,
        "NATIVE_ENHANCER_HOST_UNAVAILABLE","NATIVE_ENHANCER_DEVICE_CHANGED",
        "NATIVE_ENHANCER_UNSUPPORTED_AUDIO_FORMAT","NATIVE_ENHANCER_PREPARE_REJECTED",
        "NATIVE_ENHANCER_PREPARE_EXCEPTION","Saved Enhancer V2 state rejected; graph unchanged",
        prepareNativeBuiltInFx<EnhancerV2Processor>},
#endif
};

// Compile-time registration contract: one stable catalog identity per FX,
// with one prepare function and a bounded device-rate policy. The same
// validator is usable by a fixture registry without adding a product host
// branch or touching the realtime callback.
constexpr bool validNativeBuiltInFxCatalog(std::span<const NativeBuiltInFx> registry) {
    if(registry.empty())return false;
    for(std::size_t i=0;i<registry.size();++i) {
        const auto& fx=registry[i];
        if(!fx.id || !fx.name || !fx.category || !fx.prepare ||
           std::string_view(fx.id).empty() ||
           std::string_view(fx.name).empty() ||
           std::string_view(fx.category).empty() ||
           !(fx.minimumLiveRate>=8000.) ||
           !(fx.maximumLiveRate>=fx.minimumLiveRate) ||
           !(fx.maximumLiveRate<=384000.))
            return false;
        for(std::size_t j=i+1;j<registry.size();++j)
            if(registry[j].id && std::string_view(fx.id)==registry[j].id)
                return false;
    }
    return true;
}
static_assert(validNativeBuiltInFxCatalog(nativeBuiltInFx));
#if defined(ARMIX_MULTIBAND_FIELD_SMOKE)
// The full Windows WebView candidate must never silently lose a processor.
// AntiVals requires a separate exact licensed checkout and opt-in; the
// standard FIELD workflow does not supply it. All other 26 entries remain mandatory.
#if defined(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
static_assert(nativeBuiltInFx.size()==27,"Incomplete integrated WebView native FX registry (AntiVals)");
#else
static_assert(nativeBuiltInFx.size()==26,"Incomplete integrated WebView native FX registry");
#endif
#endif

#if defined(ARMIX_M9_BETA_QUALIFICATION)
constexpr bool hasM9PickerFx(std::string_view id) {
    for(const auto& fx:nativeBuiltInFx)
        if(id==fx.id && fx.showInPicker)
            return true;
    return false;
}
constexpr bool hasM9RegisteredFx(std::string_view id) {
    for(const auto& fx:nativeBuiltInFx)
        if(id==fx.id)
            return true;
    return false;
}
static_assert(hasM9PickerFx("armix.builtin.antivals.v1"));
static_assert(hasM9PickerFx("armix.builtin.harmony-v2.v1"));
static_assert(hasM9PickerFx("armix.builtin.8d-sonku.v1"));
static_assert(hasM9PickerFx("armix.builtin.imersip.v1"));
static_assert(!hasM9RegisteredFx("armix.builtin.limiter.v1"));
static_assert(!hasM9RegisteredFx("armix.builtin.enhancer.v1"));
static_assert(!hasM9RegisteredFx("armix.builtin.key-control.v1"));
#if !defined(ARMIX_SONKU_NATIVE_GUI_PILOT)
#error M9 qualification requires the native SonKu editor
#endif
#endif


// One lookup contract for production registration and isolated extension
// fixtures. Catalog IDs are exact and are never inferred from a slot index.
inline const NativeBuiltInFx* findNativeBuiltInFxIn(
        std::span<const NativeBuiltInFx> registry,const juce::String& id) {
    if(id.isEmpty())return nullptr;
    for(const auto& fx:registry)
        if(fx.id && id==fx.id)return &fx;
    return nullptr;
}
inline const NativeBuiltInFx* findNativeBuiltInFx(const juce::String& id) {
    return findNativeBuiltInFxIn(nativeBuiltInFx,id);
}
} // namespace armix::builtin_fx
