// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ParameterIds.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <stdexcept>
#include <functional>

namespace rappson {
// Construct on the message thread after APVTS is fully initialized. The
// processor owns APVTS and must outlive both this adapter and the Editor.
// Supply an explicit mapping: preview enum ordinals are NOT persisted IDs.
// The actual processor must implement key/scale mask policy and DSP itself.
class ApvtsParameterPort final : public ParameterPort {
public:
    using IdMap = std::array<juce::String,index(Param::count)>;
    using CompoundRestore=std::function<bool(const Snapshot&)>;
    static IdMap canonicalIds(){
        IdMap result{};
        for(std::size_t i=0;i<result.size();++i){
            const auto id=parameterIds[i];
            result[i]=juce::String::fromUTF8(id.data(),static_cast<int>(id.size()));
        }
        return result;
    }
    explicit ApvtsParameterPort(juce::AudioProcessorValueTreeState& state):ApvtsParameterPort(state,canonicalIds()){}
    ApvtsParameterPort(juce::AudioProcessorValueTreeState& state,const IdMap& ids,CompoundRestore restoreTransaction={}):compoundRestore(std::move(restoreTransaction)) {
        for(std::size_t i=0;i<ids.size();++i) {
            auto* p=state.getParameter(ids[i]);auto* raw=state.getRawParameterValue(ids[i]);
            if(p==nullptr||raw==nullptr)throw std::invalid_argument("Missing RappSon parameter: "+ids[i].toStdString());
            for(std::size_t j=0;j<i;++j)if(params[j]==p)throw std::invalid_argument("Duplicate RappSon parameter mapping");
            const auto r=range(static_cast<Param>(i));const auto native=p->getNormalisableRange();
            if(std::abs(native.start-r.lo)>.001f||std::abs(native.end-r.hi)>.001f||
               std::abs(native.interval-r.step)>.001f)
                throw std::invalid_argument("Parameter range mismatch: "+ids[i].toStdString());
            params[i]=p;values[i]=raw;
        }
    }
    ~ApvtsParameterPort() override {for(unsigned i=0;i<index(Param::count);++i)end(static_cast<Param>(i));}
    ApvtsParameterPort(const ApvtsParameterPort&)=delete;
    ApvtsParameterPort& operator=(const ApvtsParameterPort&)=delete;
    // The future processor supplies a non-RT, validated compound transaction.
    // Do not emulate it by a series of unrelated parameter writes.
    bool canRestore() const noexcept override {return static_cast<bool>(compoundRestore);}
    bool restore(const Snapshot& s) override {return validSnapshot(s)&&compoundRestore&&compoundRestore(s);}
    float read(Param p) const noexcept override {return values[index(p)]->load(std::memory_order_relaxed);}
    void begin(Param p) override {auto i=index(p);if(!active[i]){params[i]->beginChangeGesture();active[i]=true;}}
    void end(Param p) override {auto i=index(p);if(active[i]){params[i]->endChangeGesture();active[i]=false;}}
    void write(Param p,float value) override {
        const auto i=index(p);auto* param=params[i];const bool own=!active[i];
        const float normalizedValue=param->convertTo0to1(sanitize(p,value));
        if(std::abs(param->getValue()-normalizedValue)<1.e-7f)return;
        if(own)begin(p);
        param->setValueNotifyingHost(normalizedValue);
        if(own)end(p);
    }
private:
    std::array<juce::RangedAudioParameter*,index(Param::count)> params{};
    std::array<std::atomic<float>*,index(Param::count)> values{};
    std::array<bool,index(Param::count)> active{};
    CompoundRestore compoundRestore;
};
}
