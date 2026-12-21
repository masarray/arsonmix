// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../HarmonyMusicKey.h"

namespace arsonmix::harmony_v2 {
// Single audio owner. Read-only tonal evidence, never mixed into the vocal.
class HarmonyMusicGuide final {
public:
    void prepare(double rate) noexcept {
        limit_=detector_.prepare(rate)?static_cast<int>(rate*1.5):0;
        source_=0;hasAudio_=false;age_=limit_;
    }
    void select(std::uint64_t source) noexcept {
        if(source!=source_){source_=source;reset();}
    }
    void observe(std::uint64_t source,const float* l,const float* r,int frames) noexcept {
        if(limit_<=0||source==0||source!=source_||!l||!r||frames<=0)return;
        detector_.process(l,r,frames);age_=0;hasAudio_=true;
    }
    void advance(int samples) noexcept {
        if(!hasAudio_||samples<=0)return;
        if(samples>=limit_-age_)reset();
        else age_+=samples;
    }
    armix::harmony::MusicKeyEstimate estimate() const noexcept {
        return hasAudio_?detector_.estimate():armix::harmony::MusicKeyEstimate{};
    }
private:
    void reset() noexcept {detector_.reset();hasAudio_=false;age_=limit_;}
    armix::harmony::MusicKeyDetector detector_{};
    std::uint64_t source_=0;
    int limit_=0,age_=0;
    bool hasAudio_=false;
};
}
