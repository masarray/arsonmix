// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../engine/builtin_fx/EnhancerProcessor.h"
#include "../engine/builtin_fx/enhancer/Presets.h"
#include <juce_core/juce_core.h>
namespace armix::builtin_fx::enhancer::bridge {
inline juce::String decimal(std::uint64_t v){return juce::String(std::to_string(v));}
inline bool decimal(const juce::var& v,std::uint64_t& out){
    if(!v.isString())return false;
    const auto s=v.toString();
    if(s.isEmpty()||s.length()>20||(s.length()>1&&s[0]=='0'))return false;
    std::uint64_t n=0;
    for(auto c:s){if(c<'0'||c>'9')return false;const auto d=std::uint64_t(c-'0');
        if(n>(std::numeric_limits<std::uint64_t>::max()-d)/10)return false;n=n*10+d;}
    out=n;return true;
}
inline bool decodeParams(const juce::var& raw,Parameters& out){
    if(!raw.isObject()||raw.getDynamicObject()->getProperties().size()!=7)return false;
    Parameters p;
    const auto number=[&](const char* name,float& v,double lo,double hi){
        const auto x=raw.getProperty(name,{});
        if(!x.isDouble()&&!x.isInt())return false;
        const double d=static_cast<double>(x);
        if(!std::isfinite(d)||d<lo||d>hi)return false;
        v=static_cast<float>(d);return true;};
    const auto smart=raw.getProperty("smart",{});
    if(!number("amount",p.amount,0,1)||!number("bass",p.bass,0,1)||
       !number("body",p.body,0,1)||!number("detail",p.detail,0,1)||
       !number("width",p.width,0,1)||!number("trimDb",p.trimDb,-12,6)||!smart.isBool())return false;
    p.smart=static_cast<bool>(smart);if(!p.valid())return false;out=p;return true;
}
inline juce::var encode(Parameters p){
    auto o=std::make_unique<juce::DynamicObject>();
    o->setProperty("amount",p.amount);o->setProperty("bass",p.bass);o->setProperty("body",p.body);
    o->setProperty("detail",p.detail);o->setProperty("width",p.width);o->setProperty("trimDb",p.trimDb);
    o->setProperty("smart",p.smart);return juce::var(o.release());
}
inline juce::var snapshot(EnhancerProcessor& p,bool includePresets){
    auto o=std::make_unique<juce::DynamicObject>();
    o->setProperty("instance",decimal(p.instance()));o->setProperty("epoch",decimal(p.epoch()));
    o->setProperty("revision",decimal(p.revision()));o->setProperty("params",encode(p.accepted()));
    if(includePresets){
        juce::Array<juce::var> a;
        for(const auto& preset:presets){
            auto v=std::make_unique<juce::DynamicObject>();
            v->setProperty("id",juce::String(std::string(preset.id)));
            v->setProperty("name",juce::String(std::string(preset.name)));
            v->setProperty("params",encode(preset.params));a.add(juce::var(v.release()));
        }
        o->setProperty("presets",juce::var(a));
    }
    Insert::Observation observation;
    if(p.pollObservation(observation)&&observation.epoch==p.epoch()){
        auto m=std::make_unique<juce::DynamicObject>();
        m->setProperty("frames",decimal(observation.frames));
        m->setProperty("peakL",observation.peakL);m->setProperty("peakR",observation.peakR);
        m->setProperty("bypassed",observation.bypassed);
        o->setProperty("meter",juce::var(m.release()));
    }
    p.requestObservation();return juce::var(o.release());
}
inline bool decodeCommand(const juce::var& raw,const EnhancerProcessor& p,Control::Command& out){
    std::uint64_t instance=0,epoch=0,base=0;
    Parameters params;
    if(!raw.isObject()||!decimal(raw.getProperty("instance",{}),instance)||instance!=p.instance()||
       !decimal(raw.getProperty("epoch",{}),epoch)||epoch!=p.epoch()||
       !decimal(raw.getProperty("baseRevision",{}),base)||base!=p.revision()||
       base==std::numeric_limits<std::uint64_t>::max()||!decodeParams(raw.getProperty("params",{}),params))return false;
    out={epoch,base+1,params};return true;
}
}
