// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "SmartState.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <mutex>

namespace rappson {
// The first shipping host ABI uses absolute key/scale plus per-pitch-class
// XOR overrides. This lets host key/scale automation take effect immediately
// without writing other host parameters from the realtime thread.
// Editor snapshots and disk presets remain absolute enabled-note masks.
template<bool Smart> class HostPortImpl final : public ParameterPort {
public:
    static juce::String id(Param p){
        const auto s=parameterId(p);return juce::String::fromUTF8(s.data(),static_cast<int>(s.size()));
    }
    static bool isNote(Param p) noexcept{return index(p)>=index(Param::note0)&&index(p)<=index(Param::note11);}
    static juce::AudioProcessorValueTreeState::ParameterLayout layout(){
        juce::AudioProcessorValueTreeState::ParameterLayout out;
        const auto initial=Smart?smartDefaults():cleanStartSnapshot();
        for(unsigned i=0;i<index(Param::count);++i){
            const auto p=static_cast<Param>(i);const auto r=range(p);
            if constexpr(Smart)if(!smartParameter(p))continue;
            auto name=id(p);
            if(isNote(p))name+=" override";
            out.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id(p),1},name,
                juce::NormalisableRange<float>{r.lo,r.hi,r.step},isNote(p)?0.f:initial[i]));
        }
        return out;
    }
    explicit HostPortImpl(juce::AudioProcessorValueTreeState& state){
        for(unsigned i=0;i<index(Param::count);++i){
            const auto p=static_cast<Param>(i);
            if constexpr(Smart)if(!smartParameter(p))continue;
            params_[i]=state.getParameter(id(p));raw_[i]=state.getRawParameterValue(id(p));
            jassert(params_[i]&&raw_[i]);
        }
    }
    ~HostPortImpl() override {for(unsigned i=0;i<index(Param::count);++i)end(static_cast<Param>(i));}
    juce::RangedAudioParameter* parameter(Param p)const noexcept{return params_[index(p)];}
    float read(Param p)const noexcept override {
        if constexpr(Smart)if(!smartParameter(p))return defaults_[index(p)];
        if(!isNote(p))return raw_[index(p)]->load(std::memory_order_relaxed);
        const auto mask=effectiveMask();
        return static_cast<float>((mask>>(index(p)-index(Param::note0)))&1u);
    }
    std::uint64_t externalStateRevision()const noexcept override{return externalRevision_.load();}
    bool canRestore()const noexcept override{return true;}
    void begin(Param p)override {const auto i=index(p);if(params_[i]&&!active_[i]){active_[i]=true;params_[i]->beginChangeGesture();}}
    void end(Param p)override {const auto i=index(p);if(active_[i]){active_[i]=false;params_[i]->endChangeGesture();}}
    void write(Param p,float v)override {
        std::lock_guard<std::recursive_mutex> lock(writer_);
        if(revision_.load()&1u)return;
        if constexpr(Smart)if(!smartParameter(p))return;
        v=sanitize(p,v);
        if(p==Param::key||p==Param::scale){
            auto s=capture();if(s[index(p)]==v)return;s[index(p)]=v;
            const auto mask=scaleMask(static_cast<unsigned>(s[index(Param::key)]),static_cast<unsigned>(s[index(Param::scale)]));
            for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=static_cast<float>((mask>>i)&1u);
            restore(s);return;
        }
        if(isNote(p)){
            const auto mask=effectiveMask();const unsigned bit=1u<<(index(p)-index(Param::note0));
            if(v==0.f&&mask==bit)return;
            const auto base=baseMask();
            v=static_cast<float>((v>.5f)!=((base&bit)!=0));
        }
        setRaw(p,v,true);
    }
    // Compound non-RT writer. Host automation remains independent scalar
    // events. Audio reads a bounded snapshot and retains its previous state
    // if a compound writer overlaps. No lock is acquired by audio.
    bool restore(const Snapshot& s)override{return restoreImpl(s,true);}
    bool restoreFromHost(const Snapshot& s){return restoreImpl(s,false);}
    bool audioSnapshot(Snapshot& dst) noexcept {
        const auto before=revision_.load();
        if(before&1u)return false;
        Snapshot next{};
        for(unsigned i=0;i<index(Param::count);++i){
            if constexpr(Smart){if(!raw_[i]){next[i]=defaults_[i];continue;}}
            next[i]=raw_[i]->load();
        }
        if(revision_.load()!=before)return false;
        if(rawCached_&&next==lastRaw_)return false;
        lastRaw_=next;rawCached_=true;
        decodeNotes(next);dst=next;return true;
    }
    template<class F> decltype(auto) withStateLock(F&& fn)const {
        std::lock_guard<std::recursive_mutex> lock(writer_);return fn();
    }
    Snapshot stateSnapshot()const {
        // Non-RT host save; serialize against preset/session replacement.
        std::lock_guard<std::recursive_mutex> lock(writer_);
        if(revision_.load()&1u)return beforeRestore_;
        Snapshot next{};
        for(unsigned i=0;i<index(Param::count);++i){
            if constexpr(Smart){if(!raw_[i]){next[i]=defaults_[i];continue;}}
            next[i]=raw_[i]->load();
        }
        decodeNotes(next);return next;
    }
