// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "CanonicalMixerProjection.h"
#include <array>

namespace armix::native_mixer {
// Same six V51 steps as the approved GEQ31 WebView. Only CHANNEL-ID
// telemetry from the accepted graph can light a row. A missing stereo
// side is independent; mirror only an explicitly mono strip.
inline int fxMeterLedSteps(const juce::var& level) noexcept {
    const auto peak=finiteNumber(level);
    if(!peak||*peak<=0.)return 0;
    const auto db=20.*std::log10(*peak);
    int count=0;
    for(const double threshold:{-50.,-40.,-30.,-20.,-10.,-3.})
        if(db>=threshold)++count;
    return count;
}
inline std::array<int,2> nativeFxStereoMeter(const MixerProjection& projection,const juce::var& snapshot,
        std::uint64_t epoch,std::uint64_t channel,std::size_t slot,const juce::String& token) {
    if(!projection.admitted||projection.logicalOnly||projection.epoch!=epoch||token.isEmpty())return {};
    const auto* row=projection.find(channel);
    if(!row||slot>=row->effects.size()||row->effects[slot].instance!=token)return {};
    const auto t=snapshot.getProperty("telemetry",{});
    if(t.getProperty("channelMeterGraphRevision",{})!=juce::var(decimalText(projection.revision)))return {};
    const auto meters=t.getProperty("channelMeterRmsPeak",{});
    const auto meter=meters.getProperty(juce::Identifier(decimalText(channel)),{});
    const int left=fxMeterLedSteps(meter.isObject()?meter.getProperty("peakL",{}):meter);
    const int right=row->stereo?fxMeterLedSteps(meter.getProperty("peakR",{})):left;
    return {left,right};
}
}
