// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicChannelRoster.h"
#include <juce_core/juce_core.h>

namespace armix::mixer {
// CONTROL-only coordinates in the current accepted PCM revision.
struct NativeFxBypassTarget final {
    ChannelId channel{};
    int slot=-1; // -1 is the rack master, not an insert
    juce::String instanceId;
};
inline constexpr std::size_t maxNativeFxBypassGroup=128;
}
