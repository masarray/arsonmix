// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <bitset>
#include <cmath>
#include <optional>

namespace armix::native_mixer {
struct AudioPinDraft {
    static constexpr int limit=64;
    using Mask=std::bitset<limit>;
    using Masks=std::array<Mask,2>;
    std::array<juce::StringArray,2> names;
    Masks installed{},staged{};
    juce::var opened;

    static std::optional<Mask> parseMask(const juce::var& value,int size){
        const auto* entries=value.getArray();if(!entries||size<0||size>limit)return {};
        Mask result;
        for(const auto& item:*entries){
            const auto v=integer(item);
            if(!v||*v>=size||result.test(static_cast<size_t>(*v)))return {};
            result.set(static_cast<size_t>(*v));
        }
        return result;
    }
    static std::optional<juce::int64> integer(const juce::var& v){
        if(!(v.isInt()||v.isInt64()||v.isDouble()))return {};
        const auto n=double(v);
        if(!std::isfinite(n)||n<0||n>9007199254740991.||std::floor(n)!=n)return {};
        return static_cast<juce::int64>(n);
    }
    static juce::var pins(const Mask& mask){
        juce::Array<juce::var> a;
        for(int i=0;i<limit;++i)if(mask.test(static_cast<size_t>(i)))a.add(i);
        return juce::var(a);
    }
    static std::optional<AudioPinDraft> read(const juce::var& inventory){
        const auto a=inventory.getProperty("active",{});
        if(inventory.getProperty("driverReadbackStale",{})!=juce::var(false)||
           a.getProperty("driverReadbackStale",{})!=juce::var(false)||
           a.getProperty("open",{})!=juce::var(true)||
           !integer(a.getProperty("deviceGeneration",{}))||
           a.getProperty("backend",{}).toString().isEmpty()||
           a.getProperty("playbackDevice",{}).toString().isEmpty())return {};
        const auto rate=a.getProperty("rate",{});
        const auto buffer=integer(a.getProperty("buffer",{}));
        if(!(rate.isInt()||rate.isInt64()||rate.isDouble())||!std::isfinite(double(rate))||
           double(rate)<=0||!buffer||*buffer==0)return {};
        AudioPinDraft draft;
        for(size_t side=0;side<2;++side){
            const auto source=a.getProperty(side?"outputNames":"inputNames",{});
            const auto* names=source.getArray();if(!names||names->size()>limit)return {};
            // Duplicate or blank driver captions never change the physical index.
            for(const auto& n:*names){if(!n.isString())return {};draft.names[side].add(n.toString());}
            const auto mask=parseMask(a.getProperty(side?"enabledOutputs":"enabledInputs",{}),names->size());
            if(!mask)return {};
            draft.staged[side]=draft.installed[side]=*mask;
        }
        draft.opened=a;
        return draft;
    }
    bool canApply()const{return staged!=installed&&staged[1].count()>=2;}
    juce::var request(const juce::String& id)const{
        if(!canApply()||id.isEmpty()||id.length()>64)return {};
        auto c=std::make_unique<juce::DynamicObject>();
        for(const char* x:{"backend","captureDevice","playbackDevice"})c->setProperty(x,opened.getProperty(x,{}));
        c->setProperty("sampleRate",opened.getProperty("rate",{}));
        c->setProperty("bufferSize",opened.getProperty("buffer",{}));
        c->setProperty("enabledInputs",pins(staged[0]));c->setProperty("enabledOutputs",pins(staged[1]));
        auto r=std::make_unique<juce::DynamicObject>();
        r->setProperty("action","nativeAudioPinsApply");r->setProperty("requestId",id);
        r->setProperty("expectedDeviceGeneration",opened.getProperty("deviceGeneration",{}));
        r->setProperty("config",juce::var(c.release()));return juce::var(r.release());
    }
    bool matches(const juce::var& a,bool snapshot)const{
        for(const char* key:{"backend","captureDevice","playbackDevice"})
            if(a.getProperty(key,{})!=opened.getProperty(key,{}))return false;
        const auto rate=a.getProperty(snapshot?"sampleRate":"rate",{});
        if(!(rate.isDouble()||rate.isInt()||rate.isInt64())||double(rate)!=double(opened.getProperty("rate",{}))||
           integer(a.getProperty(snapshot?"bufferFrames":"buffer",{}))!=integer(opened.getProperty("buffer",{})))return false;
        for(size_t side=0;side<2;++side)
            if(parseMask(a.getProperty(side?"enabledOutputs":"enabledInputs",{}),names[side].size())!=staged[side])return false;
        return true;
    }
};
}
