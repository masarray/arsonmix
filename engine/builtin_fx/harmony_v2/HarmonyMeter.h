// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace arsonmix::harmony_v2 {
// Four aligned stem peaks: delayed dry, third, fifth, lower third.
// Audio-thread owned. Publish only the packed, completed 10 ms frame.
class HarmonyMeter {
public:
    using Frame = std::uint64_t;
    static constexpr std::size_t lanes = 4;
    void prepare(double rate) noexcept
    {
        interval_ = rate >= 32000. && rate <= 192000.
            ? static_cast<unsigned>(std::lround(rate * .01)) : 1u;
        count_ = 0;
        peaks_.fill(0.f);
        frame_ = 0;
    }
    void observe(std::size_t lane,float sample) noexcept
    {
        if (lane < lanes && std::isfinite(sample))
            peaks_[lane] = std::max(peaks_[lane],std::abs(sample));
    }
    void finishSample() noexcept
    {
        if (++count_ < interval_) return;
        Frame next = 0;
        for (std::size_t i=0;i<lanes;++i) {
            const auto q = static_cast<Frame>(std::min(peaks_[i],1.f)*65535.f+.5f);
            next |= q << (16*i);
        }
        frame_ = next;
        peaks_.fill(0.f);
        count_ = 0;
    }
    Frame frame() const noexcept { return frame_; }
    static float level(Frame frame,std::size_t lane) noexcept
    {
        return lane < lanes ? float((frame >> (16*lane)) & 0xffffu)/65535.f : 0.f;
    }
private:
    std::array<float,lanes> peaks_{};
    unsigned interval_ = 1, count_ = 0;
    Frame frame_ = 0;
};
}
