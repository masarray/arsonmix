// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>

namespace armix::ui {
// CONTROL only. Time passing is not a negative DSP receipt. A stopped
// callback can still consume the request after the same graph/FX recovers.
// Dropping its only consumer strands the processor's in-flight state.
template<class Poll, class Retained>
bool nativeFxReceiptReady(Poll&& poll,std::uint32_t elapsedMs,Retained&& retained) {
    if(poll())return true;
    return elapsedMs>=3000u&&!retained();
}
}
