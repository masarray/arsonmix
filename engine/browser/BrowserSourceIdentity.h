// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace armix::browser {
// Stable internal PCM identity; 1 = Music Player, 2 = SoundPad.
// The existing serialized virtual stereo slot carries this ID, never a
// physical pin. Operator intent/readback uses BROWSER, not PLAYER.
inline constexpr std::uint64_t sourceId=3;
}
