// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>

namespace armix::browser {
inline constexpr std::uint64_t browserMiB=1024ull*1024;
// A commit ceiling is NOT a reservation. Retain the old minimum/baseline
// on small or busy machines; lift the artificial 3 GiB ceiling only with
// actual RAM and commit headroom, while preserving mixer/system reserve.
constexpr std::uint64_t browserCommitBudget(bool available,std::uint64_t totalPhys,
                                            std::uint64_t availPhys,std::uint64_t availCommit)noexcept{
    if(!available)return 1536*browserMiB;
    const auto baseline=std::clamp(totalPhys/4,768*browserMiB,3072*browserMiB);
    const auto reserve=std::max(1024*browserMiB,totalPhys/8);
    const auto free=std::min(availPhys,availCommit);
    const auto extraHeadroom=free>reserve?free-reserve:0;
    const auto candidate=std::min({totalPhys/4,6144*browserMiB,extraHeadroom});
    return std::max(baseline,candidate);
}
}
