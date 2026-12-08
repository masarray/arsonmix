// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace armix::browser_probe {
// Called only from the CEF audio capture thread; inspected after CefShutdown.
struct StereoProbe {
    explicit StereoProbe(int expectedRate=48000):expectedRate_(expectedRate) {}
    void start(int channels, int rate) noexcept {
        rate_ = rate;
        stereo_ = channels == 2 && rate == expectedRate_;
        crossing_.fill(0);
        last_.fill(0);
        activeFrames_ = 0;
    }

    void packet(const float* const* audio, int frames) noexcept {
        if (!stereo_ || !audio || !audio[0] || !audio[1] || frames <= 0 || frames > 4800) return;
        for (int i=0;i<frames;++i) {
            const float left=audio[0][i],right=audio[1][i];
            if (!std::isfinite(left)||!std::isfinite(right)) { bad_=true;continue; }
            if (activeFrames_==0 && std::abs(left)+std::abs(right)<.01f) continue;
            if (activeFrames_>=rate_) continue;
            const std::array<float,2> next{left,right};
            for (unsigned j=0;j<2;++j) {
                if(last_[j]<=0 && next[j]>0) ++crossing_[j];
            }
            last_=next;
            ++activeFrames_;
        }
        if (stereo_ && !bad_ && activeFrames_>=rate_/2) {
            const double l=frequency(0),r=frequency(1);
            stereoTone_ = stereoTone_ || (std::abs(l-440)<=5 && std::abs(r-660)<=5);
        }
    }
    bool pass() const noexcept { return stereoTone_ && !bad_; }
    double frequency(unsigned lane) const noexcept {
        return activeFrames_ ? double(crossing_[lane])*rate_/activeFrames_ : 0;
    }
    int activeFrames() const noexcept { return activeFrames_; }

private:
    std::array<unsigned,2> crossing_{};
    std::array<float,2> last_{};
    const int expectedRate_;
    int rate_=0,activeFrames_=0;
    bool stereo_=false,bad_=false,stereoTone_=false;
};
}
