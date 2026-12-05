// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyV2Parameters.h"
#include <juce_core/juce_core.h>
#include <memory>

namespace arsonmix::harmony_v2 {
struct PortablePreset {
    static juce::var encode(const ParameterValues& values) {
        if(!validValues(values))return {};
        auto data=std::make_unique<juce::DynamicObject>();
        for(std::size_t i=0;i<values.size();++i) {
            const auto& p=parameterSpecs[i];
            data->setProperty(p.id,p.step==1.f?juce::var(static_cast<int>(values[i])):
                juce::var(static_cast<double>(values[i])));
        }
        return juce::var(data.release());
    }
    static bool decode(const juce::var& object,ParameterValues& out) {
        if(!object.isObject())return false;
        const auto count=object.getDynamicObject()->getProperties().size();
        if(count!=int(parameterSpecs.size())&&count!=int(legacyParameterCount))return false;
        ParameterValues result{}; // old presets preserve legacy mode 0
        for(std::size_t i=0;i<std::size_t(count);++i) {
            const auto value=object.getProperty(parameterSpecs[i].id,{});
            if(!(value.isInt()||value.isDouble())||
                (parameterSpecs[i].step==1.f&&!value.isInt()))return false;
            const double x=static_cast<double>(value);
            if(!std::isfinite(x)||x<parameterSpecs[i].low||x>parameterSpecs[i].high)return false;
            result[i]=static_cast<float>(x);
        }
        if(!validValues(result))return false;
        out=result;return true;
    }
};
}
