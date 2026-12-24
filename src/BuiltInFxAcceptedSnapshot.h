// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BuiltInFxUserPresetStore.h"
#include "../engine/builtin_fx/ChannelEqProcessor.h"
#include "../engine/builtin_fx/GraphicEq31Processor.h"
#include "../engine/builtin_fx/ChannelCompressorProcessor.h"
#include "../engine/builtin_fx/ChannelHarmonyProcessor.h"
#include "../engine/builtin_fx/harmony_v2/HarmonyV2Processor.h"
#include "../engine/builtin_fx/VocalThrowProcessor.h"
#include "../engine/builtin_fx/DeEzzerProcessor.h"
#include "../engine/builtin_fx/EnhancerProcessor.h"
#include "AntiNoizNativeBinding.h"
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
#include "NativeLimiterWebControl.h"
#endif

// CONTROL THREAD ONLY. One portable, catalog-scoped snapshot adapter for all
// built-in insert types. A native lease + quiescent accepted DSP state MUST be
// checked by the owner before calling acceptedSettings(). This adapter never
// constructs an insert, queues audio, touches playback histories or serializes
// session-specific source ChannelIds.
namespace armix::storage {
struct BuiltInFxAcceptedSnapshot final {
    static bool matchesReady(juce::AudioProcessor* p,const juce::String& catalog) noexcept {
        if(!p)return false;
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
        if(catalog==armix::builtin_fx::LimiterProcessor::catalogIdentity){
            const auto* fx=dynamic_cast<armix::builtin_fx::LimiterProcessor*>(p);return fx&&fx->isReady();
        }
#endif
        if(catalog==armix::builtin_fx::AntiNoizProcessor::catalogIdentity) {
            const auto* an=dynamic_cast<armix::builtin_fx::AntiNoizProcessor*>(p);
            return an&&an->isReady();
        }
        if(catalog==armix::builtin_fx::ChannelEqProcessor::catalogIdentity) {
            const auto* eq=dynamic_cast<armix::builtin_fx::ChannelEqProcessor*>(p);
            return eq&&eq->isReady();
        }
        if(catalog==armix::builtin_fx::GraphicEq31Processor::catalogIdentity) {
            const auto* geq=dynamic_cast<armix::builtin_fx::GraphicEq31Processor*>(p);
            return geq&&geq->isReady();
        }
        if(catalog==armix::builtin_fx::ChannelCompressorProcessor::catalogIdentity) {
            const auto* comp=dynamic_cast<armix::builtin_fx::ChannelCompressorProcessor*>(p);
            return comp&&comp->isReady();
        }
        if(catalog==arsonmix::harmony_v2::HarmonyV2Processor::catalogIdentity){
            const auto* fx=dynamic_cast<arsonmix::harmony_v2::HarmonyV2Processor*>(p);
            return fx&&fx->isReady();
        }
        if(catalog==armix::builtin_fx::ChannelHarmonyProcessor::catalogIdentity) {
            const auto* harmony=dynamic_cast<armix::builtin_fx::ChannelHarmonyProcessor*>(p);
            return harmony&&harmony->isReady();
        }
        if(catalog==armix::builtin_fx::VocalThrowProcessor::catalogIdentity) {
            const auto* vthrow=dynamic_cast<armix::builtin_fx::VocalThrowProcessor*>(p);
            return vthrow&&vthrow->isReady();
        }
        if(catalog==armix::builtin_fx::DeEzzerProcessor::catalogIdentity) {
            const auto* dez=dynamic_cast<armix::builtin_fx::DeEzzerProcessor*>(p);
            return dez&&dez->isReady();
        }
        if(armix::builtin_fx::EnhancerProcessor::matchesCatalog(catalog)){
            const auto* e=dynamic_cast<armix::builtin_fx::EnhancerProcessor*>(p);
            return e&&e->isReady()&&(e->isV2()==(catalog==armix::builtin_fx::EnhancerProcessor::v2CatalogIdentity));
        }
        return false; // External VST3/factory identity is never admitted.
    }

