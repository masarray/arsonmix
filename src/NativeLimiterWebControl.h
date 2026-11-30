// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/builtin_fx/LimiterProcessor.h"
#include "BuiltInFxUserPresetStore.h"

namespace armix::builtin_fx {
struct NativeLimiterWebControl final {
    using P=LimiterProcessor;
    static juce::var settings(const P::Settings& s){
        auto v=std::make_unique<juce::DynamicObject>();
        v->setProperty("gainDb",double(s.gainDb));v->setProperty("ceilingDb",double(s.ceilingDb));
        v->setProperty("releaseMs",double(s.releaseMs));v->setProperty("style",static_cast<int>(s.style));
        v->setProperty("autoRelease",s.autoRelease);return juce::var(v.release());
    }
    static std::optional<P::Settings> parse(const juce::var& v){
        if(!armix::storage::BuiltInFxUserPresetStore::validateSettings(P::catalogIdentity,v))return {};
        P::Settings s;
        s.gainDb=static_cast<float>(double(v.getProperty("gainDb",{})));s.ceilingDb=static_cast<float>(double(v.getProperty("ceilingDb",{})));
        s.releaseMs=static_cast<float>(double(v.getProperty("releaseMs",{})));s.style=static_cast<limiter::Style>(int(v.getProperty("style",{})));s.autoRelease=bool(v.getProperty("autoRelease",{}));
        return limiter::validSettings(s)?std::optional<P::Settings>{s}:std::nullopt;
    }
    static juce::var delivery(P::Delivery d){
        auto v=std::make_unique<juce::DynamicObject>();v->setProperty("profile",d.profile);
        v->setProperty("customLufs",double(d.customLufs));v->setProperty("customDbtp",double(d.customDbtp));
        v->setProperty("outputLock",d.outputLock);return juce::var(v.release());
    }
    static std::optional<P::Delivery> parseDelivery(const juce::var& v){
        if(!v.isObject()||!v.getProperty("profile",{}).isInt()||!v.getProperty("outputLock",{}).isBool())return {};
        auto numeric=[](const juce::var& x){return (x.isDouble()||x.isInt())&&std::isfinite(double(x));};
        if(!numeric(v.getProperty("customLufs",{}))||!numeric(v.getProperty("customDbtp",{})))return {};
        P::Delivery d;d.profile=int(v.getProperty("profile",{}));d.outputLock=bool(v.getProperty("outputLock",{}));
        d.customLufs=static_cast<float>(double(v.getProperty("customLufs",{})));d.customDbtp=static_cast<float>(double(v.getProperty("customDbtp",{})));return d;
    }
    static juce::var metadata(){
        auto v=std::make_unique<juce::DynamicObject>();
        juce::var presets(juce::Array<juce::var>{}),targets(juce::Array<juce::var>{});
        for(const auto& p:limiter::presets){
            auto item=std::make_unique<juce::DynamicObject>();item->setProperty("id",p.id);
            item->setProperty("name",p.name);item->setProperty("settings",settings(p.settings));presets.append(juce::var(item.release()));
        }
        for(const auto& t:P::targets){
            auto item=std::make_unique<juce::DynamicObject>();item->setProperty("name",t.name);
            item->setProperty("lufs",double(t.lufs));item->setProperty("dbtp",double(t.dbtp));targets.append(juce::var(item.release()));
        }
        v->setProperty("presets",presets);v->setProperty("targets",targets);
        return juce::var(v.release());
    }
    static juce::var finite(double n){return std::isfinite(n)?juce::var(n):juce::var{};}
    static juce::var peak(double n){return n>0?finite(20*std::log10(n)):juce::var{};}
    static juce::var analysis(const P::Analysis::Reading& m,double rate){
        auto v=std::make_unique<juce::DynamicObject>();
        const char* states[]{"unavailable","warming","measured","stale","gap"};
        v->setProperty("state",states[static_cast<unsigned>(m.state)]);
        v->setProperty("generation",juce::String(std::to_string(m.generation)));
        v->setProperty("segment",juce::String(std::to_string(m.segment)));
        v->setProperty("seconds",rate>0?double(m.frames)/rate:0.);
        v->setProperty("gaps",juce::String(std::to_string(m.gaps)));
        auto field=[&](const char* key,bool valid,double value){
            v->setProperty(key,valid?finite(value):juce::var{});
            v->setProperty(juce::String(key)+"Valid",valid);
        };
        field("m",m.momentaryValid,m.momentary);field("s",m.shortTermValid,m.shortTerm);
        field("i",m.integratedValid,m.integrated);field("lra",m.lraValid,m.lra);
        field("tp",m.windowPeakValid,m.windowPeak);field("maxTp",m.truePeakValid,m.truePeak);
        return juce::var(v.release());
    }
    static juce::var meter(P& p){
        juce::var rows(juce::Array<juce::var>{});P::Meter m;
        for(unsigned i=0;i<8&&p.popMeter(m);++i){
            auto v=std::make_unique<juce::DynamicObject>();v->setProperty("driven",peak(m.driven));
            v->setProperty("output",peak(m.output));v->setProperty("gr",m.minimumGain>0?-20*std::log10(double(m.minimumGain)):300.);
            v->setProperty("inputL",peak(m.inputL));v->setProperty("inputR",peak(m.inputR));
            v->setProperty("outputL",peak(m.outputL));v->setProperty("outputR",peak(m.outputR));
            v->setProperty("frames",static_cast<juce::int64>(m.frames));
            v->setProperty("generation",juce::String(std::to_string(m.serial)));rows.append(juce::var(v.release()));
        }
        return rows;
    }
};
} // namespace armix::builtin_fx