private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    unsigned baseMask()const noexcept{
        return scaleMask(static_cast<unsigned>(read(Param::key)),static_cast<unsigned>(read(Param::scale)));
    }
    unsigned effectiveMask()const noexcept{
        const auto base=baseMask();auto mask=base;
        for(unsigned i=0;i<12;++i)if(raw_[index(offset(Param::note0,i))]->load(std::memory_order_relaxed)>.5f)mask^=1u<<i;
        return mask?mask:base;
    }
    static void decodeNotes(Snapshot& s)noexcept{
        for(unsigned i=0;i<index(Param::count);++i)s[i]=sanitize(static_cast<Param>(i),s[i]);
        const auto base=scaleMask(static_cast<unsigned>(s[index(Param::key)]),static_cast<unsigned>(s[index(Param::scale)]));
        auto mask=base;
        for(unsigned i=0;i<12;++i)if(s[index(offset(Param::note0,i))]>.5f)mask^=1u<<i;
        if(!mask)mask=base;
        for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=static_cast<float>((mask>>i)&1u);
    }
    bool restoreImpl(const Snapshot& s,bool gestures){
        if constexpr(Smart){if(!validSmartSnapshot(s))return false;}
        else if(!validSnapshot(s))return false;
        std::lock_guard<std::recursive_mutex> lock(writer_);
        // Reject a recursive restore from a host notification, not the audio.
        if(revision_.load()&1u)return false;
        beforeRestore_=stateSnapshot();
        revision_.fetch_add(1);
        struct End {std::atomic<std::uint64_t>& r;~End(){r.fetch_add(1);}} end{revision_};
        const auto base=scaleMask(static_cast<unsigned>(s[index(Param::key)]),static_cast<unsigned>(s[index(Param::scale)]));
        for(unsigned i=0;i<index(Param::count);++i){
            const auto p=static_cast<Param>(i);float v=s[i];
            if constexpr(Smart)if(!smartParameter(p))continue;
            if(isNote(p))v=static_cast<float>((v>.5f)!=((base&(1u<<(i-index(Param::note0))))!=0));
            setRaw(p,v,gestures);
        }
        if(!gestures)externalRevision_.fetch_add(1);
        return true;
    }
    void setRaw(Param p,float v,bool gestures){
        const auto i=index(p);auto* param=params_[i];
        const auto normalized=param->convertTo0to1(v);
        if(std::abs(param->getValue()-normalized)<1.e-7f)return;
        const bool own=gestures&&!active_[i];if(own)begin(p);
        param->setValueNotifyingHost(normalized);
        if(own)end(p);
    }
    std::array<juce::RangedAudioParameter*,index(Param::count)> params_{};
    std::array<std::atomic<float>*,index(Param::count)> raw_{};
    std::array<bool,index(Param::count)> active_{};
    mutable std::recursive_mutex writer_;
    std::atomic<std::uint64_t> revision_{0},externalRevision_{0};
    Snapshot beforeRestore_{},lastRaw_{}; // lastRaw_ is exclusively audio-owned
    bool rawCached_=false;
    inline static const Snapshot defaults_=Smart?smartDefaults():cleanStartSnapshot();
};
using HostPort=HostPortImpl<false>;
using SmartHostPort=HostPortImpl<true>;
}
