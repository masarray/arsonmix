// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
namespace arsonmix::harmony_v2 {
// Persisted numeric identities; append only.
enum class Mode { legacy=0, harmony=1, shift=2 };
constexpr bool validMode(Mode m) noexcept {
    return m==Mode::legacy||m==Mode::harmony||m==Mode::shift;
}
}
