// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
namespace armix::mixer {
// Source identities are mixer ingress keys, not app PIDs or device pin indexes.
// Player=1, SoundPad=2, Browser reserves 3. External Windows App=4.
inline constexpr std::uint64_t applicationPcmSourceId=4;
// No producer is ever admitted for the parked key. It only holds a previously
// active application's prepared track/tail alive when explicitly unassigned.
inline constexpr std::uint64_t parkedApplicationPcmSourceId=5;
constexpr bool isEphemeralApplicationPcmSource(std::uint64_t id) noexcept {
    return id==applicationPcmSourceId||id==parkedApplicationPcmSourceId;
}
inline constexpr std::size_t maxVirtualPcmSources=4;
}