    static juce::var acceptedSettings(juce::AudioProcessor* p,
                                      const juce::String& catalog) {
        if(!matchesReady(p,catalog))return {};
        if(catalog==arsonmix::harmony_v2::HarmonyV2Processor::catalogIdentity){
            const auto* fx=static_cast<arsonmix::harmony_v2::HarmonyV2Processor*>(p);
            if(!fx->stateSnapshotQuiescent())return {};
            return arsonmix::harmony_v2::PortablePreset::encode(fx->values());
        }
        if(catalog==armix::builtin_fx::AntiNoizProcessor::catalogIdentity)
            return armix::builtin_fx::AntiNoizNativeBinding::settings(
                static_cast<armix::builtin_fx::AntiNoizProcessor*>(p)->acceptedSettings());
        auto data=std::make_unique<juce::DynamicObject>();
#if defined(ARMIX_NATIVE_LIMITER_CANDIDATE)
        if(catalog==armix::builtin_fx::LimiterProcessor::catalogIdentity){
            const auto* fx=static_cast<armix::builtin_fx::LimiterProcessor*>(p);
            if(!fx->stateSnapshotQuiescent())return {};
            return armix::builtin_fx::NativeLimiterWebControl::settings(fx->accepted().settings);
        }else
#endif
        if(catalog==armix::builtin_fx::ChannelEqProcessor::catalogIdentity) {
            const auto bands=static_cast<armix::builtin_fx::ChannelEqProcessor*>(p)
                ->acceptedBands();
            juce::var items(juce::Array<juce::var>{});
            for(const auto& band:bands) {
                auto b=std::make_unique<juce::DynamicObject>();
                b->setProperty("enabled",band.enabled);
                b->setProperty("frequencyHz",band.frequencyHz);
                b->setProperty("gainDb",band.gainDb);
                b->setProperty("q",band.q);
                b->setProperty("slope",band.slope==armix::builtin_fx::Slope::db24?24:12);
                items.append(juce::var(b.release()));
            }
            data->setProperty("bands",items);
        }else if(catalog==armix::builtin_fx::GraphicEq31Processor::catalogIdentity) {
            const auto bands=static_cast<armix::builtin_fx::GraphicEq31Processor*>(p)
                ->acceptedBands();
            juce::var values(juce::Array<juce::var>{});
            for(const auto db:bands)
                values.append(static_cast<double>(db));
            data->setProperty("bands",values);
            data->setProperty("levelDb",static_cast<double>(
                static_cast<armix::builtin_fx::GraphicEq31Processor*>(p)
                ->acceptedLevelDb()));
        }else if(catalog==armix::builtin_fx::ChannelCompressorProcessor::catalogIdentity) {
            const auto v=static_cast<armix::builtin_fx::ChannelCompressorProcessor*>(p)
                ->acceptedSettings();
            data->setProperty("thresholdDb",v.thresholdDb);
            data->setProperty("ratio",v.ratio);
            data->setProperty("attackMs",v.attackMs);
            data->setProperty("releaseMs",v.releaseMs);
            data->setProperty("kneeDb",v.kneeDb);
            data->setProperty("makeupDb",v.makeupDb);
            data->setProperty("mix",v.mix);
        }else if(catalog==armix::builtin_fx::ChannelHarmonyProcessor::catalogIdentity) {
            const auto v=static_cast<armix::builtin_fx::ChannelHarmonyProcessor*>(p)
                ->acceptedSettings();
            data->setProperty("key",v.key);
            data->setProperty("scale",v.scale);
            data->setProperty("voices",v.voices);
            data->setProperty("voiceMode",v.voiceMode);
            data->setProperty("correction",v.correction);
            data->setProperty("wet",v.wet);
            data->setProperty("space",v.space);
            data->setProperty("color",v.color);
            data->setProperty("gainDb",v.gainDb);
            // Music source ChannelId is session-bound and excluded.
        }else if(catalog==armix::builtin_fx::VocalThrowProcessor::catalogIdentity) {
            const auto v=static_cast<armix::builtin_fx::VocalThrowProcessor*>(p)
                ->acceptedSettings();
            data->setProperty("mode",v.mode);
            data->setProperty("bpm",v.bpm);
            data->setProperty("division",v.division);
            data->setProperty("repeats",v.repeats);
            data->setProperty("captureMs",v.captureMs);
            data->setProperty("silenceMs",v.silenceMs);
            data->setProperty("thresholdDb",v.thresholdDb);
            data->setProperty("wet",v.wet);
            data->setProperty("decay",v.decay);
            data->setProperty("ducking",v.ducking);
            // Music source ChannelId, detected BPM and echo history excluded.
        }else if(catalog==armix::builtin_fx::DeEzzerProcessor::catalogIdentity) {
            auto* dez=static_cast<armix::builtin_fx::DeEzzerProcessor*>(p);
            if(!dez->stateSnapshotQuiescent())return {};
            const auto v=dez->readback().settings;
            data->setProperty("amount",v.amount);
            data->setProperty("sensitivity",v.sensitivity);
            data->setProperty("rangeDb",v.rangeDb);
            data->setProperty("mode",v.mode==armix::builtin_fx::de_ezzer::Mode::Auto?"Auto":"Voice");
            data->setProperty("shape",v.shape==armix::builtin_fx::de_ezzer::Shape::Shelf?"Shelf":"Focused");
        }else if(armix::builtin_fx::EnhancerProcessor::matchesCatalog(catalog)){
            auto* e=static_cast<armix::builtin_fx::EnhancerProcessor*>(p);
            if(!e->stateSnapshotQuiescent())return {};
            const auto v=e->accepted();
            data->setProperty("amount",v.amount);data->setProperty("bass",v.bass);
            data->setProperty("body",v.body);data->setProperty("detail",v.detail);
            data->setProperty("width",v.width);data->setProperty("trimDb",v.trimDb);
            data->setProperty("smart",v.smart);
        }else return {};
        const juce::var result(data.release());
        return BuiltInFxUserPresetStore::validateSettings(catalog,result)?
               result:juce::var{};
    }
};
} // namespace armix::storage
